/* Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
   file LICENSE.rst or https://cmake.org/licensing for details.  */
#include "cmCTestLaunch.h"

#include <cstdio>
#include <cstring>
#include <functional>
#include <iostream>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <utility>

#include <cmext/string_view>

#include <cm3p/json/value.h>
#include <cm3p/json/writer.h>
#include <cm3p/uv.h>

#include "cmsys/FStream.hxx"
#include "cmsys/RegularExpression.hxx"
#include "cmsys/SystemInformation.hxx"

#include "cmCMakePath.h"
#include "cmCTestLaunchReporter.h"
#include "cmGlobalGenerator.h"
#include "cmInstrumentation.h"
#include "cmInstrumentationQuery.h"
#include "cmMakefile.h"
#include "cmProcessOutput.h"
#include "cmState.h"
#include "cmStateSnapshot.h"
#include "cmStringAlgorithms.h"
#include "cmSystemTools.h"
#include "cmUVHandlePtr.h"
#include "cmUVProcessChain.h"
#include "cmUVStream.h"
#include "cmake.h"

#ifdef _WIN32
#  include <cstdio> // for std{out,err} and fileno

#  include <windows.h>

#  include <fcntl.h> // for _O_BINARY
#  include <io.h>    // for _setmode
#endif

cmCTestLaunch::cmCTestLaunch(int argc, char const* const* argv, Op operation)
{
  if (!this->ParseArguments(argc, argv)) {
    return;
  }

  this->Reporter.RealArgs = this->RealArgs;
  this->Reporter.ComputeFileNames();

  this->ScrapeRulesLoaded = false;
  this->HaveOut = false;
  this->HaveErr = false;
  this->Operation = operation;
}

#ifdef _WIN32
cmCTestLaunch::~cmCTestLaunch()
{
  if (this->ProcessTreeJob) {
    CloseHandle(static_cast<HANDLE>(this->ProcessTreeJob));
  }
}
#else
cmCTestLaunch::~cmCTestLaunch() = default;
#endif

void cmCTestLaunch::TrackProcessTree()
{
#ifdef _WIN32
  // Call before the first uv_spawn so libuv's kill-on-close job nests in ours,
  // tracking descendants without killing them when this process exits.
  if (this->ProcessTreeJob) {
    return;
  }
  HANDLE job = CreateJobObjectW(nullptr, nullptr);
  if (!job) {
    return;
  }
  JOBOBJECT_EXTENDED_LIMIT_INFORMATION info{};
  info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_BREAKAWAY_OK;
  if (SetInformationJobObject(job, JobObjectExtendedLimitInformation, &info,
                              sizeof(info)) &&
      AssignProcessToJobObject(job, GetCurrentProcess())) {
    this->ProcessTreeJob = job;
  } else {
    CloseHandle(job);
  }
#endif
}

bool cmCTestLaunch::ParseArguments(int argc, char const* const* argv)
{
  // Launcher options occur first and are separated from the real
  // command line by a '--' option.
  enum Doing
  {
    DoingNone,
    DoingOutput,
    DoingOutputAsFileName,
    DoingSource,
    DoingLanguage,
    DoingTargetLabels,
    DoingTargetName,
    DoingTargetType,
    DoingCommandType,
    DoingRole,
    DoingBuildDir,
    DoingCurrentBuildDir,
    DoingCount,
    DoingFilterPrefix,
    DoingConfig,
    DoingInstallID,
    DoingObjectDir,
    DoingMetricsFile,
  };
  Doing doing = DoingNone;
  int arg0 = 0;
  for (int i = 1; !arg0 && i < argc; ++i) {
    char const* arg = argv[i];
    if (strcmp(arg, "--") == 0) {
      arg0 = i + 1;
    } else if (strcmp(arg, "--command-type") == 0) {
      doing = DoingCommandType;
    } else if (strcmp(arg, "--output") == 0) {
      doing = DoingOutput;
    } else if (strcmp(arg, "--output-as-file-name") == 0) {
      doing = DoingOutputAsFileName;
    } else if (strcmp(arg, "--source") == 0) {
      doing = DoingSource;
    } else if (strcmp(arg, "--language") == 0) {
      doing = DoingLanguage;
    } else if (strcmp(arg, "--target-labels") == 0) {
      doing = DoingTargetLabels;
    } else if (strcmp(arg, "--target-name") == 0) {
      doing = DoingTargetName;
    } else if (strcmp(arg, "--target-type") == 0) {
      doing = DoingTargetType;
    } else if (strcmp(arg, "--role") == 0) {
      doing = DoingRole;
    } else if (strcmp(arg, "--build-dir") == 0) {
      doing = DoingBuildDir;
    } else if (strcmp(arg, "--current-build-dir") == 0) {
      doing = DoingCurrentBuildDir;
    } else if (strcmp(arg, "--filter-prefix") == 0) {
      doing = DoingFilterPrefix;
    } else if (strcmp(arg, "--config") == 0) {
      doing = DoingConfig;
    } else if (strcmp(arg, "--install-id") == 0) {
      doing = DoingInstallID;
    } else if (strcmp(arg, "--object-dir") == 0) {
      doing = DoingObjectDir;
    } else if (strcmp(arg, "--metrics-file") == 0) {
      doing = DoingMetricsFile;
    } else if (doing == DoingOutput) {
      this->Reporter.OptionOutput = arg;
      doing = DoingNone;
    } else if (doing == DoingOutputAsFileName) {
      // Read all data from the file name
      cmsys::ifstream file(arg, std::ios::in);
      if (!file) {
        std::cerr << "failed to open file '" << arg << "' for reading ("
                  << cmSystemTools::GetLastSystemError() << "):\n";
        return false;
      }

      this->Reporter.OptionOutput =
        std::string(std::istreambuf_iterator<char>(file),
                    std::istreambuf_iterator<char>());
      doing = DoingNone;
    } else if (doing == DoingSource) {
      this->Reporter.OptionSource = arg;
      doing = DoingNone;
    } else if (doing == DoingLanguage) {
      this->Reporter.OptionLanguage = arg;
      if (this->Reporter.OptionLanguage == "CXX") {
        this->Reporter.OptionLanguage = "C++";
      }
      doing = DoingNone;
    } else if (doing == DoingTargetLabels) {
      this->Reporter.OptionTargetLabels = arg;
      doing = DoingNone;
    } else if (doing == DoingTargetName) {
      this->Reporter.OptionTargetName = arg;
      doing = DoingNone;
    } else if (doing == DoingTargetType) {
      this->Reporter.OptionTargetType = arg;
      doing = DoingNone;
    } else if (doing == DoingBuildDir) {
      this->Reporter.OptionBuildDir = arg;
      doing = DoingNone;
    } else if (doing == DoingCurrentBuildDir) {
      this->Reporter.OptionCurrentBuildDir = arg;
      doing = DoingNone;
    } else if (doing == DoingFilterPrefix) {
      this->Reporter.OptionFilterPrefix = arg;
      doing = DoingNone;
    } else if (doing == DoingCommandType) {
      this->Reporter.OptionCommandType = arg;
      doing = DoingNone;
    } else if (doing == DoingRole) {
      this->Reporter.OptionRole = arg;
      doing = DoingNone;
    } else if (doing == DoingConfig) {
      this->Reporter.OptionConfig = arg;
      doing = DoingNone;
    } else if (doing == DoingInstallID) {
      this->Reporter.OptionInstallID = arg;
      doing = DoingNone;
    } else if (doing == DoingObjectDir) {
      this->Reporter.OptionObjectDir = arg;
      doing = DoingNone;
    } else if (doing == DoingMetricsFile) {
      this->MetricsFile = arg;
      doing = DoingNone;
    }
  }

  // Older builds do not pass `--object-dir`, so construct a default if the
  // components are available.
  if (this->Reporter.OptionObjectDir.empty() &&
      !this->Reporter.OptionCurrentBuildDir.empty() &&
      !this->Reporter.OptionTargetName.empty()) {
    this->Reporter.OptionObjectDir =
      cmStrCat(this->Reporter.OptionCurrentBuildDir, "/CMakeFiles/"_s,
               this->Reporter.OptionTargetName, ".dir"_s);
  }
  if (!this->Reporter.OptionObjectDir.empty() &&
      !cmCMakePath(this->Reporter.OptionObjectDir).IsAbsolute() &&
      !this->Reporter.OptionBuildDir.empty()) {
    this->Reporter.OptionObjectDir = cmStrCat(
      this->Reporter.OptionBuildDir, '/', this->Reporter.OptionObjectDir);
  }

  // Extract the real command line.
  if (arg0) {
    for (int i = 0; i < argc - arg0; ++i) {
      this->RealArgV.emplace_back((argv + arg0)[i]);
      this->HandleRealArg((argv + arg0)[i]);
    }
    return true;
  }
  std::cerr << "No launch/command separator ('--') found!\n";
  return false;
}

void cmCTestLaunch::HandleRealArg(char const* arg)
{
#ifdef _WIN32
  // Expand response file arguments.
  if (arg[0] == '@' && cmSystemTools::FileExists(arg + 1)) {
    cmsys::ifstream fin(arg + 1);
    std::string line;
    while (cmSystemTools::GetLineFromStream(fin, line)) {
      cmSystemTools::ParseWindowsCommandLine(line.c_str(), this->RealArgs);
    }
    return;
  }
#endif
  this->RealArgs.emplace_back(arg);
}

void cmCTestLaunch::RunChild()
{
  // Ignore noopt make rules
  if (this->RealArgs.empty() || this->RealArgs[0] == ":") {
    this->Reporter.ExitCode = 0;
    return;
  }

  this->ChildResourceUsage = std::nullopt;

  this->CapturedStdOut.clear();
  this->CapturedStdErr.clear();

  // Prepare to run the real command.
  cmUVProcessChainBuilder builder;
  builder.AddCommand(this->RealArgV);

  // We always share the input pipe.
  builder.SetExternalStream(cmUVProcessChainBuilder::Stream_INPUT, stdin);

  builder.SetBuiltinStream(cmUVProcessChainBuilder::Stream_OUTPUT)
    .SetBuiltinStream(cmUVProcessChainBuilder::Stream_ERROR);
  cmsys::ofstream fout;
  cmsys::ofstream ferr;
  cmsys::ofstream* foutPtr = nullptr;
  cmsys::ofstream* ferrPtr = nullptr;

  if (!this->Reporter.Passthru) {
    // In full mode we record the child output pipes to log files.
    fout.open(this->Reporter.LogOut.c_str(), std::ios::out | std::ios::binary);
    ferr.open(this->Reporter.LogErr.c_str(), std::ios::out | std::ios::binary);
    foutPtr = &fout;
    ferrPtr = &ferr;
  }

#ifdef _WIN32
  // Do this so that newline transformation is not done when writing to cout
  // and cerr below.
  _setmode(fileno(stdout), _O_BINARY);
  _setmode(fileno(stderr), _O_BINARY);
#endif

  // Run the real command.
  auto chain = builder.Start();

  // Record child stdout and stderr if necessary.
  bool outFinished = true;
  bool errFinished = true;
  cmProcessOutput processOutput;
  std::unique_ptr<cmUVStreamReadHandle> outputHandle;
  std::unique_ptr<cmUVStreamReadHandle> errorHandle;
  auto beginRead =
    [&processOutput](
      uv_stream_t* stream, std::ostream& out, cmsys::ofstream* file,
      bool& haveData, bool& finished, int id,
      std::string& capture) -> std::unique_ptr<cmUVStreamReadHandle> {
    finished = false;
    return cmUVStreamRead(
      stream,
      [&processOutput, &out, file, id, &haveData,
       &capture](std::vector<char> data) {
        std::string strdata;
        processOutput.DecodeText(data.data(), data.size(), strdata, id);
        if (file && file->is_open()) {
          file->write(strdata.c_str(), strdata.size());
        }
        out.write(strdata.c_str(), strdata.size());
        capture.append(strdata);
        haveData = true;
      },
      [&processOutput, &out, file, &finished, id, &capture]() {
        std::string strdata;
        processOutput.DecodeText(std::string(), strdata, id);
        if (!strdata.empty()) {
          if (file && file->is_open()) {
            file->write(strdata.c_str(), strdata.size());
          }
          out.write(strdata.c_str(), strdata.size());
          capture.append(strdata);
        }
        finished = true;
      });
  };
  outputHandle =
    beginRead(chain.StdOutStream(), std::cout, foutPtr, this->HaveOut,
              outFinished, 1, this->CapturedStdOut);
  errorHandle = beginRead(chain.StdErrStream(), std::cerr, ferrPtr,
                          this->HaveErr, errFinished, 2, this->CapturedStdErr);

  // Wait for the real command to finish.
  while (!(chain.Finished() && outFinished && errFinished)) {
    uv_run(&chain.GetLoop(), UV_RUN_ONCE);
  }
  this->Reporter.Status = chain.GetStatus(0);
  if (this->Reporter.Status.SpawnResult != 0 ||
      this->Reporter.Status.TermSignal != 0) {
    // The child process could not be spawned or was terminated by a signal
    // (POSIX).
    this->Reporter.ExitCode = 1;
  } else {
    this->Reporter.ExitCode =
      static_cast<int>(this->Reporter.Status.ExitStatus);
  }

  cmsys::SystemInformation::ProcessResourceUsage processUsage{};
  if (cmsys::SystemInformation::GetProcessResourceUsage(
        processUsage, chain.GetNativeProcessHandle(0), this->ProcessTreeJob)) {
    this->ChildResourceUsage = processUsage;
  }
}

int cmCTestLaunch::Run()
{
  auto instrumentation = cmInstrumentation(this->Reporter.OptionBuildDir);
  if (this->Operation == Op::InstrumentTest) {
    if (!instrumentation.IsDisabled() && !this->MetricsFile.empty()) {
      this->TrackProcessTree();
    }
    this->RunChild();
    if (!instrumentation.IsDisabled()) {
      this->WriteMetricsFile();
    }
    return this->Reporter.ExitCode;
  }

  bool const captureOutput =
    instrumentation.HasOption(cmInstrumentationQuery::Option::CaptureOutput);
  bool const processMetrics =
    instrumentation.HasOption(cmInstrumentationQuery::Option::ProcessMetrics);
  std::map<std::string, std::string> options;
  if (this->Reporter.OptionTargetName != "TARGET_NAME") {
    options["target"] = this->Reporter.OptionTargetName;
  }
  options["source"] = this->Reporter.OptionSource;
  options["language"] = this->Reporter.OptionLanguage;
  options["targetType"] = this->Reporter.OptionTargetType;
  options["config"] = this->Reporter.OptionConfig;
  options["installID"] = this->Reporter.OptionInstallID;
  std::map<std::string, std::string> arrayOptions;
  arrayOptions["outputs"] = this->Reporter.OptionOutput;
  arrayOptions["targetLabels"] = this->Reporter.OptionTargetLabels;
  std::optional<cmInstrumentation::SnippetType> commandType =
    cmInstrumentation::SnippetTypeFromString(
      this->Reporter.OptionRole.empty() ? this->Reporter.OptionCommandType
                                        : this->Reporter.OptionRole);
  if (!commandType) {
    this->RunChild();
  } else {
    if (processMetrics) {
      this->TrackProcessTree();
    }
    instrumentation.InstrumentCommand(
      *commandType, this->RealArgV,
      [this, captureOutput,
       processMetrics]() -> cmInstrumentation::CommandResult {
        this->RunChild();
        cmInstrumentation::CommandResult result;
        result.ExitCode = this->Reporter.ExitCode;
        if (captureOutput) {
          result.StdOut = this->CapturedStdOut;
          result.StdErr = this->CapturedStdErr;
        }
        if (processMetrics && this->ChildResourceUsage) {
          result.ChildResourceUsage =
            cmInstrumentation::ProcessMetrics(*this->ChildResourceUsage);
        }
        return result;
      },
      options, arrayOptions);
  }

  if (this->Operation == Op::Normal) {

    if (this->CheckResults()) {
      return this->Reporter.ExitCode;
    }

    this->LoadConfig();
    this->Reporter.WriteXML();
  }

  return this->Reporter.ExitCode;
}

void cmCTestLaunch::WriteMetricsFile() const
{
  if (this->MetricsFile.empty() || !this->ChildResourceUsage) {
    return;
  }

  Json::Value root(Json::objectValue);
  Json::Value processMetrics(Json::objectValue);
  processMetrics["maxRSS"] =
    static_cast<Json::Value::UInt64>(this->ChildResourceUsage->ru_maxrss);
  processMetrics["userTime"] = static_cast<Json::Value::UInt64>(
    this->ChildResourceUsage->ru_utime.tv_sec * 1000000ULL +
    this->ChildResourceUsage->ru_utime.tv_usec);
  processMetrics["systemTime"] = static_cast<Json::Value::UInt64>(
    this->ChildResourceUsage->ru_stime.tv_sec * 1000000ULL +
    this->ChildResourceUsage->ru_stime.tv_usec);
  root["processMetrics"] = std::move(processMetrics);

  cmsys::ofstream out(this->MetricsFile.c_str(),
                      std::ios::out | std::ios::trunc | std::ios::binary);
  Json::StreamWriterBuilder builder;
  out << Json::writeString(builder, root) << "\n";
}

bool cmCTestLaunch::CheckResults()
{
  // Skip XML in passthru mode.
  if (this->Reporter.Passthru) {
    return true;
  }

  // We always report failure for error conditions.
  if (this->Reporter.IsError()) {
    return false;
  }

  // Scrape the output logs to look for warnings.
  if ((this->HaveErr && this->ScrapeLog(this->Reporter.LogErr)) ||
      (this->HaveOut && this->ScrapeLog(this->Reporter.LogOut))) {
    return false;
  }
  return true;
}

void cmCTestLaunch::LoadScrapeRules()
{
  if (this->ScrapeRulesLoaded) {
    return;
  }
  this->ScrapeRulesLoaded = true;

  // Load custom match rules given to us by CTest.
  this->LoadScrapeRules("Warning", this->Reporter.RegexWarning);
  this->LoadScrapeRules("WarningSuppress",
                        this->Reporter.RegexWarningSuppress);
}

void cmCTestLaunch::LoadScrapeRules(
  char const* purpose, std::vector<cmsys::RegularExpression>& regexps) const
{
  std::string fname =
    cmStrCat(this->Reporter.LogDir, "Custom"_s, purpose, ".txt"_s);
  cmsys::ifstream fin(fname.c_str(), std::ios::in | std::ios::binary);
  std::string line;
  cmsys::RegularExpression rex;
  while (cmSystemTools::GetLineFromStream(fin, line)) {
    if (rex.compile(line)) {
      regexps.push_back(rex);
    }
  }
}

bool cmCTestLaunch::ScrapeLog(std::string const& fname)
{
  this->LoadScrapeRules();

  // Look for log file lines matching warning expressions but not
  // suppression expressions.
  cmsys::ifstream fin(fname.c_str(), std::ios::in | std::ios::binary);
  std::string line;
  while (cmSystemTools::GetLineFromStream(fin, line)) {
    if (this->Reporter.MatchesFilterPrefix(line)) {
      continue;
    }

    if (this->Reporter.Match(line, this->Reporter.RegexWarning) &&
        !this->Reporter.Match(line, this->Reporter.RegexWarningSuppress)) {
      return true;
    }
  }
  return false;
}

int cmCTestLaunch::Main(int argc, char const* const argv[], Op operation)
{
  if (argc == 2) {
    std::cerr << "ctest --launch: this mode is for internal CTest use only"
              << std::endl;
    return 1;
  }
  cmCTestLaunch self(argc, argv, operation);
  return self.Run();
}

void cmCTestLaunch::LoadConfig()
{
  cmake cm(cmState::Role::CTest);
  cm.GetCurrentSnapshot().SetDefaultDefinitions();
  cmGlobalGenerator gg(&cm);
  cmMakefile mf(&gg, cm.GetCurrentSnapshot());
  std::string fname =
    cmStrCat(this->Reporter.LogDir, "CTestLaunchConfig.cmake"_s);
  if (cmSystemTools::FileExists(fname) && mf.ReadListFile(fname)) {
    this->Reporter.SourceDir = mf.GetSafeDefinition("CTEST_SOURCE_DIRECTORY");
    cmSystemTools::ConvertToUnixSlashes(this->Reporter.SourceDir);
  }
}
