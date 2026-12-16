/* Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
   file LICENSE.rst or https://cmake.org/licensing for details.  */
#include "cmCTestMultiProcessHandler.h"

#include <algorithm>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstddef> // IWYU pragma: keep
#include <cstdlib>
#include <functional>
#include <initializer_list>
#include <iostream>
#include <iterator>
#include <list>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stack>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include <cm/vector>
#include <cmext/algorithm>
#include <cmext/string_view>

#include <cm3p/json/value.h>
#include <cm3p/json/writer.h>
#include <cm3p/uv.h>

#include "cmsys/FStream.hxx"
#include "cmsys/SystemInformation.hxx"

#include "cmAffinity.h"
#include "cmCTest.h"
#include "cmCTestBinPacker.h"
#include "cmCTestRunTest.h"
#include "cmCTestTestHandler.h"
#include "cmCTestTypes.h"
#include "cmInstrumentationInterrupt.h"
#include "cmJSONState.h"
#include "cmListFileCache.h"
#include "cmRange.h"
#include "cmStringAlgorithms.h"
#include "cmSystemTools.h"
#include "cmUVJobServerClient.h"
#include "cmUnreachable.h"
#include "cmWorkingDirectory.h"

namespace {
// For unspecified parallelism, limit to the number of processors,
// but with a minimum greater than 1 so there is some parallelism.
constexpr unsigned long kParallelLevelMinimum = 2u;

// For "unbounded" parallelism, limit to a very high value.
// Under a job server, parallelism is effectively limited
// only by available job server tokens.
constexpr unsigned long kParallelLevelUnbounded = 0x10000u;

struct CostEntry
{
  std::string_view name;
  int prevRuns;
  float cost;
};

std::optional<CostEntry> splitCostLine(std::string_view line)
{
  std::string part;
  std::string_view::size_type pos1 = line.size();
  std::string_view::size_type pos2 = line.find_last_of(' ', pos1);
  auto findNext = [line, &part, &pos1, &pos2]() -> bool {
    if (pos2 != std::string_view::npos) {
      std::string_view sub = line.substr(pos2 + 1, pos1 - pos2 - 1);
      part.assign(sub.begin(), sub.end());
      pos1 = pos2;
      if (pos1 > 0) {
        pos2 = line.find_last_of(' ', pos1 - 1);
      }
      return true;
    }
    return false;
  };

  // parse the cost
  if (!findNext()) {
    return std::nullopt;
  }
  float cost = static_cast<float>(atof(part.c_str()));

  // parse the previous runs
  if (!findNext()) {
    return std::nullopt;
  }
  int prev = atoi(part.c_str());

  // from start to the last found space is the name
  return CostEntry{ line.substr(0, pos1), prev, cost };
}

std::string FixtureRepeatModeString(cmCTestTestHandler::FixtureRepeatMode mode)
{
  switch (mode) {
    case cmCTestTestHandler::FixtureRepeatMode::AroundAllRepeats:
      return "AROUND_ALL_REPEATS";
    case cmCTestTestHandler::FixtureRepeatMode::AroundEachRepeat:
      return "AROUND_EACH_REPEAT";
    case cmCTestTestHandler::FixtureRepeatMode::EachTestSeparately:
      return "EACH_TEST_SEPARATELY";
  }
  CM_UNREACHABLE;
}

// A fixture and everything ctest needs to decide how it repeats.
struct Fixture
{
  // The fixture's own setup and cleanup tests.
  std::set<int> SetupAndCleanupTests;
  // Those tests and the tests requiring the fixture, which together are
  // everything that repeats with it in AROUND_EACH_REPEAT mode.
  std::set<int> AllTests;
  // The modes the setup and cleanup tests request.  Each is mapped to one
  // test that requests it, so that a report of conflicting modes can name
  // the tests responsible.
  std::map<cmCTestTestHandler::FixtureRepeatMode, int> RequestedModes;
  // The mode CMake recorded as the CMP0224 default, taken from the first
  // setup or cleanup test that carries one.
  std::optional<cmCTestTestHandler::FixtureRepeatMode> DefaultMode;
};

}

namespace cmsys {
class RegularExpression;
}

class TestComparator
{
public:
  TestComparator(cmCTestMultiProcessHandler* handler)
    : Handler(handler)
  {
  }

  // Sorts tests in descending order of cost
  bool operator()(int index1, int index2) const
  {
    return this->Handler->Properties[index1]->Cost >
      this->Handler->Properties[index2]->Cost;
  }

private:
  cmCTestMultiProcessHandler* Handler;
};

cmCTestMultiProcessHandler::cmCTestMultiProcessHandler(
  cmCTest* ctest, cmCTestTestHandler* handler)
  : CTest(ctest)
  , TestHandler(handler)
  , ProcessorsAvailable(cmAffinity::GetProcessorsAvailable())
  , HaveAffinity(this->ProcessorsAvailable.size())
  , ParallelLevelDefault(kParallelLevelMinimum)
{
}

cmCTestMultiProcessHandler::~cmCTestMultiProcessHandler() = default;

// Set the tests
bool cmCTestMultiProcessHandler::SetTests(TestMap tests,
                                          PropertiesMap properties)
{
  this->PendingTests = std::move(tests);
  this->Properties = std::move(properties);
  this->Total = this->PendingTests.size();
  if (!this->CTest->GetShowOnly()) {
    this->ReadCostData();
    this->HasCycles = !this->CheckCycles();
    this->HasInvalidGeneratedResourceSpec =
      !this->CheckGeneratedResourceSpec();
    if (this->HasCycles || this->HasInvalidGeneratedResourceSpec ||
        !this->ComputeFixtureRepetition()) {
      return false;
    }
    this->CreateTestCostList();
  }
  return true;
}

bool cmCTestMultiProcessHandler::ComputeFixtureRepetition()
{
  using Mode = cmCTestTestHandler::FixtureRepeatMode;

  if (this->RepeatMode == cmCTest::Repeat::Never || this->RepeatCount <= 1) {
    return true;
  }

  // Collect the tests taking part in each fixture and the modes its own
  // setup and cleanup tests ask for.
  std::map<std::string, Fixture> fixtures;
  for (auto const& p : this->Properties) {
    int const test = p.first;
    auto const& props = *p.second;
    for (std::string const& name : props.FixturesRequired) {
      fixtures[name].AllTests.insert(test);
    }
    for (std::set<std::string> const* own :
         { &props.FixturesSetup, &props.FixturesCleanup }) {
      for (std::string const& name : *own) {
        Fixture& fixture = fixtures[name];
        fixture.SetupAndCleanupTests.insert(test);
        fixture.AllTests.insert(test);
        if (props.RequestedFixtureRepeatMode) {
          fixture.RequestedModes.emplace(*props.RequestedFixtureRepeatMode,
                                         test);
        } else if (!fixture.DefaultMode) {
          fixture.DefaultMode = props.DefaultFixtureRepeatMode;
        }
      }
    }
  }

  // Resolve each fixture's mode.  A mode requested by one of its own tests
  // applies to the whole fixture, so its own tests must agree.
  std::map<std::string, Mode> fixtureMode;
  for (auto const& fi : fixtures) {
    Fixture const& fixture = fi.second;
    if (fixture.RequestedModes.size() > 1) {
      std::string e = cmStrCat(
        "Error: the setup and cleanup tests of fixture \""_s, fi.first,
        "\" request conflicting FIXTURE_REPEAT_MODE values:\n"_s);
      for (auto const& r : fixture.RequestedModes) {
        e = cmStrCat(std::move(e), "  \""_s, this->GetName(r.second),
                     "\" requests "_s, FixtureRepeatModeString(r.first), '\n');
      }
      e += "All setup and cleanup tests of a fixture must request the same "
           "mode.\n";
      cmCTestLog(this->CTest, ERROR_MESSAGE, e);
      return false;
    }
    fixtureMode[fi.first] = !fixture.RequestedModes.empty()
      ? fixture.RequestedModes.begin()->first
      : fixture.DefaultMode.value_or(Mode::EachTestSeparately);
  }

  // Fixtures that share a test repeat together, so they must agree as well.
  // Otherwise a test could repeat with one fixture after another fixture it
  // takes part in has been cleaned up.
  for (auto const& p : this->Properties) {
    auto const& props = *p.second;
    std::map<Mode, std::string> modes;
    for (std::set<std::string> const* used :
         { &props.FixturesSetup, &props.FixturesCleanup,
           &props.FixturesRequired }) {
      for (std::string const& name : *used) {
        modes.emplace(fixtureMode[name], name);
      }
    }
    if (modes.size() > 1) {
      std::string e = cmStrCat("Error: test \""_s, this->GetName(p.first),
                               "\" takes part in fixtures with conflicting "
                               "FIXTURE_REPEAT_MODE values:\n"_s);
      for (auto const& m : modes) {
        e = cmStrCat(std::move(e), "  fixture \""_s, m.second, "\" uses "_s,
                     FixtureRepeatModeString(m.first), '\n');
      }
      e += "Fixtures that share a test must use the same mode.\n";
      cmCTestLog(this->CTest, ERROR_MESSAGE, e);
      return false;
    }
  }

  // Record what the resolved modes ask of each fixture's tests.
  for (auto const& fi : fixtures) {
    switch (fixtureMode[fi.first]) {
      case Mode::AroundAllRepeats:
        this->TestsRunOnce.insert(fi.second.SetupAndCleanupTests.begin(),
                                  fi.second.SetupAndCleanupTests.end());
        break;
      case Mode::AroundEachRepeat:
        this->AddRepeatGroup(fi.second.AllTests);
        break;
      case Mode::EachTestSeparately:
        break;
    }
  }

  // Record what each group needs to repeat itself.
  for (auto& group : this->RepeatGroups) {
    group.RepetitionsLeft = this->RepeatCount - 1;
    group.Unfinished = group.Tests.size();
    for (auto& t : group.Tests) {
      // Keep only dependencies within the group.  Dependencies on other
      // tests are satisfied once, by the group's first repetition.
      for (int depend : this->PendingTests[t.first].Depends) {
        if (cm::contains(group.Tests, depend)) {
          t.second.insert(depend);
        }
      }
    }
  }

  return true;
}

void cmCTestMultiProcessHandler::AddRepeatGroup(std::set<int> const& tests)
{
  // Reuse the group of any test that is already in one, so that fixtures
  // sharing a test end up repeating together.
  int groupNumber = -1;
  for (int test : tests) {
    auto const gi = this->RepeatGroupOfTest.find(test);
    if (gi != this->RepeatGroupOfTest.end()) {
      groupNumber = gi->second;
      break;
    }
  }
  if (groupNumber < 0) {
    groupNumber = static_cast<int>(this->RepeatGroups.size());
    this->RepeatGroups.emplace_back();
  }
  RepeatGroup& group = this->RepeatGroups[groupNumber];

  for (int test : tests) {
    auto const gi = this->RepeatGroupOfTest.find(test);
    if (gi == this->RepeatGroupOfTest.end()) {
      this->RepeatGroupOfTest[test] = groupNumber;
      group.Tests[test];
    } else if (gi->second != groupNumber) {
      // Move the tests of the other group over.  It is left behind empty in
      // RepeatGroups, where no test refers to it any more.
      RepeatGroup& other = this->RepeatGroups[gi->second];
      for (auto const& t : other.Tests) {
        this->RepeatGroupOfTest[t.first] = groupNumber;
      }
      group.Tests.insert(other.Tests.begin(), other.Tests.end());
      other.Tests.clear();
    }
  }
}

// Set the max number of tests that can be run at the same time.
void cmCTestMultiProcessHandler::SetParallelLevel(std::optional<size_t> level)
{
  this->ParallelLevel = level;

  if (!this->ParallelLevel) {
    // '-j' was given with no value.  Limit by number of processors.
    cmsys::SystemInformation info;
    info.RunCPUCheck();
    unsigned long processorCount = info.GetNumberOfLogicalCPU();

    if (std::optional<std::string> fakeProcessorCount =
          cmSystemTools::GetEnvVar(
            "__CTEST_FAKE_PROCESSOR_COUNT_FOR_TESTING")) {
      unsigned long pc = 0;
      if (cmStrToULong(*fakeProcessorCount, &pc)) {
        processorCount = pc;
      } else {
        cmSystemTools::Error("Failed to parse fake processor count: " +
                             *fakeProcessorCount);
      }
    }

    this->ParallelLevelDefault =
      std::max(kParallelLevelMinimum, processorCount);
  }
}

size_t cmCTestMultiProcessHandler::GetParallelLevel() const
{
  if ((this->ParallelLevel && *this->ParallelLevel == 0) ||
      (!this->ParallelLevel && this->JobServerClient)) {
    return kParallelLevelUnbounded;
  }
  if (this->ParallelLevel) {
    return *this->ParallelLevel;
  }
  return this->ParallelLevelDefault;
}

void cmCTestMultiProcessHandler::SetTestLoad(unsigned long load)
{
  this->TestLoad = load;

  std::string fake_load_value;
  if (cmSystemTools::GetEnv("__CTEST_FAKE_LOAD_AVERAGE_FOR_TESTING",
                            fake_load_value)) {
    if (!cmStrToULong(fake_load_value, &this->FakeLoadForTesting)) {
      cmSystemTools::Error("Failed to parse fake load value: " +
                           fake_load_value);
    }
  }
}

bool cmCTestMultiProcessHandler::Complete()
{
  return this->Completed == this->Total;
}

void cmCTestMultiProcessHandler::InitializeLoop()
{
  this->Loop.init();
  this->StartNextTestsOnIdle_.init(*this->Loop, this);
  this->StartNextTestsOnTimer_.init(*this->Loop, this);

  this->JobServerClient = cmUVJobServerClient::Connect(
    *this->Loop, /*onToken=*/[this]() { this->JobServerReceivedToken(); },
    /*onDisconnect=*/nullptr);
  if (this->JobServerClient) {
    cmCTestLog(this->CTest, OUTPUT, "Connected to MAKE jobserver\n"_s);
  }
}

void cmCTestMultiProcessHandler::FinalizeLoop()
{
  this->JobServerClient.reset();
  this->StartNextTestsOnTimer_.reset();
  this->StartNextTestsOnIdle_.reset();
  this->Loop.reset();
}

void cmCTestMultiProcessHandler::RunTests()
{
  this->CheckResume();
  if (this->HasCycles || this->HasInvalidGeneratedResourceSpec) {
    return;
  }
  this->TestHandler->SetMaxIndex(this->FindMaxIndex());

  if (this->Total != 0) {
    cmCTestOptionalLog(this->CTest, HANDLER_OUTPUT, this->Quiet, "Selected "_s,
                       this->Total,
                       this->Total > 1 ? " tests\n"_s : " test\n"_s);
  }

  this->InitializeLoop();
  this->StartNextTestsOnIdle();
  uv_run(this->Loop, UV_RUN_DEFAULT);
  this->FinalizeLoop();

  // A user interrupt (e.g. Ctrl+C) deliberately stops scheduling with tests
  // still pending, so skip the completion asserts in that case.  Canceled
  // launches release their resources, so AllResourcesAvailable() still holds.
  if (!this->StopTimePassed && !this->CheckStopOnFailure() &&
      cmInstrumentationInterrupt::PendingInterruptSignal() == 0) {
    assert(this->Complete());
    assert(this->PendingTests.empty());
  }
  assert(this->AllResourcesAvailable());

  // On interrupt, leave the checkpoint file intact so a later `ctest -F` can
  // resume from where this run left off; MarkFinished() would delete it.
  if (cmInstrumentationInterrupt::PendingInterruptSignal() == 0) {
    this->MarkFinished();
  }
  this->UpdateCostData();
}

void cmCTestMultiProcessHandler::StartTestProcess(int test)
{
  cmCTestOptionalLog(this->CTest, HANDLER_VERBOSE_OUTPUT, this->Quiet,
                     "test "_s, test, '\n');

  auto testRun = std::make_unique<cmCTestRunTest>(*this, test);

  if (this->RepeatMode != cmCTest::Repeat::Never) {
    auto const gi = this->RepeatGroupOfTest.find(test);
    if (gi != this->RepeatGroupOfTest.end()) {
      // The group repeats the test, so report the repetition it is running.
      int const left = this->RepeatGroups[gi->second].RepetitionsLeft;
      testRun->SetRunNumber(this->RepeatCount - left, this->RepeatCount);
    } else if (!cm::contains(this->TestsRunOnce, test)) {
      testRun->SetRepeatMode(this->RepeatMode);
      testRun->SetRunNumber(1, this->RepeatCount);
    }
  }
  if (this->UseResourceSpec) {
    testRun->SetUseAllocatedResources(true);
    testRun->SetAllocatedResources(this->AllocatedResources[test]);
  }

  // Find any failed dependencies for this test. We assume the more common
  // scenario has no failed tests, so make it the outer loop.
  for (std::string const& f : *this->Failed) {
    if (cm::contains(this->Properties[test]->RequireSuccessDepends, f)) {
      testRun->AddFailedDependency(f);
    }
  }

  if (!this->ResourceAvailabilityErrors[test].empty()) {
    std::string e = cmStrCat("Insufficient resources for test "_s,
                             this->Properties[test]->Name, ":\n\n"_s);
    for (auto const& it : this->ResourceAvailabilityErrors[test]) {
      switch (it.second) {
        case ResourceAvailabilityError::NoResourceType:
          e = cmStrCat(std::move(e), "  Test requested resources of type '"_s,
                       it.first, "' which does not exist\n"_s);
          break;

        case ResourceAvailabilityError::InsufficientResources:
          e = cmStrCat(std::move(e), "  Test requested resources of type '"_s,
                       it.first, "' in the following amounts:\n"_s);
          for (auto const& group : this->Properties[test]->ResourceGroups) {
            for (auto const& requirement : group) {
              if (requirement.ResourceType == it.first) {
                e = cmStrCat(std::move(e), "    "_s, requirement.SlotsNeeded,
                             requirement.SlotsNeeded == 1 ? " slot\n"_s
                                                          : " slots\n"_s);
              }
            }
          }
          e = cmStrCat(std::move(e),
                       "  but only the following units were available:\n"_s);
          for (auto const& res :
               this->ResourceAllocator.GetResources().at(it.first)) {
            e = cmStrCat(std::move(e), "    '"_s, res.first, "': "_s,
                         res.second.Total,
                         res.second.Total == 1 ? " slot\n"_s : " slots\n"_s);
          }
          break;
      }
      e = cmStrCat(std::move(e), '\n');
    }
    e = cmStrCat(std::move(e), "Resource spec file:\n\n  "_s,
                 this->ResourceSpecFile);

    // Handle insufficient resources
    auto const errorAction =
      this->Properties[test]->ResourceErrorAction.value_or(
        this->TestHandler->TestOptions.ResourceErrorAction);

    if (errorAction == cmCTestTypes::ResourceErrorAction::Skip) {
      cmCTestRunTest::StartFailure(std::move(testRun), this->Total, "",
                                   "SKIP_INSUFFICIENT_RESOURCES");
    } else { // "FAIL"
      cmCTestRunTest::StartFailure(std::move(testRun), this->Total, e,
                                   "Insufficient resources");
    }
    return;
  }

  cmWorkingDirectory workdir(this->Properties[test]->Directory);
  if (workdir.Failed()) {
    cmCTestRunTest::StartFailure(std::move(testRun), this->Total,
                                 workdir.GetError(),
                                 "Failed to change working directory");
    return;
  }

  // Ownership of 'testRun' has moved to another structure.
  // When the test finishes, FinishTestProcess will be called.
  cmCTestRunTest::StartTest(std::move(testRun), this->Completed, this->Total);
}

bool cmCTestMultiProcessHandler::AllocateResources(int index)
{
  if (!this->UseResourceSpec) {
    return true;
  }

  // If the test needs unavailable resources then do not allocate anything
  // because it will never run.  We will issue the recorded errors instead.
  if (!this->ResourceAvailabilityErrors[index].empty()) {
    return true;
  }

  std::map<std::string, std::vector<cmCTestBinPackerAllocation>> allocations;
  if (!this->TryAllocateResources(index, allocations)) {
    return false;
  }

  auto& allocatedResources = this->AllocatedResources[index];
  allocatedResources.resize(this->Properties[index]->ResourceGroups.size());
  for (auto const& it : allocations) {
    for (auto const& alloc : it.second) {
      bool result = this->ResourceAllocator.AllocateResource(
        it.first, alloc.Id, alloc.SlotsNeeded);
      (void)result;
      assert(result);
      allocatedResources[alloc.ProcessIndex][it.first].push_back(
        { alloc.Id, static_cast<unsigned int>(alloc.SlotsNeeded) });
    }
  }

  return true;
}

bool cmCTestMultiProcessHandler::TryAllocateResources(
  int index,
  std::map<std::string, std::vector<cmCTestBinPackerAllocation>>& allocations,
  std::map<std::string, ResourceAvailabilityError>* errors)
{
  allocations.clear();

  std::size_t processIndex = 0;
  for (auto const& process : this->Properties[index]->ResourceGroups) {
    for (auto const& requirement : process) {
      for (int i = 0; i < requirement.UnitsNeeded; ++i) {
        allocations[requirement.ResourceType].push_back(
          { processIndex, requirement.SlotsNeeded, "" });
      }
    }
    ++processIndex;
  }

  bool result = true;
  auto const& availableResources = this->ResourceAllocator.GetResources();
  for (auto& it : allocations) {
    if (!cm::contains(availableResources, it.first)) {
      if (errors) {
        (*errors)[it.first] = ResourceAvailabilityError::NoResourceType;
        result = false;
      } else {
        return false;
      }
    } else if (!cmAllocateCTestResourcesRoundRobin(
                 availableResources.at(it.first), it.second)) {
      if (errors) {
        (*errors)[it.first] = ResourceAvailabilityError::InsufficientResources;
        result = false;
      } else {
        return false;
      }
    }
  }

  return result;
}

void cmCTestMultiProcessHandler::DeallocateResources(int index)
{
  if (!this->UseResourceSpec) {
    return;
  }

  {
    auto& allocatedResources = this->AllocatedResources[index];
    for (auto const& processAlloc : allocatedResources) {
      for (auto const& it : processAlloc) {
        auto resourceType = it.first;
        for (auto const& it2 : it.second) {
          bool success = this->ResourceAllocator.DeallocateResource(
            resourceType, it2.Id, it2.Slots);
          (void)success;
          assert(success);
        }
      }
    }
  }
  this->AllocatedResources.erase(index);
}

bool cmCTestMultiProcessHandler::AllResourcesAvailable()
{
  for (auto const& it : this->ResourceAllocator.GetResources()) {
    for (auto const& it2 : it.second) {
      if (it2.second.Locked != 0) {
        return false;
      }
    }
  }

  return true;
}

void cmCTestMultiProcessHandler::CheckResourceAvailability()
{
  if (this->UseResourceSpec) {
    for (auto const& t : this->PendingTests) {
      std::map<std::string, std::vector<cmCTestBinPackerAllocation>>
        allocations;
      this->TryAllocateResources(t.first, allocations,
                                 &this->ResourceAvailabilityErrors[t.first]);
    }
  }
}

bool cmCTestMultiProcessHandler::CheckStopOnFailure()
{
  return this->CTest->GetStopOnFailure();
}

bool cmCTestMultiProcessHandler::CheckStopTimePassed()
{
  if (!this->StopTimePassed) {
    std::chrono::system_clock::time_point stop_time =
      this->CTest->GetStopTime();
    if (stop_time != std::chrono::system_clock::time_point() &&
        stop_time <= std::chrono::system_clock::now()) {
      this->SetStopTimePassed();
    }
  }
  return this->StopTimePassed;
}

void cmCTestMultiProcessHandler::SetStopTimePassed()
{
  if (!this->StopTimePassed) {
    cmCTestLog(this->CTest, ERROR_MESSAGE,
               "The stop time has been passed. "
               "Stopping all tests.\n"_s);
    this->StopTimePassed = true;
  }
}

bool cmCTestMultiProcessHandler::ResourceLocksAvailable(int test)
{
  return std::all_of(this->Properties[test]->ProjectResources.begin(),
                     this->Properties[test]->ProjectResources.end(),
                     [this](std::string const& r) -> bool {
                       return !cm::contains(this->ProjectResourcesLocked, r);
                     });
}

void cmCTestMultiProcessHandler::LockResources(int index)
{
  this->RunningCount += this->GetProcessorsUsed(index);

  auto* properties = this->Properties[index];

  this->ProjectResourcesLocked.insert(properties->ProjectResources.begin(),
                                      properties->ProjectResources.end());

  if (properties->RunSerial) {
    this->SerialTestRunning = true;
  }

  if (this->HaveAffinity && properties->WantAffinity) {
    size_t needProcessors = this->GetProcessorsUsed(index);
    assert(needProcessors <= this->ProcessorsAvailable.size());
    std::vector<size_t> affinity;
    affinity.reserve(needProcessors);
    for (size_t i = 0; i < needProcessors; ++i) {
      auto p = this->ProcessorsAvailable.begin();
      affinity.push_back(*p);
      this->ProcessorsAvailable.erase(p);
    }
    properties->Affinity = std::move(affinity);
  }
}

void cmCTestMultiProcessHandler::UnlockResources(int index)
{
  auto* properties = this->Properties[index];

  for (auto p : properties->Affinity) {
    this->ProcessorsAvailable.insert(p);
  }
  properties->Affinity.clear();

  for (std::string const& i : properties->ProjectResources) {
    this->ProjectResourcesLocked.erase(i);
  }

  if (properties->RunSerial) {
    this->SerialTestRunning = false;
  }

  this->RunningCount -= this->GetProcessorsUsed(index);
}

inline size_t cmCTestMultiProcessHandler::GetProcessorsUsed(int test)
{
  size_t processors = this->Properties[test]->Processors;
  size_t const parallelLevel = this->GetParallelLevel();
  // If processors setting is set higher than the -j
  // setting, we default to using all of the process slots.
  processors = std::min(processors, parallelLevel);
  // Cap tests that want affinity to the maximum affinity available.
  if (this->HaveAffinity && processors > this->HaveAffinity &&
      this->Properties[test]->WantAffinity) {
    processors = this->HaveAffinity;
  }
  return processors;
}

std::string cmCTestMultiProcessHandler::GetName(int test)
{
  return this->Properties[test]->Name;
}

void cmCTestMultiProcessHandler::StartTest(int test)
{
  if (this->JobServerClient) {
    // There is a job server.  Request a token and queue the test to run
    // when a token is received.  Note that if we do not get a token right
    // away it's possible that the system load will be higher when the
    // token is received and we may violate the test-load limit.  However,
    // this is unlikely because if we do not get a token right away, some
    // other job that's currently running must finish before we get one.
    this->JobServerClient->RequestToken();
    this->JobServerQueuedTests.emplace_back(test);
  } else {
    // There is no job server.  Start the test now.
    this->StartTestProcess(test);
  }
}

void cmCTestMultiProcessHandler::JobServerReceivedToken()
{
  assert(!this->JobServerQueuedTests.empty());
  int test = this->JobServerQueuedTests.front();
  this->JobServerQueuedTests.pop_front();
  if (cmInstrumentationInterrupt::PendingInterruptSignal() != 0) {
    // Interrupted (e.g. Ctrl+C): do not launch this queued test.  Its
    // resources were locked when it was queued in StartNextTests, and this
    // callback runs holding a job server token, so release both to keep the
    // scheduler's bookkeeping balanced (see the AllResourcesAvailable() and
    // token invariants checked after the loop).
    this->DeallocateResources(test);
    this->UnlockResources(test);
    this->JobServerClient->ReleaseToken();
    return;
  }
  this->StartTestProcess(test);
}

void cmCTestMultiProcessHandler::StartNextTests()
{
  // One or more events may be scheduled to call this method again.
  // Since this method has been called they are no longer needed.
  this->StartNextTestsOnIdle_.stop();
  this->StartNextTestsOnTimer_.stop();

  if (this->PendingTests.empty() || this->CheckStopTimePassed() ||
      (this->CheckStopOnFailure() && !this->Failed->empty()) ||
      cmInstrumentationInterrupt::PendingInterruptSignal() != 0) {
    // A user interrupt (e.g. Ctrl+C) stops scheduling: launch no further
    // tests. Tests already running receive the interrupt too and unwind on
    // their own.
    return;
  }

  size_t numToStart = 0;

  size_t const parallelLevel = this->GetParallelLevel();
  if (this->RunningCount < parallelLevel) {
    numToStart = parallelLevel - this->RunningCount;
  }

  if (numToStart == 0) {
    return;
  }

  // Don't start any new tests if one with the RUN_SERIAL property
  // is already running.
  if (this->SerialTestRunning) {
    return;
  }

  bool allTestsFailedTestLoadCheck = false;
  size_t minProcessorsRequired = this->GetParallelLevel();
  std::string testWithMinProcessors;

  cmsys::SystemInformation info;

  unsigned long systemLoad = 0;
  size_t spareLoad = 0;
  if (this->TestLoad > 0) {
    // Activate possible wait.
    allTestsFailedTestLoadCheck = true;

    // Check for a fake load average value used in testing.
    if (this->FakeLoadForTesting > 0) {
      systemLoad = this->FakeLoadForTesting;
      // Drop the fake load for the next iteration to a value low enough
      // that the next iteration will start tests.
      this->FakeLoadForTesting = 1;
    }
    // If it's not set, look up the true load average.
    else {
      systemLoad = static_cast<unsigned long>(ceil(info.GetLoadAverage()));
    }
    spareLoad =
      (this->TestLoad > systemLoad ? this->TestLoad - systemLoad : 0);

    // Don't start more tests than the spare load can support.
    numToStart = std::min(numToStart, spareLoad);
  }

  // Start tests in the preferred order, each subject to readiness checks.
  auto ti = this->OrderedTests.begin();
  while (numToStart > 0 && !this->SerialTestRunning &&
         cmInstrumentationInterrupt::PendingInterruptSignal() == 0 &&
         ti != this->OrderedTests.end()) {
    // Increment the test iterator now because the current list
    // entry may be deleted below.
    auto cti = ti++;
    int test = *cti;

    // We can only start a RUN_SERIAL test if no other tests are also
    // running.
    if (this->Properties[test]->RunSerial && this->RunningCount > 0) {
      continue;
    }

    // Exclude tests that depend on unfinished tests.
    if (!this->PendingTests[test].Depends.empty()) {
      continue;
    }

    size_t processors = this->GetProcessorsUsed(test);
    if (this->TestLoad > 0) {
      // Exclude tests that are too big to fit in the spare load.
      if (processors > spareLoad) {
        // Keep track of the smallest excluded test to report in message below.
        if (processors <= minProcessorsRequired) {
          minProcessorsRequired = processors;
          testWithMinProcessors = this->GetName(test);
        }
        continue;
      }

      // We found a test that fits in the spare load.
      allTestsFailedTestLoadCheck = false;
      cmCTestLog(this->CTest, DEBUG, "OK to run "_s, this->GetName(test),
                 ", it requires "_s, processors, " procs & system load is: "_s,
                 systemLoad, '\n');
    }

    // Exclude tests that are too big to fit in the concurrency limit.
    if (processors > numToStart) {
      continue;
    }

    // Exclude tests that depend on currently-locked project resources.
    if (!this->ResourceLocksAvailable(test)) {
      continue;
    }

    // Allocate system resources needed by this test.
    if (!this->AllocateResources(test)) {
      continue;
    }

    // Lock resources needed by this test.
    this->LockResources(test);

    // The test is ready to run.
    numToStart -= processors;
    this->OrderedTests.erase(cti);
    this->PendingTests.erase(test);
    this->StartTest(test);
  }

  if (allTestsFailedTestLoadCheck) {
    // Find out whether there are any non RUN_SERIAL tests left, so that the
    // correct warning may be displayed.
    bool onlyRunSerialTestsLeft = true;
    for (auto const& t : this->PendingTests) {
      if (!this->Properties[t.first]->RunSerial) {
        onlyRunSerialTestsLeft = false;
      }
    }
    cmCTestLog(this->CTest, HANDLER_VERBOSE_OUTPUT, "***** WAITING, "_s);

    if (this->SerialTestRunning) {
      cmCTestLog(this->CTest, HANDLER_VERBOSE_OUTPUT,
                 "Waiting for RUN_SERIAL test to finish."_s);
    } else if (onlyRunSerialTestsLeft) {
      cmCTestLog(this->CTest, HANDLER_VERBOSE_OUTPUT,
                 "Only RUN_SERIAL tests remain, awaiting available slot."_s);
    } else if (!testWithMinProcessors.empty()) {
      /* clang-format off */
      cmCTestLog(this->CTest, HANDLER_VERBOSE_OUTPUT,
        "System Load: "_s, systemLoad, ", "
        "Max Allowed Load: "_s, this->TestLoad, ", "
        "Smallest test "_s, testWithMinProcessors,
        " requires "_s, minProcessorsRequired);
      /* clang-format on */
    } else {
      /* clang-format off */
      cmCTestLog(this->CTest, HANDLER_VERBOSE_OUTPUT,
        "System Load: "_s, systemLoad, ", "
        "Max Allowed Load: "_s, this->TestLoad);
      /* clang-format on */
    }
    cmCTestLog(this->CTest, HANDLER_VERBOSE_OUTPUT, "*****\n"_s);

    // Try again later when the load might be lower.
    this->StartNextTestsOnTimer();
  }
}

void cmCTestMultiProcessHandler::StartNextTestsOnIdle()
{
  // Start more tests on the next loop iteration.
  this->StartNextTestsOnIdle_.start([](uv_idle_t* idle) {
    uv_idle_stop(idle);
    auto* self = static_cast<cmCTestMultiProcessHandler*>(idle->data);
    self->StartNextTests();
  });
}

void cmCTestMultiProcessHandler::StartNextTestsOnTimer()
{
  // Wait between 1 and 5 seconds before trying again.
  unsigned int const milliseconds = this->FakeLoadForTesting
    ? 10
    : (cmSystemTools::RandomNumber() % 5 + 1) * 1000;
  this->StartNextTestsOnTimer_.start(
    [](uv_timer_t* timer) {
      uv_timer_stop(timer);
      auto* self = static_cast<cmCTestMultiProcessHandler*>(timer->data);
      self->StartNextTests();
    },
    milliseconds, 0, cm::uv_update_time::no);
}

void cmCTestMultiProcessHandler::FinishTestProcess(
  std::unique_ptr<cmCTestRunTest> runner, TestStartStatus startStatus)
{
  this->Completed++;

  int test = runner->GetIndex();
  auto* properties = runner->GetTestProperties();

  cmCTestRunTest::EndTestResult testResult =
    runner->EndTest(this->Completed, this->Total, startStatus);
  if (testResult.StopTimePassed) {
    this->SetStopTimePassed();
  }
  if (startStatus == TestStartStatus::Started && !this->StopTimePassed &&
      cmInstrumentationInterrupt::PendingInterruptSignal() == 0) {
    // Remove the completion count before a repeat can fail to start.
    size_t const completed = this->Completed--;
    if (cmCTestRunTest::StartAgain(std::move(runner), completed)) {
      return;
    }
    this->Completed++;
  }

  if (testResult.Passed) {
    this->Passed->push_back(properties->Name);
  } else if (!properties->Disabled) {
    this->Failed->push_back(properties->Name);
  }

  // Let the tests waiting on this one start.  A test that its fixture
  // repeats releases only the other tests of its group; the tests outside
  // it have to wait for the group's last repetition, so FinishRepeatGroup
  // releases those.
  auto const group = this->RepeatGroupOfTest.find(test);
  bool const repeatsWithFixture = group != this->RepeatGroupOfTest.end();
  for (auto& pending : this->PendingTests) {
    if (repeatsWithFixture) {
      auto const pendingGroup = this->RepeatGroupOfTest.find(pending.first);
      if (pendingGroup == this->RepeatGroupOfTest.end() ||
          pendingGroup->second != group->second) {
        continue;
      }
    }
    pending.second.Depends.erase(test);
  }

  // A test killed by the interrupt (e.g. Ctrl+C) never truly finished, so do
  // not record it in the checkpoint; otherwise `ctest -F` would skip it when
  // resuming this interrupted run.  A test that its fixture repeats is
  // recorded by FinishRepeatGroup instead, once its group is done.
  if (cmInstrumentationInterrupt::PendingInterruptSignal() == 0 &&
      !repeatsWithFixture) {
    this->WriteCheckpoint(test);
  }
  this->DeallocateResources(test);
  this->UnlockResources(test);

  this->FinishRepeatGroupTest(test, testResult.TestStatus);

  runner.reset();

  if (this->JobServerClient) {
    this->JobServerClient->ReleaseToken();
  }
  this->StartNextTestsOnIdle();
}

void cmCTestMultiProcessHandler::FinishRepeatGroupTest(int test,
                                                       int testStatus)
{
  auto const gi = this->RepeatGroupOfTest.find(test);
  if (gi == this->RepeatGroupOfTest.end()) {
    return;
  }
  RepeatGroup& group = this->RepeatGroups[gi->second];

  group.AllCompleted &= testStatus == cmCTestTestHandler::COMPLETED;
  group.AnyTimedOut |= testStatus == cmCTestTestHandler::TIMEOUT;
  if (--group.Unfinished > 0) {
    return;
  }

  // The group finished a repetition.  Repeat it under the same conditions
  // that make an individual test repeat.  See cmCTestRunTest::NeedsToRepeat.
  bool const conditionMet =
    (this->RepeatMode == cmCTest::Repeat::UntilFail && group.AllCompleted) ||
    (this->RepeatMode == cmCTest::Repeat::UntilPass && !group.AllCompleted) ||
    (this->RepeatMode == cmCTest::Repeat::AfterTimeout && group.AnyTimedOut);
  bool const runEnding = this->StopTimePassed ||
    (this->CheckStopOnFailure() && !this->Failed->empty()) ||
    cmInstrumentationInterrupt::PendingInterruptSignal() != 0;
  if (group.RepetitionsLeft == 0 || !conditionMet || runEnding) {
    this->FinishRepeatGroup(group);
    return;
  }

  group.RepetitionsLeft--;
  group.Unfinished = group.Tests.size();
  group.AllCompleted = true;
  group.AnyTimedOut = false;
  this->RequeueRepeatGroup(group);
}

void cmCTestMultiProcessHandler::FinishRepeatGroup(RepeatGroup const& group)
{
  // The group has run its last repetition, so record its tests the way a
  // test repeating on its own is recorded once it stops repeating: in the
  // checkpoint, unless the interrupt cut the group short, and as satisfying
  // the tests outside the group that were waiting on them.
  bool const interrupted =
    cmInstrumentationInterrupt::PendingInterruptSignal() != 0;
  for (auto const& t : group.Tests) {
    if (!interrupted) {
      this->WriteCheckpoint(t.first);
    }
    for (auto& pending : this->PendingTests) {
      pending.second.Depends.erase(t.first);
    }
  }
}

void cmCTestMultiProcessHandler::RequeueRepeatGroup(RepeatGroup const& group)
{
  // Only the last repetition of the group counts, as for a test repeating on
  // its own, so drop the results of the repetition just finished.  Leaving a
  // failure behind would also keep the tests requiring the fixture from
  // running again, since their dependency on it has to have succeeded.
  for (auto const& t : group.Tests) {
    std::string const& name = this->Properties[t.first]->Name;
    cm::erase(*this->Passed, name);
    cm::erase(*this->Failed, name);
  }
  cm::erase_if(*this->TestResults,
               [&group](cmCTestTestHandler::cmCTestTestResult const& result) {
                 return cm::contains(group.Tests, result.TestCount);
               });
  this->Completed -= group.Tests.size();

  for (auto const& t : group.Tests) {
    TestInfo info;
    info.Depends = t.second;
    this->PendingTests[t.first] = std::move(info);
    this->OrderedTests.push_back(t.first);
  }
  cmCTestOptionalLog(this->CTest, HANDLER_VERBOSE_OUTPUT, this->Quiet,
                     "Re-queued "_s, group.Tests.size(),
                     " tests to repeat their fixture\n"_s);
}

void cmCTestMultiProcessHandler::UpdateCostData()
{
  std::string fname = this->CTest->GetCostDataFile();
  std::string tmpout = fname + ".tmp";
  cmsys::ofstream fout;
  fout.open(tmpout.c_str());
  if (!fout) {
    cmCTestLog(this->CTest, WARNING, "Cannot save test cost data: "_s, fname,
               '\n');
    return;
  }

  PropertiesMap temp = this->Properties;

  if (cmSystemTools::FileExists(fname)) {
    cmsys::ifstream fin;
    fin.open(fname.c_str());

    std::string line;
    while (std::getline(fin, line)) {
      if (line == "---") {
        break;
      }
      // Format: <name> <previous_runs> <avg_cost>
      std::optional<CostEntry> entry = splitCostLine(line);
      if (!entry) {
        break;
      }

      int index = this->SearchByName(entry->name);
      if (index == -1) {
        // This test is not in memory. We just rewrite the entry
        fout << entry->name << " " << entry->prevRuns << " " << entry->cost
             << "\n";
      } else {
        // Update with our new average cost
        fout << entry->name << " " << this->Properties[index]->PreviousRuns
             << " " << this->Properties[index]->Cost << "\n";
        temp.erase(index);
      }
    }
    fin.close();
    cmSystemTools::RemoveFile(fname);
  }

  // Add all tests not previously listed in the file
  for (auto const& i : temp) {
    fout << i.second->Name << " " << i.second->PreviousRuns << " "
         << i.second->Cost << "\n";
  }

  // Write list of failed tests
  fout << "---\n";
  for (std::string const& f : *this->Failed) {
    fout << f << "\n";
  }
  fout.close();
  cmSystemTools::RenameFile(tmpout, fname);
}

void cmCTestMultiProcessHandler::ReadCostData()
{
  std::string fname = this->CTest->GetCostDataFile();

  if (cmSystemTools::FileExists(fname, true)) {
    cmsys::ifstream fin;
    fin.open(fname.c_str());
    std::string line;
    while (std::getline(fin, line)) {
      if (line == "---") {
        break;
      }

      // Format: <name> <previous_runs> <avg_cost>
      std::optional<CostEntry> entry = splitCostLine(line);

      // Probably an older version of the file, will be fixed next run
      if (!entry) {
        fin.close();
        return;
      }

      int index = this->SearchByName(entry->name);
      if (index == -1) {
        continue;
      }

      this->Properties[index]->PreviousRuns = entry->prevRuns;
      // When not running in parallel mode, don't use cost data
      if (this->GetParallelLevel() > 1 && this->Properties[index] &&
          this->Properties[index]->Cost == 0) {
        this->Properties[index]->Cost = entry->cost;
      }
    }
    // Next part of the file is the failed tests
    while (std::getline(fin, line)) {
      if (!line.empty()) {
        this->LastTestsFailed.push_back(line);
      }
    }
    fin.close();
  }
}

int cmCTestMultiProcessHandler::SearchByName(std::string_view name)
{
  int index = -1;

  for (auto const& p : this->Properties) {
    if (p.second->Name == name) {
      index = p.first;
    }
  }
  return index;
}

void cmCTestMultiProcessHandler::CreateTestCostList()
{
  if (this->GetParallelLevel() > 1) {
    this->CreateParallelTestCostList();
  } else {
    this->CreateSerialTestCostList();
  }
}

void cmCTestMultiProcessHandler::CreateParallelTestCostList()
{
  TestSet alreadyOrderedTests;

  std::list<TestSet> priorityStack;
  priorityStack.emplace_back();
  TestSet& topLevel = priorityStack.back();

  // In parallel test runs add previously failed tests to the front
  // of the cost list and queue other tests for further sorting
  for (auto const& t : this->PendingTests) {
    if (cm::contains(this->LastTestsFailed, this->Properties[t.first]->Name)) {
      // If the test failed last time, it should be run first.
      this->OrderedTests.push_back(t.first);
      alreadyOrderedTests.insert(t.first);
    } else {
      topLevel.insert(t.first);
    }
  }

  // In parallel test runs repeatedly move dependencies of the tests on
  // the current dependency level to the next level until no
  // further dependencies exist.
  while (!priorityStack.back().empty()) {
    TestSet& previousSet = priorityStack.back();
    priorityStack.emplace_back();
    TestSet& currentSet = priorityStack.back();

    for (auto const& i : previousSet) {
      TestSet const& dependencies = this->PendingTests[i].Depends;
      currentSet.insert(dependencies.begin(), dependencies.end());
    }

    for (auto const& i : currentSet) {
      previousSet.erase(i);
    }
  }

  // Remove the empty dependency level
  priorityStack.pop_back();

  // Reverse iterate over the different dependency levels (deepest first).
  // Sort tests within each level by COST and append them to the cost list.
  for (TestSet const& currentSet : cmReverseRange(priorityStack)) {
    TestList sortedCopy;
    cm::append(sortedCopy, currentSet);
    std::stable_sort(sortedCopy.begin(), sortedCopy.end(),
                     TestComparator(this));

    for (auto const& j : sortedCopy) {
      if (!cm::contains(alreadyOrderedTests, j)) {
        this->OrderedTests.push_back(j);
        alreadyOrderedTests.insert(j);
      }
    }
  }
}

void cmCTestMultiProcessHandler::GetAllTestDependencies(int test,
                                                        TestList& dependencies)
{
  TestSet const& dependencySet = this->PendingTests[test].Depends;
  for (int i : dependencySet) {
    this->GetAllTestDependencies(i, dependencies);
    dependencies.push_back(i);
  }
}

void cmCTestMultiProcessHandler::CreateSerialTestCostList()
{
  TestList presortedList;

  for (auto const& i : this->PendingTests) {
    presortedList.push_back(i.first);
  }

  std::stable_sort(presortedList.begin(), presortedList.end(),
                   TestComparator(this));

  TestSet alreadyOrderedTests;

  for (int test : presortedList) {
    if (cm::contains(alreadyOrderedTests, test)) {
      continue;
    }

    TestList dependencies;
    this->GetAllTestDependencies(test, dependencies);

    for (int testDependency : dependencies) {
      if (!cm::contains(alreadyOrderedTests, testDependency)) {
        alreadyOrderedTests.insert(testDependency);
        this->OrderedTests.push_back(testDependency);
      }
    }

    alreadyOrderedTests.insert(test);
    this->OrderedTests.push_back(test);
  }
}

void cmCTestMultiProcessHandler::WriteCheckpoint(int index)
{
  std::string fname =
    this->CTest->GetOutputDir() + "/Temporary/CTestCheckpoint.txt";
  cmsys::ofstream fout;
  fout.open(fname.c_str(), std::ios::app);
  if (!fout) {
    if (!this->CheckpointWriteFailed) {
      this->CheckpointWriteFailed = true;
      cmCTestLog(this->CTest, WARNING, "Cannot save test checkpoint: "_s,
                 fname, '\n');
    }
    return;
  }
  fout << index << "\n";
  fout.close();
}

void cmCTestMultiProcessHandler::MarkFinished()
{
  std::string fname =
    this->CTest->GetOutputDir() + "/Temporary/CTestCheckpoint.txt";
  cmSystemTools::RemoveFile(fname);
}

static Json::Value DumpToJsonArray(std::set<std::string> const& values)
{
  Json::Value jsonArray = Json::arrayValue;
  for (auto const& it : values) {
    jsonArray.append(it);
  }
  return jsonArray;
}

static Json::Value DumpToJsonArray(std::vector<std::string> const& values)
{
  Json::Value jsonArray = Json::arrayValue;
  for (auto const& it : values) {
    jsonArray.append(it);
  }
  return jsonArray;
}

static Json::Value DumpRegExToJsonArray(
  std::vector<std::pair<cmsys::RegularExpression, std::string>> const& values)
{
  Json::Value jsonArray = Json::arrayValue;
  for (auto const& it : values) {
    jsonArray.append(it.second);
  }
  return jsonArray;
}

static Json::Value DumpMeasurementToJsonArray(
  std::map<std::string, std::string> const& values)
{
  Json::Value jsonArray = Json::arrayValue;
  for (auto const& it : values) {
    Json::Value measurement = Json::objectValue;
    measurement["measurement"] = it.first;
    measurement["value"] = it.second;
    jsonArray.append(measurement);
  }
  return jsonArray;
}

static Json::Value DumpTimeoutAfterMatch(
  cmCTestTestHandler::cmCTestTestProperties& testProperties)
{
  Json::Value timeoutAfterMatch = Json::objectValue;
  timeoutAfterMatch["timeout"] = testProperties.AlternateTimeout.count();
  timeoutAfterMatch["regex"] =
    DumpRegExToJsonArray(testProperties.TimeoutRegularExpressions);
  return timeoutAfterMatch;
}

static Json::Value DumpResourceGroupsToJsonArray(
  std::vector<
    std::vector<cmCTestTestHandler::cmCTestTestResourceRequirement>> const&
    resourceGroups)
{
  Json::Value jsonResourceGroups = Json::arrayValue;
  for (auto const& it : resourceGroups) {
    Json::Value jsonResourceGroup = Json::objectValue;
    Json::Value requirements = Json::arrayValue;
    for (auto const& it2 : it) {
      Json::Value res = Json::objectValue;
      res[".type"] = it2.ResourceType;
      // res[".units"] = it2.UnitsNeeded; // Intentionally commented out
      res["slots"] = it2.SlotsNeeded;
      requirements.append(res);
    }
    jsonResourceGroup["requirements"] = requirements;
    jsonResourceGroups.append(jsonResourceGroup);
  }
  return jsonResourceGroups;
}

static Json::Value DumpCTestProperty(std::string const& name,
                                     Json::Value value)
{
  Json::Value property = Json::objectValue;
  property["name"] = name;
  property["value"] = std::move(value);
  return property;
}

static Json::Value DumpCTestPropertyRaw(std::string const& name,
                                        std::string const& value)
{
  Json::Value property = Json::objectValue;
  property["name"] = name;
  property["value"] = value;
  return property;
}

static Json::Value DumpCTestProperties(
  cmCTestTestHandler::cmCTestTestProperties& testProperties, bool raw)
{
  Json::Value properties = Json::arrayValue;
  std::unordered_map<std::string, std::string>& rawProperties =
    testProperties.RawProperties;
  if (!testProperties.AttachOnFail.empty()) {
    properties.append(
      DumpCTestProperty("ATTACHED_FILES_ON_FAIL",
                        raw ? rawProperties["ATTACHED_FILES_ON_FAIL"]
                            : DumpToJsonArray(testProperties.AttachOnFail)));
  }
  if (!testProperties.AttachedFiles.empty()) {
    properties.append(
      DumpCTestProperty("ATTACHED_FILES",
                        raw ? rawProperties["ATTACHED_FILES"]
                            : DumpToJsonArray(testProperties.AttachedFiles)));
  }
  if (testProperties.Cost != 0.0f) {
    properties.append(DumpCTestProperty(
      "COST",
      raw ? rawProperties["COST"]
          : Json::Value(static_cast<double>(testProperties.Cost))));
  }
  if (!testProperties.Depends.empty()) {
    properties.append(
      DumpCTestProperty("DEPENDS",
                        raw ? rawProperties["DEPENDS"]
                            : DumpToJsonArray(testProperties.Depends)));
  }
  if (testProperties.Disabled) {
    properties.append(DumpCTestProperty(
      "DISABLED",
      raw ? rawProperties["DISABLED"] : Json::Value(testProperties.Disabled)));
  }
  if (!testProperties.Environment.empty()) {
    properties.append(
      DumpCTestProperty("ENVIRONMENT",
                        raw ? rawProperties["ENVIRONMENT"]
                            : DumpToJsonArray(testProperties.Environment)));
  }
  if (!testProperties.EnvironmentModification.empty()) {
    properties.append(DumpCTestProperty(
      "ENVIRONMENT_MODIFICATION",
      raw ? rawProperties["ENVIRONMENT_MODIFICATION"]
          : DumpToJsonArray(testProperties.EnvironmentModification)));
  }
  if (!testProperties.ErrorRegularExpressions.empty()) {
    properties.append(DumpCTestProperty(
      "FAIL_REGULAR_EXPRESSION",
      raw ? rawProperties["FAIL_REGULAR_EXPRESSION"]
          : DumpRegExToJsonArray(testProperties.ErrorRegularExpressions)));
  }
  if (!testProperties.SkipRegularExpressions.empty()) {
    properties.append(DumpCTestProperty(
      "SKIP_REGULAR_EXPRESSION",
      raw ? rawProperties["SKIP_REGULAR_EXPRESSION"]
          : DumpRegExToJsonArray(testProperties.SkipRegularExpressions)));
  }
  if (!testProperties.FixturesCleanup.empty()) {
    properties.append(DumpCTestProperty(
      "FIXTURES_CLEANUP",
      raw ? rawProperties["FIXTURES_CLEANUP"]
          : DumpToJsonArray(testProperties.FixturesCleanup)));
  }
  if (!testProperties.FixturesRequired.empty()) {
    properties.append(DumpCTestProperty(
      "FIXTURES_REQUIRED",
      raw ? rawProperties["FIXTURES_REQUIRED"]
          : DumpToJsonArray(testProperties.FixturesRequired)));
  }
  if (!testProperties.FixturesSetup.empty()) {
    properties.append(
      DumpCTestProperty("FIXTURES_SETUP",
                        raw ? rawProperties["FIXTURES_SETUP"]
                            : DumpToJsonArray(testProperties.FixturesSetup)));
  }
  if (testProperties.RequestedFixtureRepeatMode) {
    properties.append(
      DumpCTestProperty("FIXTURE_REPEAT_MODE",
                        raw ? rawProperties["FIXTURE_REPEAT_MODE"]
                            : Json::Value(FixtureRepeatModeString(
                                *testProperties.RequestedFixtureRepeatMode))));
  }
  if (!testProperties.GeneratedResourceSpecFile.empty()) {
    properties.append(
      DumpCTestProperty("GENERATED_RESOURCE_SPEC_FILE",
                        raw ? rawProperties["GENERATED_RESOURCE_SPEC_FILE"]
                            : testProperties.GeneratedResourceSpecFile));
  }
  if (testProperties.ResourceErrorAction) {
    properties.append(DumpCTestProperty(
      "RESOURCE_ERROR_ACTION",
      raw ? rawProperties["RESOURCE_ERROR_ACTION"]
          : ResourceErrorActionToString(*testProperties.ResourceErrorAction)));
  }
  if (!testProperties.Labels.empty()) {
    properties.append(DumpCTestProperty(
      "LABELS",
      raw ? rawProperties["LABELS"] : DumpToJsonArray(testProperties.Labels)));
  }
  if (!testProperties.Measurements.empty()) {
    properties.append(DumpCTestProperty(
      "MEASUREMENT",
      raw ? rawProperties["MEASUREMENT"]
          : DumpMeasurementToJsonArray(testProperties.Measurements)));
  }
  if (!testProperties.RequiredRegularExpressions.empty()) {
    properties.append(DumpCTestProperty(
      "PASS_REGULAR_EXPRESSION",
      raw ? rawProperties["PASS_REGULAR_EXPRESSION"]
          : DumpRegExToJsonArray(testProperties.RequiredRegularExpressions)));
  }
  if (!testProperties.ResourceGroups.empty()) {
    properties.append(DumpCTestProperty(
      "RESOURCE_GROUPS",
      raw ? rawProperties["RESOURCE_GROUPS"]
          : DumpResourceGroupsToJsonArray(testProperties.ResourceGroups)));
  }
  if (testProperties.WantAffinity) {
    properties.append(
      DumpCTestProperty("PROCESSOR_AFFINITY",
                        raw ? rawProperties["PROCESSOR_AFFINITY"]
                            : Json::Value(testProperties.WantAffinity)));
  }
  if (testProperties.Processors != 1) {
    properties.append(
      DumpCTestProperty("PROCESSORS",
                        raw ? rawProperties["PROCESSORS"]
                            : Json::Value(testProperties.Processors)));
  }
  if (!testProperties.RequiredFiles.empty()) {
    properties.append(
      DumpCTestProperty("REQUIRED_FILES",
                        raw ? rawProperties["REQUIRED_FILES"]
                            : DumpToJsonArray(testProperties.RequiredFiles)));
  }
  if (!testProperties.ProjectResources.empty()) {
    properties.append(DumpCTestProperty(
      "RESOURCE_LOCK",
      raw ? rawProperties["RESOURCE_LOCK"]
          : DumpToJsonArray(testProperties.ProjectResources)));
  }
  if (testProperties.RunSerial) {
    properties.append(
      DumpCTestProperty("RUN_SERIAL",
                        raw ? rawProperties["RUN_SERIAL"]
                            : Json::Value(testProperties.RunSerial)));
  }
  if (testProperties.SkipReturnCode != -1) {
    properties.append(
      DumpCTestProperty("SKIP_RETURN_CODE",
                        raw ? rawProperties["SKIP_RETURN_CODE"]
                            : Json::Value(testProperties.SkipReturnCode)));
  }
  if (testProperties.Timeout) {
    properties.append(
      DumpCTestProperty("TIMEOUT",
                        raw ? rawProperties["TIMEOUT"]
                            : Json::Value(testProperties.Timeout->count())));
  }
  if (testProperties.TimeoutSignal) {
    properties.append(
      DumpCTestProperty("TIMEOUT_SIGNAL_NAME",
                        raw ? rawProperties["TIMEOUT_SIGNAL_NAME"]
                            : testProperties.TimeoutSignal->Name));
  }
  if (testProperties.TimeoutGracePeriod) {
    properties.append(DumpCTestProperty(
      "TIMEOUT_SIGNAL_GRACE_PERIOD",
      raw ? rawProperties["TIMEOUT_SIGNAL_GRACE_PERIOD"]
          : Json::Value(testProperties.TimeoutGracePeriod->count())));
  }
  if (!testProperties.TimeoutRegularExpressions.empty()) {
    properties.append(
      DumpCTestProperty("TIMEOUT_AFTER_MATCH",
                        raw ? rawProperties["TIMEOUT_AFTER_MATCH"]
                            : DumpTimeoutAfterMatch(testProperties)));
  }
  if (testProperties.WillFail) {
    properties.append(
      DumpCTestProperty("WILL_FAIL",
                        raw ? rawProperties["WILL_FAIL"]
                            : Json::Value(testProperties.WillFail)));
  }
  if (!testProperties.Directory.empty()) {
    properties.append(DumpCTestProperty(
      "WORKING_DIRECTORY",
      raw ? rawProperties["WORKING_DIRECTORY"] : testProperties.Directory));
  }
  if (!testProperties.CustomProperties.empty()) {
    for (auto const& it : testProperties.CustomProperties) {
      Json::Value property = raw ? DumpCTestPropertyRaw(it.first, it.second)
                                 : DumpCTestProperty(it.first, it.second);
      properties.append(std::move(property));
    }
  }
  return properties;
}

class BacktraceData
{
  std::unordered_map<std::string, Json::ArrayIndex> CommandMap;
  std::unordered_map<std::string, Json::ArrayIndex> FileMap;
  std::unordered_map<cmListFileContext const*, Json::ArrayIndex> NodeMap;
  Json::Value Commands = Json::arrayValue;
  Json::Value Files = Json::arrayValue;
  Json::Value Nodes = Json::arrayValue;

  Json::ArrayIndex AddCommand(std::string const& command)
  {
    auto i = this->CommandMap.find(command);
    if (i == this->CommandMap.end()) {
      i = this->CommandMap.emplace(command, this->Commands.size()).first;
      this->Commands.append(command);
    }
    return i->second;
  }

  Json::ArrayIndex AddFile(std::string const& file)
  {
    auto i = this->FileMap.find(file);
    if (i == this->FileMap.end()) {
      i = this->FileMap.emplace(file, this->Files.size()).first;
      this->Files.append(file);
    }
    return i->second;
  }

public:
  bool Add(cmListFileBacktrace const& bt, Json::ArrayIndex& index);
  Json::Value Dump();
};

bool BacktraceData::Add(cmListFileBacktrace const& bt, Json::ArrayIndex& index)
{
  if (bt.Empty()) {
    return false;
  }
  cmListFileContext const* top = &bt.Top();
  auto found = this->NodeMap.find(top);
  if (found != this->NodeMap.end()) {
    index = found->second;
    return true;
  }
  Json::Value entry = Json::objectValue;
  entry["file"] = this->AddFile(top->FilePath);
  if (top->Line) {
    entry["line"] = static_cast<int>(top->Line);
  }
  if (!top->Name.empty()) {
    entry["command"] = this->AddCommand(top->Name);
  }
  Json::ArrayIndex parent;
  if (this->Add(bt.Pop(), parent)) {
    entry["parent"] = parent;
  }
  index = this->NodeMap[top] = this->Nodes.size();
  this->Nodes.append(std::move(entry)); // NOLINT(*)
  return true;
}

Json::Value BacktraceData::Dump()
{
  Json::Value backtraceGraph;
  this->CommandMap.clear();
  this->FileMap.clear();
  this->NodeMap.clear();
  backtraceGraph["commands"] = std::move(this->Commands);
  backtraceGraph["files"] = std::move(this->Files);
  backtraceGraph["nodes"] = std::move(this->Nodes);
  return backtraceGraph;
}

static void AddBacktrace(BacktraceData& backtraceGraph, Json::Value& object,
                         cmListFileBacktrace const& bt)
{
  Json::ArrayIndex backtrace;
  if (backtraceGraph.Add(bt, backtrace)) {
    object["backtrace"] = backtrace;
  }
}

static Json::Value DumpCTestInfo(
  cmCTestRunTest& testRun,
  cmCTestTestHandler::cmCTestTestProperties& testProperties,
  BacktraceData& backtraceGraph)
{
  Json::Value testInfo = Json::objectValue;
  // test name should always be present
  testInfo["name"] = testProperties.Name;
  std::string const& config = testRun.GetCTest()->GetConfigType();
  if (!config.empty()) {
    testInfo["config"] = config;
  }
  std::string const& command = testRun.GetActualCommand();
  if (!command.empty()) {
    std::vector<std::string> commandAndArgs;
    commandAndArgs.push_back(command);
    std::vector<std::string> const& args = testRun.GetArguments();
    if (!args.empty()) {
      commandAndArgs.reserve(args.size() + 1);
      cm::append(commandAndArgs, args);
    }
    testInfo["command"] = DumpToJsonArray(commandAndArgs);
  }
  Json::Value properties = DumpCTestProperties(
    testProperties, testRun.GetCTest()->GetOutputAsJsonRaw());
  if (!properties.empty()) {
    testInfo["properties"] = std::move(properties);
  }
  if (!testProperties.Backtrace.Empty()) {
    AddBacktrace(backtraceGraph, testInfo, testProperties.Backtrace);
  }
  return testInfo;
}

static Json::Value DumpVersion(int major, int minor)
{
  Json::Value version = Json::objectValue;
  version["major"] = major;
  version["minor"] = minor;
  return version;
}

void cmCTestMultiProcessHandler::PrintOutputAsJson()
{
  this->TestHandler->SetMaxIndex(this->FindMaxIndex());

  Json::Value result = Json::objectValue;
  result["kind"] = "ctestInfo";
  result["version"] = DumpVersion(1, 0);

  BacktraceData backtraceGraph;
  Json::Value tests = Json::arrayValue;
  for (auto& it : this->Properties) {
    cmCTestTestHandler::cmCTestTestProperties& p = *it.second;

    // Don't worry if this fails, we are only showing the test list, not
    // running the tests
    cmWorkingDirectory workdir(p.Directory);
    cmCTestRunTest testRun(*this, p.Index);
    testRun.ComputeArguments();

    // Skip tests not available in this configuration.
    if (p.Args.size() >= 2 && p.Args[1] == "NOT_AVAILABLE") {
      continue;
    }

    Json::Value testInfo = DumpCTestInfo(testRun, p, backtraceGraph);
    tests.append(testInfo);
  }
  result["backtraceGraph"] = backtraceGraph.Dump();
  result["tests"] = std::move(tests);

  Json::StreamWriterBuilder builder;
  builder["indentation"] = "  ";
  std::unique_ptr<Json::StreamWriter> jout(builder.newStreamWriter());
  jout->write(result, &std::cout);
}

// For ShowOnly mode
void cmCTestMultiProcessHandler::PrintTestList()
{
  if (this->CTest->GetOutputAsJson()) {
    this->PrintOutputAsJson();
    return;
  }

  this->TestHandler->SetMaxIndex(this->FindMaxIndex());

  for (auto& it : this->Properties) {
    cmCTestTestHandler::cmCTestTestProperties& p = *it.second;

    // Don't worry if this fails, we are only showing the test list, not
    // running the tests
    cmWorkingDirectory workdir(p.Directory);

    cmCTestRunTest testRun(*this, p.Index);
    testRun.ComputeArguments(); // logs the command in verbose mode

    if (!p.Labels.empty()) // print the labels
    {
      cmCTestOptionalLog(this->CTest, HANDLER_VERBOSE_OUTPUT, this->Quiet,
                         "Labels:"_s);
    }
    for (std::string const& label : p.Labels) {
      cmCTestOptionalLog(this->CTest, HANDLER_VERBOSE_OUTPUT, this->Quiet, ' ',
                         label);
    }
    if (!p.Labels.empty()) // print the labels
    {
      cmCTestOptionalLog(this->CTest, HANDLER_VERBOSE_OUTPUT, this->Quiet,
                         '\n');
    }

    if (this->TestHandler->MemCheck) {
      cmCTestOptionalLog(this->CTest, HANDLER_OUTPUT, this->Quiet,
                         "  Memory Check"_s);
    } else {
      cmCTestOptionalLog(this->CTest, HANDLER_OUTPUT, this->Quiet, "  Test"_s);
    }
    std::string indexStr = cmStrCat(" #"_s, p.Index, ':');
    cmCTestOptionalLog(
      this->CTest, HANDLER_OUTPUT, this->Quiet,
      cmPadToWidth(3 + getNumWidth(this->TestHandler->GetMaxIndex()),
                   std::move(indexStr)));
    cmCTestOptionalLog(this->CTest, HANDLER_OUTPUT, this->Quiet, ' ', p.Name);
    if (p.Disabled) {
      cmCTestOptionalLog(this->CTest, HANDLER_OUTPUT, this->Quiet,
                         " (Disabled)"_s);
    }
    cmCTestOptionalLog(this->CTest, HANDLER_OUTPUT, this->Quiet, '\n');
  }

  cmCTestOptionalLog(this->CTest, HANDLER_OUTPUT, this->Quiet,
                     "\n"
                     "Total Tests: "_s,
                     this->Total, '\n');
}

void cmCTestMultiProcessHandler::PrintLabels()
{
  std::set<std::string> allLabels;
  for (auto& it : this->Properties) {
    cmCTestTestHandler::cmCTestTestProperties& p = *it.second;
    allLabels.insert(p.Labels.begin(), p.Labels.end());
  }

  if (!allLabels.empty()) {
    cmCTestOptionalLog(this->CTest, HANDLER_OUTPUT, this->Quiet,
                       "All Labels:\n"_s);
  } else {
    cmCTestOptionalLog(this->CTest, HANDLER_OUTPUT, this->Quiet,
                       "No Labels Exist\n"_s);
  }
  for (std::string const& label : allLabels) {
    cmCTestOptionalLog(this->CTest, HANDLER_OUTPUT, this->Quiet, "  "_s, label,
                       '\n');
  }
}

void cmCTestMultiProcessHandler::CheckResume()
{
  std::string fname =
    this->CTest->GetOutputDir() + "/Temporary/CTestCheckpoint.txt";
  if (this->CTest->GetFailover()) {
    if (cmSystemTools::FileExists(fname, true)) {
      *this->TestHandler->LogFile
        << "Resuming previously interrupted test set" << std::endl
        << "----------------------------------------------------------"
        << std::endl;

      cmsys::ifstream fin;
      fin.open(fname.c_str());
      std::string line;
      while (std::getline(fin, line)) {
        int index = atoi(line.c_str());
        this->RemoveTest(index);
      }
      fin.close();
    }
  } else if (cmSystemTools::FileExists(fname, true)) {
    cmSystemTools::RemoveFile(fname);
  }
}

void cmCTestMultiProcessHandler::RemoveTest(int index)
{
  auto const oi =
    std::find(this->OrderedTests.begin(), this->OrderedTests.end(), index);
  if (oi == this->OrderedTests.end()) {
    // The checkpoint names a test this run does not have pending.
    return;
  }
  this->OrderedTests.erase(oi);
  this->PendingTests.erase(index);
  this->Properties.erase(index);
  this->Completed++;
}

int cmCTestMultiProcessHandler::FindMaxIndex()
{
  if (this->PendingTests.empty()) {
    return 0;
  }
  return this->PendingTests.rbegin()->first;
}

// Returns true if no cycles exist in the dependency graph
bool cmCTestMultiProcessHandler::CheckCycles()
{
  cmCTestOptionalLog(this->CTest, HANDLER_VERBOSE_OUTPUT, this->Quiet,
                     "Checking test dependency graph...\n"_s);
  for (auto const& it : this->PendingTests) {
    // DFS from each element to itself
    int root = it.first;
    std::set<int> visited;
    std::stack<int> s;
    s.push(root);
    while (!s.empty()) {
      int test = s.top();
      s.pop();
      if (visited.insert(test).second) {
        for (auto const& d : this->PendingTests[test].Depends) {
          if (d == root) {
            // cycle exists
            cmCTestLog(this->CTest, ERROR_MESSAGE,
                       "Error: a cycle exists in the test dependency graph "
                       "for the test \""_s,
                       this->Properties[root]->Name,
                       "\".\nPlease fix the cycle and run ctest again.\n"_s);
            return false;
          }
          s.push(d);
        }
      }
    }
  }
  cmCTestOptionalLog(this->CTest, HANDLER_VERBOSE_OUTPUT, this->Quiet,
                     "Checking test dependency graph end\n"_s);
  return true;
}

bool cmCTestMultiProcessHandler::CheckGeneratedResourceSpec()
{
  for (auto& test : this->Properties) {
    if (!test.second->GeneratedResourceSpecFile.empty()) {
      if (this->ResourceSpecSetupTest) {
        cmCTestLog(this->CTest, ERROR_MESSAGE,
                   "Only one test may define the GENERATED_RESOURCE_SPEC_FILE "
                   "property\n"_s);
        return false;
      }

      if (test.second->FixturesSetup.size() != 1) {
        cmCTestLog(this->CTest, ERROR_MESSAGE,
                   "Test that defines GENERATED_RESOURCE_SPEC_FILE must have "
                   "exactly one FIXTURES_SETUP\n"_s);
        return false;
      }

      this->ResourceSpecSetupTest = test.first;
      this->ResourceSpecSetupFixture = *test.second->FixturesSetup.begin();
    }
  }

  if (!this->ResourceSpecSetupFixture.empty()) {
    for (auto& test : this->Properties) {
      if (!test.second->ResourceGroups.empty() &&
          !cm::contains(test.second->FixturesRequired,
                        this->ResourceSpecSetupFixture)) {
        cmCTestLog(
          this->CTest, ERROR_MESSAGE,
          "All tests that have RESOURCE_GROUPS must include the "
          "resource spec generator fixture in their FIXTURES_REQUIRED\n"_s);
        return false;
      }
    }
  }

  if (!this->ResourceSpecFile.empty()) {
    if (this->ResourceSpecSetupTest) {
      cmCTestLog(this->CTest, ERROR_MESSAGE,
                 "GENERATED_RESOURCE_SPEC_FILE test property cannot be used "
                 "in conjunction with ResourceSpecFile option\n"_s);
      return false;
    }
    std::string error;
    if (!this->InitResourceAllocator(error)) {
      cmCTestLog(this->CTest, ERROR_MESSAGE, error, '\n');
      return false;
    }
  }

  return true;
}

bool cmCTestMultiProcessHandler::InitResourceAllocator(std::string& error)
{
  if (!this->ResourceSpec.ReadFromJSONFile(this->ResourceSpecFile)) {
    error = cmStrCat("Could not read/parse resource spec file "_s,
                     this->ResourceSpecFile, ":\n"_s,
                     this->ResourceSpec.parseState.GetErrorMessage());
    return false;
  }
  this->UseResourceSpec = true;
  this->ResourceAllocator.InitializeFromResourceSpec(this->ResourceSpec);
  return true;
}
