/* Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
   file LICENSE.rst or https://cmake.org/licensing for details.  */
#include "cmCTestBuildCommand.h"

#include <memory>
#include <optional>
#include <utility>

#include <cmext/string_view>

#include "cmArgumentParser.h"
#include "cmCMakePresetsGraph.h"
#include "cmCTest.h"
#include "cmCTestBuildHandler.h"
#include "cmCTestGenericHandler.h"
#include "cmExecutionStatus.h"
#include "cmGlobalGenerator.h"
#include "cmJSONState.h"
#include "cmMakefile.h"
#include "cmMessageType.h"
#include "cmStringAlgorithms.h"
#include "cmSystemTools.h"
#include "cmValue.h"
#include "cmake.h"

using BuildPreset = cmCMakePresetsGraph::BuildPreset;

bool cmCTestBuildCommand::InitialPass(std::vector<std::string> const& args,
                                      cmExecutionStatus& status) const
{
  static auto const parser =
    cmArgumentParser<BuildArguments>{ MakeHandlerParser<BuildArguments>() }
      .Bind("NUMBER_ERRORS"_s, &BuildArguments::NumberErrors)
      .Bind("NUMBER_WARNINGS"_s, &BuildArguments::NumberWarnings)
      .Bind("TARGET"_s, &BuildArguments::Target)
      .Bind("CONFIGURATION"_s, &BuildArguments::Configuration)
      .Bind("FLAGS"_s, &BuildArguments::Flags)
      .Bind("PROJECT_NAME"_s, &BuildArguments::ProjectName)
      .Bind("PARALLEL_LEVEL"_s, &BuildArguments::ParallelLevel)
      .Bind("PRESET"_s, &BuildArguments::Preset)
      .Bind("PRESETS_FILE"_s, &BuildArguments::PresetsFile);

  return this->Invoke(parser, args, status, [&](BuildArguments& a) {
    return this->ExecuteHandlerCommand(a, status);
  });
}

std::unique_ptr<cmCTestGenericHandler> cmCTestBuildCommand::InitializeHandler(
  HandlerArguments& arguments, cmExecutionStatus& status) const
{
  cmMakefile& mf = status.GetMakefile();
  auto const& args = static_cast<BuildArguments&>(arguments);
  auto handler = std::make_unique<cmCTestBuildHandler>(this->CTest);

  // Build configuration is set according to the following priority order:
  // 1) The CONFIGURATION option to ctest_build()
  // 2) CTEST_BUILD_CONFIGURATION script variable
  // 3) CTEST_CONFIGURATION_TYPE script variable
  // 4) The ctest -C command line argument
  // 5) The configuration entry from the build preset
  cmValue ctestBuildConfiguration =
    mf.GetDefinition("CTEST_BUILD_CONFIGURATION");
  std::string cmakeBuildConfiguration = args.Configuration;
  if (!cmNonempty(cmakeBuildConfiguration)) {
    cmakeBuildConfiguration = cmNonempty(ctestBuildConfiguration)
      ? *ctestBuildConfiguration
      : this->CTest->GetConfigType();
  }

  std::string const& cmakeBuildAdditionalFlags = cmNonempty(args.Flags)
    ? args.Flags
    : mf.GetSafeDefinition("CTEST_BUILD_FLAGS");
  std::string const& cmakeBuildTarget = cmNonempty(args.Target)
    ? args.Target
    : mf.GetSafeDefinition("CTEST_BUILD_TARGET");

  // Preset name is set according to the following priority order:
  // 1) The PRESET option to ctest_build()
  // 2) CTEST_BUILD_PRESET script variable
  // 3) CTEST_PRESET script variable (a warning is emitted if no build preset
  //    exists with this name)
  std::string const sourceDirectory =
    mf.GetSafeDefinition("CTEST_SOURCE_DIRECTORY");

  // Presets file is set according to the following priority order:
  // 1) The PRESETS_FILE option to ctest_build()
  // 2) CTEST_PRESETS_FILE script variable
  std::string const rawPresetsFile = !args.PresetsFile.empty()
    ? args.PresetsFile
    : mf.GetSafeDefinition("CTEST_PRESETS_FILE");

  std::string const presetsFile = rawPresetsFile.empty()
    ? ""
    : cmSystemTools::CollapseFullPath(rawPresetsFile, sourceDirectory);

  std::string effectivePreset = args.Preset;
  if (effectivePreset.empty() &&
      cmNonempty(mf.GetDefinition("CTEST_BUILD_PRESET"))) {
    effectivePreset = mf.GetSafeDefinition("CTEST_BUILD_PRESET");
  }
  if (effectivePreset.empty()) {
    cmValue v = mf.GetDefinition("CTEST_PRESET");
    if (!v.IsEmpty()) {
      std::string presetError;
      auto presetCheck =
        BuildPresetExists(*v, sourceDirectory, presetsFile, presetError);
      if (presetCheck == PresetCheckResult::ReadError) {
        status.SetError(cmStrCat('\n', presetError));
        return nullptr;
      }
      if (presetCheck == PresetCheckResult::Found) {
        effectivePreset = *v;
      } else {
        cmCTestLog(this->CTest, WARNING, "No build preset named \""_s, *v,
                   "\" found, ignoring CTEST_PRESET.\n"_s);
      }
    }
  }

  // Skip checking CTEST_BUILD_COMMAND when a preset is specified.
  // We do this to avoid using a stale MakeCommand from DartConfiguration.tcl
  // that would cause us to silently ignore the requested preset.
  cmValue ctestBuildCommand = mf.GetDefinition("CTEST_BUILD_COMMAND");
  if (!ctestBuildCommand.IsEmpty() && effectivePreset.empty()) {
    this->CTest->SetCTestConfiguration("MakeCommand", *ctestBuildCommand,
                                       args.Quiet);
  } else if (!effectivePreset.empty()) {
    if (!ctestBuildCommand.IsEmpty()) {
      cmCTestOptionalLog(this->CTest, HANDLER_VERBOSE_OUTPUT, args.Quiet,
                         "Ignoring CTEST_BUILD_COMMAND because preset \""_s,
                         effectivePreset, "\" is in use.\n"_s);
    }
    cmCMakePresetsGraph presetsGraph;
    if (!presetsGraph.ReadProjectPresets(sourceDirectory, presetsFile)) {
      status.SetError(cmStrCat("\n Could not read presets from \""_s,
                               sourceDirectory, "\":\n "_s,
                               presetsGraph.parseState.GetErrorMessage()));
      return nullptr;
    }

    auto resolveResult =
      presetsGraph.ResolvePreset(effectivePreset, presetsGraph.BuildPresets);
    auto resolveError = cmCMakePresetsGraph::FormatPresetError<BuildPreset>(
      resolveResult.StatusCode, resolveResult.ErrorPresetName,
      resolveResult.Suggestion, sourceDirectory);
    if (resolveError) {
      status.SetError(*resolveError);
      return nullptr;
    }

    std::string buildCommand =
      cmStrCat('"', cmSystemTools::GetCMakeCommand(),
               "\" --build . --preset \""_s, effectivePreset, '"');

    if (!presetsFile.empty()) {
      buildCommand = cmStrCat(std::move(buildCommand), " --presets-file \""_s,
                              presetsFile, '"');
    }

    if (!cmakeBuildConfiguration.empty()) {
      buildCommand = cmStrCat(std::move(buildCommand), " --config \""_s,
                              cmakeBuildConfiguration, '"');
    }

    if (!cmakeBuildTarget.empty()) {
      buildCommand = cmStrCat(std::move(buildCommand), " --target \""_s,
                              cmakeBuildTarget, '"');
    }

    if (!args.ParallelLevel.empty()) {
      buildCommand = cmStrCat(std::move(buildCommand), " --parallel "_s,
                              args.ParallelLevel);
    }

    if (!cmakeBuildAdditionalFlags.empty()) {
      buildCommand =
        cmStrCat(std::move(buildCommand), " -- "_s, cmakeBuildAdditionalFlags);
    }

    cmCTestOptionalLog(this->CTest, HANDLER_VERBOSE_OUTPUT, args.Quiet,
                       "SetMakeCommand:"_s, buildCommand, '\n');
    this->CTest->SetCTestConfiguration("MakeCommand", buildCommand,
                                       args.Quiet);
  } else {
    cmValue cmakeGeneratorName = mf.GetDefinition("CTEST_CMAKE_GENERATOR");

    if (!cmakeGeneratorName.IsEmpty()) {
      if (cmakeBuildConfiguration.empty()) {
        cmakeBuildConfiguration = "Release";
      }

      auto globalGenerator =
        mf.GetCMakeInstance()->CreateGlobalGenerator(*cmakeGeneratorName);
      if (!globalGenerator) {
        mf.IssueMessage(MessageType::FATAL_ERROR,
                        cmStrCat("could not create generator named \""_s,
                                 *cmakeGeneratorName, '"'));
        cmSystemTools::SetFatalErrorOccurred();
        return nullptr;
      }
      if (cmakeBuildConfiguration.empty()) {
        cmakeBuildConfiguration = "Debug";
      }

      std::string buildCommand = globalGenerator->GenerateCMakeBuildCommand(
        cmakeBuildTarget, cmakeBuildConfiguration, args.ParallelLevel,
        cmakeBuildAdditionalFlags, false);
      cmCTestOptionalLog(this->CTest, HANDLER_VERBOSE_OUTPUT, args.Quiet,
                         "SetMakeCommand:"_s, buildCommand, '\n');
      this->CTest->SetCTestConfiguration("MakeCommand", buildCommand,
                                         args.Quiet);
    } else {
      std::string error;
      /* clang-format off */
      error = "has no project to build. If this is a "
        "\"built with CMake\" project, verify that CTEST_CMAKE_GENERATOR "
        "is set. Otherwise, set CTEST_BUILD_COMMAND to build the project "
        "with a custom command line.";
      /* clang-format on */
      status.SetError(error);
      return nullptr;
    }
  }

  if (cmValue useLaunchers = mf.GetDefinition("CTEST_USE_LAUNCHERS")) {
    this->CTest->SetCTestConfiguration("UseLaunchers", *useLaunchers,
                                       args.Quiet);
  }

  if (cmValue labelsForSubprojects =
        mf.GetDefinition("CTEST_LABELS_FOR_SUBPROJECTS")) {
    this->CTest->SetCTestConfiguration("LabelsForSubprojects",
                                       *labelsForSubprojects, args.Quiet);
  }

  handler->SetQuiet(args.Quiet);
  return std::unique_ptr<cmCTestGenericHandler>(std::move(handler));
}

void cmCTestBuildCommand::ProcessAdditionalValues(
  cmCTestGenericHandler* generic, HandlerArguments const& arguments,
  cmExecutionStatus& status) const
{
  cmMakefile& mf = status.GetMakefile();
  auto const& args = static_cast<BuildArguments const&>(arguments);
  auto const* handler = static_cast<cmCTestBuildHandler*>(generic);
  if (!args.NumberErrors.empty()) {
    mf.AddDefinition(args.NumberErrors,
                     std::to_string(handler->GetTotalErrors()));
  }
  if (!args.NumberWarnings.empty()) {
    mf.AddDefinition(args.NumberWarnings,
                     std::to_string(handler->GetTotalWarnings()));
  }
}
