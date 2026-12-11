/* Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
   file LICENSE.rst or https://cmake.org/licensing for details.  */
#include "cmCTestRunTest.h"

#include <algorithm>
#include <chrono>
#include <cstddef> // IWYU pragma: keep
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <optional>
#include <ratio>
#include <sstream>
#include <utility>

#include <cm/string_view>
#include <cmext/string_view>

#include <cm3p/json/value.h>

#include "cmsys/Directory.hxx"
#include "cmsys/FStream.hxx"
#include "cmsys/Glob.hxx"
#include "cmsys/RegularExpression.hxx"
#include "cmsys/String.h"

#include "cmCTest.h"
#include "cmCTestMemCheckHandler.h"
#include "cmCTestMultiProcessHandler.h"
#include "cmDuration.h"
#include "cmEnvironment.h"
#include "cmGeneratedFileStream.h"
#include "cmInstrumentation.h"
#include "cmInstrumentationQuery.h"
#include "cmJSONState.h"
#include "cmLcovTracefile.h"
#include "cmList.h"
#include "cmProcess.h"
#include "cmStringAlgorithms.h"
#include "cmSystemTools.h"
#include "cmUVHandlePtr.h"
#include "cmWorkingDirectory.h"

using TestStartStatus = cmCTestMultiProcessHandler::TestStartStatus;

cmCTestRunTest::cmCTestRunTest(cmCTestMultiProcessHandler& multiHandler,
                               int index)
  : MultiTestHandler(multiHandler)
  , Index(index)
  , CTest(MultiTestHandler.CTest)
  , TestHandler(MultiTestHandler.TestHandler)
  , TestProperties(MultiTestHandler.Properties[Index])
{
}

void cmCTestRunTest::CheckOutput(std::string const& line)
{
  cmCTestLog(this->CTest, HANDLER_VERBOSE_OUTPUT, this->GetIndex(), ": "_s,
             line, '\n');

  // Check for special CTest XML tags in this line of output.
  // If any are found, this line is excluded from ProcessOutput.
  if (!line.empty() && line.find("<CTest") != std::string::npos) {
    bool ctest_tag_found = false;
    if (this->TestHandler->CustomCompletionStatusRegex.find(line)) {
      ctest_tag_found = true;
      this->TestResult.CustomCompletionStatus =
        this->TestHandler->CustomCompletionStatusRegex.match(1);
      cmCTestLog(this->CTest, HANDLER_VERBOSE_OUTPUT, this->GetIndex(),
                 ": Test Details changed to '"_s,
                 this->TestResult.CustomCompletionStatus, "'\n"_s);
    } else if (this->TestHandler->CustomLabelRegex.find(line)) {
      ctest_tag_found = true;
      auto label = this->TestHandler->CustomLabelRegex.match(1);
      auto& labels = this->TestProperties->Labels;
      if (std::find(labels.begin(), labels.end(), label) == labels.end()) {
        labels.push_back(label);
        std::sort(labels.begin(), labels.end());
        cmCTestLog(this->CTest, HANDLER_VERBOSE_OUTPUT, this->GetIndex(),
                   ": Test Label added: '"_s, label, "'\n"_s);
      }
    }
    if (ctest_tag_found) {
      return;
    }
  }

  this->ProcessOutput = cmStrCat(std::move(this->ProcessOutput), line, '\n');

  // Check for TIMEOUT_AFTER_MATCH property.
  if (!this->TestProperties->TimeoutRegularExpressions.empty()) {
    for (auto& reg : this->TestProperties->TimeoutRegularExpressions) {
      if (reg.first.find(this->ProcessOutput)) {
        cmCTestLog(this->CTest, HANDLER_VERBOSE_OUTPUT, this->GetIndex(),
                   ": Test timeout changed to "_s,
                   std::chrono::duration_cast<std::chrono::seconds>(
                     this->TestProperties->AlternateTimeout)
                     .count(),
                   '\n');
        this->TestProcess->ResetStartTime();
        this->TestProcess->ChangeTimeout(
          this->TestProperties->AlternateTimeout);
        this->TestProperties->TimeoutRegularExpressions.clear();
        break;
      }
    }
  }
}

cmCTestRunTest::EndTestResult cmCTestRunTest::EndTest(
  size_t completed, size_t total, TestStartStatus startStatus)
{
  this->WriteLogOutputTop(completed, total);
  std::string reason;
  bool passed = true;
  cmProcess::State res = startStatus == TestStartStatus::Started
    ? this->TestProcess->GetProcessStatus()
    : cmProcess::State::Error;
  std::int64_t retVal = this->TestProcess->GetExitValue();
  bool forceFail = false;
  bool forceSkip = false;
  bool skipped = false;
  bool outputTestErrorsToConsole = false;
  if (!this->TestProperties->RequiredRegularExpressions.empty() &&
      this->FailedDependencies.empty()) {
    bool found = false;
    for (auto& pass : this->TestProperties->RequiredRegularExpressions) {
      if (pass.first.find(this->ProcessOutput)) {
        found = true;
        reason = cmStrCat("Required regular expression found. Regex=["_s,
                          pass.second, ']');
        break;
      }
    }
    if (!found) {
      reason = "Required regular expression not found. Regex=[";
      for (auto& pass : this->TestProperties->RequiredRegularExpressions) {
        reason = cmStrCat(std::move(reason), pass.second, '\n');
      }
      reason += ']';
      forceFail = true;
    }
  }
  if (!this->TestProperties->ErrorRegularExpressions.empty() &&
      this->FailedDependencies.empty()) {
    for (auto& fail : this->TestProperties->ErrorRegularExpressions) {
      if (fail.first.find(this->ProcessOutput)) {
        reason =
          cmStrCat("Error regular expression found in output. Regex=["_s,
                   fail.second, ']');
        forceFail = true;
        break;
      }
    }
  }
  if (!this->TestProperties->SkipRegularExpressions.empty() &&
      this->FailedDependencies.empty()) {
    for (auto& skip : this->TestProperties->SkipRegularExpressions) {
      if (skip.first.find(this->ProcessOutput)) {
        reason = cmStrCat("Skip regular expression found in output. Regex=["_s,
                          skip.second, ']');
        forceSkip = true;
        break;
      }
    }
  }
  std::string resourceSpecParseError;
  if (!this->TestProperties->GeneratedResourceSpecFile.empty()) {
    this->MultiTestHandler.ResourceSpecFile =
      this->TestProperties->GeneratedResourceSpecFile;
    if (!this->MultiTestHandler.InitResourceAllocator(
          resourceSpecParseError)) {
      reason = "Invalid resource spec file";
      forceFail = true;
    } else {
      this->MultiTestHandler.CheckResourceAvailability();
    }
  }
  std::ostringstream outputStream;
  if (res == cmProcess::State::Exited) {
    bool success = !forceFail &&
      (retVal == 0 ||
       !this->TestProperties->RequiredRegularExpressions.empty());
    if ((this->TestProperties->SkipReturnCode >= 0 &&
         this->TestProperties->SkipReturnCode == retVal) ||
        forceSkip) {
      this->TestResult.Status = cmCTestTestHandler::NOT_RUN;
      std::ostringstream s;
      if (forceSkip) {
        s << "SKIP_REGULAR_EXPRESSION_MATCHED";
      } else {
        s << "SKIP_RETURN_CODE=" << this->TestProperties->SkipReturnCode;
      }
      this->TestResult.CompletionStatus = s.str();
      outputStream << "***Skipped ";
      skipped = true;
    } else if (success != this->TestProperties->WillFail) {
      this->TestResult.Status = cmCTestTestHandler::COMPLETED;
      outputStream << "   Passed  ";
    } else {
      this->TestResult.Status = cmCTestTestHandler::FAILED;
      outputStream << "***Failed  " << reason;
      outputTestErrorsToConsole =
        this->CTest->GetOutputTestOutputOnTestFailure();
    }
  } else if (res == cmProcess::State::Expired) {
    outputStream << "***Timeout ";
    if (this->TestProperties->TimeoutSignal &&
        this->TestProcess->GetTerminationStyle() ==
          cmProcess::Termination::Custom) {
      outputStream << "(" << this->TestProperties->TimeoutSignal->Name << ") ";
    }
    this->TestResult.Status = cmCTestTestHandler::TIMEOUT;
    outputTestErrorsToConsole =
      this->CTest->GetOutputTestOutputOnTestFailure();
  } else if (res == cmProcess::State::Exception) {
    outputTestErrorsToConsole =
      this->CTest->GetOutputTestOutputOnTestFailure();
    outputStream << "***Exception: ";
    this->TestResult.ExceptionStatus =
      this->TestProcess->GetExitExceptionString();
    switch (this->TestProcess->GetExitException()) {
      case cmProcess::Exception::Fault:
        outputStream << "SegFault";
        this->TestResult.Status = cmCTestTestHandler::SEGFAULT;
        break;
      case cmProcess::Exception::Illegal:
        outputStream << "Illegal";
        this->TestResult.Status = cmCTestTestHandler::ILLEGAL;
        break;
      case cmProcess::Exception::Interrupt:
        outputStream << "Interrupt";
        this->TestResult.Status = cmCTestTestHandler::INTERRUPT;
        break;
      case cmProcess::Exception::Numerical:
        outputStream << "Numerical";
        this->TestResult.Status = cmCTestTestHandler::NUMERICAL;
        break;
      default:
        cmCTestLog(this->CTest, HANDLER_OUTPUT,
                   this->TestResult.ExceptionStatus);
        this->TestResult.Status = cmCTestTestHandler::OTHER_FAULT;
    }
  } else if ("SKIP_INSUFFICIENT_RESOURCES" ==
             this->TestResult.CompletionStatus) {
    outputStream << "***Skipped (Resource error)";
    skipped = true;
  } else if ("Disabled" == this->TestResult.CompletionStatus) {
    outputStream << "***Not Run (Disabled) ";
  } else // cmProcess::State::Error
  {
    outputStream << "***Not Run ";
  }

  passed = this->TestResult.Status == cmCTestTestHandler::COMPLETED;
  char buf[1024];
  snprintf(buf, sizeof(buf), "%6.2f sec",
           this->TestProcess->GetTotalTime().count());
  outputStream << buf << "\n";

  bool passedOrSkipped = passed || skipped;
  if (this->CTest->GetTestProgressOutput()) {
    if (!passedOrSkipped) {
      // If the test did not pass, reprint test name and error
      std::string output = this->GetTestPrefix(completed, total);
      std::string testName = this->TestProperties->Name;
      size_t const maxTestNameWidth =
        std::max<size_t>(this->CTest->GetMaxTestNameWidth(), testName.size());
      testName.resize(maxTestNameWidth + 4, '.');

      output = cmStrCat(std::move(output), testName, outputStream.str());
      outputStream.str(""); //-V530
      outputStream.clear();
      outputStream << output;
      cmCTestLog(this->CTest, HANDLER_TEST_PROGRESS_OUTPUT, '\n'); // flush
    }
    if (completed == total) {
      std::string testName = cmStrCat(this->GetTestPrefix(completed, total),
                                      this->TestProperties->Name, '\n');
      cmCTestLog(this->CTest, HANDLER_TEST_PROGRESS_OUTPUT, testName);
    }
  }
  if (!this->CTest->GetTestProgressOutput() || !passedOrSkipped) {
    cmCTestLog(this->CTest, HANDLER_OUTPUT, outputStream.str());
  }

  if (outputTestErrorsToConsole) {
    cmCTestLog(this->CTest, HANDLER_OUTPUT, this->ProcessOutput, '\n');
  }

  if (!resourceSpecParseError.empty()) {
    cmCTestLog(this->CTest, ERROR_MESSAGE, resourceSpecParseError, '\n');
  } else if (!this->TestProperties->GeneratedResourceSpecFile.empty()) {
    cmCTestLog(this->CTest, HANDLER_VERBOSE_OUTPUT,
               "Using generated resource spec file "_s,
               this->TestProperties->GeneratedResourceSpecFile, '\n');
  }

  if (this->TestHandler->LogFile) {
    *this->TestHandler->LogFile << "Test time = " << buf << std::endl;
  }

  this->ParseOutputForMeasurements();

  // if this is doing MemCheck then all the output needs to be put into
  // Output since that is what is parsed by cmCTestMemCheckHandler
  if (!this->TestHandler->MemCheck &&
      startStatus == TestStartStatus::Started) {
    this->TestHandler->CleanTestOutput(
      this->ProcessOutput,
      static_cast<size_t>(this->TestResult.Status ==
                              cmCTestTestHandler::COMPLETED
                            ? this->TestHandler->TestOptions.OutputSizePassed
                            : this->TestHandler->TestOptions.OutputSizeFailed),
      this->TestHandler->TestOptions.OutputTruncation);
  }
  this->TestResult.Reason = reason;
  if (this->TestHandler->LogFile) {
    bool pass = true;
    char const* reasonType = "Test Pass Reason";
    if (this->TestResult.Status != cmCTestTestHandler::COMPLETED &&
        this->TestResult.Status != cmCTestTestHandler::NOT_RUN) {
      reasonType = "Test Fail Reason";
      pass = false;
    }
    auto ttime = this->TestProcess->GetTotalTime();
    auto hours = std::chrono::duration_cast<std::chrono::hours>(ttime);
    ttime -= hours;
    auto minutes = std::chrono::duration_cast<std::chrono::minutes>(ttime);
    ttime -= minutes;
    auto seconds = std::chrono::duration_cast<std::chrono::seconds>(ttime);
    char buffer[100];
    snprintf(buffer, sizeof(buffer), "%02u:%02u:%02u",
             static_cast<unsigned>(hours.count()),
             static_cast<unsigned>(minutes.count()),
             static_cast<unsigned>(seconds.count()));
    *this->TestHandler->LogFile
      << "----------------------------------------------------------"
      << std::endl;
    if (!this->TestResult.Reason.empty()) {
      *this->TestHandler->LogFile << reasonType << ":\n"
                                  << this->TestResult.Reason << "\n";
    } else {
      if (pass) {
        *this->TestHandler->LogFile << "Test Passed.\n";
      } else {
        *this->TestHandler->LogFile << "Test Failed.\n";
      }
    }
    *this->TestHandler->LogFile
      << "\"" << this->TestProperties->Name
      << "\" end time: " << this->CTest->CurrentTime() << std::endl
      << "\"" << this->TestProperties->Name << "\" time elapsed: " << buffer
      << std::endl
      << "----------------------------------------------------------"
      << std::endl
      << std::endl;
  }
  // if the test actually started and ran
  // record the results in TestResult
  if (startStatus == TestStartStatus::Started) {
    std::string compressedOutput;
    if (!this->TestHandler->MemCheck &&
        this->CTest->ShouldCompressTestOutput()) {
      std::string str = this->ProcessOutput;
      if (this->CTest->CompressString(str)) {
        compressedOutput = std::move(str);
      }
    }
    bool compress = !compressedOutput.empty() &&
      compressedOutput.length() < this->ProcessOutput.length();
    this->TestResult.Output =
      compress ? compressedOutput : this->ProcessOutput;
    this->TestResult.CompressOutput = compress;
    this->TestResult.ReturnValue = this->TestProcess->GetExitValue();
    if (!skipped) {
      this->TestResult.CompletionStatus = "Completed";
    }
    this->TestResult.StartTestTime =
      this->TestProcess->GetSystemStartTime().time_since_epoch();
    this->TestResult.ExecutionTime = this->TestProcess->GetTotalTime();
    this->MemCheckPostProcess();
    this->ComputeWeightedCost();

    std::string const stampDir = this->CTest->GetStampDir();
    std::string const stampFile =
      cmStrCat(stampDir, '/', this->TestProperties->GetStampFile());
    auto result = cmSystemTools::MakeDirectory(stampDir);
    std::string const& failed = result.IsSuccess() ? stampFile : stampDir;
    if (result.IsSuccess()) {
      result = cmSystemTools::Touch(stampFile, true);
    }
    if (!result.IsSuccess() && !this->MultiTestHandler.StampWriteFailed) {
      this->MultiTestHandler.StampWriteFailed = true;
      cmCTestLog(this->CTest, WARNING, "Cannot save test stamp file \""_s,
                 failed, "\": "_s, result.GetString(), '\n');
    }
  }
  // If the test does not need to rerun push the current TestResult onto the
  // TestHandler vector
  if (startStatus == TestStartStatus::NotStarted || !this->NeedsToRepeat()) {
    this->TestHandler->TestResults.push_back(this->TestResult);
  }
  cmCTestRunTest::EndTestResult testResult;
  testResult.Passed = passed || skipped;
  testResult.TestStatus = this->TestResult.Status;
  if (res == cmProcess::State::Expired &&
      this->TestProcess->GetTimeoutReason() ==
        cmProcess::TimeoutReason::StopTime) {
    testResult.StopTimePassed = true;
  }
  this->TestProcess.reset();
  return testResult;
}

bool cmCTestRunTest::StartAgain(std::unique_ptr<cmCTestRunTest> runner,
                                size_t completed)
{
  auto* testRun = runner.get();

  if (!testRun->RunAgain) {
    return false;
  }
  testRun->RunAgain = false; // reset
  testRun->TestProcess = std::make_unique<cmProcess>(std::move(runner));
  // change to tests directory
  cmWorkingDirectory workdir(testRun->TestProperties->Directory);
  if (workdir.Failed()) {
    testRun->StartFailure(testRun->TotalNumberOfTests, workdir.GetError(),
                          "Failed to change working directory");
  } else if (testRun->StartTest(completed, testRun->TotalNumberOfTests)) {
    return true;
  }

  testRun->FinalizeTest(TestStartStatus::NotStarted);
  return true;
}

bool cmCTestRunTest::NeedsToRepeat()
{
  if (this->RunNumber == this->RunCount) {
    return false;
  }
  // If a test is marked as NOT_RUN it will not be repeated
  // no matter the repeat settings, so just record it as-is.
  if (this->TestResult.Status == cmCTestTestHandler::NOT_RUN) {
    return false;
  }
  // The test has runs left, so run it again if we are running until we find
  // a failed (or passed) test.
  if ((this->RepeatMode == cmCTest::Repeat::UntilFail &&
       this->TestResult.Status == cmCTestTestHandler::COMPLETED) ||
      (this->RepeatMode == cmCTest::Repeat::UntilPass &&
       this->TestResult.Status != cmCTestTestHandler::COMPLETED) ||
      (this->RepeatMode == cmCTest::Repeat::AfterTimeout &&
       this->TestResult.Status == cmCTestTestHandler::TIMEOUT)) {
    this->RunAgain = true;
    this->RunNumber++;
    return true;
  }
  return false;
}
void cmCTestRunTest::ComputeWeightedCost()
{
  double prev = static_cast<double>(this->TestProperties->PreviousRuns);
  double avgcost = static_cast<double>(this->TestProperties->Cost);
  double current = this->TestResult.ExecutionTime.count();

  if (this->TestResult.Status == cmCTestTestHandler::COMPLETED) {
    this->TestProperties->Cost =
      static_cast<float>(((prev * avgcost) + current) / (prev + 1.0));
    this->TestProperties->PreviousRuns++;
  }
}

void cmCTestRunTest::MemCheckPostProcess()
{
  if (!this->TestHandler->MemCheck) {
    return;
  }
  cmCTestOptionalLog(
    this->CTest, HANDLER_VERBOSE_OUTPUT, this->TestHandler->GetQuiet(),
    this->Index, ": process test output now: "_s, this->TestProperties->Name,
    ' ', this->TestResult.Name, '\n');
  cmCTestMemCheckHandler* handler =
    static_cast<cmCTestMemCheckHandler*>(this->TestHandler);
  handler->PostProcessTest(this->TestResult, this->Index);
}

void cmCTestRunTest::StartFailure(std::unique_ptr<cmCTestRunTest> runner,
                                  size_t total, std::string const& output,
                                  std::string const& detail)
{
  auto* testRun = runner.get();

  testRun->TestProcess = std::make_unique<cmProcess>(std::move(runner));
  testRun->StartFailure(total, output, detail);

  testRun->FinalizeTest(TestStartStatus::NotStarted);
}

void cmCTestRunTest::StartFailure(size_t total, std::string const& output,
                                  std::string const& detail)
{
  // Still need to log the Start message so the test summary records our
  // attempt to start this test
  if (!this->CTest->GetTestProgressOutput()) {
    cmCTestLog(this->CTest, HANDLER_OUTPUT,
               cmPadToWidth(2 * getNumWidth(total) + 8, "Start "),
               cmPadToWidth(getNumWidth(this->TestHandler->GetMaxIndex()),
                            std::to_string(this->TestProperties->Index)),
               ": "_s, this->TestProperties->Name, '\n');
  }

  this->ProcessOutput.clear();
  if (!output.empty()) {
    *this->TestHandler->LogFile << output << std::endl;
    cmCTestLog(this->CTest, ERROR_MESSAGE, output, '\n');
  }

  this->TestResult.Properties = this->TestProperties;
  this->TestResult.ExecutionTime = cmDuration::zero();
  this->TestResult.CompressOutput = false;
  this->TestResult.ReturnValue = -1;
  this->TestResult.CompletionStatus = detail;
  this->TestResult.Status = cmCTestTestHandler::NOT_RUN;
  this->TestResult.TestCount = this->TestProperties->Index;
  this->TestResult.Name = this->TestProperties->Name;
  this->TestResult.Path = this->TestProperties->Directory;
  this->TestResult.Output = output;
  this->TestResult.FullCommandLine.clear();
  this->TestResult.Environment.clear();
}

std::string cmCTestRunTest::GetTestPrefix(size_t completed, size_t total) const
{
  int const numWidth = getNumWidth(total);
  std::string indexStr = cmStrCat(" #"_s, this->Index, ':');
  return cmStrCat(
    cmPadToWidth(numWidth, std::to_string(completed)), '/',
    cmPadToWidth(numWidth, std::to_string(total)), ' ',
    (this->TestHandler->MemCheck ? "MemCheck" : "Test"),
    cmPadToWidth(3 + getNumWidth(this->TestHandler->GetMaxIndex()),
                 std::move(indexStr)),
    ' ');
}

void cmCTestRunTest::StartTest(std::unique_ptr<cmCTestRunTest> runner,
                               size_t completed, size_t total)
{
  auto* testRun = runner.get();

  testRun->TestProcess = std::make_unique<cmProcess>(std::move(runner));

  if (!testRun->StartTest(completed, total)) {
    testRun->FinalizeTest(TestStartStatus::NotStarted);
  }
}

// Starts the execution of a test.  Returns once it has started
bool cmCTestRunTest::StartTest(size_t completed, size_t total)
{
  this->TotalNumberOfTests = total; // save for rerun case

  std::string runIterationSuffix;
  if (this->RunCount > 1) {
    runIterationSuffix =
      cmStrCat(" (run "_s, this->RunNumber, '/', this->RunCount, ')');
  }
  if (!this->CTest->GetTestProgressOutput()) {
    cmCTestLog(this->CTest, HANDLER_OUTPUT,
               cmPadToWidth(2 * getNumWidth(total) + 8, "Start "),
               cmPadToWidth(getNumWidth(this->TestHandler->GetMaxIndex()),
                            std::to_string(this->TestProperties->Index)),
               ": "_s, this->TestProperties->Name, runIterationSuffix, '\n');
  } else {
    std::string testName = cmStrCat(this->GetTestPrefix(completed, total),
                                    this->TestProperties->Name, '\n');
    cmCTestLog(this->CTest, HANDLER_TEST_PROGRESS_OUTPUT, testName);
  }

  this->ProcessOutput.clear();

  this->TestResult.Properties = this->TestProperties;
  this->TestResult.ExecutionTime = cmDuration::zero();
  this->TestResult.CompressOutput = false;
  this->TestResult.ReturnValue = -1;
  this->TestResult.TestCount = this->TestProperties->Index;
  this->TestResult.Name = this->TestProperties->Name;
  this->TestResult.Path = this->TestProperties->Directory;

  // Reject invalid test properties.
  if (this->TestProperties->Error) {
    std::string const& msg = *this->TestProperties->Error;
    *this->TestHandler->LogFile << msg << std::endl;
    cmCTestLog(this->CTest, HANDLER_OUTPUT, msg, '\n');
    this->TestResult.CompletionStatus = "Invalid Test Properties";
    this->TestResult.Status = cmCTestTestHandler::NOT_RUN;
    this->TestResult.Output = msg;
    this->TestResult.FullCommandLine.clear();
    this->TestResult.Environment.clear();
    return false;
  }

  // Return immediately if test is disabled
  if (this->TestProperties->Disabled) {
    this->TestResult.CompletionStatus = "Disabled";
    this->TestResult.Status = cmCTestTestHandler::NOT_RUN;
    this->TestResult.Output = "Disabled";
    this->TestResult.FullCommandLine.clear();
    this->TestResult.Environment.clear();
    return false;
  }

  this->TestResult.CompletionStatus = "Failed to start";
  this->TestResult.Status = cmCTestTestHandler::BAD_COMMAND;

  // Check for failed fixture dependencies before we even look at the command
  // arguments because if we are not going to run the test, the command and
  // its arguments are irrelevant. This matters for the case where a fixture
  // dependency might be creating the executable we want to run.
  if (!this->FailedDependencies.empty()) {
    std::string msg = "Failed test dependencies:";
    for (std::string const& failedDep : this->FailedDependencies) {
      msg = cmStrCat(std::move(msg), ' ', failedDep);
    }
    *this->TestHandler->LogFile << msg << std::endl;
    cmCTestLog(this->CTest, HANDLER_OUTPUT, msg, '\n');
    this->TestResult.Output = msg;
    this->TestResult.FullCommandLine.clear();
    this->TestResult.Environment.clear();
    this->TestResult.CompletionStatus = "Fixture dependency failed";
    this->TestResult.Status = cmCTestTestHandler::NOT_RUN;
    return false;
  }

  this->ComputeArguments();
  std::vector<std::string>& args = this->TestProperties->Args;
  if (args.size() >= 2 && args[1] == "NOT_AVAILABLE") {
    std::string msg;
    if (this->CTest->GetConfigType().empty()) {
      msg = "Test not available without configuration.  (Missing \"-C "
            "<config>\"?)";
    } else {
      msg = cmStrCat("Test not available in configuration \""_s,
                     this->CTest->GetConfigType(), "\"."_s);
    }
    *this->TestHandler->LogFile << msg << std::endl;
    cmCTestLog(this->CTest, ERROR_MESSAGE, msg, '\n');
    this->TestResult.Output = msg;
    this->TestResult.FullCommandLine.clear();
    this->TestResult.Environment.clear();
    this->TestResult.CompletionStatus = "Missing Configuration";
    this->TestResult.Status = cmCTestTestHandler::NOT_RUN;
    return false;
  }

  // Check if all required files exist
  for (std::string const& file : this->TestProperties->RequiredFiles) {
    if (!cmSystemTools::FileExists(file)) {
      // Required file was not found
      *this->TestHandler->LogFile << "Unable to find required file: " << file
                                  << std::endl;
      cmCTestLog(this->CTest, ERROR_MESSAGE,
                 "Unable to find required file: "_s, file, '\n');
      this->TestResult.Output = "Unable to find required file: " + file;
      this->TestResult.FullCommandLine.clear();
      this->TestResult.Environment.clear();
      this->TestResult.CompletionStatus = "Required Files Missing";
      this->TestResult.Status = cmCTestTestHandler::NOT_RUN;
      return false;
    }
  }
  // log and return if we did not find the executable
  if (this->ActualCommand.empty()) {
    // if the command was not found create a TestResult object
    // that has that information
    *this->TestHandler->LogFile << "Unable to find executable: " << args[1]
                                << std::endl;
    cmCTestLog(this->CTest, ERROR_MESSAGE, "Unable to find executable: "_s,
               args[1], '\n');
    this->TestResult.Output = "Unable to find executable: " + args[1];
    this->TestResult.FullCommandLine.clear();
    this->TestResult.Environment.clear();
    this->TestResult.CompletionStatus = "Unable to find executable";
    this->TestResult.Status = cmCTestTestHandler::NOT_RUN;
    return false;
  }
  // log and return if we did not find any other test dependencies
  for (std::string const& dep : cmList{ this->TestProperties->BuildDepends }) {
    if (!dep.empty() && !cmSystemTools::FileExists(dep)) {
      std::string const msg = "Unable to find build dependency: " + dep;
      *this->TestHandler->LogFile << msg << std::endl;
      cmCTestLog(this->CTest, ERROR_MESSAGE, msg, '\n');
      this->TestResult.Output = msg;
      this->TestResult.FullCommandLine.clear();
      this->TestResult.Environment.clear();
      this->TestResult.CompletionStatus = "Build Dependencies Missing";
      this->TestResult.Status = cmCTestTestHandler::NOT_RUN;
      return false;
    }
  }
  if (this->TestHandler->MemCheck) {
    auto* handler = static_cast<cmCTestMemCheckHandler*>(this->TestHandler);
    if (!handler->PrepareValgrindLogDirectory(this->Index)) {
      this->TestResult.CompletionStatus =
        "Failed to prepare Valgrind log directory";
      this->TestResult.Status = cmCTestTestHandler::NOT_RUN;
      this->TestResult.Output.clear();
      this->TestResult.FullCommandLine.clear();
      this->TestResult.Environment.clear();
      return false;
    }
  }
  this->StartTime = this->CTest->CurrentTime();
  if (this->CTest->GetInstrumentation().HasQuery()) {
    this->CTest->GetInstrumentation().GetPreTestStats();
  }

  return this->ForkProcess();
}

void cmCTestRunTest::ComputeArguments()
{
  this->Arguments.clear(); // reset because this might be a rerun
  this->InstrumentationCommand.clear();
  this->InstrumentationArguments.clear();
  this->ProcessResourceUsage = std::nullopt;
  auto j = this->TestProperties->Args.begin();
  ++j; // skip test name
  // find the test executable
  if (this->TestHandler->MemCheck) {
    cmCTestMemCheckHandler* handler =
      static_cast<cmCTestMemCheckHandler*>(this->TestHandler);
    this->ActualCommand = handler->MemoryTester;
    this->TestProperties->Args[1] =
      this->TestHandler->FindTheExecutable(this->TestProperties->Args[1]);
  } else {
    this->ActualCommand =
      this->TestHandler->FindTheExecutable(this->TestProperties->Args[1]);
    ++j; // skip the executable (it will be actualCommand)
  }
  std::string testCommand =
    cmSystemTools::ConvertToOutputPath(this->ActualCommand);

  // Prepends memcheck args to our command string
  this->TestHandler->GenerateTestCommand(this->Arguments, this->Index);
  for (std::string const& arg : this->Arguments) {
    testCommand = cmStrCat(std::move(testCommand), " \""_s, arg, '"');
  }

  for (; j != this->TestProperties->Args.end(); ++j) {
    testCommand = cmStrCat(std::move(testCommand), " \""_s, *j, '"');
    this->Arguments.push_back(*j);
  }
  // Append passthrough arguments from ctest command line (after --)
  for (std::string const& arg :
       this->TestHandler->TestOptions.TestPassthroughArguments) {
    testCommand = cmStrCat(std::move(testCommand), " \""_s, arg, '"');
    this->Arguments.push_back(arg);
  }

  this->InstrumentationCommand = this->ActualCommand;
  this->InstrumentationArguments = this->Arguments;

  if (!this->CTest->GetInstrumentation().IsDisabled() &&
      this->CTest->GetInstrumentation().HasOption(
        cmInstrumentationQuery::Option::ProcessMetrics)) {
    std::string const realCommand = this->ActualCommand;
    std::vector<std::string> realArguments = this->Arguments;
    std::string metricsFile = GetTestMetricsFile();
    cmSystemTools::MakeDirectory(cmSystemTools::GetFilenamePath(metricsFile));

    this->ActualCommand = cmSystemTools::GetCTestCommand();
    this->Arguments.clear();
    this->Arguments.insert(this->Arguments.end(),
                           { "--instrument-test", "--metrics-file",
                             metricsFile, "--", realCommand });
    this->Arguments.insert(this->Arguments.end(), realArguments.begin(),
                           realArguments.end());

    testCommand = cmSystemTools::ConvertToOutputPath(this->ActualCommand);
    testCommand += cmWrap(" \"", this->Arguments, "\"", "");
    this->TestResult.Environment.clear();
  }
  this->TestResult.FullCommandLine = testCommand;

  // Print the test command in verbose mode
  cmCTestLog(this->CTest, HANDLER_VERBOSE_OUTPUT, '\n', this->Index, ": "_s,
             (this->TestHandler->MemCheck ? "MemCheck" : "Test"),
             " command: "_s, testCommand, '\n');

  // Print any test-specific env vars in verbose mode
  if (!this->TestProperties->Directory.empty()) {
    cmCTestLog(this->CTest, HANDLER_VERBOSE_OUTPUT, this->Index,
               ": Working Directory: "_s, this->TestProperties->Directory,
               '\n');
  }

  // Print any test-specific env vars in verbose mode
  if (!this->TestProperties->Environment.empty()) {
    cmCTestLog(this->CTest, HANDLER_VERBOSE_OUTPUT, this->Index,
               ": Environment variables: \n"_s);
  }
  for (std::string const& env : this->TestProperties->Environment) {
    cmCTestLog(this->CTest, HANDLER_VERBOSE_OUTPUT, this->Index, ":  "_s, env,
               '\n');
  }
  if (!this->TestProperties->EnvironmentModification.empty()) {
    cmCTestLog(this->CTest, HANDLER_VERBOSE_OUTPUT, this->Index,
               ": Environment variable modifications: \n"_s);
  }
  for (std::string const& envmod :
       this->TestProperties->EnvironmentModification) {
    cmCTestLog(this->CTest, HANDLER_VERBOSE_OUTPUT, this->Index, ":  "_s,
               envmod, '\n');
  }
}

void cmCTestRunTest::ParseOutputForMeasurements()
{
  if (!this->ProcessOutput.empty() &&
      (this->ProcessOutput.find("<DartMeasurement") != std::string::npos ||
       this->ProcessOutput.find("<CTestMeasurement") != std::string::npos)) {
    if (this->TestHandler->AllTestMeasurementsRegex.find(
          this->ProcessOutput)) {
      this->TestResult.TestMeasurementsOutput =
        this->TestHandler->AllTestMeasurementsRegex.match(1);
      // keep searching and replacing until none are left
      while (this->TestHandler->SingleTestMeasurementRegex.find(
        this->ProcessOutput)) {
        // replace the exact match for the string
        cmSystemTools::ReplaceString(
          this->ProcessOutput,
          this->TestHandler->SingleTestMeasurementRegex.match(1).c_str(), "");
      }
    }
  }
}

bool cmCTestRunTest::ForkProcess()
{
  this->TestProcess->SetId(this->Index);
  this->TestProcess->SetWorkingDirectory(this->TestProperties->Directory);
  this->TestProcess->SetCommand(this->ActualCommand);
  this->TestProcess->SetCommandArguments(this->Arguments);

  std::optional<cmDuration> timeout;

  // Check TIMEOUT test property.
  if (this->TestProperties->Timeout &&
      *this->TestProperties->Timeout >= cmDuration::zero()) {
    timeout = this->TestProperties->Timeout;
  }

  // An explicit TIMEOUT=0 test property means "no timeout".
  if (timeout) {
    if (*timeout == std::chrono::duration<double>::zero()) {
      timeout = std::nullopt;
    }
  } else {
    // Check --timeout.
    if (this->CTest->GetGlobalTimeout() > cmDuration::zero()) {
      timeout = this->CTest->GetGlobalTimeout();
    }

    if (!timeout) {
      // Check CTEST_TEST_TIMEOUT.
      cmDuration ctestTestTimeout = this->CTest->GetTimeOut();
      if (ctestTestTimeout > cmDuration::zero()) {
        timeout = ctestTestTimeout;
      }
    }
  }

  // Check CTEST_TIME_LIMIT.
  cmDuration timeRemaining = this->CTest->GetRemainingTimeAllowed();
  if (timeRemaining != cmCTest::MaxDuration()) {
    // This two minute buffer is historical.
    timeRemaining -= std::chrono::minutes(2);
  }

  // Check --stop-time.
  std::chrono::system_clock::time_point stop_time = this->CTest->GetStopTime();
  if (stop_time != std::chrono::system_clock::time_point()) {
    cmDuration timeUntilStop =
      (stop_time - std::chrono::system_clock::now()) % std::chrono::hours(24);
    this->TestProcess->SetStopTimeout(timeUntilStop);
  }

  // Enforce remaining time even over explicit TIMEOUT=0.
  if (timeRemaining <= cmDuration::zero()) {
    timeRemaining = cmDuration::zero();
  }
  if (!timeout || timeRemaining < *timeout) {
    timeout = timeRemaining;
  }

  // Inform the test process of its normal timeout
  if (timeout) {
    this->TestProcess->SetTimeout(*timeout);
  }

  // Ask the test process which timeout is in effect.
  if (auto ctimeout = this->TestProcess->GetComputedTimeout()) {
    timeout = ctimeout->Duration;
  }

  if (timeout) {
    cmCTestOptionalLog(this->CTest, HANDLER_VERBOSE_OUTPUT,
                       this->TestHandler->GetQuiet(), this->Index,
                       ": Test timeout computed to be: "_s,
                       cmDurationTo<unsigned int>(*timeout), '\n');

    this->TestProcess->SetTimeout(*timeout);
  } else {
    cmCTestOptionalLog(this->CTest, HANDLER_VERBOSE_OUTPUT,
                       this->TestHandler->GetQuiet(), this->Index,
                       ": Test timeout suppressed by TIMEOUT property.\n"_s);
  }

  // Record the original environment before modifying it
  auto const originalEnvironment =
    cmEnvironment{ cmSystemTools::GetEnvironmentVariables() };

  auto env = originalEnvironment;
  env.Update(this->TestProperties->Environment);
  if (!this->TestProperties->EnvironmentModification.empty()) {
    auto diff = cmEnvironmentModification{};
    if (!diff.Add(this->TestProperties->EnvironmentModification)) {
      return false;
    }
    diff.ApplyTo(env);
  }

  // The ctest_test() COVERAGE_TOOL option, or the CTEST_TEST_COVERAGE_TOOL
  // variable of a dashboard script, overrides the CTestTestCoverageTool
  // setting.
  std::string coverageTool = this->TestHandler->TestOptions.CoverageTool;
  if (coverageTool.empty()) {
    coverageTool = this->CTest->GetCTestConfiguration("CTestTestCoverageTool");
  }

  // Inject LLVM Profile name :
  // https://clang.llvm.org/docs/SourceBasedCodeCoverage.html#running-the-instrumented-program
  if (coverageTool == "LLVM-COV"_s) {

    this->UseLLVMCov = true;
    // Isolate the test from any ambient LLVM_PROFILE_FILE
    env.UnPutEnv("LLVM_PROFILE_FILE");
    // Value is <Test Dir>/<testName>_<processID>.profraw

    std::string profRawPath = this->GenerateLLVMPath("_%p.profraw");
    cmCTestOptionalLog(this->CTest, HANDLER_VERBOSE_OUTPUT,
                       this->TestHandler->GetQuiet(), this->Index,
                       ": Using environment variable LLVM_PROFILE_FILE="_s,
                       profRawPath, " \n"_s);
    env.PutEnv(cmStrCat("LLVM_PROFILE_FILE="_s, profRawPath));
    // ProcessID -> * to allow for glob to find all
    // files generated by the test
    std::string profRawGlobPath = this->GenerateLLVMPath("_*.profraw");

    cmsys::Glob glob;
    glob.FindFiles(profRawGlobPath);
    for (std::string const& file : glob.GetFiles()) {
      cmSystemTools::RemoveFile(file);
    }
    // Remove merged coverage data

    std::string profDataPath = this->GenerateLLVMPath(".profdata");
    cmSystemTools::RemoveFile(profDataPath);
  };

  // Give the test its own folder for CMake listfile coverage.
  if (coverageTool == "CMAKE"_s) {
    this->UseCMakeCov = true;
    // Isolate the test from any ambient CMAKE_LISTFILE_COVERAGE_DIR
    env.UnPutEnv("CMAKE_LISTFILE_COVERAGE_DIR");

    // Remove the data of an earlier run.  Never remove a regular file or a
    // symbolic link at the folder path.  A symbolic link blocks the folder,
    // because ctest would record into the link target and delete its content.
    std::string const scratch = this->GenerateLLVMPath("_cmake-coverage");
    bool cleared = true;
    if (cmSystemTools::FileIsSymlink(scratch)) {
      cleared = false;
    } else if (cmSystemTools::FileIsDirectory(scratch)) {
      cleared = static_cast<bool>(cmSystemTools::RemoveADirectory(scratch));
    }
    cmSystemTools::RemoveFile(this->GenerateLLVMPath(".cmake-coverage.info"));

    this->CMakeCovScratchOk =
      cleared && static_cast<bool>(cmSystemTools::MakeDirectory(scratch));
    if (this->CMakeCovScratchOk) {
      cmCTestOptionalLog(
        this->CTest, HANDLER_VERBOSE_OUTPUT, this->TestHandler->GetQuiet(),
        this->Index,
        ": Using environment variable CMAKE_LISTFILE_COVERAGE_DIR="_s, scratch,
        '\n');
      env.PutEnv(cmStrCat("CMAKE_LISTFILE_COVERAGE_DIR="_s, scratch));
    } else {
      cmCTestLog(this->CTest, WARNING,
                 "Cannot create CMake listfile coverage folder: "_s, scratch,
                 '\n');
    }
  }

  if (this->UseAllocatedResources) {
    this->SetupResourcesEnvironment(env);
  } else {
    env.UnPutEnv("CTEST_RESOURCE_GROUP_COUNT");
  }

  this->TestProcess->SetEnvironment(env.GetVariables());
  this->TestResult.Environment = env.RecordDifference(originalEnvironment);
  return this->TestProcess->StartProcess(*this->MultiTestHandler.Loop,
                                         &this->TestProperties->Affinity);
}

void cmCTestRunTest::SetupResourcesEnvironment(cmEnvironment& env)
{
  env.PutEnv(cmStrCat("CTEST_RESOURCE_GROUP_COUNT="_s,
                      this->AllocatedResources.size()));

  std::size_t i = 0;
  for (auto const& process : this->AllocatedResources) {
    std::string prefix = cmStrCat("CTEST_RESOURCE_GROUP_"_s, i);
    std::string resourceList = cmStrCat(prefix, '=');
    prefix += '_';
    bool firstType = true;
    for (auto const& it : process) {
      if (!firstType) {
        resourceList += ',';
      }
      firstType = false;
      auto resourceType = it.first;
      resourceList += resourceType;
      std::string var =
        cmStrCat(prefix, cmSystemTools::UpperCase(resourceType), '=');
      bool firstName = true;
      for (auto const& it2 : it.second) {
        if (!firstName) {
          var += ';';
        }
        firstName = false;
        var =
          cmStrCat(std::move(var), "id:"_s, it2.Id, ",slots:"_s, it2.Slots);
      }
      env.PutEnv(var);
    }
    env.PutEnv(resourceList);
    ++i;
  }
}

void cmCTestRunTest::WriteLogOutputTop(size_t completed, size_t total)
{
  // Print "completed/total" on the run whose result is the one recorded for
  // the test, and blanks on its other runs.  Which run that is has to be
  // decided before the run finishes: with until-fail it is the last run, and
  // with until-pass and after-timeout the repetitions may end early, so it
  // is the first.  A test that its fixture repeats records every run.
  bool countThisRun = true;
  switch (this->RepeatMode) {
    case cmCTest::Repeat::Never:
      break;
    case cmCTest::Repeat::UntilFail:
      countThisRun = this->RunNumber == this->RunCount;
      break;
    case cmCTest::Repeat::UntilPass:
      [[fallthrough]];
    case cmCTest::Repeat::AfterTimeout:
      countThisRun = this->RunNumber == 1;
      break;
  }
  int const numWidth = getNumWidth(total);
  std::string countField;
  if (countThisRun || this->CTest->GetTestProgressOutput()) {
    countField =
      cmStrCat(cmPadToWidth(numWidth, std::to_string(completed)), '/',
               cmPadToWidth(numWidth, std::to_string(total)), ' ');
  }
  // if this is one of several runs of a test just print blank space
  // to keep things neat
  else {
    countField = cmPadToWidth(2 * numWidth + 2, " ");
  }

  std::string indexStr = cmStrCat(" #"_s, this->Index, ':');
  std::string output = cmStrCat(
    std::move(countField), (this->TestHandler->MemCheck ? "MemCheck" : "Test"),
    cmPadToWidth(3 + getNumWidth(this->TestHandler->GetMaxIndex()),
                 std::move(indexStr)),
    ' ');

  std::string outname = this->TestProperties->Name + " ";
  size_t const maxTestNameWidth =
    std::max<size_t>(this->CTest->GetMaxTestNameWidth(), outname.size() - 1);
  outname.resize(maxTestNameWidth + 4, '.');
  output += outname;

  *this->TestHandler->LogFile << this->TestProperties->Index << "/"
                              << this->TestHandler->TotalNumberOfTests
                              << " Testing: " << this->TestProperties->Name
                              << std::endl;
  *this->TestHandler->LogFile << this->TestProperties->Index << "/"
                              << this->TestHandler->TotalNumberOfTests
                              << " Test: " << this->TestProperties->Name
                              << std::endl;
  *this->TestHandler->LogFile << "Command: \"" << this->ActualCommand << "\"";

  for (std::string const& arg : this->Arguments) {
    *this->TestHandler->LogFile << " \"" << arg << "\"";
  }
  *this->TestHandler->LogFile
    << std::endl
    << "Directory: " << this->TestProperties->Directory << std::endl
    << "\"" << this->TestProperties->Name
    << "\" start time: " << this->StartTime << std::endl;

  *this->TestHandler->LogFile
    << "Output:" << std::endl
    << "----------------------------------------------------------"
    << std::endl;
  *this->TestHandler->LogFile << this->ProcessOutput << "<end of output>"
                              << std::endl;

  if (!this->CTest->GetTestProgressOutput()) {
    cmCTestLog(this->CTest, HANDLER_OUTPUT, output);
  }

  cmCTestLog(this->CTest, DEBUG, "Testing "_s, this->TestProperties->Name,
             " ... "_s);
}

std::string cmCTestRunTest::GenerateLLVMPath(std::string fileString)
{
  std::string dir = this->TestProperties->CTestDirectory;
  std::string profRawRoot = cmStrCat(dir, '/', this->TestProperties->Name);
  return cmStrCat(profRawRoot, fileString);
}

std::string cmCTestRunTest::GetTestMetricsFile() const
{
  std::string safeName = this->TestProperties->Name;
  cmSystemTools::ReplaceString(safeName, "/", "_");
  cmSystemTools::ReplaceString(safeName, "\\", "_");
  return cmStrCat(this->CTest->GetInstrumentation().GetDataDir(),
                  "/test/test-"_s, safeName, '-', this->Index, ".json"_s);
}

void cmCTestRunTest::CollectLLVMCoverage()
{
  // find all *.profraw files
  cmsys::Glob gl;
  std::vector<std::string> profRawFiles;
  std::string profRawPath = this->GenerateLLVMPath("_*.profraw");
  cmCTestOptionalLog(
    this->CTest, HANDLER_VERBOSE_OUTPUT, this->TestHandler->Quiet,
    "   looking for .profraw files in: "_s, profRawPath, '\n');
  gl.FindFiles(profRawPath);
  // Keep a list of all profraw files
  profRawFiles = gl.GetFiles();
  if (profRawFiles.empty()) {
    cmCTestOptionalLog(this->CTest, HANDLER_VERBOSE_OUTPUT,
                       this->TestHandler->Quiet,
                       " Cannot find any profraw coverage files.\n"_s);
    // No coverage files is a valid thing, so the exit code is 0
    return;
  }

  // Write filenames to input file
  std::string profManifestPath = this->GenerateLLVMPath(".manifest");
  cmsys::ofstream manifestStream;
  manifestStream.open(profManifestPath);
  for (std::string const& f : profRawFiles) {
    manifestStream << f << "\n";
  }
  manifestStream.close();
  // execute merge command :
  // (xcrun) llvm-profdata merge -sparse --input-files=<test_name>.manifest -o
  // <test_name>.profdata
  std::vector<std::string> covargs;
  std::string mergeExecutable =
    this->CTest->GetCTestConfiguration("CTestTestCoverageMergeExecutable");
  if (mergeExecutable.empty()) {
    mergeExecutable = "llvm-profdata";
  }
  std::string profDataPath = this->GenerateLLVMPath(".profdata");
#ifdef __APPLE__
  covargs.push_back("xcrun");
#endif
  covargs.push_back(mergeExecutable);
  covargs.push_back("merge");
  covargs.push_back("-sparse");
  covargs.push_back(cmStrCat("--input-files="_s, profManifestPath));
  covargs.push_back("-o");
  covargs.push_back(profDataPath);
  covargs.push_back("--failure-mode=all");

  std::string output;
  std::string errors;
  int retVal = 0;
  this->CTest->RunCommand(covargs, &output, &errors, &retVal,
                          this->TestProperties->CTestDirectory.c_str(),
                          cmDuration::zero() /*this->TimeOut*/);

  if (!cmSystemTools::FileExists(profDataPath)) {
    cmCTestLog(this->CTest, ERROR_MESSAGE,
               "Something went wrong while merging .profraw data.\n"_s);
    return;
  }
  for (std::string const& f : profRawFiles) {
    cmSystemTools::RemoveFile(f);
  }
  cmSystemTools::RemoveFile(profManifestPath);
}

void cmCTestRunTest::CollectCMakeCoverage()
{
  if (!this->CMakeCovScratchOk) {
    return;
  }
  this->CMakeCovScratchOk = false;

  // Coverage problems are warnings.  An error would make ctest -S fail.
  std::string const& testName = this->TestProperties->Name;
  if (this->TestProcess->GetProcessStatus() == cmProcess::State::Expired) {
    cmCTestLog(this->CTest, WARNING, "CMake listfile coverage of test "_s,
               testName, " is incomplete because the test timed out.\n"_s);
  }

  // List the files with cmsys::Directory, because a glob pattern would
  // treat "[" and "]" in the test name as special.
  std::string const scratch = this->GenerateLLVMPath("_cmake-coverage");
  std::vector<std::string> inputs;
  {
    cmsys::Directory dir;
    if (dir.Load(scratch)) {
      for (unsigned long i = 0; i < dir.GetNumberOfFiles(); ++i) {
        std::string const& name = dir.GetFileName(i);
        if (cmHasLiteralSuffix(name, ".info") && !dir.FileIsDirectory(i)) {
          inputs.push_back(cmStrCat(scratch, '/', name));
        }
      }
    }
  }
  std::sort(inputs.begin(), inputs.end());

  cmLcovTracefile merged;
  auto const warn = [this](std::string const& warning) {
    cmCTestLog(this->CTest, WARNING, warning, '\n');
  };
  bool keepScratch = !merged.MergeFiles(inputs, warn);

  // Leave out the files in the build tree, such as generated files and
  // try_compile projects, unless the build tree is the source tree.
  std::string const sourceDir =
    this->CTest->GetCTestConfiguration("SourceDirectory");
  std::string buildDir = this->CTest->GetCTestConfiguration("BuildDirectory");
  if (buildDir.empty()) {
    buildDir = this->CTest->GetBinaryDir();
  }
  auto const logRemoved = [this](std::string const& path) {
    cmCTestLog(this->CTest, HANDLER_VERBOSE_OUTPUT, this->GetIndex(),
               ": Ignoring CMake listfile coverage of a file in the build "
               "tree: "_s,
               path, '\n');
  };
  merged.RemoveBuildTreeFiles(sourceDir, buildDir, logRemoved);

  // A test that runs no CMake code, or only code in the build tree or in
  // files with no lines and no functions, has no data.  That is not a
  // problem.
  if (merged.HasData()) {
    // lcov accepts only letters, digits and "_" in a test name.
    merged.TestName = testName;
    for (char& c : merged.TestName) {
      if (!cmsysString_isalnum(c) && c != '_') {
        c = '_';
      }
    }

    // Close() does not report a failed rename, so check the result too.
    std::string const output = this->GenerateLLVMPath(".cmake-coverage.info");
    bool written = false;
    {
      cmGeneratedFileStream fout(output, true);
      merged.Write(fout);
      written = static_cast<bool>(fout) && fout.Close() &&
        cmSystemTools::FileExists(output, true);
    }
    if (!written) {
      cmCTestLog(this->CTest, WARNING,
                 "Cannot write CMake listfile coverage file: "_s, output,
                 '\n');
      keepScratch = true;
    }
  }

  // Never remove through a symbolic link.
  if (!keepScratch && !cmSystemTools::FileIsSymlink(scratch)) {
    cmSystemTools::RemoveADirectory(scratch);
  }
}

void cmCTestRunTest::FinalizeTest(TestStartStatus startStatus)
{
  // Collect known LLVM coverage files into binary form
  if (this->UseLLVMCov) {
    this->CollectLLVMCoverage();
  }

  // Merge the CMake listfile coverage files of the test
  if (this->UseCMakeCov) {
    this->CollectCMakeCoverage();
  }

  if (startStatus == TestStartStatus::Started &&
      !this->CTest->GetInstrumentation().IsDisabled() &&
      this->CTest->GetInstrumentation().HasQuery()) {
    if (this->CTest->GetInstrumentation().HasOption(
          cmInstrumentationQuery::Option::ProcessMetrics)) {
      std::string metricsFile = GetTestMetricsFile();
      if (cmSystemTools::FileExists(metricsFile)) {
        Json::Value root;
        cmJSONState state(metricsFile, &root);
        if (state.errors.empty()) {
          ProcessMetrics usage{};
          Json::Value const& processMetrics = root["processMetrics"];
          usage.ru_maxrss = processMetrics["maxRSS"].asLargestUInt();
          auto userUSec = processMetrics["userTime"].asLargestUInt();
          auto systemUSec = processMetrics["systemTime"].asLargestUInt();
          usage.ru_utime.tv_sec = static_cast<long>(userUSec / 1000000ULL);
          usage.ru_utime.tv_usec = static_cast<long>(userUSec % 1000000ULL);
          usage.ru_stime.tv_sec = static_cast<long>(systemUSec / 1000000ULL);
          usage.ru_stime.tv_usec = static_cast<long>(systemUSec % 1000000ULL);
          this->ProcessResourceUsage = usage;
        }
        cmSystemTools::RemoveFile(metricsFile);
      }
    }
    std::optional<cmInstrumentation::ProcessMetrics> processMetrics;
    if (this->ProcessResourceUsage) {
      cmInstrumentation::ProcessMetrics metrics;
      metrics.ru_maxrss = this->ProcessResourceUsage->ru_maxrss;
      metrics.ru_utime.tv_sec = this->ProcessResourceUsage->ru_utime.tv_sec;
      metrics.ru_utime.tv_usec = this->ProcessResourceUsage->ru_utime.tv_usec;
      metrics.ru_stime.tv_sec = this->ProcessResourceUsage->ru_stime.tv_sec;
      metrics.ru_stime.tv_usec = this->ProcessResourceUsage->ru_stime.tv_usec;
      processMetrics = metrics;
    }
    std::string data_file = this->CTest->GetInstrumentation().InstrumentTest(
      this->TestProperties->Name, this->Index, this->InstrumentationCommand,
      this->InstrumentationArguments, this->TestProcess->GetExitValue(),
      this->TestProcess->GetStartTime(),
      this->TestProcess->GetSystemStartTime(),
      this->GetCTest()->GetConfigType(), this->ProcessOutput, processMetrics);
    this->TestResult.InstrumentationFile = data_file;
  }
  this->MultiTestHandler.FinishTestProcess(this->TestProcess->GetRunner(),
                                           startStatus);
}
