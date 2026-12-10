/* Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
   file LICENSE.rst or https://cmake.org/licensing for details.  */
#pragma once

#include "cmConfigure.h" // IWYU pragma: keep

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <unordered_set>
#include <vector>

#include "cmDiagnostics.h"
#include "cmJSONState.h"
#include "cmStateTypes.h" // IWYU pragma: keep

#include "CTest/cmCTestTypes.h" // IWYU pragma: keep

enum class PackageResolveMode;

class cmCMakePresetsGraph
{
public:
  enum class PresetListMode
  {
    Available,
    Defined,
  };

  std::string errors;
  cmJSONState parseState;

  enum class ArchToolsetStrategy
  {
    Set,
    External,
  };

  enum class TraceEnableMode
  {
    Disable,
    Default,
    Expand,
  };

  struct CacheVariable
  {
    std::string Type;
    std::string Value;
  };

  class Condition;

  struct File
  {
    std::unordered_set<File*> ReachableFiles;
    std::string Filename;
    int Version;
  };

  class Preset
  {
  public:
    Preset() = default;
    Preset(Preset&& /*other*/) = default;
    Preset(Preset const& /*other*/) = default;
    Preset& operator=(Preset const& /*other*/) = default;
    virtual ~Preset() = default;
    Preset& operator=(Preset&& /*other*/) = default;

    std::string Name;
    std::vector<std::string> Inherits;
    bool Hidden = false;
    File* OriginFile;
    std::string DisplayName;
    std::string Description;

    std::shared_ptr<Condition> ConditionEvaluator;
    bool ConditionResult = true;

    std::map<std::string, std::optional<std::string>> Environment;

    std::string ErrorDetail;

    virtual bool VisitPresetInherit(Preset const& parent) = 0;
    virtual bool VisitPresetBeforeInherit() { return true; }

    virtual bool VisitPresetAfterInherit(int /* version */,
                                         cmJSONState* /*state*/)
    {
      return true;
    }
  };

  class ConfigurePreset : public Preset
  {
  public:
    ConfigurePreset() = default;
    ConfigurePreset(ConfigurePreset&& /*other*/) = default;
    ConfigurePreset(ConfigurePreset const& /*other*/) = default;
    ConfigurePreset& operator=(ConfigurePreset const& /*other*/) = default;
    ~ConfigurePreset() override = default;
    ConfigurePreset& operator=(ConfigurePreset&& /*other*/) = default;

    std::string Generator;
    std::string Architecture;
    std::optional<ArchToolsetStrategy> ArchitectureStrategy;
    std::string Toolset;
    std::optional<ArchToolsetStrategy> ToolsetStrategy;
    std::string ToolchainFile;
    std::string GraphVizFile;
    std::string BinaryDir;
    std::string InstallDir;

    std::map<std::string, std::optional<CacheVariable>> CacheVariables;

    std::map<cmDiagnosticCategory, bool> Warnings;
    std::map<cmDiagnosticCategory, bool> Errors;
    std::optional<bool> WarnSystemVars;
    std::optional<bool> WarnDev;  // Deprecated synonym for Warnings.CMD_AUTHOR
    std::optional<bool> ErrorDev; // Deprecated synonym for Errors.CMD_AUTHOR

    std::optional<bool> DebugOutput;
    std::optional<bool> DebugTryCompile;
    std::optional<bool> DebugFind;

    std::optional<TraceEnableMode> TraceMode;
    std::optional<cmTraceEnums::TraceOutputFormat> TraceFormat;
    std::vector<std::string> TraceSource;
    std::string TraceRedirect;

    bool VisitPresetInherit(Preset const& parent) override;
    bool VisitPresetBeforeInherit() override;
    bool VisitPresetAfterInherit(int version, cmJSONState* state) override;

    static char const* kind() { return "configure"; }
  };

  class BuildPreset : public Preset
  {
  public:
    BuildPreset() = default;
    BuildPreset(BuildPreset&& /*other*/) = default;
    BuildPreset(BuildPreset const& /*other*/) = default;
    BuildPreset& operator=(BuildPreset const& /*other*/) = default;
    ~BuildPreset() override = default;
    BuildPreset& operator=(BuildPreset&& /*other*/) = default;

    std::string ConfigurePreset;
    std::optional<bool> InheritConfigureEnvironment;
    std::optional<unsigned int> Jobs;
    std::vector<std::string> Targets;
    std::string Configuration;
    std::optional<bool> CleanFirst;
    std::optional<bool> Verbose;
    std::vector<std::string> NativeToolOptions;
    std::optional<PackageResolveMode> ResolvePackageReferences;

    bool VisitPresetInherit(Preset const& parent) override;
    bool VisitPresetAfterInherit(int /* version */,
                                 cmJSONState* /*state*/) override;

    static char const* kind() { return "build"; }
  };

  class TestPreset : public Preset
  {
  public:
    TestPreset() = default;
    TestPreset(TestPreset&& /*other*/) = default;
    TestPreset(TestPreset const& /*other*/) = default;
    TestPreset& operator=(TestPreset const& /*other*/) = default;
    ~TestPreset() override = default;
    TestPreset& operator=(TestPreset&& /*other*/) = default;

    struct OutputOptions
    {
      enum class VerbosityEnum
      {
        Default,
        Verbose,
        Extra
      };

      std::optional<bool> ShortProgress;
      std::optional<VerbosityEnum> Verbosity;
      std::optional<bool> Debug;
      std::optional<bool> OutputOnFailure;
      std::optional<bool> Quiet;
      std::string OutputLogFile;
      std::string OutputJUnitFile;
      std::optional<bool> LabelSummary;
      std::optional<bool> SubprojectSummary;
      std::optional<int> MaxPassedTestOutputSize;
      std::optional<int> MaxFailedTestOutputSize;
      std::optional<cmCTestTypes::TruncationMode> TestOutputTruncation;
      std::optional<int> MaxTestNameWidth;
    };

    struct IncludeOptions
    {
      struct IndexOptions
      {
        std::optional<int> Start;
        std::optional<int> End;
        std::optional<int> Stride;
        std::vector<int> SpecificTests;

        std::string IndexFile;
      };

      std::string Name;
      std::string Label;
      std::optional<IndexOptions> Index;
      std::optional<bool> UseUnion;
    };

    struct ExcludeOptions
    {
      struct FixturesOptions
      {
        std::string Any;
        std::string Setup;
        std::string Cleanup;
      };

      std::string Name;
      std::string Label;
      std::optional<FixturesOptions> Fixtures;
    };

    struct FilterOptions
    {
      std::optional<IncludeOptions> Include;
      std::optional<ExcludeOptions> Exclude;
    };

    struct ExecutionOptions
    {
      enum class ShowOnlyEnum
      {
        Human,
        JsonV1
      };

      struct RepeatOptions
      {
        enum class ModeEnum
        {
          UntilFail,
          UntilPass,
          AfterTimeout
        };

        ModeEnum Mode;
        int Count;
      };

      enum class NoTestsActionEnum
      {
        Default,
        Error,
        Ignore
      };

      std::optional<bool> StopOnFailure;
      std::optional<bool> EnableFailover;
      std::optional<std::optional<unsigned int>> Jobs;
      std::string ResourceSpecFile;
      std::optional<int> TestLoad;
      std::optional<ShowOnlyEnum> ShowOnly;

      std::optional<RepeatOptions> Repeat;
      std::optional<bool> InteractiveDebugging;
      std::optional<bool> ScheduleRandom;
      std::optional<int> Timeout;
      std::optional<NoTestsActionEnum> NoTestsAction;
      std::vector<std::string> TestPassthroughArguments;
    };

    std::string ConfigurePreset;
    std::optional<bool> InheritConfigureEnvironment;
    std::string Configuration;
    std::vector<std::string> OverwriteConfigurationFile;
    std::optional<OutputOptions> Output;
    std::optional<FilterOptions> Filter;
    std::optional<ExecutionOptions> Execution;

    bool VisitPresetInherit(Preset const& parent) override;
    bool VisitPresetAfterInherit(int /* version */,
                                 cmJSONState* /*state*/) override;

    static char const* kind() { return "test"; }
  };

  class PackagePreset : public Preset
  {
  public:
    PackagePreset() = default;
    PackagePreset(PackagePreset&& /*other*/) = default;
    PackagePreset(PackagePreset const& /*other*/) = default;
    PackagePreset& operator=(PackagePreset const& /*other*/) = default;
    ~PackagePreset() override = default;
    PackagePreset& operator=(PackagePreset&& /*other*/) = default;

    std::string ConfigurePreset;
    std::optional<bool> InheritConfigureEnvironment;
    std::vector<std::string> Generators;
    std::vector<std::string> Configurations;
    std::map<std::string, std::string> Variables;
    std::string ConfigFile;

    std::optional<bool> DebugOutput;
    std::optional<bool> VerboseOutput;

    std::string PackageName;
    std::string PackageVersion;
    std::string PackageDirectory;
    std::string VendorName;

    bool VisitPresetInherit(Preset const& parent) override;
    bool VisitPresetAfterInherit(int /* version */,
                                 cmJSONState* /*state*/) override;

    static char const* kind() { return "package"; }
  };

  class WorkflowPreset : public Preset
  {
  public:
    WorkflowPreset() = default;
    WorkflowPreset(WorkflowPreset&& /*other*/) = default;
    WorkflowPreset(WorkflowPreset const& /*other*/) = default;
    WorkflowPreset& operator=(WorkflowPreset const& /*other*/) = default;
    ~WorkflowPreset() override = default;
    WorkflowPreset& operator=(WorkflowPreset&& /*other*/) = default;

    struct WorkflowStep
    {
      enum class Type
      {
        Configure,
        Build,
        Test,
        Package,
      };
      Type PresetType;
      std::string PresetName;
    };

    std::vector<WorkflowStep> Steps;

    bool VisitPresetInherit(Preset const& parent) override;
    bool VisitPresetAfterInherit(int /* version */,
                                 cmJSONState* /* state */) override;

    static char const* kind() { return "workflow"; }
  };

  template <typename T>
  struct PresetPair
  {
    T Unexpanded;
    std::optional<T> Expanded;
  };

  enum class PresetResolveStatus
  {
    Success,
    NotFound,
    Hidden,
    InvalidMacroExpansion,
    Disabled,
  };

  // Result type for preset resolution
  template <class T>
  struct PresetResolveResult
  {
    using Status = PresetResolveStatus;

    Status StatusCode = Status::Success;
    std::string ErrorPresetName;
    std::string Suggestion;
    T const* Preset = nullptr;
  };

  template <class T>
  PresetResolveResult<T> ResolvePreset(
    std::string const& presetName,
    std::map<std::string, PresetPair<T>> const& presets) const;

  // Returns an error message for a preset resolve status,
  // or std::nullopt on Success.
  template <class T>
  static std::optional<std::string> FormatPresetError(
    PresetResolveStatus status, std::string const& errorPresetName,
    std::string const& suggestion, std::string const& directory);

  template <class T>
  bool ResolveDependentPresets(std::map<std::string, PresetPair<T>>& presets);

  std::map<std::string, PresetPair<ConfigurePreset>> ConfigurePresets;
  std::map<std::string, PresetPair<BuildPreset>> BuildPresets;
  std::map<std::string, PresetPair<TestPreset>> TestPresets;
  std::map<std::string, PresetPair<PackagePreset>> PackagePresets;
  std::map<std::string, PresetPair<WorkflowPreset>> WorkflowPresets;

  std::vector<std::string> ConfigurePresetOrder;
  std::vector<std::string> BuildPresetOrder;
  std::vector<std::string> TestPresetOrder;
  std::vector<std::string> PackagePresetOrder;
  std::vector<std::string> WorkflowPresetOrder;

  std::string SourceDir;
  std::vector<std::unique_ptr<File>> Files;

  int GetVersion(Preset const& preset) const
  {
    return preset.OriginFile->Version;
  }

  enum class ReadOption
  {
    RequireFiles,
    AllowNoFiles,
  };

  bool ReadProjectPresets(
    std::string const& sourceDir, std::string const& presetsFile,
    ReadOption readFilesOption = ReadOption::RequireFiles);

  std::string GetGeneratorForPreset(std::string const& presetName) const;

  using ConfigurePresetUsabilityCheck =
    std::function<std::optional<std::string>(ConfigurePreset const&)>;

  void PrintConfigurePresetList(
    PresetListMode mode = PresetListMode::Available,
    ConfigurePresetUsabilityCheck const& usabilityCheck = {}) const;
  void PrintBuildPresetList(
    PresetListMode mode = PresetListMode::Available,
    ConfigurePresetUsabilityCheck const& configureUsabilityCheck = {}) const;
  void PrintTestPresetList(
    PresetListMode mode = PresetListMode::Available,
    ConfigurePresetUsabilityCheck const& configureUsabilityCheck = {}) const;
  void PrintPackagePresetList(
    PresetListMode mode = PresetListMode::Available,
    ConfigurePresetUsabilityCheck const& configureUsabilityCheck = {}) const;
  void PrintPackagePresetList(
    std::function<bool(PackagePreset const&)> const& packageGeneratorsPresent,
    PresetListMode mode = PresetListMode::Available,
    ConfigurePresetUsabilityCheck const& configureUsabilityCheck = {}) const;
  void PrintWorkflowPresetList(
    PresetListMode mode = PresetListMode::Available,
    ConfigurePresetUsabilityCheck const& configureUsabilityCheck = {}) const;

private:
  enum class RootType
  {
    Any,
    Project,
    User,
  };

  enum class ReadReason
  {
    Root,
    Included,
  };

  bool ReadProjectPresetsInternal(std::string const& presetsFile,
                                  ReadOption readFilesOption);
  bool ReadJSONFile(std::string const& filename, RootType rootType,
                    ReadReason readReason, std::vector<File*>& inProgressFiles,
                    File*& file, std::string& errMsg);
  void ClearPresets();

  std::optional<std::string> GetWorkflowUnavailableReason(
    WorkflowPreset const& preset,
    ConfigurePresetUsabilityCheck const& configureUsabilityCheck) const;

  static std::string GetFilename(std::string const& sourceDir);
  static std::string GetUserFilename(std::string const& sourceDir);
};

extern template cmCMakePresetsGraph::PresetResolveResult<
  cmCMakePresetsGraph::ConfigurePreset>
cmCMakePresetsGraph::ResolvePreset(
  std::string const&,
  std::map<std::string,
           cmCMakePresetsGraph::PresetPair<
             cmCMakePresetsGraph::ConfigurePreset>> const&) const;

extern template cmCMakePresetsGraph::PresetResolveResult<
  cmCMakePresetsGraph::BuildPreset>
cmCMakePresetsGraph::ResolvePreset(
  std::string const&,
  std::map<
    std::string,
    cmCMakePresetsGraph::PresetPair<cmCMakePresetsGraph::BuildPreset>> const&)
  const;

extern template cmCMakePresetsGraph::PresetResolveResult<
  cmCMakePresetsGraph::TestPreset>
cmCMakePresetsGraph::ResolvePreset(
  std::string const&,
  std::map<
    std::string,
    cmCMakePresetsGraph::PresetPair<cmCMakePresetsGraph::TestPreset>> const&)
  const;

extern template cmCMakePresetsGraph::PresetResolveResult<
  cmCMakePresetsGraph::PackagePreset>
cmCMakePresetsGraph::ResolvePreset(
  std::string const&,
  std::map<std::string,
           cmCMakePresetsGraph::PresetPair<
             cmCMakePresetsGraph::PackagePreset>> const&) const;

extern template cmCMakePresetsGraph::PresetResolveResult<
  cmCMakePresetsGraph::WorkflowPreset>
cmCMakePresetsGraph::ResolvePreset(
  std::string const&,
  std::map<std::string,
           cmCMakePresetsGraph::PresetPair<
             cmCMakePresetsGraph::WorkflowPreset>> const&) const;

extern template std::optional<std::string>
cmCMakePresetsGraph::FormatPresetError<cmCMakePresetsGraph::ConfigurePreset>(
  cmCMakePresetsGraph::PresetResolveStatus, std::string const&,
  std::string const&, std::string const&);

extern template std::optional<std::string>
cmCMakePresetsGraph::FormatPresetError<cmCMakePresetsGraph::BuildPreset>(
  cmCMakePresetsGraph::PresetResolveStatus, std::string const&,
  std::string const&, std::string const&);

extern template std::optional<std::string>
cmCMakePresetsGraph::FormatPresetError<cmCMakePresetsGraph::TestPreset>(
  cmCMakePresetsGraph::PresetResolveStatus, std::string const&,
  std::string const&, std::string const&);

extern template std::optional<std::string>
cmCMakePresetsGraph::FormatPresetError<cmCMakePresetsGraph::PackagePreset>(
  cmCMakePresetsGraph::PresetResolveStatus, std::string const&,
  std::string const&, std::string const&);

extern template std::optional<std::string>
cmCMakePresetsGraph::FormatPresetError<cmCMakePresetsGraph::WorkflowPreset>(
  cmCMakePresetsGraph::PresetResolveStatus, std::string const&,
  std::string const&, std::string const&);
