/* Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
   file LICENSE.rst or https://cmake.org/licensing for details.  */
#pragma once

#include "cmConfigure.h" // IWYU pragma: keep

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "cmsys/RegularExpression.hxx"

#include "cmCMakePresetsGraph.h"
#include "cmCTest.h"
#include "cmCTestGenericHandler.h"
#include "cmCTestTypes.h" // IWYU pragma: keep
#include "cmDuration.h"
#include "cmListFileCache.h"

class cmXMLWriter;

struct cmCTestTestOptions
{
  bool RerunFailed = false;
  bool OutOfDateOnly = false;
  bool ScheduleRandom = false;
  bool StopOnFailure = false;
  bool UseUnion = false;
  std::optional<unsigned int> ScheduleRandomSeed;

  int OutputSizePassed = 1 * 1024;
  int OutputSizeFailed = 300 * 1024;
  cmCTestTypes::TruncationMode OutputTruncation =
    cmCTestTypes::TruncationMode::Tail;

  std::string TestsToRunInformation;
  std::string IncludeRegularExpression;
  std::string ExcludeRegularExpression;

  std::vector<std::string> LabelRegularExpression;
  std::vector<std::string> ExcludeLabelRegularExpression;

  std::string ExcludeFixtureRegularExpression;
  std::string ExcludeFixtureSetupRegularExpression;
  std::string ExcludeFixtureCleanupRegularExpression;

  std::string TestListFile;
  std::string ExcludeTestListFile;
  bool TestListFromStdin = false;
  bool ExcludeTestListFromStdin = false;
  std::string ResourceSpecFile;
  cmCTestTypes::ResourceErrorAction ResourceErrorAction =
    cmCTestTypes::ResourceErrorAction::Fail;
  std::string JUnitXMLFileName;

  std::string CoverageTool;

  std::vector<std::string> TestPassthroughArguments;
};

/** Apply a resolved TestPreset's fields to \a opts.
 *
 * Both the \c ctest \c --preset CLI path and the \c ctest_test(PRESET)
 * script-command path call this to keep the mapping in one place and avoid
 * drift when new preset fields are added.
 *
 * Fields that do not live in cmCTestTestOptions (e.g. ParallelLevel, Repeat,
 * Timeout, NoTestsAction) are handled separately at each call site.
 */
void cmCTestApplyTestPresetToOptions(
  cmCTestTestOptions& opts, cmCMakePresetsGraph::TestPreset const& preset);

/** \class cmCTestTestHandler
 * \brief A class that handles ctest -S invocations
 *
 */
class cmCTestTestHandler : public cmCTestGenericHandler
{
  friend class cmCTest;
  friend class cmCTestRunTest;
  friend class cmCTestMultiProcessHandler;

public:
  using Superclass = cmCTestGenericHandler;

  /**
   * The main entry point for this class
   */
  int ProcessHandler() override;

  /**
   * This method is called when reading CTest custom file
   */
  void PopulateCustomVectors(cmMakefile* mf) override;

  //! Control the use of the regular expressions, call these methods to turn
  /// them on
  void UseIncludeRegExp();
  void UseExcludeRegExp();

  void SetMaxIndex(int n) { this->MaxIndex = n; }
  int GetMaxIndex() { return this->MaxIndex; }

  //! pass the -I argument down
  void SetTestsToRunInformation(std::string const& in);

  cmCTestTestHandler(cmCTest* ctest);

  /*
   * Add the test to the list of tests to be executed
   */
  bool AddTest(std::vector<std::string> const& args);

  /*
   * Set tests properties
   */
  bool SetTestsProperties(std::vector<std::string> const& args);

  /**
   * Set directory properties
   */
  bool SetDirectoryProperties(std::vector<std::string> const& args);

  struct cmCTestTestResourceRequirement
  {
    std::string ResourceType;
    int SlotsNeeded;
    int UnitsNeeded;

    bool operator==(cmCTestTestResourceRequirement const& other) const;
    bool operator!=(cmCTestTestResourceRequirement const& other) const;
  };

  struct Signal
  {
    int Number = 0;
    std::string Name;
  };

  // How ctest --repeat treats a fixture.  See the FIXTURE_REPEAT_MODE test
  // property and policy CMP0224.
  enum class FixtureRepeatMode
  {
    AroundAllRepeats,  // the fixture runs once, around all repetitions
    AroundEachRepeat,  // the fixture repeats with the tests requiring it
    EachTestSeparately // every test repeats on its own
  };

  struct cmCTestTestProperties
  {
    void AppendError(std::string_view err);
    std::string GetStampFile();
    std::optional<std::string> Error;
    std::string Name;
    // working directory for test, overridden by WORKING_DIRECTORY property
    std::string Directory;
    std::string DirectoryRaw;
    // Original directory of test creation
    std::string CTestDirectory;
    std::vector<std::string> Args;
    std::vector<std::string> RequiredFiles;
    std::string RequiredFilesRaw;
    std::vector<std::string> Depends;
    std::string DependsRaw;
    std::vector<std::string> AttachedFiles;
    std::string AttachedFilesRaw;
    std::vector<std::string> AttachOnFail;
    std::string AttachOnFailRaw;
    std::vector<std::pair<cmsys::RegularExpression, std::string>>
      ErrorRegularExpressions;
    std::string ErrorRegularExpressionsRaw;
    std::vector<std::pair<cmsys::RegularExpression, std::string>>
      RequiredRegularExpressions;
    std::string RequiredRegularExpressionsRaw;
    std::vector<std::pair<cmsys::RegularExpression, std::string>>
      SkipRegularExpressions;
    std::string SkipRegularExpressionsRaw;
    std::vector<std::pair<cmsys::RegularExpression, std::string>>
      TimeoutRegularExpressions;
    std::string TimeoutRegularExpressionsRaw;
    std::map<std::string, std::string> Measurements;
    std::string MeasurementsRaw;
    std::map<std::string, std::string> CustomProperties;
    std::unordered_map<std::string, std::string> RawProperties;
    bool IsInBasedOnREOptions = true;
    bool IsOutOfDate = true;
    bool WillFail = false;
    std::string WillFailRaw;
    bool Disabled = false;
    std::string DisabledRaw;
    float Cost = 0;
    std::string CostRaw;
    int PreviousRuns = 0;
    bool RunSerial = false;
    std::string RunSerialRaw;
    std::optional<cmDuration> Timeout;
    std::string TimeoutRaw;
    std::optional<Signal> TimeoutSignal;
    std::string TimeoutSignalRaw;
    std::optional<cmDuration> TimeoutGracePeriod;
    std::string TimeoutGracePeriodRaw;
    cmDuration AlternateTimeout;
    int Index = 0;
    // Requested number of process slots
    int Processors = 1;
    std::string ProcessorsRaw;
    bool WantAffinity = false;
    std::string WantAffinityRaw;
    std::vector<size_t> Affinity;
    // return code of test which will mark test as "not run"
    int SkipReturnCode = -1;
    std::string SkipReturnCodeRaw;
    std::vector<std::string> Environment;
    std::string EnvironmentRaw;
    std::vector<std::string> EnvironmentModification;
    std::string EnvironmentModificationRaw;
    std::vector<std::string> Labels;
    std::string LabelsRaw;
    std::set<std::string> ProjectResources; // RESOURCE_LOCK
    std::string ProjectResourcesRaw;
    std::set<std::string> FixturesSetup;
    std::string FixturesSetupRaw;
    std::set<std::string> FixturesCleanup;
    std::string FixturesCleanupRaw;
    std::set<std::string> FixturesRequired;
    std::string FixturesRequiredRaw;
    std::set<std::string> RequireSuccessDepends;
    // For the fixtures this test sets up or cleans up.  A mode requested by
    // any of a fixture's own tests wins over the default recorded for them.
    std::optional<FixtureRepeatMode> RequestedFixtureRepeatMode;
    std::optional<FixtureRepeatMode> DefaultFixtureRepeatMode;
    std::vector<std::vector<cmCTestTestResourceRequirement>> ResourceGroups;
    std::string ResourceGroupsRaw;
    std::string GeneratedResourceSpecFile;
    std::string GeneratedResourceSpecFileRaw;
    std::optional<cmCTestTypes::ResourceErrorAction> ResourceErrorAction;
    std::string BuildDepends;
    // Private test generator properties used to track backtraces
    cmListFileBacktrace Backtrace;
  };

  struct cmCTestTestResult
  {
    std::string Name;
    std::string Path;
    std::string Reason;
    std::string FullCommandLine;
    std::string Environment;
    cmDuration ExecutionTime = cmDuration::zero();
    std::int64_t ReturnValue = 0;
    int Status = NOT_RUN;
    std::string ExceptionStatus;
    bool CompressOutput;
    std::string CompletionStatus;
    std::string CustomCompletionStatus;
    std::string Output;
    std::string TestMeasurementsOutput;
    std::string InstrumentationFile;
    int TestCount = 0;
    std::optional<cmDuration> StartTestTime;
    cmCTestTestProperties* Properties = nullptr;
  };

  struct cmCTestTestResultLess
  {
    bool operator()(cmCTestTestResult const& lhs,
                    cmCTestTestResult const& rhs) const
    {
      return lhs.TestCount < rhs.TestCount;
    }
  };

  // add configurations to a search path for an executable
  static void AddConfigurations(cmCTest* ctest,
                                std::vector<std::string>& attempted,
                                std::vector<std::string>& attemptedConfigs,
                                std::string filepath, std::string& filename);

  // full signature static method to find an executable
  static std::string FindExecutable(cmCTest* ctest,
                                    std::string const& testCommand,
                                    std::string& resultingConfig,
                                    std::vector<std::string>& extraPaths,
                                    std::vector<std::string>& failed);

  static bool ParseResourceGroupsProperty(
    std::string const& val,
    std::vector<std::vector<cmCTestTestResourceRequirement>>& resourceGroups);

  using ListOfTests = std::vector<cmCTestTestProperties>;

  // Support for writing test results in JUnit XML format.
  void SetJUnitXMLFileName(std::string const& id);

protected:
  using SetOfTests =
    std::set<cmCTestTestHandler::cmCTestTestResult, cmCTestTestResultLess>;

  // compute a final test list
  virtual int PreProcessHandler();
  virtual int PostProcessHandler();
  virtual void GenerateTestCommand(std::vector<std::string>& args, int test);
  int ExecuteCommands(std::vector<std::string>& vec);

  bool ProcessOptions();
  void LogTestSummary(std::vector<std::string> const& passed,
                      std::vector<std::string> const& failed,
                      cmDuration durationInSecs);
  void LogDisabledTests(std::vector<cmCTestTestResult> const& disabledTests);
  void LogFailedTests(std::vector<std::string> const& failed,
                      SetOfTests const& resultsSet);
  bool GenerateXML();

  void WriteTestResultHeader(cmXMLWriter& xml,
                             cmCTestTestResult const& result);
  void WriteTestResultFooter(cmXMLWriter& xml,
                             cmCTestTestResult const& result);

  // Write attached test files into the xml
  void AttachFiles(cmXMLWriter& xml, cmCTestTestResult& result);
  void AttachFile(cmXMLWriter& xml, std::string const& file,
                  std::string const& name);

  //! Clean test output to specified length and truncation mode
  void CleanTestOutput(std::string& output, size_t length,
                       cmCTestTypes::TruncationMode truncate);

  cmCTestTestOptions TestOptions;

  cmDuration ElapsedTestingTime;

  using TestResultsVector = std::vector<cmCTestTestResult>;
  TestResultsVector TestResults;

  std::vector<std::string> CustomTestsIgnore;
  std::string StartTest;
  std::string EndTest;
  std::chrono::system_clock::time_point StartTestTime;
  std::chrono::system_clock::time_point EndTestTime;
  bool MemCheck = false;
  int MaxIndex;

public:
  enum
  { // Program statuses
    NOT_RUN = 0,
    TIMEOUT,
    SEGFAULT,
    ILLEGAL,
    INTERRUPT,
    NUMERICAL,
    OTHER_FAULT,
    FAILED,
    BAD_COMMAND,
    COMPLETED
  };

private:
  /**
   * Write test results in CTest's Test.xml format
   */
  virtual void GenerateCTestXML(cmXMLWriter& xml);

  /**
   * Write test results in JUnit XML format
   */
  bool WriteJUnitXML();

  void PrintLabelOrSubprojectSummary(bool isSubProject);

  /**
   * Run the tests for a directory and any subdirectories
   */
  bool ProcessDirectory(std::vector<std::string>& passed,
                        std::vector<std::string>& failed);

  /**
   * Get the list of tests in directory and subdirectories.
   */
  bool GetListOfTests();
  // compute the lists of tests that will actually run
  // based on union regex and -I stuff
  bool ComputeTestList();

  // compute the lists of tests that will actually run
  // based on LastTestFailed.log
  bool ComputeTestListForRerunFailed();
  void ComputeOutOfDateTests();

  // add required setup/cleanup tests not already in the
  // list of tests to be run and update dependencies between
  // tests to account for fixture setup/cleanup
  void UpdateForFixtures(ListOfTests& tests) const;

  void UpdateMaxTestNameWidth();

  bool GetValue(char const* tag, std::string& value, std::istream& fin);
  bool GetValue(char const* tag, int& value, std::istream& fin);
  bool GetValue(char const* tag, size_t& value, std::istream& fin);
  bool GetValue(char const* tag, bool& value, std::istream& fin);
  bool GetValue(char const* tag, double& value, std::istream& fin);
  /**
   * Find the executable for a test
   */
  std::string FindTheExecutable(std::string const& exe);

  std::string GetTestStatus(cmCTestTestResult const&);
  void ExpandTestsToRunInformation(size_t numPossibleTests);
  void ExpandTestsToRunInformationForRerunFailed();
  std::optional<std::set<std::string>> ReadTestListFile(
    std::string const& testListFileName) const;

  std::vector<std::string> CustomPreTest;
  std::vector<std::string> CustomPostTest;

  std::vector<int> TestsToRun;

  bool UseIncludeRegExpFlag = false;
  bool UseExcludeRegExpFlag = false;
  bool UseExcludeRegExpFirst = false;
  std::vector<cmsys::RegularExpression> IncludeLabelRegularExpressions;
  std::vector<cmsys::RegularExpression> ExcludeLabelRegularExpressions;
  cmsys::RegularExpression IncludeTestsRegularExpression;
  cmsys::RegularExpression ExcludeTestsRegularExpression;
  std::optional<std::set<std::string>> TestsToRunByName;
  std::optional<std::set<std::string>> TestsToExcludeByName;
  std::optional<std::string> ParallelLevel;
  std::optional<std::string> Repeat;

  void RecordCustomTestMeasurements(cmXMLWriter& xml, std::string content);
  void CheckLabelFilter(cmCTestTestProperties& it);
  void CheckLabelFilterExclude(cmCTestTestProperties& it);
  void CheckLabelFilterInclude(cmCTestTestProperties& it);

  std::string TestsToRunString;
  ListOfTests TestList;
  size_t TotalNumberOfTests;
  cmsys::RegularExpression AllTestMeasurementsRegex;
  cmsys::RegularExpression SingleTestMeasurementRegex;
  cmsys::RegularExpression CustomCompletionStatusRegex;
  cmsys::RegularExpression CustomLabelRegex;

  std::ostream* LogFile = nullptr;

  cmCTest::Repeat RepeatMode = cmCTest::Repeat::Never;
  int RepeatCount = 1;

  friend class cmCTestTestCommand;
};
