/* Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
   file LICENSE.rst or https://cmake.org/licensing for details.  */
#include "cmCTest.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <ratio>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <cmext/algorithm>
#include <cmext/string_view>

#include <cm3p/json/value.h>
#include <cm3p/uv.h>
#include <cm3p/zlib.h>

#include "cmsys/Base64.h"
#include "cmsys/Directory.hxx"
#include "cmsys/FStream.hxx"
#include "cmsys/RegularExpression.hxx"
#include "cmsys/String.h"
#include "cmsys/SystemInformation.hxx"
#ifndef _WIN32
#  include <unistd.h> // IWYU pragma: keep
#endif

#include "cm_parse_date.h"

#include "cmCMakePresetsArgs.h"
#include "cmCMakePresetsGraph.h"
#include "cmCTestBuildAndTest.h"
#include "cmCTestScriptHandler.h"
#include "cmCTestTestHandler.h"
#include "cmCTestTypes.h"
#include "cmCommandLineArgument.h"
#include "cmExecutionStatus.h"
#include "cmGeneratedFileStream.h"
#include "cmGlobalGenerator.h"
#include "cmInstrumentation.h"
#include "cmInstrumentationInterrupt.h"
#include "cmInstrumentationQuery.h"
#include "cmJSONState.h"
#include "cmList.h"
#include "cmListFileCache.h"
#include "cmMakefile.h"
#include "cmProcessOutput.h"
#include "cmState.h"
#include "cmStateSnapshot.h"
#include "cmStateTypes.h"
#include "cmStdIoStream.h"
#include "cmStdIoTerminal.h"
#include "cmStringAlgorithms.h"
#include "cmSystemTools.h"
#include "cmUVHandlePtr.h"
#include "cmUVProcessChain.h"
#include "cmUVStream.h"
#include "cmUnreachable.h"
#include "cmValue.h"
#include "cmVersion.h"
#include "cmVersionConfig.h"
#include "cmWorkingDirectory.h"
#include "cmXMLWriter.h"
#include "cmake.h"

#if defined(__BEOS__) || defined(__HAIKU__)
#  include <be/kernel/OS.h> /* disable_debugger() API. */
#endif

namespace {
std::string_view const kVT100_EraseLine = "\x1B[K"_s;
}

struct tm;

struct cmCTest::Private
{
  Private(cmCTest* ctest)
    : BuildAndTest(ctest)
  {
  }

  /** Representation of one part.  */
  struct PartInfo
  {
    void SetName(std::string const& name) { this->Name = name; }
    std::string const& GetName() const { return this->Name; }

    void Enable() { this->Enabled = true; }
    explicit operator bool() const { return this->Enabled; }

    std::vector<std::string> SubmitFiles;

  private:
    bool Enabled = false;
    std::string Name;
  };

  int RepeatCount = 1; // default to run each test once
  cmCTest::Repeat RepeatMode = cmCTest::Repeat::Never;
  std::string ConfigType;
  std::string ScheduleType;
  std::chrono::system_clock::time_point StopTime;
  bool StopOnFailure = false;
  bool TestProgressOutput = false;
  bool Verbose = false;
  bool ExtraVerbose = false;
  bool ProduceXML = false;
  bool LabelSummary = true;
  bool SubprojectSummary = true;
  bool UseHTTP10 = false;
  bool PrintLabels = false;
  bool Failover = false;
  cmJSONState parseState;

  bool TestProgressNewlinePending = false;

  // these are helper classes
  cmCTestBuildAndTest BuildAndTest;

  bool ShowOnly = false;
  bool OutputAsJson = false;
  int OutputAsJsonVersion = 1;
  bool OutputAsJsonRaw = false;

  // TODO: The ctest configuration should be a hierarchy of
  // configuration option sources: command-line, script, ini file.
  // Then the ini file can get re-loaded whenever it changes without
  // affecting any higher-precedence settings.
  std::map<std::string, std::string> CTestConfiguration;
  std::map<std::string, std::string> CTestConfigurationOverwrites;

  PartInfo Parts[PartCount];
  std::map<std::string, Part> PartMap;

  std::string CurrentTag;
  bool TomorrowTag = false;

  int TestModel = cmCTest::EXPERIMENTAL;
  std::string SpecificGroup;

  cmDuration TimeOut = cmDuration::zero();

  cmDuration GlobalTimeout = cmDuration::zero();

  std::chrono::steady_clock::time_point StartTime =
    std::chrono::steady_clock::now();
  cmDuration TimeLimit = cmCTest::MaxDuration();

  // Longest width of all test names (does not take any override into account).
  int LongestTestNameWidth = 30;
  // Override from the command line or profile for the maximum width.
  std::optional<int> MaxTestNameWidthOverride;

  std::optional<size_t> ParallelLevel = 1;
  bool ParallelLevelSetInCli = false;

  unsigned long TestLoad = 0;

  int CompatibilityMode;

  // Build and source directories used by various operating modes.
  // BinaryDir is the active build tree.
  // TestDir and SourceDir hold the raw values from --test-dir/--build-dir and
  // --source-dir respectively, before path normalization is applied.
  std::string BinaryDir;
  std::string TestDir;
  std::string SourceDir;

  std::string NotesFiles;

  // Output directory as requested on the command line or by a script.  It
  // may be empty or relative; OutputDir holds the resolved absolute path.
  std::string RequestedOutputDir;

  std::string OutputDir;

  // Default for the current mode; an explicit user choice takes precedence.
  bool InteractiveDebugMode = true;
  std::optional<bool> InteractiveDebugModeCli;

  bool ShortDateFormat = true;

  bool CompressXMLFiles = false;
  bool CompressTestOutput = true;

  bool Debug = false;
  bool Quiet = false;

  std::string BuildID;

  std::vector<std::string> InitialCommandLineArguments;

  int SubmitIndex = 0;

  std::unique_ptr<cmGeneratedFileStream> OutputLogFile;
  std::optional<cmCTest::LogType> OutputLogFileLastTag;

  bool OutputTestOutputOnTestFailure = false;

  std::map<std::string, std::string> Definitions;

  cmCTest::NoTests NoTestsMode = cmCTest::NoTests::Legacy;
  bool NoTestsModeSetInCli = false;

  cmCTestTestOptions TestOptions;
  std::vector<std::string> CommandLineHttpHeaders;

  std::unique_ptr<cmInstrumentation> Instrumentation;
};

struct tm* cmCTest::GetNightlyTime(std::string const& str, bool tomorrowtag)
{
  struct tm* lctime;
  time_t tctime = time(nullptr);
  lctime = gmtime(&tctime);
  cmCTestLog(this, OUTPUT,
             "Determine Nightly Start Time\n"
             "   Specified time: "_s,
             str, '\n');
  // Convert the nightly start time to seconds. The current date of
  // the local machine is assumed. Consequently, nightlySeconds
  // is the time at which the nightly dashboard was opened or
  // will be opened on the date of the current client machine.
  // As such, this time may be in the past or in the future.
  char buf[1024];
  std::snprintf(buf, sizeof(buf), "%d-%02d-%02d %s", lctime->tm_year + 1900,
                lctime->tm_mon + 1, lctime->tm_mday, str.c_str());
  time_t ntime = cm_parse_date(tctime, buf);
  if (ntime == -1) {
    cmCTestLog(this, ERROR_MESSAGE, "Invalid nightly start time: "_s, str,
               '\n');
    return nullptr;
  }
  cmCTestLog(this, DEBUG, "   Get the nightly start time: "_s, ntime, '\n');
  tctime = time(nullptr);
  cmCTestLog(this, DEBUG, "   Get the current time: "_s, tctime, '\n');

  int const dayLength = 24 * 60 * 60;
  cmCTestLog(this, DEBUG, "Seconds: "_s, tctime, '\n');
  while (ntime > tctime) {
    // If nightlySeconds is in the past, this is the current
    // open dashboard, then return nightlySeconds.  If
    // nightlySeconds is in the future, this is the next
    // dashboard to be opened, so subtract 24 hours to get the
    // time of the current open dashboard
    ntime -= dayLength;
    cmCTestLog(this, DEBUG, "Pick yesterday\n"_s);
    cmCTestLog(this, DEBUG, "   Future time, subtract day: "_s, ntime, '\n');
  }
  while (tctime > (ntime + dayLength)) {
    ntime += dayLength;
    cmCTestLog(this, DEBUG, "   Past time, add day: "_s, ntime, '\n');
  }
  cmCTestLog(this, DEBUG, "nightlySeconds: "_s, ntime, '\n');
  cmCTestLog(this, DEBUG, "   Current time: "_s, tctime, " Nightly time: "_s,
             ntime, '\n');
  if (tomorrowtag) {
    cmCTestLog(this, OUTPUT, "   Use future tag, Add a day\n"_s);
    ntime += dayLength;
  }
  lctime = gmtime(&ntime);
  return lctime;
}

bool cmCTest::GetTomorrowTag() const
{
  return this->Impl->TomorrowTag;
}

std::string cmCTest::CleanString(std::string const& str,
                                 std::string::size_type spos)
{
  spos = str.find_first_not_of(" \n\t\r\f\v", spos);
  std::string::size_type epos = str.find_last_not_of(" \n\t\r\f\v");
  if (spos == std::string::npos) {
    return std::string();
  }
  if (epos != std::string::npos) {
    epos = epos - spos + 1;
  }
  return str.substr(spos, epos);
}

std::string cmCTest::CurrentTime()
{
  time_t currenttime = time(nullptr);
  struct tm* t = localtime(&currenttime);
  // return ::CleanString(ctime(&currenttime));
  char current_time[1024];
  if (this->Impl->ShortDateFormat) {
    strftime(current_time, 1000, "%b %d %H:%M %Z", t);
  } else {
    strftime(current_time, 1000, "%a %b %d %H:%M:%S %Z %Y", t);
  }
  cmCTestLog(this, DEBUG, "   Current_Time: "_s, current_time, '\n');
  return cmCTest::CleanString(current_time);
}

std::string cmCTest::GetCostDataFile()
{
  std::string fname = this->GetCTestConfiguration("CostDataFile");
  if (fname.empty()) {
    fname = this->GetOutputDir() + "/Temporary/CTestCostData.txt";
  }
  return fname;
}

std::string cmCTest::DecodeURL(std::string const& in)
{
  std::string out;
  for (char const* c = in.c_str(); *c; ++c) {
    if (*c == '%' && cmsysString_isxdigit(*(c + 1)) &&
        cmsysString_isxdigit(*(c + 2))) {
      char buf[3] = { *(c + 1), *(c + 2), 0 };
      out.append(1, static_cast<char>(strtoul(buf, nullptr, 16)));
      c += 2;
    } else {
      out.append(1, *c);
    }
  }
  return out;
}

cmCTest::cmCTest()
  : Impl(std::make_unique<Private>(this))
{
  std::string envValue;
  if (cmSystemTools::GetEnv("CTEST_OUTPUT_ON_FAILURE", envValue)) {
    this->Impl->OutputTestOutputOnTestFailure = !cmIsOff(envValue);
  }
  envValue.clear();
  if (cmSystemTools::GetEnv("CTEST_PROGRESS_OUTPUT", envValue)) {
    this->Impl->TestProgressOutput = !cmIsOff(envValue);
  }
  envValue.clear();

  this->Impl->Parts[PartStart].SetName("Start");
  this->Impl->Parts[PartUpdate].SetName("Update");
  this->Impl->Parts[PartConfigure].SetName("Configure");
  this->Impl->Parts[PartBuild].SetName("Build");
  this->Impl->Parts[PartTest].SetName("Test");
  this->Impl->Parts[PartCoverage].SetName("Coverage");
  this->Impl->Parts[PartMemCheck].SetName("MemCheck");
  this->Impl->Parts[PartSubmit].SetName("Submit");
  this->Impl->Parts[PartNotes].SetName("Notes");
  this->Impl->Parts[PartExtraFiles].SetName("ExtraFiles");
  this->Impl->Parts[PartUpload].SetName("Upload");
  this->Impl->Parts[PartDone].SetName("Done");

  // Fill the part name-to-id map.
  for (Part p = PartStart; p != PartCount; p = static_cast<Part>(p + 1)) {
    this->Impl
      ->PartMap[cmSystemTools::LowerCase(this->Impl->Parts[p].GetName())] = p;
  }

  // Make sure we can capture the build tool output.
  cmSystemTools::EnableVSConsoleOutput();
}

cmCTest::~cmCTest() = default;

std::optional<size_t> cmCTest::GetParallelLevel() const
{
  return this->Impl->ParallelLevel;
}

void cmCTest::SetParallelLevel(std::optional<size_t> level)
{
  this->Impl->ParallelLevel = level;
}

bool cmCTest::UpdateStateFromEnvironment()
{
  // handle CTEST_PARALLEL_LEVEL environment variable
  if (!this->Impl->ParallelLevelSetInCli) {
    if (std::optional<std::string> parallelEnv =
          cmSystemTools::GetEnvVar("CTEST_PARALLEL_LEVEL")) {
      if (parallelEnv->empty() ||
          parallelEnv->find_first_not_of(" \t") == std::string::npos) {
        // An empty value tells ctest to choose a default.
        this->SetParallelLevel(std::nullopt);
      } else {
        // A non-empty value must be a non-negative integer.
        // Otherwise, ignore it.
        unsigned long plevel = 0;
        if (cmStrToULong(*parallelEnv, &plevel)) {
          this->SetParallelLevel(plevel);
        }
      }
    }
  }

  // handle CTEST_NO_TESTS_ACTION environment variable
  if (!this->Impl->NoTestsModeSetInCli) {
    std::string action;
    if (cmSystemTools::GetEnv("CTEST_NO_TESTS_ACTION", action) &&
        !action.empty()) {
      if (action == "error"_s) {
        this->Impl->NoTestsMode = cmCTest::NoTests::Error;
      } else if (action == "ignore"_s) {
        this->Impl->NoTestsMode = cmCTest::NoTests::Ignore;
      } else {
        cmCTestLog(this, ERROR_MESSAGE,
                   "Unknown value for CTEST_NO_TESTS_ACTION: '"_s, action,
                   '\'');
        return false;
      }
    }
  }

  return true;
}

unsigned long cmCTest::GetTestLoad() const
{
  return this->Impl->TestLoad;
}

void cmCTest::SetTestLoad(unsigned long load)
{
  this->Impl->TestLoad = load;
}

bool cmCTest::ShouldCompressTestOutput()
{
  return this->Impl->CompressTestOutput;
}

cmCTest::Part cmCTest::GetPartFromName(std::string const& name)
{
  // Look up by lower-case to make names case-insensitive.
  std::string lower_name = cmSystemTools::LowerCase(name);
  auto const i = this->Impl->PartMap.find(lower_name);
  if (i != this->Impl->PartMap.end()) {
    return i->second;
  }

  // The string does not name a valid part.
  return PartCount;
}

bool cmCTest::Initialize(std::string const& binary_dir,
                         std::string const& output_dir)
{
  this->Impl->BuildID = "";
  for (Part p = PartStart; p != PartCount; p = static_cast<Part>(p + 1)) {
    this->Impl->Parts[p].SubmitFiles.clear();
  }

  if (!this->GetInteractiveDebugMode()) {
    this->BlockTestErrorDiagnostics();
  } else {
    cmSystemTools::PutEnv("CTEST_INTERACTIVE_DEBUG_MODE=1");
  }

  this->Impl->BinaryDir = binary_dir;
  cmSystemTools::ConvertToUnixSlashes(this->Impl->BinaryDir);

  if (!output_dir.empty()) {
    this->Impl->RequestedOutputDir = output_dir;
  }
  this->UpdateOutputDir();
  return this->EnsureOutputDir();
}

bool cmCTest::CreateNewTag(bool quiet)
{
  std::string const testingDir = this->Impl->OutputDir;
  std::string const tagfile = testingDir + "/TAG";

  cmCTestOptionalLog(this, DEBUG, quiet, "TestModel: "_s,
                     this->GetTestGroupString(), '\n');
  cmCTestOptionalLog(this, DEBUG, quiet, "TestModel: "_s,
                     this->Impl->TestModel, '\n');

  struct tm* lctime = [this]() -> tm* {
    if (this->Impl->TestModel == cmCTest::NIGHTLY) {
      return this->GetNightlyTime(
        this->GetCTestConfiguration("NightlyStartTime"),
        this->Impl->TomorrowTag);
    }
    time_t tctime = time(nullptr);
    if (this->Impl->TomorrowTag) {
      tctime += (24 * 60 * 60);
    }
    return gmtime(&tctime);
  }();

  if (!lctime) {
    return false;
  }

  char datestring[100];
  snprintf(datestring, sizeof(datestring), "%04d%02d%02d-%02d%02d",
           lctime->tm_year + 1900, lctime->tm_mon + 1, lctime->tm_mday,
           lctime->tm_hour, lctime->tm_min);
  this->Impl->CurrentTag = datestring;

  cmsys::ofstream ofs(tagfile.c_str());
  ofs << this->Impl->CurrentTag << std::endl;
  ofs << this->GetTestGroupString() << std::endl;
  ofs << this->GetTestModelString() << std::endl;

  return true;
}

bool cmCTest::ReadExistingTag(bool quiet)
{
  std::string const testingDir = this->Impl->OutputDir;
  std::string const tagfile = testingDir + "/TAG";

  std::string tag;
  std::string group;
  std::string modelStr;
  int model = cmCTest::UNKNOWN;

  cmsys::ifstream tfin(tagfile.c_str());
  if (tfin) {
    cmSystemTools::GetLineFromStream(tfin, tag);
    cmSystemTools::GetLineFromStream(tfin, group);
    if (cmSystemTools::GetLineFromStream(tfin, modelStr)) {
      model = GetTestModelFromString(modelStr);
    }
    tfin.close();
  }

  if (tag.empty()) {
    if (!quiet) {
      cmCTestLog(this, ERROR_MESSAGE, "Cannot read existing TAG file in "_s,
                 testingDir, '\n');
    }
    return false;
  }

  if (this->Impl->TestModel == cmCTest::UNKNOWN) {
    if (model == cmCTest::UNKNOWN) {
      cmCTestLog(this, ERROR_MESSAGE,
                 "TAG file does not contain model and "
                 "no model specified in start command\n"_s);
      return false;
    }

    this->SetTestModel(model);
  }

  if (model != this->Impl->TestModel && model != cmCTest::UNKNOWN &&
      this->Impl->TestModel != cmCTest::UNKNOWN) {
    cmCTestOptionalLog(this, WARNING, quiet,
                       "Model given in TAG does not match "
                       "model given in ctest_start()\n"_s);
  }

  if (!this->Impl->SpecificGroup.empty() &&
      group != this->Impl->SpecificGroup) {
    cmCTestOptionalLog(this, WARNING, quiet,
                       "Group given in TAG does not match "
                       "group given in ctest_start()\n"_s);
  } else {
    this->Impl->SpecificGroup = group;
  }

  cmCTestOptionalLog(this, OUTPUT, quiet, "  Use existing tag: "_s, tag,
                     " - "_s, this->GetTestGroupString(), '\n');

  this->Impl->CurrentTag = tag;
  return true;
}

bool cmCTest::UpdateCTestConfiguration()
{
  std::string fileName = this->Impl->BinaryDir + "/CTestConfiguration.ini";
  if (!cmSystemTools::FileExists(fileName)) {
    fileName = this->Impl->BinaryDir + "/DartConfiguration.tcl";
  }
  cmCTestLog(this, HANDLER_VERBOSE_OUTPUT,
             "UpdateCTestConfiguration  from :"_s, fileName, '\n');
  if (!cmSystemTools::FileExists(fileName)) {
    // No need to exit if we are not producing XML
    if (this->Impl->ProduceXML) {
      cmCTestLog(this, WARNING, "Cannot find file: "_s, fileName, '\n');
      this->ApplyDefinitionsToCTestConfig();
      return false;
    }
  } else {
    cmCTestLog(this, HANDLER_VERBOSE_OUTPUT, "Parse Config file:"_s, fileName,
               '\n');
    // parse the dart test file
    cmsys::ifstream fin(fileName.c_str());

    if (!fin) {
      return false;
    }

    char buffer[1024];
    while (fin) {
      buffer[0] = 0;
      fin.getline(buffer, 1023);
      buffer[1023] = 0;
      std::string line = cmCTest::CleanString(buffer);
      if (line.empty()) {
        continue;
      }
      while (fin && (line.back() == '\\')) {
        line.resize(line.size() - 1);
        buffer[0] = 0;
        fin.getline(buffer, 1023);
        buffer[1023] = 0;
        line += cmCTest::CleanString(buffer);
      }
      if (line[0] == '#') {
        continue;
      }
      std::string::size_type cpos = line.find_first_of(':');
      if (cpos == std::string::npos) {
        continue;
      }
      std::string key = line.substr(0, cpos);
      std::string value = cmCTest::CleanString(line, cpos + 1);
      this->Impl->CTestConfiguration[key] = value;
    }
    fin.close();
  }
  if (!this->GetCTestConfiguration("BuildDirectory").empty()) {
    this->Impl->BinaryDir = this->GetCTestConfiguration("BuildDirectory");
    if (this->Impl->TestDir.empty()) {
      cmSystemTools::SetLogicalWorkingDirectory(this->Impl->BinaryDir);
    }
  }
  // The binary directory may have just changed, so resolve the output
  // directory against its final value.
  this->UpdateOutputDir();
  this->Impl->TimeOut =
    std::chrono::seconds(atoi(this->GetCTestConfiguration("TimeOut").c_str()));
  std::string const& testLoad = this->GetCTestConfiguration("TestLoad");
  if (!testLoad.empty()) {
    unsigned long load;
    if (cmStrToULong(testLoad, &load)) {
      this->SetTestLoad(load);
    } else {
      cmCTestLog(this, WARNING, "Invalid value for 'Test Load' : "_s, testLoad,
                 '\n');
    }
  }
  if (this->Impl->ProduceXML) {
    this->Impl->CompressXMLFiles =
      cmIsOn(this->GetCTestConfiguration("CompressSubmission"));
  }
  // Command-line definitions override values loaded from the config file.
  this->ApplyDefinitionsToCTestConfig();
  return true;
}

void cmCTest::BlockTestErrorDiagnostics()
{
  cmSystemTools::PutEnv("DART_TEST_FROM_DART=1");
  cmSystemTools::PutEnv("DASHBOARD_TEST_FROM_CTEST=" CMake_VERSION);
#if defined(_WIN32)
  SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
#elif defined(__BEOS__) || defined(__HAIKU__)
  disable_debugger(1);
#endif
}

void cmCTest::SetTestModel(int mode)
{
  this->Impl->InteractiveDebugMode = false;
  this->Impl->TestModel = mode;
}

int cmCTest::GetTestModel() const
{
  return this->Impl->TestModel;
}

bool cmCTest::SetTest(std::string const& ttype, bool report)
{
  if (cmSystemTools::LowerCase(ttype) == "all") {
    for (Part p = PartStart; p != PartCount; p = static_cast<Part>(p + 1)) {
      this->Impl->Parts[p].Enable();
    }
    return true;
  }
  Part p = this->GetPartFromName(ttype);
  if (p != PartCount) {
    this->Impl->Parts[p].Enable();
    return true;
  }
  if (report) {
    cmCTestLog(this, ERROR_MESSAGE, "Don't know about test \""_s, ttype,
               "\" yet...\n"_s);
  }
  return false;
}

bool cmCTest::OpenOutputFile(std::string const& path, std::string const& name,
                             cmGeneratedFileStream& stream, bool compress)
{
  std::string testingDir = this->Impl->OutputDir;
  if (!path.empty()) {
    testingDir = cmStrCat(std::move(testingDir), '/', path);
  }
  if (cmSystemTools::FileExists(testingDir)) {
    if (!cmSystemTools::FileIsDirectory(testingDir)) {
      cmCTestLog(this, ERROR_MESSAGE, "File "_s, testingDir,
                 " is in the place of the testing directory\n"_s);
      return false;
    }
  } else {
    if (!cmSystemTools::MakeDirectory(testingDir)) {
      cmCTestLog(this, ERROR_MESSAGE, "Cannot create directory "_s, testingDir,
                 '\n');
      return false;
    }
  }
  std::string filename = cmStrCat(testingDir, '/', name);
  stream.Open(filename);
  if (!stream) {
    cmCTestLog(this, ERROR_MESSAGE, "Problem opening file: "_s, filename,
               '\n');
    return false;
  }
  if (compress) {
    if (this->Impl->CompressXMLFiles) {
      stream.SetCompression(true);
    }
  }
  return true;
}

bool cmCTest::AddIfExists(Part part, std::string const& file)
{
  if (this->CTestFileExists(file)) {
    this->AddSubmitFile(part, file);
  } else {
    std::string name = cmStrCat(file, ".gz"_s);
    if (this->CTestFileExists(name)) {
      this->AddSubmitFile(part, file);
    } else {
      return false;
    }
  }
  return true;
}

bool cmCTest::CTestFileExists(std::string const& filename)
{
  std::string testingDir = cmStrCat(this->Impl->OutputDir, '/',
                                    this->Impl->CurrentTag, '/', filename);
  return cmSystemTools::FileExists(testingDir);
}

int cmCTest::ProcessSteps()
{
  this->Impl->ExtraVerbose = this->Impl->Verbose;
  this->Impl->Verbose = true;
  this->Impl->ProduceXML = true;
  // Dashboard mode defaults to non-interactive even if no model is set.
  this->Impl->InteractiveDebugMode = false;

  // Minimal dashboard client script configuration.
  this->SetCTestConfiguration("BuildDirectory", this->Impl->BinaryDir);

  this->UpdateCTestConfiguration();
  if (!this->GetInteractiveDebugMode()) {
    this->BlockTestErrorDiagnostics();
  } else {
    cmSystemTools::PutEnv("CTEST_INTERACTIVE_DEBUG_MODE=1");
  }

  if (this->GetCTestConfiguration("TimeOut").empty()) {
    this->SetCTestConfiguration(
      "TimeOut",
      std::to_string(cmDurationTo<unsigned int>(cmCTest::MaxDuration())),
      true);
  }

  int res = 0;
  cmCTestScriptHandler script(this);
  script.CreateCMake();
  cmMakefile& mf = *script.GetMakefile();
  this->ReadCustomConfigurationFileTree(this->Impl->BinaryDir, &mf);
  this->SetCMakeVariables(mf);

  // Inject variables passed via -D so that ctest_* commands can read them
  // using mf.GetDefinition(). This matches what cmCTestScriptHandler does
  // before running a -S script. SetCMakeVariables() (above) only defines
  // variables that correspond to a CTest Configuration key. Other variables
  // such as CTEST_PRESET are read directly from the makefile and would
  // otherwise be invisible here.
  for (auto const& def : this->GetDefinitions()) {
    mf.AddDefinition(def.first, def.second);
  }

  if (!this->Impl->SourceDir.empty() && this->Impl->TestDir.empty() &&
      !cm::contains(this->Impl->CTestConfigurationOverwrites,
                    "BuildDirectory")) {
    std::string const configurePresetName =
      cmNonempty(mf.GetDefinition("CTEST_CONFIGURE_PRESET"))
      ? *mf.GetDefinition("CTEST_CONFIGURE_PRESET")
      : mf.GetSafeDefinition("CTEST_PRESET");
    if (!configurePresetName.empty()) {
      // Check if we should use the binary directory from the specified
      // configure preset.
      std::string const sourceDir =
        this->GetCTestConfiguration("SourceDirectory");
      std::string const rawPresetsFile =
        mf.GetSafeDefinition("CTEST_PRESETS_FILE");
      std::string const presetsFile = rawPresetsFile.empty()
        ? std::string{}
        : cmSystemTools::CollapseFullPath(rawPresetsFile, sourceDir);
      cmCMakePresetsGraph presetsGraph;
      if (!sourceDir.empty()) {
        if (!presetsGraph.ReadProjectPresets(sourceDir, presetsFile)) {
          cmCTestLog(this, ERROR_MESSAGE, "Could not read presets from \""_s,
                     sourceDir, "\":\n "_s,
                     presetsGraph.parseState.GetErrorMessage(), '\n');
          return 12;
        }
        cmCMakePresetsGraph::PresetResolveResult<
          cmCMakePresetsGraph::ConfigurePreset>
          resolveResult = presetsGraph.ResolvePreset(
            configurePresetName, presetsGraph.ConfigurePresets);
        std::optional<std::string> resolveError =
          cmCMakePresetsGraph::FormatPresetError<
            cmCMakePresetsGraph::ConfigurePreset>(
            resolveResult.StatusCode, resolveResult.ErrorPresetName,
            resolveResult.Suggestion, sourceDir);
        if (resolveError) {
          cmCTestLog(this, ERROR_MESSAGE, *resolveError, '\n');
          return 12;
        }
        if (resolveResult.Preset && !resolveResult.Preset->BinaryDir.empty()) {
          std::string const binaryDir = resolveResult.Preset->BinaryDir;
          this->SetCTestConfiguration("BuildDirectory", binaryDir);
          this->Impl->BinaryDir = binaryDir;
          // Resolve the output directory against the new binary directory.
          // UpdateCTestConfiguration may return early without doing so.
          this->UpdateOutputDir();
          cmSystemTools::SetLogicalWorkingDirectory(binaryDir);
          mf.AddDefinition("CTEST_BINARY_DIRECTORY", binaryDir);
          // Re-parse DartConfiguration.tcl since we changed BinaryDir.
          this->UpdateCTestConfiguration();
          this->SetCMakeVariables(mf);
        }
      }
    }
  }

  // Reconcile --output-dir with CTEST_OUTPUT_DIRECTORY, which the
  // ctest_start() synthesized below reads.  An explicit value, from -D or
  // CTestCustom.cmake, wins over the option, matching CTEST_SOURCE_DIRECTORY
  // and CTEST_BINARY_DIRECTORY; adopt it so that the steps below use it even
  // when no ctest_start() runs.  Otherwise publish the option so that
  // ctest_start() sees it.  This comes after the binary directory is settled
  // so that a relative path resolves against the final one.
  if (cmValue outputDir = mf.GetDefinition("CTEST_OUTPUT_DIRECTORY")) {
    this->SetOutputDir(*outputDir);
  } else if (!this->Impl->RequestedOutputDir.empty()) {
    mf.AddDefinition("CTEST_OUTPUT_DIRECTORY", this->Impl->OutputDir);
  }

  // The binary directory is settled now that any configure preset has been
  // applied, so the output directory can be created.
  if (!this->EnsureOutputDir()) {
    return 12;
  }

  // CTEST_TIME_LIMIT may come from CTestCustom.cmake (already in the makefile)
  // or from the config map (just populated by SetCMakeVariables above).
  this->SetTimeLimit(mf.GetDefinition("CTEST_TIME_LIMIT"));
  std::vector<cmListFileArgument> args{
    cmListFileArgument("RETURN_VALUE"_s, cmListFileArgument::Unquoted, 0),
    cmListFileArgument("return_value"_s, cmListFileArgument::Unquoted, 0),
  };

  if (this->Impl->Parts[PartStart]) {
    auto const func = cmListFileFunction(
      "ctest_start", 0, 0,
      {
        { this->GetTestModelString(), cmListFileArgument::Unquoted, 0 },
        { "GROUP", cmListFileArgument::Unquoted, 0 },
        { this->GetTestGroupString(), cmListFileArgument::Unquoted, 0 },
      });
    auto status = cmExecutionStatus(mf);
    if (!mf.ExecuteCommand(func, status)) {
      return 12;
    }
  } else if (!this->ReadExistingTag(true) && !this->CreateNewTag(false)) {
    cmCTestLog(this, ERROR_MESSAGE, "Problem initializing the dashboard.\n"_s);
    return 12;
  }

  if (this->Impl->Parts[PartUpdate] &&
      (this->GetRemainingTimeAllowed() > std::chrono::minutes(2))) {
    auto const func = cmListFileFunction("ctest_update", 0, 0, args);
    auto status = cmExecutionStatus(mf);
    if (!mf.ExecuteCommand(func, status)) {
      res |= cmCTest::UPDATE_ERRORS;
    }
  }
  if (this->Impl->TestModel == cmCTest::CONTINUOUS &&
      mf.GetDefinition("return_value").IsOff()) {
    return 0;
  }
  if (this->Impl->Parts[PartConfigure] &&
      (this->GetRemainingTimeAllowed() > std::chrono::minutes(2))) {
    auto const func = cmListFileFunction("ctest_configure", 0, 0, args);
    auto status = cmExecutionStatus(mf);
    if (!mf.ExecuteCommand(func, status) ||
        std::stoi(mf.GetDefinition("return_value")) < 0) {
      res |= cmCTest::CONFIGURE_ERRORS;
    }
  }
  if (this->Impl->Parts[PartBuild] &&
      (this->GetRemainingTimeAllowed() > std::chrono::minutes(2))) {
    this->UpdateCTestConfiguration();
    this->SetCMakeVariables(mf);
    auto const func = cmListFileFunction("ctest_build", 0, 0, args);
    auto status = cmExecutionStatus(mf);
    if (!mf.ExecuteCommand(func, status) ||
        std::stoi(mf.GetDefinition("return_value")) < 0) {
      res |= cmCTest::BUILD_ERRORS;
    }
  }
  if (this->Impl->Parts[PartTest] &&
      (this->GetRemainingTimeAllowed() > std::chrono::minutes(2))) {
    this->UpdateCTestConfiguration();
    this->SetCMakeVariables(mf);
    auto const func = cmListFileFunction("ctest_test", 0, 0, args);
    auto status = cmExecutionStatus(mf);
    if (!mf.ExecuteCommand(func, status) ||
        std::stoi(mf.GetDefinition("return_value")) < 0) {
      res |= cmCTest::TEST_ERRORS;
    }
  }
  if (this->Impl->Parts[PartCoverage] &&
      (this->GetRemainingTimeAllowed() > std::chrono::minutes(2))) {
    this->UpdateCTestConfiguration();
    this->SetCMakeVariables(mf);
    auto const func = cmListFileFunction("ctest_coverage", 0, 0, args);
    auto status = cmExecutionStatus(mf);
    if (!mf.ExecuteCommand(func, status) ||
        std::stoi(mf.GetDefinition("return_value")) < 0) {
      res |= cmCTest::COVERAGE_ERRORS;
    }
  }
  if (this->Impl->Parts[PartMemCheck] &&
      (this->GetRemainingTimeAllowed() > std::chrono::minutes(2))) {
    this->UpdateCTestConfiguration();
    this->SetCMakeVariables(mf);
    auto const func = cmListFileFunction("ctest_memcheck", 0, 0, args);
    auto status = cmExecutionStatus(mf);
    if (!mf.ExecuteCommand(func, status) ||
        std::stoi(mf.GetDefinition("return_value")) < 0) {
      res |= cmCTest::MEMORY_ERRORS;
    }
  }
  std::string notes_dir = this->Impl->OutputDir + "/Notes";
  if (cmSystemTools::FileIsDirectory(notes_dir)) {
    cmsys::Directory d;
    d.Load(notes_dir);
    unsigned long kk;
    for (kk = 0; kk < d.GetNumberOfFiles(); kk++) {
      std::string const& file = d.GetFileName(kk);
      std::string fullname = cmStrCat(notes_dir, '/', file);
      if (cmSystemTools::FileExists(fullname, true)) {
        if (!this->Impl->NotesFiles.empty()) {
          this->Impl->NotesFiles += ';';
        }
        this->Impl->NotesFiles += fullname;
        this->Impl->Parts[PartNotes].Enable();
      }
    }
  }
  if (this->Impl->Parts[PartNotes]) {
    this->UpdateCTestConfiguration();
    if (!this->Impl->NotesFiles.empty()) {
      this->GenerateNotesFile(script.GetCMake(), this->Impl->NotesFiles);
    }
  }
  if (this->Impl->Parts[PartSubmit]) {
    this->UpdateCTestConfiguration();
    this->SetCMakeVariables(mf);

    std::string count = this->GetCTestConfiguration("CTestSubmitRetryCount");
    std::string delay = this->GetCTestConfiguration("CTestSubmitRetryDelay");
    std::vector<cmListFileArgument> submitArgs = {
      cmListFileArgument("RETRY_COUNT"_s, cmListFileArgument::Unquoted, 0),
      cmListFileArgument(count, cmListFileArgument::Quoted, 0),
      cmListFileArgument("RETRY_DELAY"_s, cmListFileArgument::Unquoted, 0),
      cmListFileArgument(delay, cmListFileArgument::Quoted, 0),
      cmListFileArgument("RETURN_VALUE"_s, cmListFileArgument::Unquoted, 0),
      cmListFileArgument("return_value"_s, cmListFileArgument::Unquoted, 0),
    };
    cmValue submitParts = mf.GetDefinition("CTEST_SUBMIT_PARTS");
    if (submitParts && !submitParts->empty()) {
      cmList submitPartsList{ *submitParts };
      if (!submitPartsList.empty()) {
        submitArgs.emplace_back("PARTS"_s, cmListFileArgument::Unquoted, 0);
        for (auto const& part : submitPartsList) {
          submitArgs.emplace_back(part, cmListFileArgument::Quoted, 0);
        }
      }
    }
    auto const func =
      cmListFileFunction("ctest_submit", 0, 0, std::move(submitArgs));
    auto status = cmExecutionStatus(mf);
    if (!mf.ExecuteCommand(func, status) ||
        std::stoi(mf.GetDefinition("return_value")) < 0) {
      res |= cmCTest::SUBMIT_ERRORS;
    }
  }
  return res;
}

std::string cmCTest::GetTestModelString() const
{
  switch (this->Impl->TestModel) {
    case cmCTest::NIGHTLY:
      return "Nightly";
    case cmCTest::CONTINUOUS:
      return "Continuous";
    default:
      break;
  }
  return "Experimental";
}

std::string cmCTest::GetTestGroupString() const
{
  if (!this->Impl->SpecificGroup.empty()) {
    return this->Impl->SpecificGroup;
  }
  return this->GetTestModelString();
}

int cmCTest::GetTestModelFromString(std::string const& str)
{
  if (str.empty()) {
    return cmCTest::EXPERIMENTAL;
  }
  std::string rstr = cmSystemTools::LowerCase(str);
  if (cmHasLiteralPrefix(rstr, "cont")) {
    return cmCTest::CONTINUOUS;
  }
  if (cmHasLiteralPrefix(rstr, "nigh")) {
    return cmCTest::NIGHTLY;
  }
  return cmCTest::EXPERIMENTAL;
}

bool cmCTest::RunMakeCommand(std::string const& command, std::string& output,
                             int* retVal, char const* dir, cmDuration timeout,
                             std::ostream& ofs, Encoding encoding)
{
  // First generate the command and arguments
  std::vector<std::string> args = cmSystemTools::ParseArguments(command);

  if (args.empty()) {
    return false;
  }

  output.clear();
  cmCTestLog(this, HANDLER_VERBOSE_OUTPUT, "Run command:"_s);
  for (auto const& arg : args) {
    cmCTestLog(this, HANDLER_VERBOSE_OUTPUT, " \""_s, arg, '"');
  }
  cmCTestLog(this, HANDLER_VERBOSE_OUTPUT, '\n');

  // Now create process object
  cmUVProcessChainBuilder builder;
  builder.AddCommand(args).SetMergedBuiltinStreams();
  if (dir) {
    builder.SetWorkingDirectory(dir);
  }
  auto chain = builder.Start();
  uv_stream_t* outputStream = chain.OutputStream();

  // Initialize tick's
  std::string::size_type tick = 0;
  std::string::size_type tick_len = 1024;
  std::string::size_type tick_line_len = 50;

  cmProcessOutput processOutput(encoding);
  cmCTestLog(this, HANDLER_PROGRESS_OUTPUT, "   Each . represents "_s,
             tick_len,
             " bytes of output\n"
             "    "_s);
  auto outputHandle = cmUVStreamRead(
    outputStream,
    [this, &processOutput, &output, &tick, &tick_len, &tick_line_len,
     &ofs](std::vector<char> data) {
      std::string strdata;
      processOutput.DecodeText(data.data(), data.size(), strdata);
      for (char& cc : strdata) {
        if (cc == 0) {
          cc = '\n';
        }
      }
      output.append(strdata);
      while (output.size() > (tick * tick_len)) {
        tick++;
        cmCTestLog(this, HANDLER_PROGRESS_OUTPUT, '.');
        if (tick % tick_line_len == 0 && tick > 0) {
          cmCTestLog(this, HANDLER_PROGRESS_OUTPUT, "  Size: "_s,
                     int((double(output.size()) / 1024.0) + 1), "K\n    "_s);
        }
      }
      cmCTestLog(this, HANDLER_VERBOSE_OUTPUT, strdata);
      if (ofs) {
        ofs << strdata;
      }
    },
    [this, &processOutput, &output, &ofs]() {
      std::string strdata;
      processOutput.DecodeText(std::string(), strdata);
      if (!strdata.empty()) {
        output.append(strdata);
        cmCTestLog(this, HANDLER_VERBOSE_OUTPUT, strdata);
        if (ofs) {
          ofs << strdata;
        }
      }
    });

  bool finished = chain.Wait(static_cast<uint64_t>(timeout.count() * 1000.0));
  cmCTestLog(this, HANDLER_PROGRESS_OUTPUT, " Size of output: "_s,
             int(double(output.size()) / 1024.0), "K\n"_s);

  if (finished) {
    auto const& status = chain.GetStatus(0);
    auto exception = status.GetException();
    switch (exception.first) {
      case cmUVProcessChain::ExceptionCode::None:
        *retVal = static_cast<int>(status.ExitStatus);
        cmCTestLog(this, HANDLER_VERBOSE_OUTPUT,
                   "Command exited with the value: "_s, *retVal, '\n');
        break;
      case cmUVProcessChain::ExceptionCode::Spawn:
        output += "\n*** ERROR executing: ";
        output += exception.second;
        output += "\n***The build process failed.";
        cmCTestLog(this, ERROR_MESSAGE, "There was an error: "_s,
                   exception.second, '\n');
        break;
      default:
        *retVal = static_cast<int>(exception.first);
        cmCTestLog(this, WARNING, "There was an exception: "_s, *retVal, '\n');
        break;
    }
  } else {
    chain.Terminate();
    cmCTestLog(this, WARNING, "There was a timeout\n"_s);
  }

  return true;
}

std::string cmCTest::SafeBuildIdField(std::string const& value)
{
  return value.empty() ? "(empty)" : value;
}

void cmCTest::StartXML(cmXMLWriter& xml, cmake* cm, bool append)
{
  if (this->Impl->CurrentTag.empty()) {
    cmCTestLog(this, ERROR_MESSAGE,
               "Current Tag empty, this may mean"
               " NightlStartTime was not set correctly.\n"_s);
    cmSystemTools::SetFatalErrorOccurred();
  }

  // find out about the system
  cmsys::SystemInformation info;
  info.RunCPUCheck();
  info.RunOSCheck();
  info.RunMemoryCheck();

  std::string buildname =
    cmCTest::SafeBuildIdField(this->GetCTestConfiguration("BuildName"));
  std::string stamp = cmCTest::SafeBuildIdField(
    cmStrCat(this->Impl->CurrentTag, '-', this->GetTestGroupString()));
  std::string site =
    cmCTest::SafeBuildIdField(this->GetCTestConfiguration("Site"));

  xml.StartDocument();
  xml.StartElement("Site");
  xml.Attribute("BuildName", buildname);
  xml.BreakAttributes();
  xml.Attribute("BuildStamp", stamp);
  xml.Attribute("Name", site);
  xml.Attribute("Generator",
                std::string("ctest-") + cmVersion::GetCMakeVersion());
  if (append) {
    xml.Attribute("Append", "true");
  }
  xml.Attribute("CompilerName", this->GetCTestConfiguration("Compiler"));
  xml.Attribute("CompilerVersion",
                this->GetCTestConfiguration("CompilerVersion"));
  xml.Attribute("OSName", info.GetOSName());
  xml.Attribute("Hostname", info.GetHostname());
  xml.Attribute("OSRelease", info.GetOSRelease());
  xml.Attribute("OSVersion", info.GetOSVersion());
  xml.Attribute("OSPlatform", info.GetOSPlatform());
  xml.Attribute("Is64Bits", info.Is64Bits());
  xml.Attribute("VendorString", info.GetVendorString());
  xml.Attribute("VendorID", info.GetVendorID());
  xml.Attribute("FamilyID", info.GetFamilyID());
  xml.Attribute("ModelID", info.GetModelID());
  xml.Attribute("ModelName", info.GetModelName());
  xml.Attribute("ProcessorCacheSize", info.GetProcessorCacheSize());
  xml.Attribute("NumberOfLogicalCPU", info.GetNumberOfLogicalCPU());
  xml.Attribute("NumberOfPhysicalCPU", info.GetNumberOfPhysicalCPU());
  xml.Attribute("TotalVirtualMemory", info.GetTotalVirtualMemory());
  xml.Attribute("TotalPhysicalMemory", info.GetTotalPhysicalMemory());
  xml.Attribute("LogicalProcessorsPerPhysical",
                info.GetLogicalProcessorsPerPhysical());
  xml.Attribute("ProcessorClockFrequency", info.GetProcessorClockFrequency());

  std::string changeId = this->GetCTestConfiguration("ChangeId");
  if (!changeId.empty()) {
    xml.Attribute("ChangeId", changeId);
  }

  this->AddSiteProperties(xml, cm);
}

void cmCTest::AddSiteProperties(cmXMLWriter& xml, cmake* cm)
{
  // This code should go when cdash is changed to use labels only
  cmValue subproject = cm->GetState()->GetGlobalProperty("SubProject");
  if (subproject) {
    xml.StartElement("Subproject");
    xml.Attribute("name", *subproject);
    cmValue labels = cm->GetState()->GetGlobalProperty("SubProjectLabels");
    if (labels) {
      xml.StartElement("Labels");
      cmList args{ *labels };
      for (std::string const& i : args) {
        xml.Element("Label", i);
      }
      xml.EndElement();
    }
    xml.EndElement();
  }

  // This code should stay when cdash only does label based sub-projects
  cmValue label = cm->GetState()->GetGlobalProperty("Label");
  if (label) {
    xml.StartElement("Labels");
    xml.Element("Label", *label);
    xml.EndElement();
  }
}

void cmCTest::GenerateSubprojectsOutput(cmXMLWriter& xml)
{
  for (std::string const& subproj : this->GetLabelsForSubprojects()) {
    xml.StartElement("Subproject");
    xml.Attribute("name", subproj);
    xml.Element("Label", subproj);
    xml.EndElement(); // Subproject
  }
}

std::vector<std::string> cmCTest::GetLabelsForSubprojects()
{
  std::string labelsForSubprojects =
    this->GetCTestConfiguration("LabelsForSubprojects");
  cmList subprojects{ labelsForSubprojects };

  // sort the array
  std::sort(subprojects.begin(), subprojects.end());
  // remove duplicates
  auto new_end = std::unique(subprojects.begin(), subprojects.end());
  subprojects.erase(new_end, subprojects.end());

  return std::move(subprojects.data());
}

void cmCTest::EndXML(cmXMLWriter& xml)
{
  xml.EndElement(); // Site
  xml.EndDocument();
}

int cmCTest::GenerateCTestNotesOutput(cmXMLWriter& xml, cmake* cm,
                                      std::vector<std::string> const& files)
{
  std::string buildname =
    cmCTest::SafeBuildIdField(this->GetCTestConfiguration("BuildName"));
  xml.StartDocument();
  xml.ProcessingInstruction("xml-stylesheet",
                            "type=\"text/xsl\" "
                            "href=\"Dart/Source/Server/XSL/Build.xsl "
                            "<file:///Dart/Source/Server/XSL/Build.xsl> \"");
  xml.StartElement("Site");
  xml.Attribute("BuildName", buildname);
  xml.Attribute(
    "BuildStamp",
    cmStrCat(this->Impl->CurrentTag, '-', this->GetTestGroupString()));
  xml.Attribute("Name", this->GetCTestConfiguration("Site"));
  xml.Attribute("Generator",
                std::string("ctest-") + cmVersion::GetCMakeVersion());
  this->AddSiteProperties(xml, cm);
  xml.StartElement("Notes");

  for (std::string const& file : files) {
    cmCTestLog(this, OUTPUT, "\tAdd file: "_s, file, '\n');
    std::string note_time = this->CurrentTime();
    xml.StartElement("Note");
    xml.Attribute("Name", file);
    xml.Element("Time", std::chrono::system_clock::now());
    xml.Element("DateTime", note_time);
    xml.StartElement("Text");
    cmsys::ifstream ifs(file.c_str());
    if (ifs) {
      std::string line;
      while (cmSystemTools::GetLineFromStream(ifs, line)) {
        xml.Content(line);
        xml.Content("\n");
      }
      ifs.close();
    } else {
      xml.Content(cmStrCat("Problem reading file: "_s, file, '\n'));
      cmCTestLog(this, ERROR_MESSAGE, "Problem reading file: "_s, file,
                 " while creating notes\n"_s);
    }
    xml.EndElement(); // Text
    xml.EndElement(); // Note
  }
  xml.EndElement(); // Notes
  xml.EndElement(); // Site
  xml.EndDocument();
  return 1;
}

int cmCTest::GenerateNotesFile(cmake* cm,
                               std::vector<std::string> const& files)
{
  cmGeneratedFileStream ofs;
  if (!this->OpenOutputFile(this->Impl->CurrentTag, "Notes.xml", ofs)) {
    cmCTestLog(this, ERROR_MESSAGE, "Cannot open notes file\n"_s);
    return 1;
  }
  cmXMLWriter xml(ofs);
  this->GenerateCTestNotesOutput(xml, cm, files);
  return 0;
}

int cmCTest::GenerateNotesFile(cmake* cm, std::string const& cfiles)
{
  if (cfiles.empty()) {
    return 1;
  }

  cmCTestLog(this, OUTPUT, "Create notes file\n"_s);

  std::vector<std::string> const files =
    cmSystemTools::SplitString(cfiles, ';');
  if (files.empty()) {
    return 1;
  }

  return this->GenerateNotesFile(cm, files);
}

int cmCTest::GenerateDoneFile()
{
  cmGeneratedFileStream ofs;
  if (!this->OpenOutputFile(this->Impl->CurrentTag, "Done.xml", ofs)) {
    cmCTestLog(this, ERROR_MESSAGE, "Cannot open done file\n"_s);
    return 1;
  }
  cmXMLWriter xml(ofs);
  xml.StartDocument();
  xml.StartElement("Done");
  xml.Element("buildId", this->Impl->BuildID);
  xml.Element("time", std::chrono::system_clock::now());
  xml.EndElement(); // Done
  xml.EndDocument();

  return 0;
}

std::string cmCTest::Base64GzipEncodeFile(std::string const& file)
{
  // Temporarily change to the file's directory so the tar gets created
  // with a flat directory structure.
  cmWorkingDirectory workdir(cmSystemTools::GetParentDirectory(file));
  if (workdir.Failed()) {
    cmCTestLog(this, ERROR_MESSAGE, workdir.GetError(), '\n');
    return "";
  }

  std::string tarFile = file + "_temp.tar.gz";
  std::vector<std::string> files;
  files.push_back(file);

  if (!cmSystemTools::CreateTar(tarFile, files, {}, {},
                                cmSystemTools::TarCompressGZip, "UTF-8",
                                false)) {
    cmCTestLog(this, ERROR_MESSAGE,
               "Error creating tar while "
               "encoding file: "_s,
               file, '\n');
    return "";
  }
  std::string base64 = this->Base64EncodeFile(tarFile);
  cmSystemTools::RemoveFile(tarFile);
  return base64;
}

std::string cmCTest::Base64EncodeFile(std::string const& file)
{
  size_t const len = cmSystemTools::FileLength(file);
  cmsys::ifstream ifs(file.c_str(),
                      std::ios::in
#ifdef _WIN32
                        | std::ios::binary
#endif
  );
  std::vector<char> file_buffer(len + 1);
  ifs.read(file_buffer.data(), len);
  ifs.close();

  std::vector<char> encoded_buffer((len * 3) / 2 + 5);

  size_t const rlen = cmsysBase64_Encode(
    reinterpret_cast<unsigned char*>(file_buffer.data()), len,
    reinterpret_cast<unsigned char*>(encoded_buffer.data()), 1);

  return std::string(encoded_buffer.data(), rlen);
}

bool cmCTest::SubmitExtraFiles(std::vector<std::string> const& files)
{
  return std::all_of(
    files.begin(), files.end(), [this](std::string const& file) {
      if (!cmSystemTools::FileExists(file)) {
        cmCTestLog(this, ERROR_MESSAGE, "Cannot find extra file: "_s, file,
                   " to submit.\n"_s);
        return false;
      }
      this->AddSubmitFile(PartExtraFiles, file);
      return true;
    });
}

bool cmCTest::SubmitExtraFiles(std::string const& cfiles)
{
  if (cfiles.empty()) {
    return true;
  }

  cmCTestLog(this, OUTPUT, "Submit extra files\n"_s);

  std::vector<std::string> const files =
    cmSystemTools::SplitString(cfiles, ';');
  if (files.empty()) {
    return true;
  }

  return this->SubmitExtraFiles(files);
}

// for a -D argument convert the next argument into
// the proper list of dashboard steps via SetTest
bool cmCTest::AddTestsForDashboardType(std::string const& targ)
{
  if (targ == "Experimental") {
    this->SetTestModel(cmCTest::EXPERIMENTAL);
    this->SetTest("Start");
    this->SetTest("Configure");
    this->SetTest("Build");
    this->SetTest("Test");
    this->SetTest("Coverage");
    this->SetTest("Submit");
  } else if (targ == "ExperimentalStart") {
    this->SetTestModel(cmCTest::EXPERIMENTAL);
    this->SetTest("Start");
  } else if (targ == "ExperimentalUpdate") {
    this->SetTestModel(cmCTest::EXPERIMENTAL);
    this->SetTest("Update");
  } else if (targ == "ExperimentalConfigure") {
    this->SetTestModel(cmCTest::EXPERIMENTAL);
    this->SetTest("Configure");
  } else if (targ == "ExperimentalBuild") {
    this->SetTestModel(cmCTest::EXPERIMENTAL);
    this->SetTest("Build");
  } else if (targ == "ExperimentalTest") {
    this->SetTestModel(cmCTest::EXPERIMENTAL);
    this->SetTest("Test");
  } else if (targ == "ExperimentalMemCheck" || targ == "ExperimentalPurify") {
    this->SetTestModel(cmCTest::EXPERIMENTAL);
    this->SetTest("MemCheck");
  } else if (targ == "ExperimentalCoverage") {
    this->SetTestModel(cmCTest::EXPERIMENTAL);
    this->SetTest("Coverage");
  } else if (targ == "ExperimentalSubmit") {
    this->SetTestModel(cmCTest::EXPERIMENTAL);
    this->SetTest("Submit");
  } else if (targ == "Continuous") {
    this->SetTestModel(cmCTest::CONTINUOUS);
    this->SetTest("Start");
    this->SetTest("Update");
    this->SetTest("Configure");
    this->SetTest("Build");
    this->SetTest("Test");
    this->SetTest("Coverage");
    this->SetTest("Submit");
  } else if (targ == "ContinuousStart") {
    this->SetTestModel(cmCTest::CONTINUOUS);
    this->SetTest("Start");
  } else if (targ == "ContinuousUpdate") {
    this->SetTestModel(cmCTest::CONTINUOUS);
    this->SetTest("Update");
  } else if (targ == "ContinuousConfigure") {
    this->SetTestModel(cmCTest::CONTINUOUS);
    this->SetTest("Configure");
  } else if (targ == "ContinuousBuild") {
    this->SetTestModel(cmCTest::CONTINUOUS);
    this->SetTest("Build");
  } else if (targ == "ContinuousTest") {
    this->SetTestModel(cmCTest::CONTINUOUS);
    this->SetTest("Test");
  } else if (targ == "ContinuousMemCheck" || targ == "ContinuousPurify") {
    this->SetTestModel(cmCTest::CONTINUOUS);
    this->SetTest("MemCheck");
  } else if (targ == "ContinuousCoverage") {
    this->SetTestModel(cmCTest::CONTINUOUS);
    this->SetTest("Coverage");
  } else if (targ == "ContinuousSubmit") {
    this->SetTestModel(cmCTest::CONTINUOUS);
    this->SetTest("Submit");
  } else if (targ == "Nightly") {
    this->SetTestModel(cmCTest::NIGHTLY);
    this->SetTest("Start");
    this->SetTest("Update");
    this->SetTest("Configure");
    this->SetTest("Build");
    this->SetTest("Test");
    this->SetTest("Coverage");
    this->SetTest("Submit");
  } else if (targ == "NightlyStart") {
    this->SetTestModel(cmCTest::NIGHTLY);
    this->SetTest("Start");
  } else if (targ == "NightlyUpdate") {
    this->SetTestModel(cmCTest::NIGHTLY);
    this->SetTest("Update");
  } else if (targ == "NightlyConfigure") {
    this->SetTestModel(cmCTest::NIGHTLY);
    this->SetTest("Configure");
  } else if (targ == "NightlyBuild") {
    this->SetTestModel(cmCTest::NIGHTLY);
    this->SetTest("Build");
  } else if (targ == "NightlyTest") {
    this->SetTestModel(cmCTest::NIGHTLY);
    this->SetTest("Test");
  } else if (targ == "NightlyMemCheck" || targ == "NightlyPurify") {
    this->SetTestModel(cmCTest::NIGHTLY);
    this->SetTest("MemCheck");
  } else if (targ == "NightlyCoverage") {
    this->SetTestModel(cmCTest::NIGHTLY);
    this->SetTest("Coverage");
  } else if (targ == "NightlySubmit") {
    this->SetTestModel(cmCTest::NIGHTLY);
    this->SetTest("Submit");
  } else if (targ == "MemoryCheck") {
    this->SetTestModel(cmCTest::EXPERIMENTAL);
    this->SetTest("Start");
    this->SetTest("Configure");
    this->SetTest("Build");
    this->SetTest("MemCheck");
    this->SetTest("Coverage");
    this->SetTest("Submit");
  } else if (targ == "NightlyMemoryCheck") {
    this->SetTestModel(cmCTest::NIGHTLY);
    this->SetTest("Start");
    this->SetTest("Update");
    this->SetTest("Configure");
    this->SetTest("Build");
    this->SetTest("MemCheck");
    this->SetTest("Coverage");
    this->SetTest("Submit");
  } else {
    return false;
  }
  return true;
}

void cmCTest::ErrorMessageUnknownDashDValue(std::string const& val)
{
  cmCTestLog(this, ERROR_MESSAGE, "CTest -D called with incorrect option: "_s,
             val, '\n');

  cmCTestLog(this, ERROR_MESSAGE,
             "Available options are:\n"
             "  ctest -D Continuous\n"
             "  ctest -D Continuous(Start|Update|Configure|Build)\n"
             "  ctest -D Continuous(Test|Coverage|MemCheck|Submit)\n"
             "  ctest -D Experimental\n"_s
             "  ctest -D Experimental(Start|Update|Configure|Build)\n"
             "  ctest -D Experimental(Test|Coverage|MemCheck|Submit)\n"
             "  ctest -D Nightly\n"_s
             "  ctest -D Nightly(Start|Update|Configure|Build)\n"
             "  ctest -D Nightly(Test|Coverage|MemCheck|Submit)\n"
             "  ctest -D NightlyMemoryCheck\n"
             "  ctest -D CTEST_<VAR>=<value>\n"
             "  ctest -D <var>:<type>=<value>\n"_s);
}

bool cmCTest::CheckArgument(std::string const& arg, std::string_view varg1,
                            char const* varg2)
{
  return (arg == varg1) || (varg2 && arg == varg2);
}

bool cmCTest::ProgressOutputSupportedByConsole()
{
  return cm::StdIo::Out().Kind() == cm::StdIo::TermKind::VT100;
}

bool cmCTest::AddVariableDefinition(std::string const& arg)
{
  std::string name;
  std::string value;
  cmStateEnums::CacheEntryType type = cmStateEnums::UNINITIALIZED;

  if (cmake::ParseCacheEntry(arg, name, value, type)) {
    this->Impl->Definitions[name] = value;
    return true;
  }

  // Also accept CTEST_VAR=VALUE (without :TYPE=).
  auto const eq = arg.find('=');
  if (eq != std::string::npos && eq > 0) {
    name = arg.substr(0, eq);
    if (cmHasLiteralPrefix(name, "CTEST_")) {
      this->Impl->Definitions[name] = arg.substr(eq + 1);
      return true;
    }
  }

  return false;
}

bool cmCTest::SetArgsFromPreset(cmCMakePresetsArgs const& args)
{
  auto const& workingDirectory = cmSystemTools::GetLogicalWorkingDirectory();

  cmCMakePresetsGraph settingsFile;
  auto result =
    settingsFile.ReadProjectPresets(workingDirectory, args.PresetsFile);
  if (result != true) {
    cmSystemTools::Error(cmStrCat("Could not read presets from "_s,
                                  workingDirectory, ":\n"_s,
                                  settingsFile.parseState.GetErrorMessage()));
    return false;
  }

  if (args.ListPresetsMode) {
    cmake cm(cmState::Role::CTest);
    auto configureUsabilityCheck = cm.CreateConfigurePresetUsabilityCheck();
    settingsFile.PrintTestPresetList(*args.ListPresetsMode,
                                     configureUsabilityCheck);
    return true;
  }

  auto resolveResult =
    settingsFile.ResolvePreset(args.PresetName, settingsFile.TestPresets);
  auto resolveError =
    cmCMakePresetsGraph::FormatPresetError<cmCMakePresetsGraph::TestPreset>(
      resolveResult.StatusCode, resolveResult.ErrorPresetName,
      resolveResult.Suggestion, workingDirectory);
  if (resolveError) {
    cmSystemTools::Error(*resolveError);
    cmake cm(cmState::Role::CTest);
    auto configureUsabilityCheck = cm.CreateConfigurePresetUsabilityCheck();
    settingsFile.PrintTestPresetList(
      cmCMakePresetsGraph::PresetListMode::Available, configureUsabilityCheck);
    return false;
  }
  auto const* expandedPreset = resolveResult.Preset;

  auto configurePresetPair =
    settingsFile.ConfigurePresets.find(expandedPreset->ConfigurePreset);
  if (configurePresetPair == settingsFile.ConfigurePresets.end()) {
    cmSystemTools::Error(cmStrCat("No such configure preset in "_s,
                                  workingDirectory, ": \""_s,
                                  expandedPreset->ConfigurePreset, '"'));
    cmake cm(cmState::Role::CTest);
    auto configureUsabilityCheck = cm.CreateConfigurePresetUsabilityCheck();
    settingsFile.PrintConfigurePresetList(
      cmCMakePresetsGraph::PresetListMode::Available, configureUsabilityCheck);
    return false;
  }

  if (configurePresetPair->second.Unexpanded.Hidden) {
    cmSystemTools::Error(cmStrCat("Cannot use hidden configure preset in "_s,
                                  workingDirectory, ": \""_s,
                                  expandedPreset->ConfigurePreset, '"'));
    cmake cm(cmState::Role::CTest);
    auto configureUsabilityCheck = cm.CreateConfigurePresetUsabilityCheck();
    settingsFile.PrintConfigurePresetList(
      cmCMakePresetsGraph::PresetListMode::Available, configureUsabilityCheck);
    return false;
  }

  auto const& expandedConfigurePreset = configurePresetPair->second.Expanded;
  if (!expandedConfigurePreset) {
    cmSystemTools::Error(cmStrCat("Could not evaluate configure preset \""_s,
                                  expandedPreset->ConfigurePreset,
                                  "\": Invalid macro expansion"_s));
    return false;
  }

  auto presetEnvironment = expandedPreset->Environment;
  for (auto const& var : presetEnvironment) {
    if (var.second) {
      cmSystemTools::PutEnv(cmStrCat(var.first, '=', *var.second));
    }
  }

  if (!expandedPreset->Configuration.empty()) {
    this->SetConfigType(expandedPreset->Configuration);
  }

  // Set build directory to value specified by the configure preset.
  this->AddCTestConfigurationOverwrite(
    cmStrCat("BuildDirectory="_s, expandedConfigurePreset->BinaryDir));
  for (auto const& kvp : expandedPreset->OverwriteConfigurationFile) {
    this->AddCTestConfigurationOverwrite(kvp);
  }

  if (expandedPreset->Output) {
    this->Impl->TestProgressOutput =
      expandedPreset->Output->ShortProgress.value_or(false);

    if (expandedPreset->Output->Verbosity) {
      auto const& verbosity = *expandedPreset->Output->Verbosity;
      switch (verbosity) {
        case cmCMakePresetsGraph::TestPreset::OutputOptions::VerbosityEnum::
          Extra:
          this->Impl->ExtraVerbose = true;
          [[fallthrough]];
        case cmCMakePresetsGraph::TestPreset::OutputOptions::VerbosityEnum::
          Verbose:
          this->Impl->Verbose = true;
          break;
        case cmCMakePresetsGraph::TestPreset::OutputOptions::VerbosityEnum::
          Default:
          [[fallthrough]];
        default:
          // leave default settings
          break;
      }
    }

    this->Impl->Debug = expandedPreset->Output->Debug.value_or(false);
    this->Impl->OutputTestOutputOnTestFailure =
      expandedPreset->Output->OutputOnFailure.value_or(false);
    this->Impl->Quiet = expandedPreset->Output->Quiet.value_or(false);

    if (!expandedPreset->Output->OutputLogFile.empty()) {
      this->SetOutputLogFileName(expandedPreset->Output->OutputLogFile);
    }
    if (!expandedPreset->Output->OutputJUnitFile.empty()) {
      this->SetOutputJUnitFileName(expandedPreset->Output->OutputJUnitFile);
    }

    this->Impl->LabelSummary =
      expandedPreset->Output->LabelSummary.value_or(true);
    this->Impl->SubprojectSummary =
      expandedPreset->Output->SubprojectSummary.value_or(true);

    if (expandedPreset->Output->MaxTestNameWidth) {
      this->Impl->MaxTestNameWidthOverride =
        expandedPreset->Output->MaxTestNameWidth;
    }
  }

  cmCTestApplyTestPresetToOptions(this->Impl->TestOptions, *expandedPreset);

  if (expandedPreset->Execution) {
    this->Impl->StopOnFailure =
      expandedPreset->Execution->StopOnFailure.value_or(false);
    this->Impl->Failover =
      expandedPreset->Execution->EnableFailover.value_or(false);

    if (expandedPreset->Execution->Jobs) {
      std::optional<unsigned int> jobs = *expandedPreset->Execution->Jobs;
      if (jobs.has_value()) {
        this->SetParallelLevel(static_cast<size_t>(jobs.value()));
      } else {
        this->SetParallelLevel(std::nullopt);
      }
      this->Impl->ParallelLevelSetInCli = true;
    }

    if (expandedPreset->Execution->TestLoad) {
      auto testLoad = *expandedPreset->Execution->TestLoad;
      this->SetTestLoad(testLoad);
    }

    if (expandedPreset->Execution->ShowOnly) {
      this->Impl->ShowOnly = true;

      switch (*expandedPreset->Execution->ShowOnly) {
        case cmCMakePresetsGraph::TestPreset::ExecutionOptions::ShowOnlyEnum::
          JsonV1:
          this->Impl->Quiet = true;
          this->Impl->OutputAsJson = true;
          this->Impl->OutputAsJsonVersion = 1;
          break;
        case cmCMakePresetsGraph::TestPreset::ExecutionOptions::ShowOnlyEnum::
          Human:
          [[fallthrough]];
        default:
          break;
      }
    }

    if (expandedPreset->Execution->Repeat) {
      this->Impl->RepeatCount = expandedPreset->Execution->Repeat->Count;
      switch (expandedPreset->Execution->Repeat->Mode) {
        case cmCMakePresetsGraph::TestPreset::ExecutionOptions::RepeatOptions::
          ModeEnum::UntilFail:
          this->Impl->RepeatMode = cmCTest::Repeat::UntilFail;
          break;
        case cmCMakePresetsGraph::TestPreset::ExecutionOptions::RepeatOptions::
          ModeEnum::UntilPass:
          this->Impl->RepeatMode = cmCTest::Repeat::UntilPass;
          break;
        case cmCMakePresetsGraph::TestPreset::ExecutionOptions::RepeatOptions::
          ModeEnum::AfterTimeout:
          this->Impl->RepeatMode = cmCTest::Repeat::AfterTimeout;
          break;
        default:
          CM_UNREACHABLE;
          return false;
      }
    }

    if (expandedPreset->Execution->InteractiveDebugging) {
      this->Impl->InteractiveDebugModeCli =
        expandedPreset->Execution->InteractiveDebugging;
    }

    if (expandedPreset->Execution->ScheduleRandom.value_or(false)) {
      this->Impl->ScheduleType = "Random";
    }

    if (expandedPreset->Execution->Timeout) {
      this->Impl->GlobalTimeout =
        cmDuration(*expandedPreset->Execution->Timeout);
    }

    if (expandedPreset->Execution->NoTestsAction) {
      switch (*expandedPreset->Execution->NoTestsAction) {
        case cmCMakePresetsGraph::TestPreset::ExecutionOptions::
          NoTestsActionEnum::Error:
          this->Impl->NoTestsMode = cmCTest::NoTests::Error;
          break;
        case cmCMakePresetsGraph::TestPreset::ExecutionOptions::
          NoTestsActionEnum::Ignore:
          this->Impl->NoTestsMode = cmCTest::NoTests::Ignore;
          break;
        case cmCMakePresetsGraph::TestPreset::ExecutionOptions::
          NoTestsActionEnum::Default:
          break;
        default:
          CM_UNREACHABLE;
          return false;
      }
    }
  }

  return true;
}

// the main entry point of ctest, called from main
int cmCTest::Run(std::vector<std::string> const& args)
{
  char const* ctestExec = "ctest";
  bool cmakeAndTest = false;
  bool processSteps = false;
  bool SRArgumentSpecified = false;
  std::vector<std::pair<std::string, bool>> runScripts;
  cmCMakePresetsArgs presetsArgs;

  // copy the command line
  cm::append(this->Impl->InitialCommandLineArguments, args);

  auto const dashD = [this, &processSteps](std::string const& targ) -> bool {
    // AddTestsForDashboard parses the dashboard type and converts it
    // into the separate stages
    if (this->AddTestsForDashboardType(targ)) {
      processSteps = true;
      return true;
    }
    if (this->AddVariableDefinition(targ)) {
      return true;
    }
    this->ErrorMessageUnknownDashDValue(targ);
    return false;
  };
  auto const dashT = [this, &processSteps,
                      ctestExec](std::string const& action) -> bool {
    if (!this->SetTest(action, false)) {
      cmCTestLog(this, ERROR_MESSAGE,
                 "CTest -T called with incorrect option: "_s, action, '\n');
      /* clang-format off */
      cmCTestLog(
        this,
        ERROR_MESSAGE,
        "Available options are:\n"
        "  "_s, ctestExec, " -T all\n"
        "  "_s, ctestExec, " -T start\n"
        "  "_s, ctestExec, " -T update\n"
        "  "_s, ctestExec, " -T configure\n"
        "  "_s, ctestExec, " -T build\n"
        "  "_s, ctestExec, " -T test\n"
        "  "_s, ctestExec, " -T coverage\n"
        "  "_s, ctestExec, " -T memcheck\n"
        "  "_s, ctestExec, " -T notes\n"
        "  "_s, ctestExec, " -T submit\n"_s
      );
      /* clang-format on */
      return false;
    }
    processSteps = true;
    return true;
  };
  auto const dashM = [this, &processSteps,
                      ctestExec](std::string const& model) -> bool {
    if (cmSystemTools::LowerCase(model) == "nightly"_s) {
      this->SetTestModel(cmCTest::NIGHTLY);
    } else if (cmSystemTools::LowerCase(model) == "continuous"_s) {
      this->SetTestModel(cmCTest::CONTINUOUS);
    } else if (cmSystemTools::LowerCase(model) == "experimental"_s) {
      this->SetTestModel(cmCTest::EXPERIMENTAL);
    } else {
      cmCTestLog(this, ERROR_MESSAGE,
                 "CTest -M called with incorrect option: "_s, model, '\n');
      /* clang-format off */
      cmCTestLog(
        this,
        ERROR_MESSAGE,
        "Available options are:\n"
        "  "_s, ctestExec, " -M Continuous\n"
        "  "_s, ctestExec, " -M Experimental\n"
        "  "_s, ctestExec, " -M Nightly\n"_s
      );
      /* clang-format on */
      return false;
    }
    processSteps = true;
    return true;
  };
  auto const dashSP =
    [&runScripts, &SRArgumentSpecified](std::string const& script) -> bool {
    // -SR is an internal argument, -SP should be ignored when it is passed
    if (!SRArgumentSpecified) {
      runScripts.emplace_back(cmSystemTools::ToNormalizedPathOnDisk(script),
                              false);
    }
    return true;
  };
  auto const dashSR =
    [&runScripts, &SRArgumentSpecified](std::string const& script) -> bool {
    // -SR should be processed only once
    if (!SRArgumentSpecified) {
      SRArgumentSpecified = true;
      runScripts.emplace_back(cmSystemTools::ToNormalizedPathOnDisk(script),
                              true);
    }
    return true;
  };
  auto const dash_S =
    [&runScripts, &SRArgumentSpecified](std::string const& script) -> bool {
    // -SR is an internal argument, -S should be ignored when it is passed
    if (!SRArgumentSpecified) {
      runScripts.emplace_back(cmSystemTools::ToNormalizedPathOnDisk(script),
                              true);
    }
    return true;
  };
  auto const dashJ = [this](std::string_view arg,
                            std::string const& j) -> bool {
    std::optional<size_t> parallelLevel;
    // No value or an empty value tells ctest to choose a default.
    if (!j.empty()) {
      // A non-empty value must be a non-negative integer.
      unsigned long plevel = 0;
      if (!cmStrToULong(j, &plevel)) {
        cmSystemTools::Error(
          cmStrCat('\'', arg, "' given invalid value '"_s, j, '\''));
        return false;
      }
      parallelLevel = plevel;
    }
    this->SetParallelLevel(parallelLevel);
    this->Impl->ParallelLevelSetInCli = true;
    return true;
  };
  auto const dashC = [this](std::string const& config) -> bool {
    this->SetConfigType(config);
    return true;
  };
  auto const dashVV = [this](std::string const&) -> bool {
    this->Impl->ExtraVerbose = true;
    this->Impl->Verbose = true;
    return true;
  };
  auto const dashO = [this](std::string const& log) -> bool {
    this->SetOutputLogFileName(log);
    return true;
  };
  auto const dashW = [this](std::string const& width) -> bool {
    this->Impl->MaxTestNameWidthOverride = atoi(width.c_str());
    return true;
  };
  auto const dashA = [this, &processSteps](std::string const& notes) -> bool {
    processSteps = true;
    this->SetTest("Notes");
    this->SetNotesFiles(notes);
    return true;
  };

  // Helpers to build handlers for arguments that simply store their value.
  auto const assign = [](std::string& field) {
    return [&field](std::string const& value) -> bool {
      field = value;
      return true;
    };
  };
  auto const append = [](std::vector<std::string>& field) {
    return [&field](std::string const& value) -> bool {
      field.push_back(value);
      return true;
    };
  };
  auto const setFlag = [](bool& field) {
    return [&field](std::string const&) -> bool {
      field = true;
      return true;
    };
  };
  cmCTestTestOptions& testOptions = this->Impl->TestOptions;
  auto const dashGroup = assign(this->Impl->SpecificGroup);
  auto const dashQ = setFlag(this->Impl->Quiet);
  auto const dashV = setFlag(this->Impl->Verbose);
  auto const dashI = assign(testOptions.TestsToRunInformation);
  auto const dashU = setFlag(testOptions.UseUnion);
  auto const dashR = assign(testOptions.IncludeRegularExpression);
  auto const dashE = assign(testOptions.ExcludeRegularExpression);
  auto const dashL = append(testOptions.LabelRegularExpression);
  auto const dashLE = append(testOptions.ExcludeLabelRegularExpression);
  auto const dashFA = assign(testOptions.ExcludeFixtureRegularExpression);
  auto const dashFS = assign(testOptions.ExcludeFixtureSetupRegularExpression);
  auto const dashFC =
    assign(testOptions.ExcludeFixtureCleanupRegularExpression);

  using CommandArgument =
    cmCommandLineArgument<bool(std::string const& value)>;

  auto const presetArguments = std::vector<CommandArgument>{
    CommandArgument{ "--list-presets", CommandArgument::Values::ZeroOrOne,
                     [&presetsArgs](std::string const& value) -> bool {
                       if (presetsArgs.SetListPresets(value)) {
                         return true;
                       }
                       cmSystemTools::Error(
                         "Invalid value specified for --list-presets.\n"
                         "The only supported value is \"defined\".");
                       return false;
                     } },
    CommandArgument{ "--preset", "'--preset' requires an argument",
                     CommandArgument::Values::One,
                     [&presetsArgs](std::string const& presetArg) -> bool {
                       presetsArgs.PresetName = presetArg;
                       return true;
                     } },
    CommandArgument{ "--presets-file", "'--presets-file' requires an argument",
                     CommandArgument::Values::One,
                     [&presetsArgs](std::string const& presetFileArg) -> bool {
                       presetsArgs.PresetsFile =
                         cmSystemTools::ToNormalizedPathOnDisk(presetFileArg);
                       return true;
                     } }
  };
  auto const isPresetArgument = [&presetArguments](std::string const& arg) {
    return std::any_of(
      presetArguments.begin(), presetArguments.end(),
      [&arg](CommandArgument const& option) { return option.matches(arg); });
  };

  auto const arguments = std::vector<CommandArgument>{
    CommandArgument{ "--dashboard", CommandArgument::Values::One, dashD },
    CommandArgument{ "-D",
                     "-D must be followed by dashboard mode or VAR=VALUE.",
                     CommandArgument::Values::One, dashD },
    CommandArgument{
      "-D", "-D must be followed by dashboard mode or VAR=VALUE.",
      CommandArgument::Values::One, CommandArgument::RequiresSeparator::No,
      [this](std::string const& def) -> bool {
        // Unsuccessful parsing of VAR=VALUE has historically
        // been ignored.
        this->AddVariableDefinition(def);
        return true;
      } },
    CommandArgument{ "-T", CommandArgument::Values::One, dashT },
    CommandArgument{ "--test-action", CommandArgument::Values::One, dashT },
    CommandArgument{ "-M", CommandArgument::Values::One, dashM },
    CommandArgument{ "--test-model", CommandArgument::Values::One, dashM },
    CommandArgument{ "--extra-submit", CommandArgument::Values::One,
                     [this, &processSteps](std::string const& extra) -> bool {
                       processSteps = true;
                       this->SetTest("Submit");
                       return this->SubmitExtraFiles(extra);
                     } },
    CommandArgument{
      "--build-and-test", "--build-and-test must have source and binary dir",
      CommandArgument::Values::Two,
      [this, &cmakeAndTest](std::string const& dirs) -> bool {
        cmakeAndTest = true;
        cmList dirList{ dirs };
        if (dirList.size() != 2) {
          return false;
        }
        this->Impl->BuildAndTest.SourceDir =
          cmSystemTools::ToNormalizedPathOnDisk(dirList[0]);
        this->Impl->BuildAndTest.BinaryDir =
          cmSystemTools::ToNormalizedPathOnDisk(dirList[1]);
        cmSystemTools::MakeDirectory(this->Impl->BuildAndTest.BinaryDir);
        return true;
      } },
    CommandArgument{ "--build-target", CommandArgument::Values::One,
                     [this](std::string const& t) -> bool {
                       this->Impl->BuildAndTest.BuildTargets.emplace_back(t);
                       return true;
                     } },
    CommandArgument{ "--build-noclean", CommandArgument::Values::Zero,
                     [this](std::string const&) -> bool {
                       this->Impl->BuildAndTest.BuildNoClean = true;
                       return true;
                     } },
    CommandArgument{ "--build-nocmake", CommandArgument::Values::Zero,
                     [this](std::string const&) -> bool {
                       this->Impl->BuildAndTest.BuildNoCMake = true;
                       return true;
                     } },
    CommandArgument{ "--build-two-config", CommandArgument::Values::Zero,
                     [this](std::string const&) -> bool {
                       this->Impl->BuildAndTest.BuildTwoConfig = true;
                       return true;
                     } },
    CommandArgument{ "--build-run-dir", CommandArgument::Values::One,
                     [this](std::string const& dir) -> bool {
                       this->Impl->BuildAndTest.BuildRunDir = dir;
                       return true;
                     } },
    CommandArgument{ "--build-exe-dir", CommandArgument::Values::One,
                     [this](std::string const& dir) -> bool {
                       this->Impl->BuildAndTest.ExecutableDirectory = dir;
                       return true;
                     } },
    CommandArgument{ "--test-timeout", CommandArgument::Values::One,
                     [this](std::string const& t) -> bool {
                       this->Impl->BuildAndTest.Timeout =
                         cmDuration(atof(t.c_str()));
                       return true;
                     } },
    CommandArgument{ "--build-generator", CommandArgument::Values::One,
                     [this](std::string const& g) -> bool {
                       this->Impl->BuildAndTest.BuildGenerator = g;
                       return true;
                     } },
    CommandArgument{ "--build-generator-platform",
                     CommandArgument::Values::One,
                     [this](std::string const& p) -> bool {
                       this->Impl->BuildAndTest.BuildGeneratorPlatform = p;
                       return true;
                     } },
    CommandArgument{ "--build-generator-toolset", CommandArgument::Values::One,
                     [this](std::string const& t) -> bool {
                       this->Impl->BuildAndTest.BuildGeneratorToolset = t;
                       return true;
                     } },
    CommandArgument{ "--build-project", CommandArgument::Values::One,
                     [this](std::string const& p) -> bool {
                       this->Impl->BuildAndTest.BuildProject = p;
                       return true;
                     } },
    CommandArgument{ "--build-makeprogram", CommandArgument::Values::One,
                     [this](std::string const& p) -> bool {
                       this->Impl->BuildAndTest.BuildMakeProgram = p;
                       return true;
                     } },
    CommandArgument{ "--build-config-sample", CommandArgument::Values::One,
                     [this](std::string const& s) -> bool {
                       this->Impl->BuildAndTest.ConfigSample = s;
                       return true;
                     } },
    CommandArgument{ "-SP", CommandArgument::Values::One, dashSP },
    CommandArgument{ "--script-new-process", CommandArgument::Values::One,
                     dashSP },
    CommandArgument{ "-SR", CommandArgument::Values::One, dashSR },
    CommandArgument{ "--script-run", CommandArgument::Values::One, dashSR },
    CommandArgument{ "-S", CommandArgument::Values::One, dash_S },
    CommandArgument{ "--script", CommandArgument::Values::One, dash_S },
    CommandArgument{ "-F", CommandArgument::Values::Zero,
                     [this](std::string const&) -> bool {
                       this->Impl->Failover = true;
                       return true;
                     } },
    CommandArgument{
      "-j", CommandArgument::Values::ZeroOrOne,
      [&dashJ](std::string const& j) -> bool { return dashJ("-j"_s, j); } },
    CommandArgument{ "--parallel", CommandArgument::Values::ZeroOrOne,
                     [&dashJ](std::string const& j) -> bool {
                       return dashJ("--parallel"_s, j);
                     } },
    CommandArgument{ "-j", CommandArgument::Values::One,
                     CommandArgument::RequiresSeparator::No,
                     [this](std::string const& j) -> bool {
                       // The value must be a non-negative integer.
                       unsigned long plevel = 0;
                       if (!cmStrToULong(j, &plevel)) {
                         cmSystemTools::Error(
                           cmStrCat("'-j' given invalid value '"_s, j, '\''));
                         return false;
                       }
                       this->SetParallelLevel(plevel);
                       this->Impl->ParallelLevelSetInCli = true;
                       return true;
                     } },
    CommandArgument{
      "--repeat-until-fail", "'--repeat-until-fail' requires an argument",
      CommandArgument::Values::One,
      [this](std::string const& r) -> bool {
        if (this->Impl->RepeatMode != cmCTest::Repeat::Never) {
          cmSystemTools::Error("At most one '--repeat' option may be used.");
          return false;
        }
        long repeat = 1;
        if (!cmStrToLong(r, &repeat)) {
          cmSystemTools::Error(cmStrCat(
            "'--repeat-until-fail' given non-integer value '"_s, r, '\''));
          return false;
        }
        this->Impl->RepeatCount = static_cast<int>(repeat);
        if (repeat > 1) {
          this->Impl->RepeatMode = cmCTest::Repeat::UntilFail;
        }
        return true;
      } },
    CommandArgument{
      "--repeat", CommandArgument::Values::One,
      [this](std::string const& r) -> bool {
        if (this->Impl->RepeatMode != cmCTest::Repeat::Never) {
          cmSystemTools::Error("At most one '--repeat' option may be used.");
          return false;
        }
        cmsys::RegularExpression repeatRegex(
          "^(until-fail|until-pass|after-timeout):([0-9]+)$");
        if (repeatRegex.find(r)) {
          std::string const& count = repeatRegex.match(2);
          unsigned long n = 1;
          cmStrToULong(count, &n); // regex guarantees success
          this->Impl->RepeatCount = static_cast<int>(n);
          if (this->Impl->RepeatCount > 1) {
            std::string const& mode = repeatRegex.match(1);
            if (mode == "until-fail") {
              this->Impl->RepeatMode = cmCTest::Repeat::UntilFail;
            } else if (mode == "until-pass") {
              this->Impl->RepeatMode = cmCTest::Repeat::UntilPass;
            } else if (mode == "after-timeout") {
              this->Impl->RepeatMode = cmCTest::Repeat::AfterTimeout;
            }
          }
        } else {
          cmSystemTools::Error(
            cmStrCat("'--repeat' given invalid value '"_s, r, '\''));
          return false;
        }
        return true;
      } },
    CommandArgument{ "--test-load", CommandArgument::Values::One,
                     [this](std::string const& l) -> bool {
                       unsigned long load;
                       if (cmStrToULong(l, &load)) {
                         this->SetTestLoad(load);
                       } else {
                         cmCTestLog(this, WARNING,
                                    "Invalid value for 'Test Load' : "_s, l,
                                    '\n');
                       }
                       return true;
                     } },
    CommandArgument{ "--no-compress-output", CommandArgument::Values::Zero,
                     [this](std::string const&) -> bool {
                       this->Impl->CompressTestOutput = false;
                       return true;
                     } },
    CommandArgument{ "--print-labels", CommandArgument::Values::Zero,
                     [this](std::string const&) -> bool {
                       this->Impl->PrintLabels = true;
                       return true;
                     } },
    CommandArgument{ "--http1.0", CommandArgument::Values::Zero,
                     [this](std::string const&) -> bool {
                       this->Impl->UseHTTP10 = true;
                       return true;
                     } },
    CommandArgument{ "--timeout", CommandArgument::Values::One,
                     [this](std::string const& t) -> bool {
                       auto timeout = cmDuration(atof(t.c_str()));
                       this->Impl->GlobalTimeout = timeout;
                       return true;
                     } },
    CommandArgument{ "--stop-time", CommandArgument::Values::One,
                     [this](std::string const& t) -> bool {
                       this->SetStopTime(t);
                       return true;
                     } },
    CommandArgument{ "--stop-on-failure", CommandArgument::Values::Zero,
                     [this](std::string const&) -> bool {
                       this->Impl->StopOnFailure = true;
                       return true;
                     } },
    CommandArgument{ "-C", CommandArgument::Values::One, dashC },
    CommandArgument{ "--build-config", CommandArgument::Values::One, dashC },
    CommandArgument{ "--debug", CommandArgument::Values::Zero,
                     [this](std::string const&) -> bool {
                       this->Impl->Debug = true;
                       return true;
                     } },
    CommandArgument{ "--group", CommandArgument::Values::One, dashGroup },
    // This is an undocumented / deprecated option.
    // "Track" has been renamed to "Group".
    CommandArgument{ "--track", CommandArgument::Values::One, dashGroup },
    CommandArgument{ "--show-line-numbers", CommandArgument::Values::Zero,
                     [](std::string const&) -> bool {
                       // Silently ignore this never-documented and now-removed
                       // option.
                       return true;
                     } },
    CommandArgument{ "--no-label-summary", CommandArgument::Values::Zero,
                     [this](std::string const&) -> bool {
                       this->Impl->LabelSummary = false;
                       return true;
                     } },
    CommandArgument{ "--no-subproject-summary", CommandArgument::Values::Zero,
                     [this](std::string const&) -> bool {
                       this->Impl->SubprojectSummary = false;
                       return true;
                     } },
    CommandArgument{ "--progress", CommandArgument::Values::Zero,
                     [this](std::string const&) -> bool {
                       this->Impl->TestProgressOutput = true;
                       return true;
                     } },
    CommandArgument{ "-Q", CommandArgument::Values::Zero, dashQ },
    CommandArgument{ "--quiet", CommandArgument::Values::Zero, dashQ },
    CommandArgument{ "-V", CommandArgument::Values::Zero, dashV },
    CommandArgument{ "--verbose", CommandArgument::Values::Zero, dashV },
    CommandArgument{ "-VV", CommandArgument::Values::Zero, dashVV },
    CommandArgument{ "--extra-verbose", CommandArgument::Values::Zero,
                     dashVV },
    CommandArgument{ "--output-on-failure", CommandArgument::Values::Zero,
                     [this](std::string const&) -> bool {
                       this->Impl->OutputTestOutputOnTestFailure = true;
                       return true;
                     } },
    CommandArgument{ "--output-dir", CommandArgument::Values::One,
                     [this](std::string const& od) -> bool {
                       this->Impl->RequestedOutputDir = od;
                       return true;
                     } },
    CommandArgument{ "--test-output-size-passed", CommandArgument::Values::One,
                     [this](std::string const& sz) -> bool {
                       long outputSize;
                       if (cmStrToLong(sz, &outputSize)) {
                         this->Impl->TestOptions.OutputSizePassed =
                           static_cast<int>(outputSize);
                       } else {
                         cmCTestLog(
                           this, WARNING,
                           "Invalid value for '--test-output-size-passed': "_s,
                           sz, '\n');
                       }
                       return true;
                     } },
    CommandArgument{ "--test-output-size-failed", CommandArgument::Values::One,
                     [this](std::string const& sz) -> bool {
                       long outputSize;
                       if (cmStrToLong(sz, &outputSize)) {
                         this->Impl->TestOptions.OutputSizeFailed =
                           static_cast<int>(outputSize);
                       } else {
                         cmCTestLog(
                           this, WARNING,
                           "Invalid value for '--test-output-size-failed': "_s,
                           sz, '\n');
                       }
                       return true;
                     } },
    CommandArgument{ "--test-output-truncation", CommandArgument::Values::One,
                     [this](std::string const& mode) -> bool {
                       if (!SetTruncationMode(
                             this->Impl->TestOptions.OutputTruncation, mode)) {
                         cmSystemTools::Error(cmStrCat(
                           "Invalid value for '--test-output-truncation': "_s,
                           mode));
                         return false;
                       }
                       return true;
                     } },
    CommandArgument{ "--show-only", CommandArgument::Values::ZeroOrOne,
                     [this](std::string const& format) -> bool {
                       this->Impl->ShowOnly = true;
                       // Check if a specific format is requested.
                       // Defaults to human readable text.
                       if (format == "json-v1") {
                         // Force quiet mode so the only output
                         // is the json object model.
                         this->Impl->Quiet = true;
                         this->Impl->OutputAsJson = true;
                         this->Impl->OutputAsJsonVersion = 1;
                       } else if (format == "json-v1-raw") {
                         // Force quiet mode so the only output
                         // is the json object model.
                         this->Impl->Quiet = true;
                         this->Impl->OutputAsJson = true;
                         this->Impl->OutputAsJsonVersion = 1;
                         this->Impl->OutputAsJsonRaw = true;
                       } else if (format == "human") {
                       } else if (!format.empty()) {
                         cmSystemTools::Error(
                           cmStrCat("'--show-only=' given unknown value '"_s,
                                    format, '\''));
                         return false;
                       }
                       return true;
                     } },
    CommandArgument{ "-N", CommandArgument::Values::Zero,
                     [this](std::string const&) -> bool {
                       this->Impl->ShowOnly = true;
                       return true;
                     } },
    CommandArgument{ "-O", CommandArgument::Values::One, dashO },
    CommandArgument{ "--output-log", CommandArgument::Values::One, dashO },
    CommandArgument{ "--tomorrow-tag", CommandArgument::Values::Zero,
                     [this](std::string const&) -> bool {
                       this->Impl->TomorrowTag = true;
                       return true;
                     } },
    CommandArgument{ "--force-new-ctest-process",
                     CommandArgument::Values::Zero,
                     [](std::string const&) -> bool {
                       // Silently ignore now-removed option.
                       return true;
                     } },
    CommandArgument{ "-W", CommandArgument::Values::One, dashW },
    CommandArgument{ "--max-width", CommandArgument::Values::One, dashW },
    CommandArgument{ "--interactive-debug-mode", CommandArgument::Values::One,
                     [this](std::string const& idm) -> bool {
                       this->Impl->InteractiveDebugModeCli = cmIsOn(idm);
                       return true;
                     } },
    CommandArgument{ "--http-header", CommandArgument::Values::One,
                     [this](std::string const& h) -> bool {
                       this->Impl->CommandLineHttpHeaders.push_back(h);
                       return true;
                     } },
    CommandArgument{ "--submit-index", CommandArgument::Values::One,
                     [this](std::string const& index) -> bool {
                       this->Impl->SubmitIndex =
                         std::max(atoi(index.c_str()), 0);
                       return true;
                     } },
    CommandArgument{ "--overwrite", CommandArgument::Values::One,
                     [this](std::string const& opt) -> bool {
                       this->AddCTestConfigurationOverwrite(opt);
                       return true;
                     } },
    CommandArgument{ "-A", CommandArgument::Values::One, dashA },
    CommandArgument{ "--add-notes", CommandArgument::Values::One, dashA },
    CommandArgument{ "--source-dir", "'--source-dir' requires an argument",
                     CommandArgument::Values::One,
                     [this](std::string const& dir) -> bool {
                       this->Impl->SourceDir = dir;
                       return true;
                     } },
    CommandArgument{ "--build-dir", "'--build-dir' requires an argument",
                     CommandArgument::Values::One,
                     [this](std::string const& dir) -> bool {
                       this->Impl->TestDir = dir;
                       return true;
                     } },
    CommandArgument{ "--test-dir", "'--test-dir' requires an argument",
                     CommandArgument::Values::One,
                     [this](std::string const& dir) -> bool {
                       this->Impl->TestDir = dir;
                       return true;
                     } },
    CommandArgument{ "--output-junit", CommandArgument::Values::One,
                     [this](std::string const& file) -> bool {
                       this->SetOutputJUnitFileName(file);
                       return true;
                     } },
    CommandArgument{ "--no-tests", CommandArgument::Values::One,
                     [this](std::string const& action) -> bool {
                       if (action == "error"_s) {
                         this->Impl->NoTestsMode = cmCTest::NoTests::Error;
                       } else if (action == "ignore"_s) {
                         this->Impl->NoTestsMode = cmCTest::NoTests::Ignore;
                       } else {
                         cmSystemTools::Error(
                           cmStrCat("'--no-tests=' given unknown value '"_s,
                                    action, '\''));
                         return false;
                       }
                       this->Impl->NoTestsModeSetInCli = true;
                       return true;
                     } },
    CommandArgument{ "-I", CommandArgument::Values::One, dashI },
    CommandArgument{ "--tests-information", CommandArgument::Values::One,
                     dashI },
    CommandArgument{ "-U", CommandArgument::Values::Zero, dashU },
    CommandArgument{ "--union", CommandArgument::Values::Zero, dashU },
    CommandArgument{ "-R", CommandArgument::Values::One, dashR },
    CommandArgument{ "--tests-regex", CommandArgument::Values::One, dashR },
    CommandArgument{ "-E", CommandArgument::Values::One, dashE },
    CommandArgument{ "--exclude-regex", CommandArgument::Values::One, dashE },
    CommandArgument{ "-L", CommandArgument::Values::One, dashL },
    CommandArgument{ "--label-regex", CommandArgument::Values::One, dashL },
    CommandArgument{ "-LE", CommandArgument::Values::One, dashLE },
    CommandArgument{ "--label-exclude", CommandArgument::Values::One, dashLE },
    CommandArgument{ "-FA", CommandArgument::Values::One, dashFA },
    CommandArgument{ "--fixture-exclude-any", CommandArgument::Values::One,
                     dashFA },
    CommandArgument{ "-FS", CommandArgument::Values::One, dashFS },
    CommandArgument{ "--fixture-exclude-setup", CommandArgument::Values::One,
                     dashFS },
    CommandArgument{ "-FC", CommandArgument::Values::One, dashFC },
    CommandArgument{ "--fixture-exclude-cleanup", CommandArgument::Values::One,
                     dashFC },
    CommandArgument{ "--resource-spec-file", CommandArgument::Values::One,
                     [this](std::string const& file) -> bool {
                       this->Impl->TestOptions.ResourceSpecFile = file;
                       return true;
                     } },
    CommandArgument{ "--tests-from-file", CommandArgument::Values::One,
                     [this](std::string const& file) -> bool {
                       auto& opts = this->Impl->TestOptions;
                       opts.TestListFromStdin = (file == "-"_s);
                       if (opts.TestListFromStdin) {
                         opts.TestListFile.clear();
                       } else {
                         opts.TestListFile = file;
                       }
                       return true;
                     } },
    CommandArgument{ "--exclude-from-file", CommandArgument::Values::One,
                     [this](std::string const& file) -> bool {
                       auto& opts = this->Impl->TestOptions;
                       opts.ExcludeTestListFromStdin = (file == "-"_s);
                       if (opts.ExcludeTestListFromStdin) {
                         opts.ExcludeTestListFile.clear();
                       } else {
                         opts.ExcludeTestListFile = file;
                       }
                       return true;
                     } },
    CommandArgument{ "--schedule-random", CommandArgument::Values::Zero,
                     [this](std::string const&) -> bool {
                       this->Impl->TestOptions.ScheduleRandom = true;
                       return true;
                     } },
    CommandArgument{ "--schedule-random-seed", CommandArgument::Values::One,
                     [this](std::string const& sz) -> bool {
                       unsigned long seed_value;
                       if (cmStrToULong(sz, &seed_value)) {
                         this->Impl->TestOptions.ScheduleRandomSeed =
                           static_cast<unsigned int>(seed_value);
                       } else {
                         cmCTestLog(
                           this, WARNING,
                           "Invalid value for '--schedule-random-seed': "_s,
                           sz, '\n');
                       }
                       return true;
                     } },
    CommandArgument{ "--rerun-failed", CommandArgument::Values::Zero,
                     [this](std::string const&) -> bool {
                       this->Impl->TestOptions.RerunFailed = true;
                       return true;
                     } },
    CommandArgument{ "--out-of-date", CommandArgument::Values::Zero,
                     [this](std::string const&) -> bool {
                       this->Impl->TestOptions.OutOfDateOnly = true;
                       return true;
                     } },
  };

  // Parse `arg` using the first entry of `table` that matches it. Returns
  // nothing if no entry matches, or the result of parsing otherwise.
  auto const tryParse = [&args](std::vector<CommandArgument> const& table,
                                std::string const& arg,
                                size_t& i) -> std::optional<bool> {
    for (auto const& m : table) {
      if (m.matches(arg)) {
        return m.parse(arg, i, args);
      }
    }
    return std::nullopt;
  };

  // Process command line arguments for presets first, since other arguments
  // can override those settings.
  for (size_t i = 1; i < args.size(); ++i) {
    std::optional<bool> const parsed = tryParse(presetArguments, args[i], i);
    if (parsed && !parsed.value()) {
      return 1;
    }
  }

  if (presetsArgs.HasPresetsArg()) {
    bool success = this->SetArgsFromPreset(presetsArgs);
    if (presetsArgs.ListPresetsMode) {
      return static_cast<int>(!success);
    }
    if (!success) {
      return 1;
    }
  }

  // Process the remaining command line arguments.
  bool hadPassthroughDelimiter = false;
  for (size_t i = 1; i < args.size(); ++i) {
    std::string const& arg = args[i];

    // The "--" argument terminates processing and passes
    // all remaining arguments through to the tests.
    if (arg == "--"_s) {
      hadPassthroughDelimiter = true;
      std::copy(
        args.begin() + i + 1, args.end(),
        std::back_inserter(this->Impl->TestOptions.TestPassthroughArguments));
      break;
    }

    std::optional<bool> const parsed = tryParse(arguments, arg, i);
    if (parsed && !parsed.value()) {
      return 1;
    }
    bool matched = parsed.has_value();
    if (!matched && arg == "--build-options"_s) {
      matched = true;
      while (i + 1 < args.size() && args[i + 1] != "--build-target"_s &&
             args[i + 1] != "--test-command"_s) {
        ++i;
        this->Impl->BuildAndTest.BuildOptions.emplace_back(args[i]);
      }
    }
    if (!matched && arg == "--test-command"_s && i + 1 < args.size()) {
      matched = true;
      ++i;
      this->Impl->BuildAndTest.TestCommand = args[i];
      while (i + 1 < args.size()) {
        ++i;
        this->Impl->BuildAndTest.TestCommandArgs.emplace_back(args[i]);
      }
    }
    if (!matched && cmHasPrefix(arg, '-') && !isPresetArgument(arg)) {
      std::string error = cmStrCat("Unknown argument: "_s, arg);
      std::vector<CommandArgument> allArguments = arguments;
      cm::append(allArguments, presetArguments);
      std::string const suggestion =
        cmFindClosestCommandLineArgument(arg, allArguments);
      if (!suggestion.empty()) {
        error =
          cmStrCat(std::move(error), ". Did you mean: "_s, suggestion, '?');
      }
      cmSystemTools::Error(error);
      cmSystemTools::Error("Run 'ctest --help' for all supported options.");
      return 1;
    }
  }

  if (this->Impl->TestOptions.TestListFromStdin &&
      this->Impl->TestOptions.ExcludeTestListFromStdin) {
    cmCTestLog(this, ERROR_MESSAGE,
               "Cannot read both '--tests-from-file' and "
               "'--exclude-from-file' from standard input ('-').\n"_s);
    return 1;
  }

  if (!this->UpdateStateFromEnvironment()) {
    return 1;
  }

  // Passthrough arguments (after --) are only supported in direct test
  // execution mode, not --build-and-test, -S, or -D/-T/-M modes.
  if (hadPassthroughDelimiter) {
    if (cmakeAndTest) {
      cmSystemTools::Error(
        "The -- option cannot be used with --build-and-test. "
        "Use --build-options or --test-command to forward arguments.");
      return 1;
    }
    if (!runScripts.empty()) {
      cmSystemTools::Error(
        "The -- option cannot be used with -S or -SP script mode.");
      return 1;
    }
    if (processSteps) {
      cmSystemTools::Error(
        "The -- option cannot be used with -D, -T, or -M dashboard mode.");
      return 1;
    }
  }

  // TestProgressOutput only supported if console supports it and not
  // logging to a file
  this->Impl->TestProgressOutput = this->Impl->TestProgressOutput &&
    !this->Impl->OutputLogFile && cmCTest::ProgressOutputSupportedByConsole();
#ifdef _WIN32
  if (this->Impl->TestProgressOutput) {
    // Disable output line buffering so we can print content without
    // a newline.
    std::setvbuf(stdout, nullptr, _IONBF, 0);
  }
#endif

  // now what should cmake do? if --build-and-test was specified then
  // we run the build and test handler and return
  if (cmakeAndTest) {
    return this->RunCMakeAndTest();
  }

  // -S, -SP, and/or -SP was specified
  if (!runScripts.empty()) {
    // A dashboard script states these itself, so the options never reach
    // ctest_start().  Warn rather than let them be dropped silently.
    auto const warnIgnored = [this](std::string_view opt, std::string_view var,
                                    std::string const& value) {
      if (!value.empty()) {
        cmCTestLog(this, WARNING, opt,
                   " is ignored when running a dashboard script.  Set "_s, var,
                   " in the script instead.\n"_s);
      }
    };
    warnIgnored("--source-dir"_s, "CTEST_SOURCE_DIRECTORY"_s,
                this->Impl->SourceDir);
    warnIgnored("--test-dir/--build-dir"_s, "CTEST_BINARY_DIRECTORY"_s,
                this->Impl->TestDir);
    warnIgnored("--output-dir"_s, "CTEST_OUTPUT_DIRECTORY"_s,
                this->Impl->RequestedOutputDir);
    return this->RunScripts(runScripts);
  }

  // Establish the working directory.
  std::string workDir = cmSystemTools::GetLogicalWorkingDirectory();
  if (!this->Impl->TestDir.empty()) {
    workDir = cmSystemTools::ToNormalizedPathOnDisk(this->Impl->TestDir);
  }

  // When --source-dir is given, record it as the source directory override
  // and ensure the binary directory exists so an empty dir is accepted.
  if (!this->Impl->SourceDir.empty()) {
    this->Impl->CTestConfigurationOverwrites["SourceDirectory"] =
      cmSystemTools::ToNormalizedPathOnDisk(this->Impl->SourceDir);
    if (!cmSystemTools::MakeDirectory(workDir)) {
      cmCTestLog(this, ERROR_MESSAGE, "Failed to create directory: "_s,
                 workDir, '\n');
      return 1;
    }
  }

  cmWorkingDirectory changeDir(workDir);
  if (changeDir.Failed()) {
    cmCTestLog(this, ERROR_MESSAGE, changeDir.GetError(), '\n');
    return 1;
  }
  this->Impl->BinaryDir = workDir;
  this->UpdateOutputDir();

  // -D, -T, and/or -M was specified
  if (processSteps) {
    return this->ProcessSteps();
  }

  return this->ExecuteTests(args);
}

int cmCTest::RunScripts(
  std::vector<std::pair<std::string, bool>> const& scripts)
{
  if (this->Impl->ExtraVerbose) {
    cmCTestLog(this, OUTPUT, "* Extra verbosity turned on\n"_s);
  }

  auto ch = std::make_unique<cmCTestScriptHandler>(this);
  for (auto const& script : scripts) {
    ch->AddConfigurationScript(script.first, script.second);
  }

  int res = ch->ProcessHandler();
  if (res != 0) {
    cmCTestLog(this, DEBUG, "running script failing returning: "_s, res, '\n');
  }

  return res;
}

int cmCTest::ExecuteTests(std::vector<std::string> const& args)
{
  this->Impl->ExtraVerbose = this->Impl->Verbose;
  this->Impl->Verbose = true;

  cmCTestLog(this, DEBUG, "Here: "_s, __LINE__, '\n');
  if (!this->GetInteractiveDebugMode()) {
    this->BlockTestErrorDiagnostics();
  } else {
    cmSystemTools::PutEnv("CTEST_INTERACTIVE_DEBUG_MODE=1");
  }

  this->UpdateCTestConfiguration();
  if (!this->EnsureOutputDir()) {
    return 1;
  }

  cmCTestLog(this, DEBUG, "Here: "_s, __LINE__, '\n');

  cmCTestTestHandler handler(this);

  {
    cmake cm(cmState::Role::CTest);
    cm.GetCurrentSnapshot().SetDefaultDefinitions();
    cmGlobalGenerator gg(&cm);
    cmMakefile mf(&gg, cm.GetCurrentSnapshot());
    this->ReadCustomConfigurationFileTree(this->Impl->BinaryDir, &mf);
    handler.PopulateCustomVectors(&mf);
  }

  handler.SetVerbose(this->Impl->Verbose);

  cmInstrumentation& instrumentation = this->GetInstrumentation();
  auto processHandler = [&handler]() -> int {
    return handler.ProcessHandler() != 0 ? cmCTest::TEST_ERRORS : 0;
  };
  std::map<std::string, std::string> data;
  data["showOnly"] = this->GetShowOnly() ? "1" : "0";
  // Run the tests under an interrupt handler so that a user interrupt (e.g.
  // Ctrl+C) still writes the overall `ctest` snippet before we exit.
  cmInstrumentationInterrupt::InterruptOutcome testsOutcome =
    cmInstrumentationInterrupt::HandleInterrupt(
      instrumentation.HasQuery(),
      [&instrumentation, &args, &processHandler, &data]() -> int {
        return instrumentation.InstrumentCommand(
          cmInstrumentation::SnippetType::CTest, args,
          [&processHandler]() -> cmInstrumentation::CommandResult {
            return { processHandler(), std::nullopt, std::nullopt,
                     std::nullopt };
          },
          data);
      });
  int ret = testsOutcome.ExitCode;
  if (testsOutcome.Interrupted) {
    // The tests were interrupted and the `ctest` snippet has been written.
    // Skip the post-ctest indexing hook and make the exit status reflect the
    // interrupt the same way it does without instrumentation, so enabling
    // instrumentation does not change the exit code of an interrupted run.
    // For a real signal, re-raise it on POSIX (the shell then reports
    // 128+signo); on Windows our console handler suppressed the OS default, so
    // report the status Windows itself uses for a Ctrl+C-terminated process.
    // A test-injected interrupt has no real signal, so it instead returns a
    // normal error status to keep the seam case deterministic.
    if (testsOutcome.ShouldRaise) {
      cmInstrumentationInterrupt::RaiseInterrupt(testsOutcome.Signal);
#ifdef _WIN32
      // STATUS_CONTROL_C_EXIT: the exit status Windows reports for a process
      // terminated by Ctrl+C, which our console handler otherwise suppressed.
      return static_cast<int>(0xC000013A);
#endif
    }
    return cmCTest::TEST_ERRORS;
  }
  instrumentation.CollectTimingData(cmInstrumentationQuery::Hook::PostCTest);
  if (ret == cmCTest::TEST_ERRORS) {
    cmCTestLog(this, ERROR_MESSAGE, "Errors while running CTest\n"_s);
    if (!this->Impl->OutputTestOutputOnTestFailure) {
      std::string const lastTestLog =
        this->GetOutputDir() + "/Temporary/LastTest.log";
      cmCTestLog(this, ERROR_MESSAGE, "Output from these tests are in: "_s,
                 lastTestLog, '\n');
      cmCTestLog(this, ERROR_MESSAGE,
                 "Use \"--rerun-failed --output-on-failure\" to re-run the "
                 "failed cases verbosely.\n"_s);
    }
  }
  return ret;
}

int cmCTest::RunCMakeAndTest()
{
  return this->Impl->BuildAndTest.Run();
}

void cmCTest::SetNotesFiles(std::string const& notes)
{
  this->Impl->NotesFiles = notes;
}

bool cmCTest::GetStopOnFailure() const
{
  return this->Impl->StopOnFailure;
}

void cmCTest::SetStopOnFailure(bool stop)
{
  this->Impl->StopOnFailure = stop;
}

std::chrono::system_clock::time_point cmCTest::GetStopTime() const
{
  return this->Impl->StopTime;
}

void cmCTest::SetStopTime(std::string const& time_str)
{

  struct tm* lctime;
  time_t current_time = time(nullptr);
  lctime = gmtime(&current_time);
  int gm_hour = lctime->tm_hour;
  time_t gm_time = mktime(lctime);
  lctime = localtime(&current_time);
  int local_hour = lctime->tm_hour;

  int tzone_offset = local_hour - gm_hour;
  if (gm_time > current_time && gm_hour < local_hour) {
    // this means gm_time is on the next day
    tzone_offset -= 24;
  } else if (gm_time < current_time && gm_hour > local_hour) {
    // this means gm_time is on the previous day
    tzone_offset += 24;
  }

  tzone_offset *= 100;
  char buf[1024];
  snprintf(buf, sizeof(buf), "%d-%02d-%02d %s %+05i", lctime->tm_year + 1900,
           lctime->tm_mon + 1, lctime->tm_mday, time_str.c_str(),
           tzone_offset);

  time_t stop_time = cm_parse_date(current_time, buf);
  if (stop_time == -1) {
    this->Impl->StopTime = std::chrono::system_clock::time_point();
    return;
  }
  this->Impl->StopTime = std::chrono::system_clock::from_time_t(stop_time);

  if (stop_time < current_time) {
    this->Impl->StopTime += std::chrono::hours(24);
  }
}

std::optional<unsigned int> cmCTest::GetRandomSeed() const
{
  return this->Impl->TestOptions.ScheduleRandomSeed;
}

std::string cmCTest::GetScheduleType() const
{
  return this->Impl->ScheduleType;
}

void cmCTest::SetScheduleType(std::string const& type)
{
  this->Impl->ScheduleType = type;
}

void cmCTest::ReadCustomConfigurationFileTree(std::string const& dir,
                                              cmMakefile* mf)
{
  cmCTestLog(this, DEBUG, "* Read custom CTest configuration directory: "_s,
             dir, '\n');

  auto const fname = [this, &dir]() -> std::string {
    for (char const* ext : { ".cmake", ".ctest" }) {
      std::string path = cmStrCat(dir, "/CTestCustom"_s, ext);
      cmCTestLog(this, DEBUG, "* Check for file: "_s, path, '\n');
      if (cmSystemTools::FileExists(path)) {
        return path;
      }
    }
    return "";
  }();

  if (!fname.empty()) {
    cmCTestLog(this, DEBUG, "* Read custom CTest configuration file: "_s,
               fname, '\n');
    bool erroroc = cmSystemTools::GetErrorOccurredFlag();
    cmSystemTools::ResetErrorOccurredFlag();

    if (!mf->ReadListFile(fname) || cmSystemTools::GetErrorOccurredFlag()) {
      cmCTestLog(this, ERROR_MESSAGE,
                 "Problem reading custom configuration: "_s, fname, '\n');
    }
    if (erroroc) {
      cmSystemTools::SetErrorOccurred();
    }
  }
}

void cmCTest::PopulateCustomVector(cmMakefile* mf, std::string const& def,
                                   std::vector<std::string>& vec)
{
  cmValue dval = mf->GetDefinition(def);
  if (!dval) {
    return;
  }
  cmCTestLog(this, DEBUG, "PopulateCustomVector: "_s, def, '\n');

  cmList::assign(vec, *dval);

  for (std::string const& it : vec) {
    cmCTestLog(this, DEBUG, "  -- "_s, it, '\n');
  }
}

void cmCTest::PopulateCustomInteger(cmMakefile* mf, std::string const& def,
                                    int& val)
{
  cmValue dval = mf->GetDefinition(def);
  if (!dval) {
    return;
  }
  val = atoi(dval->c_str());
}

std::string cmCTest::GetShortPathToFile(std::string const& cfname)
{
  std::string const& sourceDir =
    this->GetCTestConfiguration("SourceDirectory");
  std::string const& buildDir = this->GetCTestConfiguration("BuildDirectory");
  std::string fname = cmSystemTools::CollapseFullPath(cfname);

  // Find relative paths to both directories
  std::string srcRelpath = cmSystemTools::RelativePath(sourceDir, fname);
  std::string bldRelpath = cmSystemTools::RelativePath(buildDir, fname);

  // If any contains "." it is not parent directory
  bool inSrc = srcRelpath.find("..") == std::string::npos;
  bool inBld = bldRelpath.find("..") == std::string::npos;
  // TODO: Handle files with .. in their name

  std::string* res = nullptr;

  if (inSrc && inBld) {
    // If both have relative path with no dots, pick the shorter one
    if (srcRelpath.size() < bldRelpath.size()) {
      res = &srcRelpath;
    } else {
      res = &bldRelpath;
    }
  } else if (inSrc) {
    res = &srcRelpath;
  } else if (inBld) {
    res = &bldRelpath;
  }

  std::string path;

  if (!res) {
    path = fname;
  } else {
    cmSystemTools::ConvertToUnixSlashes(*res);

    path = "./" + *res;
    if (path.back() == '/') {
      path.resize(path.size() - 1);
    }
  }

  cmsys::SystemTools::ReplaceString(path, ":", "_");
  cmsys::SystemTools::ReplaceString(path, " ", "_");
  return path;
}

std::string cmCTest::GetCTestConfiguration(std::string const& name)
{
  if (cm::contains(this->Impl->CTestConfigurationOverwrites, name)) {
    return this->Impl->CTestConfigurationOverwrites[name];
  }
  return this->Impl->CTestConfiguration[name];
}

void cmCTest::EmptyCTestConfiguration()
{
  this->Impl->CTestConfiguration.clear();
}

void cmCTest::SetCTestConfiguration(char const* name, std::string const& value,
                                    bool suppress)
{
  cmCTestOptionalLog(this, HANDLER_VERBOSE_OUTPUT, suppress,
                     "SetCTestConfiguration:"_s, name, ':', value, '\n');

  if (!name) {
    return;
  }
  if (value.empty()) {
    this->Impl->CTestConfiguration.erase(name);
    return;
  }
  this->Impl->CTestConfiguration[name] = value;
}

std::string cmCTest::GetSubmitURL()
{
  std::string url = this->GetCTestConfiguration("SubmitURL");
  if (url.empty()) {
    std::string method = this->GetCTestConfiguration("DropMethod");
    std::string user = this->GetCTestConfiguration("DropSiteUser");
    std::string password = this->GetCTestConfiguration("DropSitePassword");
    std::string site = this->GetCTestConfiguration("DropSite");
    std::string location = this->GetCTestConfiguration("DropLocation");

    url = cmStrCat(method.empty() ? "http" : method, "://"_s);
    if (!user.empty()) {
      url += user;
      if (!password.empty()) {
        url += ':';
        url += password;
      }
      url += '@';
    }
    url += site;
    url += location;
  }
  return url;
}

std::string cmCTest::GetCurrentTag()
{
  return this->Impl->CurrentTag;
}

std::string cmCTest::GetBinaryDir()
{
  return this->Impl->BinaryDir;
}

std::string cmCTest::GetStampDir()
{
  return this->Impl->OutputDir + "/Temporary/LastTestRun";
}

std::string cmCTest::ComputeOutputDir(std::string const& binary_dir,
                                      std::string const& output_dir)
{
  if (output_dir.empty()) {
    return cmStrCat(binary_dir, "/Testing"_s);
  }
  // Expand a leading '~', normalize separators, collapse repeated slashes,
  // and drop any trailing slash.
  std::string dir = output_dir;
  cmSystemTools::ConvertToUnixSlashes(dir);
  // Resolve a relative path against the binary directory so that it means the
  // same thing as the default value, "<binary-dir>/Testing".
  return cmSystemTools::CollapseFullPath(dir, binary_dir);
}

void cmCTest::UpdateOutputDir()
{
  this->Impl->OutputDir = cmCTest::ComputeOutputDir(
    this->Impl->BinaryDir, this->Impl->RequestedOutputDir);
}

bool cmCTest::EnsureOutputDir()
{
  return this->EnsureOutputDir(this->Impl->OutputDir);
}

bool cmCTest::EnsureOutputDir(std::string const& output_dir)
{
  // Create the output directory up front so that writes which do not create
  // their own parent directory find it.
  auto const create = [this](std::string const& dir) -> bool {
    auto const result = cmSystemTools::MakeDirectory(dir);
    if (!result.IsSuccess()) {
      cmCTestLog(this, ERROR_MESSAGE, "Cannot create directory \""_s, dir,
                 "\": "_s, result.GetString(), '\n');
      return false;
    }
    return true;
  };
  return create(output_dir) && create(cmStrCat(output_dir, "/Temporary"_s));
}

std::string cmCTest::GetOutputDir()
{
  return this->Impl->OutputDir;
}

void cmCTest::SetOutputDir(std::string const& outdir)
{
  this->Impl->RequestedOutputDir = outdir;
  this->UpdateOutputDir();
}

std::string const& cmCTest::GetConfigType()
{
  return this->Impl->ConfigType;
}

cmDuration cmCTest::GetTimeOut() const
{
  return this->Impl->TimeOut;
}

void cmCTest::SetTimeOut(cmDuration t)
{
  this->Impl->TimeOut = t;
}

cmDuration cmCTest::GetGlobalTimeout() const
{
  return this->Impl->GlobalTimeout;
}

bool cmCTest::GetShowOnly()
{
  return this->Impl->ShowOnly;
}

bool cmCTest::GetOutputAsJson()
{
  return this->Impl->OutputAsJson;
}

int cmCTest::GetOutputAsJsonVersion()
{
  return this->Impl->OutputAsJsonVersion;
}

bool cmCTest::GetOutputAsJsonRaw() const
{
  return this->Impl->OutputAsJsonRaw;
}

bool cmCTest::ShouldUseHTTP10() const
{
  return this->Impl->UseHTTP10;
}

bool cmCTest::ShouldPrintLabels() const
{
  return this->Impl->PrintLabels;
}

int cmCTest::GetMaxTestNameWidth() const
{
  return this->Impl->MaxTestNameWidthOverride.value_or(
    this->Impl->LongestTestNameWidth);
}

int cmCTest::GetLongestTestNameWidth() const
{
  return this->Impl->LongestTestNameWidth;
}

void cmCTest::SetLongestTestNameWidth(int w)
{
  this->Impl->LongestTestNameWidth = w;
}

void cmCTest::SetProduceXML(bool v)
{
  this->Impl->ProduceXML = v;
}

bool cmCTest::GetProduceXML()
{
  return this->Impl->ProduceXML;
}

std::vector<std::string>& cmCTest::GetInitialCommandLineArguments()
{
  return this->Impl->InitialCommandLineArguments;
}

char const* cmCTest::GetSpecificGroup()
{
  if (this->Impl->SpecificGroup.empty()) {
    return nullptr;
  }
  return this->Impl->SpecificGroup.c_str();
}

void cmCTest::SetSpecificGroup(char const* group)
{
  if (!group) {
    this->Impl->SpecificGroup.clear();
    return;
  }
  this->Impl->SpecificGroup = group;
}

void cmCTest::SetFailover(bool failover)
{
  this->Impl->Failover = failover;
}

bool cmCTest::GetFailover() const
{
  return this->Impl->Failover;
}

bool cmCTest::GetTestProgressOutput() const
{
  return this->Impl->TestProgressOutput && !GetExtraVerbose();
}

bool cmCTest::GetVerbose() const
{
  return this->Impl->Verbose;
}

bool cmCTest::GetExtraVerbose() const
{
  return this->Impl->ExtraVerbose;
}

bool cmCTest::GetInteractiveDebugMode() const
{
  return this->Impl->InteractiveDebugModeCli.value_or(
    this->Impl->InteractiveDebugMode);
}

bool cmCTest::GetLabelSummary() const
{
  return this->Impl->LabelSummary;
}

bool cmCTest::GetSubprojectSummary() const
{
  return this->Impl->SubprojectSummary;
}

bool cmCTest::GetOutputTestOutputOnTestFailure() const
{
  return this->Impl->OutputTestOutputOnTestFailure;
}

std::map<std::string, std::string> const& cmCTest::GetDefinitions() const
{
  return this->Impl->Definitions;
}

int cmCTest::GetRepeatCount() const
{
  return this->Impl->RepeatCount;
}

cmCTest::Repeat cmCTest::GetRepeatMode() const
{
  return this->Impl->RepeatMode;
}

cmCTest::NoTests cmCTest::GetNoTestsMode() const
{
  return this->Impl->NoTestsMode;
}

void cmCTest::SetBuildID(std::string const& id)
{
  this->Impl->BuildID = id;
}

std::string cmCTest::GetBuildID() const
{
  return this->Impl->BuildID;
}

cmCTestTestOptions const& cmCTest::GetTestOptions() const
{
  return this->Impl->TestOptions;
}

std::vector<std::string> cmCTest::GetCommandLineHttpHeaders() const
{
  return this->Impl->CommandLineHttpHeaders;
}

void cmCTest::AddSubmitFile(Part part, std::string const& name)
{
  this->Impl->Parts[part].SubmitFiles.emplace_back(name);
}

std::vector<std::string> const& cmCTest::GetSubmitFiles(Part part) const
{
  return this->Impl->Parts[part].SubmitFiles;
}

void cmCTest::ClearSubmitFiles(Part part)
{
  this->Impl->Parts[part].SubmitFiles.clear();
}

void cmCTest::AddCTestConfigurationOverwrite(std::string const& overStr)
{
  size_t epos = overStr.find('=');
  if (epos == std::string::npos) {
    cmCTestLog(this, ERROR_MESSAGE,
               "CTest configuration overwrite specified in the wrong format.\n"
               "Valid format is: --overwrite key=value\n"
               "The specified was: --overwrite "_s,
               overStr, '\n');
    return;
  }
  std::string key = overStr.substr(0, epos);
  std::string value = overStr.substr(epos + 1);
  this->Impl->CTestConfigurationOverwrites[key] = value;
}

void cmCTest::SetConfigType(std::string const& ct)
{
  this->Impl->ConfigType = ct;
  cmSystemTools::ReplaceString(this->Impl->ConfigType, ".\\", "");
  std::string confTypeEnv = "CMAKE_CONFIG_TYPE=" + this->Impl->ConfigType;
  cmSystemTools::PutEnv(confTypeEnv);
}

bool cmCTest::SetCTestConfigurationFromCMakeVariable(
  cmMakefile* mf, char const* dconfig, std::string const& cmake_var,
  bool suppress)
{
  cmValue ctvar = mf->GetDefinition(cmake_var);
  if (!ctvar) {
    return false;
  }
  cmCTestOptionalLog(this, HANDLER_VERBOSE_OUTPUT, suppress,
                     "SetCTestConfigurationFromCMakeVariable:"_s, dconfig, ':',
                     cmake_var, '\n');
  this->SetCTestConfiguration(dconfig, *ctvar, suppress);
  return true;
}

namespace {
// Mapping of CTEST_* variable names to CTest configuration keys.
struct CTestVarConfigEntry
{
  char const* Var;    // CTEST_* variable name
  char const* Config; // CTest configuration key
};

// clang-format off
CTestVarConfigEntry const kCTestVarConfigMap[] = {
  // General
  { "CTEST_SITE",                          "Site"                        },
  { "CTEST_BUILD_NAME",                    "BuildName"                   },
  { "CTEST_NIGHTLY_START_TIME",            "NightlyStartTime"            },
  { "CTEST_SOURCE_DIRECTORY",              "SourceDirectory"             },
  { "CTEST_BINARY_DIRECTORY",              "BuildDirectory"              },
  // Start step
  { "CTEST_CHECKOUT_COMMAND",              "CheckoutCommand"             },
  // Update step
  { "CTEST_UPDATE_COMMAND",                "UpdateCommand"               },
  { "CTEST_UPDATE_OPTIONS",                "UpdateOptions"               },
  { "CTEST_UPDATE_TYPE",                   "UpdateType"                  },
  { "CTEST_CVS_COMMAND",                   "CVSCommand"                  },
  { "CTEST_CVS_UPDATE_OPTIONS",            "CVSUpdateOptions"            },
  { "CTEST_SVN_COMMAND",                   "SVNCommand"                  },
  { "CTEST_SVN_UPDATE_OPTIONS",            "SVNUpdateOptions"            },
  { "CTEST_SVN_OPTIONS",                   "SVNOptions"                  },
  { "CTEST_BZR_COMMAND",                   "BZRCommand"                  },
  { "CTEST_BZR_UPDATE_OPTIONS",            "BZRUpdateOptions"            },
  { "CTEST_GIT_COMMAND",                   "GITCommand"                  },
  { "CTEST_GIT_UPDATE_OPTIONS",            "GITUpdateOptions"            },
  { "CTEST_GIT_INIT_SUBMODULES",           "GITInitSubmodules"           },
  { "CTEST_GIT_UPDATE_CUSTOM",             "GITUpdateCustom"             },
  { "CTEST_UPDATE_VERSION_ONLY",           "UpdateVersionOnly"           },
  { "CTEST_UPDATE_VERSION_OVERRIDE",       "UpdateVersionOverride"       },
  { "CTEST_HG_COMMAND",                    "HGCommand"                   },
  { "CTEST_HG_UPDATE_OPTIONS",             "HGUpdateOptions"             },
  { "CTEST_P4_COMMAND",                    "P4Command"                   },
  { "CTEST_P4_UPDATE_CUSTOM",              "P4UpdateCustom"              },
  { "CTEST_P4_UPDATE_OPTIONS",             "P4UpdateOptions"             },
  { "CTEST_P4_CLIENT",                     "P4Client"                    },
  { "CTEST_P4_OPTIONS",                    "P4Options"                   },
  // Configure step
  { "CTEST_CONFIGURE_COMMAND",             "ConfigureCommand"            },
  { "CTEST_CONFIGURE_OPTIONS",             "ConfigureOptions"            },
  { "CTEST_LABELS_FOR_SUBPROJECTS",        "LabelsForSubprojects"        },
  { "CTEST_CMAKE_GENERATOR",               "CMakeGenerator"              },
  { "CTEST_CMAKE_GENERATOR_PLATFORM",      "CMakeGeneratorPlatform"      },
  { "CTEST_CMAKE_GENERATOR_TOOLSET",       "CMakeGeneratorToolset"       },
  // Build step
  { "CTEST_BUILD_COMMAND",                 "MakeCommand"                 },
  { "CTEST_USE_LAUNCHERS",                 "UseLaunchers"                },
  { "CTEST_BUILD_FLAGS",                   "BuildFlags"                  },
  { "CTEST_BUILD_TARGET",                  "BuildTarget"                 },
  // Test step
  { "CTEST_TEST_TIMEOUT",                  "TimeOut"                     },
  { "CTEST_TEST_COVERAGE_TOOL",            "CTestTestCoverageTool"       },
  { "CTEST_RESOURCE_SPEC_FILE",            "ResourceSpecFile"            },
  { "CTEST_RESOURCE_ERROR_ACTION",         "ResourceErrorAction"         },
  { "CTEST_TEST_LOAD",                     "TestLoad"                    },
  // Coverage step
  { "CTEST_COVERAGE_COMMAND",              "CoverageCommand"             },
  { "CTEST_COVERAGE_EXTRA_FLAGS",          "CoverageExtraFlags"          },
  { "CTEST_EXTRA_COVERAGE_GLOB",           "ExtraCoverageGlob"           },
  // MemCheck step
  { "CTEST_MEMORYCHECK_TYPE",              "MemoryCheckType"             },
  { "CTEST_MEMORYCHECK_SANITIZER_OPTIONS", "MemoryCheckSanitizerOptions" },
  { "CTEST_MEMORYCHECK_COMMAND",           "MemoryCheckCommand"          },
  { "CTEST_MEMORYCHECK_COMMAND_OPTIONS",   "MemoryCheckCommandOptions"   },
  { "CTEST_MEMORYCHECK_SUPPRESSIONS_FILE", "MemoryCheckSuppressionFile"  },
  // Submit step
  { "CTEST_NOTES_FILES",                   "NotesFiles"                  },
  { "CTEST_EXTRA_SUBMIT_FILES",            "ExtraSubmitFiles"            },
  { "CTEST_SUBMIT_PARTS",                  "SubmitParts"                 },
  { "CTEST_SUBMIT_URL",                    "SubmitURL"                   },
  { "CTEST_DROP_METHOD",                   "DropMethod"                  },
  { "CTEST_DROP_SITE_USER",                "DropSiteUser"                },
  { "CTEST_DROP_SITE_PASSWORD",            "DropSitePassword"            },
  { "CTEST_DROP_SITE",                     "DropSite"                    },
  { "CTEST_DROP_LOCATION",                 "DropLocation"                },
  { "CTEST_TLS_VERIFY",                    "TLSVerify"                   },
  { "CTEST_TLS_VERSION",                   "TLSVersion"                  },
  { "CTEST_CURL_OPTIONS",                  "CurlOptions"                 },
  { "CTEST_SUBMIT_INACTIVITY_TIMEOUT",     "SubmitInactivityTimeout"     },
  { "CTEST_TIME_LIMIT",                    "TimeLimit"                   },
};
// clang-format on

// Entries accepted by ApplyDefinitionsToCTestConfig() (i.e. settable via
// "ctest -D") but not emitted by SetCMakeVariables(), because their forward
// direction is handled outside of that function.
//
//   CTEST_CVS_CHECKOUT - Deprecated alias for CTEST_CHECKOUT_COMMAND.
//                        The canonical name is already in kCTestVarConfigMap.
//   CTEST_CHANGE_ID    - Handler commands push this *into* the config map
//                        themselves rather than reading it out;
//                        SetCMakeVariables intentionally has no entry for it.
CTestVarConfigEntry const kCTestVarConfigMapReverseOnly[] = {
  { "CTEST_CVS_CHECKOUT", "CheckoutCommand" },
  { "CTEST_CHANGE_ID", "ChangeId" },
};
} // namespace

void cmCTest::SetCMakeVariables(cmMakefile& mf)
{
  for (auto const& entry : kCTestVarConfigMap) {
    std::string val = this->GetCTestConfiguration(entry.Config);
    if (!val.empty()) {
      cmCTestOptionalLog(this, HANDLER_VERBOSE_OUTPUT, false,
                         "SetCMakeVariable:"_s, entry.Var, ':', val, '\n');
      mf.AddDefinition(entry.Var, val);
    }
  }
}

void cmCTest::ApplyDefinitionsToCTestConfig()
{
  // Build a reverse-lookup map from both tables the first time this is called.
  static std::map<std::string, std::string> const reverseMap = []() {
    std::map<std::string, std::string> m;
    for (auto const& e : kCTestVarConfigMap) {
      m.emplace(e.Var, e.Config);
    }
    for (auto const& e : kCTestVarConfigMapReverseOnly) {
      m.emplace(e.Var, e.Config);
    }
    return m;
  }();

  for (auto const& def : this->Impl->Definitions) {
    auto const it = reverseMap.find(def.first);
    if (it != reverseMap.end()) {
      this->SetCTestConfiguration(it->second.c_str(), def.second);
    }
  }
}

bool cmCTest::RunCommand(std::vector<std::string> const& args,
                         std::string* stdOut, std::string* stdErr, int* retVal,
                         char const* dir, cmDuration timeout,
                         Encoding encoding)
{
  std::vector<char const*> argv;
  argv.reserve(args.size() + 1);
  for (std::string const& a : args) {
    argv.push_back(a.c_str());
  }
  argv.push_back(nullptr);

  stdOut->clear();
  stdErr->clear();

  cmUVProcessChainBuilder builder;
  builder.AddCommand(args)
    .SetBuiltinStream(cmUVProcessChainBuilder::Stream_OUTPUT)
    .SetBuiltinStream(cmUVProcessChainBuilder::Stream_ERROR);
  if (dir) {
    builder.SetWorkingDirectory(dir);
  }
  auto chain = builder.Start();

  cm::uv_timer_ptr timer;
  bool timedOut = false;
  if (timeout.count()) {
    timer.init(chain.GetLoop(), &timedOut);
    timer.start(
      [](uv_timer_t* t) {
        auto* timedOutPtr = static_cast<bool*>(t->data);
        *timedOutPtr = true;
      },
      static_cast<uint64_t>(timeout.count() * 1000.0), 0,
      cm::uv_update_time::yes);
  }

  std::vector<char> tempOutput;
  bool outFinished = false;
  std::vector<char> tempError;
  bool errFinished = false;
  cmProcessOutput processOutput(encoding);
  auto startRead = [this, &processOutput](
                     uv_stream_t* stream, std::vector<char>& temp,
                     bool& finished) -> std::unique_ptr<cmUVStreamReadHandle> {
    return cmUVStreamRead(
      stream,
      [this, &temp, &processOutput](std::vector<char> data) {
        cm::append(temp, data);
        if (this->Impl->ExtraVerbose) {
          std::string strdata;
          processOutput.DecodeText(data.data(), data.size(), strdata);
          cmSystemTools::Stdout(strdata);
        }
      },
      [&finished]() { finished = true; });
  };
  auto outputHandle = startRead(chain.OutputStream(), tempOutput, outFinished);
  auto errorHandle = startRead(chain.ErrorStream(), tempError, errFinished);
  while (!timedOut && !(outFinished && errFinished)) {
    uv_run(&chain.GetLoop(), UV_RUN_ONCE);
  }
  if (this->Impl->ExtraVerbose) {
    std::string strdata;
    processOutput.DecodeText(std::string(), strdata);
    if (!strdata.empty()) {
      cmSystemTools::Stdout(strdata);
    }
  }

  while (!timedOut && !chain.Finished()) {
    uv_run(&chain.GetLoop(), UV_RUN_ONCE);
  }
  if (!tempOutput.empty()) {
    processOutput.DecodeText(tempOutput, tempOutput);
    stdOut->append(tempOutput.data(), tempOutput.size());
  }
  if (!tempError.empty()) {
    processOutput.DecodeText(tempError, tempError);
    stdErr->append(tempError.data(), tempError.size());
  }

  bool result = true;
  if (timedOut) {
    chain.Terminate();
    char const* error_str = "Process terminated due to timeout\n";
    cmCTestLog(this, ERROR_MESSAGE, error_str, '\n');
    stdErr->append(error_str, strlen(error_str));
    result = false;
  } else {
    auto const& status = chain.GetStatus(0);
    auto exception = status.GetException();
    switch (exception.first) {
      case cmUVProcessChain::ExceptionCode::None:
        if (retVal) {
          *retVal = static_cast<int>(status.ExitStatus);
        } else {
          if (status.ExitStatus != 0) {
            result = false;
          }
        }
        break;
      default: {
        cmCTestLog(this, ERROR_MESSAGE, exception.second, '\n');
        stdErr->append(exception.second);
        result = false;
      } break;
    }
  }

  return result;
}

void cmCTest::SetOutputLogFileName(std::string const& name)
{
  if (!name.empty()) {
    this->Impl->OutputLogFile = std::make_unique<cmGeneratedFileStream>(name);
  } else {
    this->Impl->OutputLogFile.reset();
  }
}

void cmCTest::SetOutputJUnitFileName(std::string const& name)
{
  this->Impl->TestOptions.JUnitXMLFileName = name;
  // Turn test output compression off.
  // This makes it easier to include test output in the resulting
  // JUnit XML report.
  this->Impl->CompressTestOutput = false;
}

static char const* cmCTestStringLogType[] = { "DEBUG",
                                              "OUTPUT",
                                              "HANDLER_OUTPUT",
                                              "HANDLER_PROGRESS_OUTPUT",
                                              "HANDLER_TEST_PROGRESS_OUTPUT",
                                              "HANDLER_VERBOSE_OUTPUT",
                                              "WARNING",
                                              "ERROR_MESSAGE" };

void cmCTest::Log(LogType logType, std::string msg, bool suppress)
{
  static cm::StdIo::TermAttrSet const noAttrs;
  this->Log(logType, std::move(msg), noAttrs, suppress);
}

void cmCTest::Log(LogType logType, std::string msg,
                  cm::StdIo::TermAttrSet const& attrs, bool suppress)
{
  if (msg.empty()) {
    return;
  }
  if (suppress && logType != cmCTest::ERROR_MESSAGE) {
    return;
  }
  if (logType == cmCTest::HANDLER_PROGRESS_OUTPUT &&
      (this->Impl->Debug || this->Impl->ExtraVerbose)) {
    return;
  }
  if (this->Impl->OutputLogFile) {
    bool display = true;
    if (logType == cmCTest::DEBUG && !this->Impl->Debug) {
      display = false;
    }
    if (logType == cmCTest::HANDLER_VERBOSE_OUTPUT && !this->Impl->Debug &&
        !this->Impl->ExtraVerbose) {
      display = false;
    }
    if (display) {
      if (this->Impl->OutputLogFileLastTag &&
          logType != *this->Impl->OutputLogFileLastTag) {
        *this->Impl->OutputLogFile << "[" << cmCTestStringLogType[logType]
                                   << "] " << std::endl;
      }
      *this->Impl->OutputLogFile << msg << std::flush;
      if (this->Impl->OutputLogFileLastTag &&
          logType != *this->Impl->OutputLogFileLastTag) {
        *this->Impl->OutputLogFile << std::endl;
        this->Impl->OutputLogFileLastTag = logType;
      }
    }
  }
  if (!this->Impl->Quiet) {
    if (logType == HANDLER_TEST_PROGRESS_OUTPUT) {
      if (this->Impl->TestProgressOutput) {
        if (this->Impl->TestProgressNewlinePending) {
          this->Impl->TestProgressNewlinePending = false;
          cm::StdIo::Out().IOS() << '\r';
        }

        if (msg.find('\n') != std::string::npos) {
          this->Impl->TestProgressNewlinePending = true;
          msg.erase(std::remove(msg.begin(), msg.end(), '\n'), msg.end());
        }

        // ProgressOutputSupportedByConsole() already verified VT100 support.
        // Erase the rest of the line before printing the message.
        cm::StdIo::Out().IOS() << kVT100_EraseLine << msg << std::flush;
        return;
      }
      logType = HANDLER_OUTPUT;
    }

    switch (logType) {
      case DEBUG:
        if (this->Impl->Debug) {
          cm::StdIo::Print(cm::StdIo::Out(), attrs, msg);
          cm::StdIo::Out().IOS() << std::flush;
        }
        break;
      case OUTPUT:
      case HANDLER_OUTPUT:
        if (this->Impl->Debug || this->Impl->Verbose) {
          cm::StdIo::Print(cm::StdIo::Out(), attrs, msg);
          cm::StdIo::Out().IOS() << std::flush;
        }
        break;
      case HANDLER_VERBOSE_OUTPUT:
        if (this->Impl->Debug || this->Impl->ExtraVerbose) {
          cm::StdIo::Print(cm::StdIo::Out(), attrs, msg);
          cm::StdIo::Out().IOS() << std::flush;
        }
        break;
      case WARNING:
        cm::StdIo::Print(cm::StdIo::Err(), attrs, msg);
        cm::StdIo::Err().IOS() << std::flush;
        break;
      case ERROR_MESSAGE:
        cm::StdIo::Print(cm::StdIo::Err(), attrs, msg);
        cm::StdIo::Err().IOS() << std::flush;
        cmSystemTools::SetErrorOccurred();
        break;
      default:
        cm::StdIo::Print(cm::StdIo::Out(), attrs, msg);
        cm::StdIo::Out().IOS() << std::flush;
    }
  }
}

void cmCTest::SetTimeLimit(cmValue val)
{
  this->Impl->TimeLimit =
    val ? cmDuration(atof(val->c_str())) : cmCTest::MaxDuration();
}

cmDuration cmCTest::GetElapsedTime() const
{
  return std::chrono::duration_cast<cmDuration>(
    std::chrono::steady_clock::now() - this->Impl->StartTime);
}

cmDuration cmCTest::GetRemainingTimeAllowed() const
{
  if (this->Impl->TimeLimit == cmCTest::MaxDuration()) {
    return cmCTest::MaxDuration();
  }
  return this->Impl->TimeLimit - this->GetElapsedTime();
}

cmDuration cmCTest::MaxDuration()
{
  return cmDuration(1.0e7);
}

bool cmCTest::CompressString(std::string& str)
{
  int ret;
  z_stream strm;

  strm.zalloc = Z_NULL;
  strm.zfree = Z_NULL;
  strm.opaque = Z_NULL;
  ret = deflateInit(&strm, -1); // default compression level
  if (ret != Z_OK) {
    return false;
  }

  unsigned char* in =
    reinterpret_cast<unsigned char*>(const_cast<char*>(str.c_str()));
  // zlib makes the guarantee that this is the maximum output size
  int outSize =
    static_cast<int>(static_cast<double>(str.size()) * 1.001 + 13.0);
  std::vector<unsigned char> out(outSize);

  strm.avail_in = static_cast<uInt>(str.size());
  strm.next_in = in;
  strm.avail_out = outSize;
  strm.next_out = out.data();
  ret = deflate(&strm, Z_FINISH);

  if (ret != Z_STREAM_END) {
    cmCTestLog(this, ERROR_MESSAGE, "Error during gzip compression.\n"_s);
    return false;
  }

  (void)deflateEnd(&strm);

  // Now base64 encode the resulting binary string
  std::vector<unsigned char> base64EncodedBuffer((outSize * 3) / 2);

  size_t rlen = cmsysBase64_Encode(out.data(), strm.total_out,
                                   base64EncodedBuffer.data(), 1);

  str.assign(reinterpret_cast<char*>(base64EncodedBuffer.data()), rlen);

  return true;
}

bool cmCTest::StartResultingXML(Part part, char const* name, int submitIndex,
                                cmGeneratedFileStream& xofs)
{
  if (!name) {
    cmCTestLog(
      this, ERROR_MESSAGE,
      "Cannot create resulting XML file without providing the name\n"_s);
    return false;
  }
  if (submitIndex == 0) {
    submitIndex = this->Impl->SubmitIndex;
  }
  std::string fname;
  if (submitIndex > 0) {
    fname = cmStrCat(name, '_', submitIndex, ".xml"_s);
  } else {
    fname = cmStrCat(name, ".xml"_s);
  }
  if (this->Impl->CurrentTag.empty()) {
    cmCTestLog(this, ERROR_MESSAGE,
               "Current Tag empty, this may mean NightlyStartTime / "
               "CTEST_NIGHTLY_START_TIME was not set correctly. Or "_s
               "maybe you forgot to call ctest_start() before calling "
               "ctest_configure().\n"_s);
    cmSystemTools::SetFatalErrorOccurred();
    return false;
  }
  if (!this->OpenOutputFile(this->Impl->CurrentTag, fname, xofs, true)) {
    cmCTestLog(this, ERROR_MESSAGE, "Cannot create resulting XML file: "_s,
               fname, '\n');
    return false;
  }
  this->AddSubmitFile(part, fname);
  return true;
}

bool cmCTest::StartLogFile(char const* name, int submitIndex,
                           cmGeneratedFileStream& xofs)
{
  if (!name) {
    cmCTestLog(this, ERROR_MESSAGE,
               "Cannot create log file without providing the name\n"_s);
    return false;
  }
  if (submitIndex == 0) {
    submitIndex = this->Impl->SubmitIndex;
  }
  std::string fname;
  if (submitIndex > 0) {
    fname = cmStrCat("Last"_s, name, '_', submitIndex);
  } else {
    fname = cmStrCat("Last"_s, name);
  }
  if (!this->Impl->CurrentTag.empty()) {
    fname = cmStrCat(std::move(fname), '_', this->Impl->CurrentTag, ".log"_s);
  } else {
    fname = cmStrCat(std::move(fname), ".log"_s);
  }
  if (!this->OpenOutputFile("Temporary", fname, xofs)) {
    cmCTestLog(this, ERROR_MESSAGE, "Cannot create log file: "_s, fname, '\n');
    return false;
  }
  return true;
}

cmInstrumentation& cmCTest::GetInstrumentation()
{
  if (!this->Impl->Instrumentation) {
    this->Impl->Instrumentation =
      std::make_unique<cmInstrumentation>(this->GetBinaryDir());
  }
  return *this->Impl->Instrumentation;
}

void cmCTest::ConvertInstrumentationSnippetsToXML(cmXMLWriter& xml,
                                                  std::string const& subdir)
{
  if (!this->GetInstrumentation().HasOption(
        cmInstrumentationQuery::Option::CDashSubmit)) {
    return;
  }

  std::string data_dir =
    cmStrCat(this->GetInstrumentation().GetCDashDir(), '/', subdir);

  cmsys::Directory d;
  if (!d.Load(data_dir) || d.GetNumberOfFiles() == 0) {
    return;
  }

  xml.StartElement("Commands");

  for (unsigned int i = 0; i < d.GetNumberOfFiles(); i++) {
    std::string fpath = d.GetFilePath(i);
    std::string const& fname = d.GetFileName(i);
    if (fname.rfind('.', 0) == 0) {
      continue;
    }
    this->ConvertInstrumentationJSONFileToXML(fpath, xml);
  }

  xml.EndElement(); // Commands
}

bool cmCTest::ConvertInstrumentationJSONFileToXML(std::string const& fpath,
                                                  cmXMLWriter& xml)
{
  bool verboseCommands = this->GetInstrumentation().HasOption(
    cmInstrumentationQuery::Option::CDashVerbose);
  Json::Value root;
  this->Impl->parseState = cmJSONState(fpath, &root);
  if (!this->Impl->parseState.errors.empty()) {
    cmCTestLog(this, ERROR_MESSAGE,
               this->Impl->parseState.GetErrorMessage(true), '\n');
    return false;
  }

  if (root.type() != Json::objectValue) {
    cmCTestLog(this, ERROR_MESSAGE, "Expected object, found "_s, root.type(),
               " for "_s, root.asString(), '\n');
    return false;
  }

  std::vector<std::string> required_members = {
    "command",
    "role",
    "dynamicSystemInformation",
  };
  for (std::string const& required_member : required_members) {
    if (!root.isMember(required_member)) {
      cmCTestLog(this, ERROR_MESSAGE, fpath, " is missing the '"_s,
                 required_member, "' key\n"_s);
      return false;
    }
  }

  // Do not record command-level data for Test.xml files because
  // it is redundant with information actually captured by CTest.
  bool generating_test_xml = root["role"] == "test";
  if (!generating_test_xml) {
    std::string element_name = root["role"].asString();
    element_name[0] = static_cast<char>(cmsysString_toupper(element_name[0]));
    xml.StartElement(element_name);
    std::vector<std::string> keys = root.getMemberNames();
    for (auto const& key : keys) {
      auto key_type = root[key].type();
      if (key_type == Json::objectValue || key_type == Json::arrayValue) {
        continue;
      }
      if (key == "role" || key == "target" || key == "targetType" ||
          key == "targetLabels" || key == "processMetrics") {
        continue;
      }
      // Truncate the full command line if verbose instrumentation
      // was not requested.
      if (key == "command" && !verboseCommands) {
        std::string command_str = root[key].asString();
        std::string truncated = command_str.substr(0, command_str.find(' '));
        if (command_str != truncated) {
          truncated = cmStrCat(std::move(truncated), " (truncated)"_s);
        }
        xml.Attribute(key.c_str(), truncated);
        continue;
      }
      xml.Attribute(key.c_str(), root[key].asString());
    }
  }

  // Record dynamicSystemInformation section as XML.
  auto dynamic_information = root["dynamicSystemInformation"];
  std::vector<std::string> keys = dynamic_information.getMemberNames();
  for (auto const& key : keys) {
    std::string measurement_name = key;
    measurement_name[0] =
      static_cast<char>(cmsysString_toupper(measurement_name[0]));

    xml.StartElement("NamedMeasurement");
    xml.Attribute("type", "numeric/double");
    xml.Attribute("name", measurement_name);
    xml.Element("Value", dynamic_information[key].asString());
    xml.EndElement(); // NamedMeasurement
  }

  // Record available processMetrics as integer measurements.
  Json::Value const& process_metrics = root["processMetrics"];
  if (process_metrics.isObject()) {
    for (char const* key : { "maxRSS", "userTime", "systemTime" }) {
      Json::Value const& value = process_metrics[key];
      if (value.isNull()) {
        continue;
      }
      std::string measurement_name = key;
      measurement_name[0] =
        static_cast<char>(cmsysString_toupper(measurement_name[0]));

      xml.StartElement("NamedMeasurement");
      xml.Attribute("type", "numeric/integer");
      xml.Attribute("name", measurement_name);
      xml.Element("Value", value.asString());
      xml.EndElement(); // NamedMeasurement
    }
  }

  // Record information about outputs and their sizes if found.
  if (root.isMember("outputs") && root.isMember("outputSizes")) {
    Json::ArrayIndex num_outputs =
      std::min(root["outputs"].size(), root["outputSizes"].size());
    if (num_outputs > 0) {
      xml.StartElement("Outputs");
      for (Json::ArrayIndex i = 0; i < num_outputs; ++i) {
        xml.StartElement("Output");
        xml.Attribute("name", root["outputs"][i].asString());
        xml.Attribute("size", root["outputSizes"][i].asString());
        xml.EndElement(); // Output
      }
      xml.EndElement(); // Outputs
    }
  }

  if (!generating_test_xml) {
    xml.EndElement(); // role
  }

  cmSystemTools::RemoveFile(fpath);
  return true;
}
