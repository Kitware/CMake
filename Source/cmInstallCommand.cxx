/* Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
   file LICENSE.rst or https://cmake.org/licensing for details.  */
#include "cmInstallCommand.h"

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string_view>
#include <utility>

#include <cmext/algorithm>
#include <cmext/string_view>

#include "cmsys/Glob.hxx"

#include "cmArgumentParser.h"
#include "cmArgumentParserTypes.h"
#include "cmCMakePath.h"
#include "cmComputeLinkInformation.h"
#include "cmDiagnosticContext.h"
#include "cmDiagnostics.h"
#include "cmExecutionStatus.h"
#include "cmExperimental.h"
#include "cmExportSet.h"
#include "cmGeneratorExpression.h"
#include "cmGeneratorTarget.h"
#include "cmGlobalGenerator.h"
#include "cmInstallAndroidMKExportGenerator.h"
#include "cmInstallCMakeConfigExportGenerator.h"
#include "cmInstallCommandArguments.h"
#include "cmInstallCxxModuleBmiGenerator.h"
#include "cmInstallDirectoryGenerator.h"
#include "cmInstallDirs.h"
#include "cmInstallFileSetGenerator.h"
#include "cmInstallFilesGenerator.h"
#include "cmInstallGenerator.h"
#include "cmInstallGetRuntimeDependenciesGenerator.h"
#include "cmInstallImportedRuntimeArtifactsGenerator.h"
#include "cmInstallPackageInfoExportGenerator.h"
#include "cmInstallRuntimeDependencySet.h"
#include "cmInstallRuntimeDependencySetGenerator.h"
#include "cmInstallSbomGenerator.h"
#include "cmInstallScriptGenerator.h"
#include "cmInstallTargetGenerator.h"
#include "cmList.h"
#include "cmLocalGenerator.h"
#include "cmMakefile.h"
#include "cmMessageType.h"
#include "cmPackageInfoArguments.h"
#include "cmPolicies.h"
#include "cmRange.h"
#include "cmRuntimeDependencyArchive.h"
#include "cmSbomArguments.h"
#include "cmStringAlgorithms.h"
#include "cmSubcommandTable.h"
#include "cmSystemTools.h"
#include "cmTarget.h"
#include "cmTargetExport.h"
#include "cmTargetTypes.h"
#include "cmUnreachable.h"
#include "cmValue.h"

class cmListFileBacktrace;

namespace {

enum class RuntimeOnly
{
  No,
  Yes,
};

struct InstallCategoryFlags
{
  bool Archive = false;
  bool Library = false;
  bool Namelink = false;
  bool Importlink = false;
  bool Runtime = false;
  bool Object = false;
  bool Framework = false;
  bool Bundle = false;
  bool PrivateHeader = false;
  bool PublicHeader = false;
  bool Resource = false;
  std::vector<bool> FileSet;
  bool CxxModuleBmi = false;
};

struct InstallContext
{
  std::unique_ptr<cmInstallCommandArguments> GenericArgs;
  std::unique_ptr<cmInstallCommandArguments> ArchiveArgs;
  std::unique_ptr<cmInstallCommandArguments> LibraryArgs;
  std::unique_ptr<cmInstallCommandArguments> RuntimeArgs;
  std::unique_ptr<cmInstallCommandArguments> ObjectArgs;
  std::unique_ptr<cmInstallCommandArguments> FrameworkArgs;
  std::unique_ptr<cmInstallCommandArguments> BundleArgs;
  std::unique_ptr<cmInstallCommandArguments> PrivateHeaderArgs;
  std::unique_ptr<cmInstallCommandArguments> PublicHeaderArgs;
  std::unique_ptr<cmInstallCommandArguments> ResourceArgs;
  std::unique_ptr<cmInstallCommandArguments> CxxModuleBmiArgs;
  cmInstallCommandIncludesArgument IncludesArgs;
  std::vector<cmInstallCommandFileSetArguments> FileSetArgs;

  cmInstallTargetGenerator::NamelinkModeType NamelinkMode =
    cmInstallTargetGenerator::NamelinkModeNone;
  cmInstallTargetGenerator::NamelinkModeType ImportlinkMode =
    cmInstallTargetGenerator::NamelinkModeNone;
  std::string Exports;
  cmInstallRuntimeDependencySet* RuntimeDependencySet = nullptr;

  void BindGenericArguments()
  {
    cmInstallCommandArguments* generic = this->GenericArgs.get();
    this->ArchiveArgs->SetGenericArguments(generic);
    this->LibraryArgs->SetGenericArguments(generic);
    this->RuntimeArgs->SetGenericArguments(generic);
    this->ObjectArgs->SetGenericArguments(generic);
    this->FrameworkArgs->SetGenericArguments(generic);
    this->BundleArgs->SetGenericArguments(generic);
    this->PrivateHeaderArgs->SetGenericArguments(generic);
    this->PublicHeaderArgs->SetGenericArguments(generic);
    this->ResourceArgs->SetGenericArguments(generic);
    this->CxxModuleBmiArgs->SetGenericArguments(generic);
    for (auto& fileSetArg : this->FileSetArgs) {
      fileSetArg.SetGenericArguments(generic);
    }
  }
};

void CollectEvaluatedTransitiveSharedModuleTargets(
  cmLocalGenerator& lg, std::vector<std::string> const& rootNames,
  std::set<cmTarget*>& out, std::string const& config)
{
  std::set<cmGeneratorTarget const*> visited;
  std::vector<cmGeneratorTarget const*> stack;
  std::set<std::string> const rootNameSet(rootNames.begin(), rootNames.end());

  auto consider = [&](cmGeneratorTarget const* dep) {
    if (!dep || dep->IsImported()) {
      return;
    }
    if (!visited.insert(dep).second) {
      return;
    }
    cm::TargetType type = dep->GetType();
    if (type == cm::TargetType::SHARED_LIBRARY) {
      if (!cm::contains(rootNameSet, dep->GetName())) {
        out.insert(dep->Target);
      }
      stack.push_back(dep);
    }
  };
  auto enqueue = [&](cmGeneratorTarget const* current) {
    cmComputeLinkInformation* linkInfo = current->GetLinkInformation(config);
    std::set<cmGeneratorTarget const*> const& sharedTargets =
      linkInfo->GetSharedLibrariesLinked();

    for (cmGeneratorTarget const* dep : sharedTargets) {
      consider(dep);
    }
  };

  for (std::string const& name : rootNames) {
    cmGeneratorTarget* root = lg.FindGeneratorTargetToUse(name);
    if (!root) {
      root = lg.GetGlobalGenerator()->FindGeneratorTarget(name);
    }
    if (!root) {
      continue;
    }
    visited.insert(root);
    enqueue(root);
  }
  while (!stack.empty()) {
    cmGeneratorTarget const* current = stack.back();
    stack.pop_back();
    enqueue(current);
  }
}

struct RuntimeDependenciesArgs
{
  ArgumentParser::MaybeEmpty<std::vector<std::string>> Directories;
  ArgumentParser::MaybeEmpty<std::vector<std::string>> PreIncludeRegexes;
  ArgumentParser::MaybeEmpty<std::vector<std::string>> PreExcludeRegexes;
  ArgumentParser::MaybeEmpty<std::vector<std::string>> PostIncludeRegexes;
  ArgumentParser::MaybeEmpty<std::vector<std::string>> PostExcludeRegexes;
  ArgumentParser::MaybeEmpty<std::vector<std::string>> PostIncludeFiles;
  ArgumentParser::MaybeEmpty<std::vector<std::string>> PostExcludeFiles;
};

auto const RuntimeDependenciesArgHelper =
  cmArgumentParser<RuntimeDependenciesArgs>{}
    .Bind("DIRECTORIES"_s, &RuntimeDependenciesArgs::Directories)
    .Bind("PRE_INCLUDE_REGEXES"_s, &RuntimeDependenciesArgs::PreIncludeRegexes)
    .Bind("PRE_EXCLUDE_REGEXES"_s, &RuntimeDependenciesArgs::PreExcludeRegexes)
    .Bind("POST_INCLUDE_REGEXES"_s,
          &RuntimeDependenciesArgs::PostIncludeRegexes)
    .Bind("POST_EXCLUDE_REGEXES"_s,
          &RuntimeDependenciesArgs::PostExcludeRegexes)
    .Bind("POST_INCLUDE_FILES"_s, &RuntimeDependenciesArgs::PostIncludeFiles)
    .Bind("POST_EXCLUDE_FILES"_s, &RuntimeDependenciesArgs::PostExcludeFiles);

class Helper
{
public:
  Helper(cmExecutionStatus& status)
    : Status(status)
    , Makefile(&status.GetMakefile())
  {
    this->DefaultComponentName = this->Makefile->GetSafeDefinition(
      "CMAKE_INSTALL_DEFAULT_COMPONENT_NAME");
    if (this->DefaultComponentName == "<PROJECT_NAME>") {
      cmValue projectName = this->Makefile->GetDefinition("PROJECT_NAME");
      if (!projectName->empty()) {
        this->DefaultComponentName = projectName;
      } else {
        this->DefaultComponentName = "Unspecified";
      }
    }
    if (this->DefaultComponentName.empty()) {
      this->DefaultComponentName = "Unspecified";
    }
  }

  cmDiagnosticContext CaptureContext() const
  {
    return cmInstallGenerator::CaptureContext(this->Makefile);
  }

  void SetError(std::string const& err) { this->Status.SetError(err); }

  bool MakeFilesFullPath(char const* modeName,
                         std::vector<std::string> const& relFiles,
                         std::vector<std::string>& absFiles);
  bool MakeFilesFullPath(char const* modeName, std::string const& basePath,
                         std::vector<std::string> const& relFiles,
                         std::vector<std::string>& absFiles);

  std::string GetRuntimeDestination(
    cmInstallCommandArguments const* args) const;
  std::string GetArchiveDestination(
    cmInstallCommandArguments const* args) const;
  std::string GetLibraryDestination(
    cmInstallCommandArguments const* args) const;
  std::string GetCxxModulesBmiDestination(
    cmInstallCommandArguments const* args) const;
  std::string GetIncludeDestination(
    cmInstallCommandArguments const* args) const;
  std::string GetDestinationForType(cmInstallCommandArguments const* args,
                                    std::string const& type) const;

  cmExecutionStatus& Status;
  cmMakefile* Makefile;
  std::string DefaultComponentName;
};

std::vector<std::string> const& SelectConfigurations(
  cmInstallCommandArguments const& args,
  std::optional<std::vector<std::string>> const& configurations)
{
  return configurations ? *configurations : args.GetConfigurations();
}

std::unique_ptr<cmInstallTargetGenerator> CreateInstallTargetGenerator(
  cmTarget& target, cmInstallCommandArguments const& args, bool impLib,
  cmDiagnosticContext context, std::string const& destination,
  bool forceOpt = false, bool namelink = false,
  std::optional<std::vector<std::string>> const& configurations = {})
{
  cmInstallGenerator::MessageLevel message =
    cmInstallGenerator::SelectMessageLevel(target.GetMakefile());
  target.SetHaveInstallRule(true);
  std::string const& component =
    namelink ? args.GetNamelinkComponent() : args.GetComponent();
  auto g = std::make_unique<cmInstallTargetGenerator>(
    target.GetName(), destination, impLib, args.GetPermissions(),
    SelectConfigurations(args, configurations), component, message,
    args.GetExcludeFromAll(), args.GetOptional() || forceOpt,
    std::move(context));
  target.AddInstallGenerator(g.get());
  return g;
}

std::unique_ptr<cmInstallTargetGenerator> CreateInstallTargetGenerator(
  cmTarget& target, cmInstallCommandArguments const& args, bool impLib,
  cmDiagnosticContext context, bool forceOpt = false, bool namelink = false,
  std::optional<std::vector<std::string>> const& configurations = {})
{
  return CreateInstallTargetGenerator(target, args, impLib, std::move(context),
                                      args.GetDestination(), forceOpt,
                                      namelink, configurations);
}

std::unique_ptr<cmInstallFilesGenerator> CreateInstallFilesGenerator(
  cmMakefile* mf, std::vector<std::string> const& absFiles,
  cmInstallCommandArguments const& args, bool programs,
  std::string const& destination, std::vector<std::string> const& buildDepends,
  std::optional<std::vector<std::string>> const& configurations = {})
{
  cmInstallGenerator::MessageLevel message =
    cmInstallGenerator::SelectMessageLevel(mf);
  return std::make_unique<cmInstallFilesGenerator>(
    absFiles, destination, programs, args.GetPermissions(),
    SelectConfigurations(args, configurations), args.GetComponent(),
    buildDepends, message, args.GetExcludeFromAll(), args.GetRename(),
    args.GetOptional(), cmInstallGenerator::CaptureContext(mf));
}

std::unique_ptr<cmInstallFileSetGenerator> CreateInstallFileSetGenerator(
  Helper& helper, cmTarget& target,
  cmInstallCommandFileSetArguments const& args,
  std::optional<std::vector<std::string>> const& configurations = {})
{
  cmInstallGenerator::MessageLevel message =
    cmInstallGenerator::SelectMessageLevel(helper.Makefile);
  return std::make_unique<cmInstallFileSetGenerator>(
    target.GetName(), args.GetFileSet(), args.GetDestination(),
    args.GetPermissions(), SelectConfigurations(args, configurations),
    args.GetComponent(), message, args.GetExcludeFromAll(), args.GetOptional(),
    helper.CaptureContext());
}

void AddInstallRuntimeDependenciesGenerator(
  Helper& helper, cmInstallRuntimeDependencySet* runtimeDependencySet,
  cmInstallCommandArguments const& runtimeArgs,
  cmInstallCommandArguments const& libraryArgs,
  cmInstallCommandArguments const& frameworkArgs,
  RuntimeDependenciesArgs runtimeDependenciesArgs, bool& installsRuntime,
  bool& installsLibrary, bool& installsFramework)
{
  bool dllPlatform =
    !helper.Makefile->GetSafeDefinition("CMAKE_IMPORT_LIBRARY_SUFFIX").empty();
  bool apple =
    helper.Makefile->GetSafeDefinition("CMAKE_HOST_SYSTEM_NAME") == "Darwin";
  auto const& runtimeDependenciesArgsRef =
    dllPlatform ? runtimeArgs : libraryArgs;
  std::vector<std::string> configurations =
    runtimeDependenciesArgsRef.GetConfigurations();
  if (apple) {
    std::copy(frameworkArgs.GetConfigurations().begin(),
              frameworkArgs.GetConfigurations().end(),
              std::back_inserter(configurations));
  }

  // Create file(GET_RUNTIME_DEPENDENCIES) generator.
  auto getRuntimeDependenciesGenerator =
    std::make_unique<cmInstallGetRuntimeDependenciesGenerator>(
      runtimeDependencySet, std::move(runtimeDependenciesArgs.Directories),
      std::move(runtimeDependenciesArgs.PreIncludeRegexes),
      std::move(runtimeDependenciesArgs.PreExcludeRegexes),
      std::move(runtimeDependenciesArgs.PostIncludeRegexes),
      std::move(runtimeDependenciesArgs.PostExcludeRegexes),
      std::move(runtimeDependenciesArgs.PostIncludeFiles),
      std::move(runtimeDependenciesArgs.PostExcludeFiles),
      runtimeDependenciesArgsRef.GetComponent(),
      apple ? frameworkArgs.GetComponent() : "", true, "_CMAKE_DEPS",
      "_CMAKE_RPATH", configurations,
      cmInstallGenerator::SelectMessageLevel(helper.Makefile),
      runtimeDependenciesArgsRef.GetExcludeFromAll() &&
        (apple ? frameworkArgs.GetExcludeFromAll() : true),
      helper.Makefile->GetBacktrace(),
      helper.Makefile->GetPolicyStatus(cmPolicies::CMP0207));
  helper.Makefile->AddInstallGenerator(
    std::move(getRuntimeDependenciesGenerator));

  // Create the library dependencies generator.
  auto libraryRuntimeDependenciesGenerator =
    std::make_unique<cmInstallRuntimeDependencySetGenerator>(
      cmInstallRuntimeDependencySetGenerator::DependencyType::Library,
      runtimeDependencySet, std::vector<std::string>{}, true, std::string{},
      true, "_CMAKE_DEPS", "_CMAKE_RPATH", "_CMAKE_TMP",
      dllPlatform ? helper.GetRuntimeDestination(&runtimeArgs)
                  : helper.GetLibraryDestination(&libraryArgs),
      runtimeDependenciesArgsRef.GetConfigurations(),
      runtimeDependenciesArgsRef.GetComponent(),
      runtimeDependenciesArgsRef.GetPermissions(),
      cmInstallGenerator::SelectMessageLevel(helper.Makefile),
      runtimeDependenciesArgsRef.GetExcludeFromAll(), helper.CaptureContext());
  helper.Makefile->AddInstallGenerator(
    std::move(libraryRuntimeDependenciesGenerator));
  if (dllPlatform) {
    installsRuntime = true;
  } else {
    installsLibrary = true;
  }

  if (apple) {
    // Create the framework dependencies generator.
    auto frameworkRuntimeDependenciesGenerator =
      std::make_unique<cmInstallRuntimeDependencySetGenerator>(
        cmInstallRuntimeDependencySetGenerator::DependencyType::Framework,
        runtimeDependencySet, std::vector<std::string>{}, true, std::string{},
        true, "_CMAKE_DEPS", "_CMAKE_RPATH", "_CMAKE_TMP",
        frameworkArgs.GetDestination(), frameworkArgs.GetConfigurations(),
        frameworkArgs.GetComponent(), frameworkArgs.GetPermissions(),
        cmInstallGenerator::SelectMessageLevel(helper.Makefile),
        frameworkArgs.GetExcludeFromAll(), helper.CaptureContext());
    helper.Makefile->AddInstallGenerator(
      std::move(frameworkRuntimeDependenciesGenerator));
    installsFramework = true;
  }
}

std::set<std::string> const allowedTypes{
  "BIN",         "SBIN",       "LIB",      "INCLUDE", "SYSCONF",
  "SHAREDSTATE", "LOCALSTATE", "RUNSTATE", "DATA",    "INFO",
  "LOCALE",      "MAN",        "DOC",      "LIBEXEC",
};

template <typename T>
bool AddBundleExecutable(Helper& helper,
                         cmInstallRuntimeDependencySet* runtimeDependencySet,
                         T&& bundleExecutable)
{
  if (!runtimeDependencySet->AddBundleExecutable(bundleExecutable)) {
    helper.SetError(
      "A runtime dependency set may only have one bundle executable.");
    return false;
  }
  return true;
}

void RegisterInstallComponents(cmMakefile* makefile, InstallContext const& ctx,
                               InstallCategoryFlags const& flags)
{
  cmGlobalGenerator* gg = makefile->GetGlobalGenerator();

  // Tell the global generator about any installation component names
  // specified
  if (flags.Archive) {
    gg->AddInstallComponent(ctx.ArchiveArgs->GetComponent());
  }
  if (flags.Library) {
    gg->AddInstallComponent(ctx.LibraryArgs->GetComponent());
  }
  if (flags.Namelink) {
    gg->AddInstallComponent(ctx.LibraryArgs->GetNamelinkComponent());
  }
  if (flags.Importlink) {
    gg->AddInstallComponent(ctx.ArchiveArgs->GetNamelinkComponent());
  }
  if (flags.Runtime) {
    gg->AddInstallComponent(ctx.RuntimeArgs->GetComponent());
  }
  if (flags.Object) {
    gg->AddInstallComponent(ctx.ObjectArgs->GetComponent());
  }
  if (flags.Framework) {
    gg->AddInstallComponent(ctx.FrameworkArgs->GetComponent());
  }
  if (flags.Bundle) {
    gg->AddInstallComponent(ctx.BundleArgs->GetComponent());
  }
  if (flags.PrivateHeader) {
    gg->AddInstallComponent(ctx.PrivateHeaderArgs->GetComponent());
  }
  if (flags.PublicHeader) {
    gg->AddInstallComponent(ctx.PublicHeaderArgs->GetComponent());
  }
  if (flags.Resource) {
    gg->AddInstallComponent(ctx.ResourceArgs->GetComponent());
  }
  for (std::size_t i = 0; i < ctx.FileSetArgs.size(); ++i) {
    if (flags.FileSet[i]) {
      gg->AddInstallComponent(ctx.FileSetArgs[i].GetComponent());
    }
  }
  if (flags.CxxModuleBmi) {
    gg->AddInstallComponent(ctx.CxxModuleBmiArgs->GetComponent());
  }
}

bool CreateInstallGeneratorsForTarget(
  Helper& helper, cmTarget& target, InstallContext const& ctx,
  InstallCategoryFlags& flags, std::string& error,
  std::optional<std::vector<std::string>> configurations = {},
  RuntimeOnly runtimeOnly = RuntimeOnly::No)
{
  cmInstallCommandArguments const& archiveArgs = *ctx.ArchiveArgs;
  cmInstallCommandArguments const& libraryArgs = *ctx.LibraryArgs;
  cmInstallCommandArguments const& runtimeArgs = *ctx.RuntimeArgs;
  cmInstallCommandArguments const& objectArgs = *ctx.ObjectArgs;
  cmInstallCommandArguments const& frameworkArgs = *ctx.FrameworkArgs;
  cmInstallCommandArguments const& bundleArgs = *ctx.BundleArgs;
  cmInstallCommandArguments const& privateHeaderArgs = *ctx.PrivateHeaderArgs;
  cmInstallCommandArguments const& publicHeaderArgs = *ctx.PublicHeaderArgs;
  cmInstallCommandArguments const& resourceArgs = *ctx.ResourceArgs;
  cmInstallCommandArguments const& cxxModuleBmiArgs = *ctx.CxxModuleBmiArgs;
  cmInstallCommandIncludesArgument const& includesArgs = ctx.IncludesArgs;
  std::vector<cmInstallCommandFileSetArguments> const& fileSetArgs =
    ctx.FileSetArgs;
  cmInstallTargetGenerator::NamelinkModeType const namelinkMode =
    ctx.NamelinkMode;
  cmInstallTargetGenerator::NamelinkModeType const importlinkMode =
    ctx.ImportlinkMode;
  std::string const& exports = ctx.Exports;
  cmInstallRuntimeDependencySet* runtimeDependencySet =
    ctx.RuntimeDependencySet;

  auto fail = [&](std::string const& msg) -> bool {
    error = msg;
    helper.SetError(msg);
    return false;
  };

  std::unique_ptr<cmInstallTargetGenerator> archiveGenerator;
  std::unique_ptr<cmInstallTargetGenerator> libraryGenerator;
  std::unique_ptr<cmInstallTargetGenerator> namelinkGenerator;
  std::unique_ptr<cmInstallTargetGenerator> importlinkGenerator;
  std::unique_ptr<cmInstallTargetGenerator> runtimeGenerator;
  std::unique_ptr<cmInstallTargetGenerator> objectGenerator;
  std::unique_ptr<cmInstallTargetGenerator> frameworkGenerator;
  std::unique_ptr<cmInstallTargetGenerator> bundleGenerator;
  std::unique_ptr<cmInstallFilesGenerator> privateHeaderGenerator;
  std::unique_ptr<cmInstallFilesGenerator> publicHeaderGenerator;
  std::unique_ptr<cmInstallFilesGenerator> resourceGenerator;
  std::vector<std::unique_ptr<cmInstallFileSetGenerator>> fileSetGenerators;
  std::unique_ptr<cmInstallCxxModuleBmiGenerator> cxxModuleBmiGenerator;

  // Avoid selecting default destinations for PUBLIC_HEADER and
  // PRIVATE_HEADER if any artifacts are specified.
  bool artifactsSpecified = false;

  // Track whether this is a namelink-only rule.
  bool namelinkOnly = false;

  auto addTargetExport = [&]() -> bool {
    // Add this install rule to an export if one was specified.
    if (!exports.empty()) {
      auto interfaceFileSets = target.GetAllInterfaceFileSets();
      if (std::any_of(
            interfaceFileSets.begin(), interfaceFileSets.end(),
            [&](std::string const& name) -> bool {
              return !std::any_of(
                fileSetArgs.begin(), fileSetArgs.end(),
                [&](cmInstallCommandFileSetArguments const& fileSetArg)
                  -> bool { return fileSetArg.GetFileSet() == name; });
            })) {
        return fail(cmStrCat("TARGETS target "_s, target.GetName(),
                             " is exported but not all of its interface "
                             "file sets are installed"_s));
      }

      auto te = std::make_unique<cmTargetExport>();
      te->TargetName = target.GetName();
      te->ArchiveGenerator = archiveGenerator.get();
      te->BundleGenerator = bundleGenerator.get();
      te->FrameworkGenerator = frameworkGenerator.get();
      te->HeaderGenerator = publicHeaderGenerator.get();
      te->LibraryGenerator = libraryGenerator.get();
      te->RuntimeGenerator = runtimeGenerator.get();
      te->ObjectsGenerator = objectGenerator.get();
      for (auto const& gen : fileSetGenerators) {
        te->FileSetGenerators[gen->GetFileSetName()] = gen.get();
      }
      te->CxxModuleBmiGenerator = cxxModuleBmiGenerator.get();
      target.AddInstallIncludeDirectories(
        *te, cmMakeRange(includesArgs.GetIncludeDirs()));
      te->NamelinkOnly = namelinkOnly;
      helper.Makefile->GetGlobalGenerator()
        ->GetExportSets()[exports]
        .AddTargetExport(std::move(te));
    }
    return true;
  };

  switch (target.GetType()) {
    case cm::TargetType::SHARED_LIBRARY: {
      // Shared libraries are handled differently on DLL and non-DLL
      // platforms.  All windows platforms are DLL platforms including
      // cygwin.  Currently no other platform is a DLL platform.
      if (target.IsDLLPlatform()) {
        // When in namelink only mode skip all libraries on Windows.
        if (runtimeOnly == RuntimeOnly::No &&
            namelinkMode == cmInstallTargetGenerator::NamelinkModeOnly) {
          namelinkOnly = true;
          return addTargetExport();
        }

        // This is a DLL platform.
        if (runtimeOnly == RuntimeOnly::No &&
            !archiveArgs.GetDestination().empty()) {
          // The import library uses the ARCHIVE properties.
          archiveGenerator = CreateInstallTargetGenerator(
            target, archiveArgs, true, helper.CaptureContext(), false, false,
            configurations);
          artifactsSpecified = true;
        }
        if (runtimeOnly == RuntimeOnly::Yes ||
            !runtimeArgs.GetDestination().empty()) {
          // The DLL uses the RUNTIME properties.
          runtimeGenerator = CreateInstallTargetGenerator(
            target, runtimeArgs, false, helper.CaptureContext(),
            helper.GetRuntimeDestination(&runtimeArgs), false, false,
            configurations);
          artifactsSpecified = true;
        }
        if (runtimeOnly == RuntimeOnly::No && !archiveGenerator &&
            !runtimeGenerator) {
          archiveGenerator = CreateInstallTargetGenerator(
            target, archiveArgs, true, helper.CaptureContext(),
            helper.GetArchiveDestination(nullptr), false, false,
            configurations);
          runtimeGenerator = CreateInstallTargetGenerator(
            target, runtimeArgs, false, helper.CaptureContext(),
            helper.GetRuntimeDestination(nullptr), false, false,
            configurations);
        }
        if (runtimeDependencySet && runtimeGenerator) {
          runtimeDependencySet->AddLibrary(runtimeGenerator.get());
        }
      } else {
        // This is a non-DLL platform.
        // If it is marked with FRAMEWORK property use the FRAMEWORK set of
        // INSTALL properties. Otherwise, use the LIBRARY properties.
        if (target.IsFrameworkOnApple()) {
          // When in namelink only mode skip frameworks.
          if (runtimeOnly == RuntimeOnly::No &&
              namelinkMode == cmInstallTargetGenerator::NamelinkModeOnly) {
            namelinkOnly = true;
            return addTargetExport();
          }

          // Use the FRAMEWORK properties.
          if (!frameworkArgs.GetDestination().empty()) {
            frameworkGenerator = CreateInstallTargetGenerator(
              target, frameworkArgs, false, helper.CaptureContext(), false,
              false, configurations);
          } else {
            return fail(
              cmStrCat("TARGETS given no FRAMEWORK DESTINATION for shared "
                       "library FRAMEWORK target \""_s,
                       target.GetName(), "\"."_s));
          }
        } else {
          // The shared library uses the LIBRARY properties.
          if (!libraryArgs.GetDestination().empty()) {
            artifactsSpecified = true;
          }
          if (runtimeOnly == RuntimeOnly::Yes ||
              namelinkMode != cmInstallTargetGenerator::NamelinkModeOnly) {
            libraryGenerator = CreateInstallTargetGenerator(
              target, libraryArgs, false, helper.CaptureContext(),
              helper.GetLibraryDestination(&libraryArgs), false, false,
              configurations);
            libraryGenerator->SetNamelinkMode(
              cmInstallTargetGenerator::NamelinkModeSkip);
          }
          if (runtimeOnly == RuntimeOnly::No &&
              namelinkMode != cmInstallTargetGenerator::NamelinkModeSkip) {
            namelinkGenerator = CreateInstallTargetGenerator(
              target, libraryArgs, false, helper.CaptureContext(),
              helper.GetLibraryDestination(&libraryArgs), false, true,
              configurations);
            namelinkGenerator->SetNamelinkMode(
              cmInstallTargetGenerator::NamelinkModeOnly);
          }
          namelinkOnly = runtimeOnly == RuntimeOnly::No &&
            (namelinkMode == cmInstallTargetGenerator::NamelinkModeOnly);

          if (runtimeOnly == RuntimeOnly::No &&
              target.GetMakefile()->PlatformSupportsAppleTextStubs() &&
              target.IsSharedLibraryWithExports()) {
            // Apple .tbd files use the ARCHIVE properties
            if (!archiveArgs.GetDestination().empty()) {
              artifactsSpecified = true;
            }
            if (importlinkMode != cmInstallTargetGenerator::NamelinkModeOnly) {
              archiveGenerator = CreateInstallTargetGenerator(
                target, archiveArgs, true, helper.CaptureContext(),
                helper.GetLibraryDestination(&archiveArgs), false, false,
                configurations);
              archiveGenerator->SetImportlinkMode(
                cmInstallTargetGenerator::NamelinkModeSkip);
            }
            if (importlinkMode != cmInstallTargetGenerator::NamelinkModeSkip) {
              importlinkGenerator = CreateInstallTargetGenerator(
                target, archiveArgs, true, helper.CaptureContext(),
                helper.GetLibraryDestination(&archiveArgs), false, true,
                configurations);
              importlinkGenerator->SetImportlinkMode(
                cmInstallTargetGenerator::NamelinkModeOnly);
            }
            namelinkOnly =
              (importlinkMode == cmInstallTargetGenerator::NamelinkModeOnly);
          }
        }
        if (runtimeDependencySet && libraryGenerator) {
          runtimeDependencySet->AddLibrary(libraryGenerator.get());
        }
      }
    } break;
    case cm::TargetType::STATIC_LIBRARY: {
      if (runtimeOnly == RuntimeOnly::Yes) {
        break;
      }
      // If it is marked with FRAMEWORK property use the FRAMEWORK set of
      // INSTALL properties. Otherwise, use the LIBRARY properties.
      if (target.IsFrameworkOnApple()) {
        // When in namelink only mode skip frameworks.
        if (namelinkMode == cmInstallTargetGenerator::NamelinkModeOnly) {
          namelinkOnly = true;
          return addTargetExport();
        }

        // Use the FRAMEWORK properties.
        if (!frameworkArgs.GetDestination().empty()) {
          frameworkGenerator = CreateInstallTargetGenerator(
            target, frameworkArgs, false, helper.CaptureContext(), false,
            false, configurations);
        } else {
          return fail(
            cmStrCat("TARGETS given no FRAMEWORK DESTINATION for static "
                     "library FRAMEWORK target \""_s,
                     target.GetName(), "\"."_s));
        }
      } else {
        // Static libraries use ARCHIVE properties.
        if (!archiveArgs.GetDestination().empty()) {
          artifactsSpecified = true;
        }
        archiveGenerator = CreateInstallTargetGenerator(
          target, archiveArgs, false, helper.CaptureContext(),
          helper.GetArchiveDestination(&archiveArgs), false, false,
          configurations);
      }
    } break;
    case cm::TargetType::MODULE_LIBRARY: {
      // Modules use LIBRARY properties.
      std::string moduleDest;
      if (!libraryArgs.GetDestination().empty()) {
        moduleDest = libraryArgs.GetDestination();
      } else if (target.IsDLLPlatform()) {
        moduleDest = helper.GetRuntimeDestination(nullptr);
      } else {
        moduleDest = helper.GetLibraryDestination(nullptr);
      }

      libraryGenerator = CreateInstallTargetGenerator(
        target, libraryArgs, false, helper.CaptureContext(), moduleDest, false,
        false, configurations);

      libraryGenerator->SetNamelinkMode(
        runtimeOnly == RuntimeOnly::Yes
          ? cmInstallTargetGenerator::NamelinkModeNone
          : namelinkMode);
      namelinkOnly = runtimeOnly == RuntimeOnly::No &&
        (namelinkMode == cmInstallTargetGenerator::NamelinkModeOnly);
      if (runtimeDependencySet) {
        runtimeDependencySet->AddModule(libraryGenerator.get());
      }
    } break;
    case cm::TargetType::OBJECT_LIBRARY: {
      if (runtimeOnly == RuntimeOnly::Yes) {
        break;
      }
      // Objects use OBJECT properties.
      if (!objectArgs.GetDestination().empty()) {
        // Verify that we know where the objects are to install them.
        std::string reason;
        if (!target.HasKnownObjectFileLocation(&reason)) {
          return fail(
            cmStrCat("TARGETS given OBJECT library \""_s, target.GetName(),
                     "\" whose objects may not be installed"_s, reason, '.'));
        }

        objectGenerator = CreateInstallTargetGenerator(
          target, objectArgs, false, helper.CaptureContext(), false, false,
          configurations);
      } else {
        // Installing an OBJECT library without a destination transforms
        // it to an INTERFACE library.  It installs no files but can be
        // exported.
      }
    } break;
    case cm::TargetType::EXECUTABLE: {
      if (runtimeOnly == RuntimeOnly::Yes) {
        break;
      }
      if (target.IsAppBundleOnApple()) {
        // Application bundles use the BUNDLE properties.
        if (!bundleArgs.GetDestination().empty()) {
          bundleGenerator = CreateInstallTargetGenerator(
            target, bundleArgs, false, helper.CaptureContext(), false, false,
            configurations);
        }
        if (!bundleGenerator) {
          return fail(cmStrCat("TARGETS given no BUNDLE DESTINATION for "
                               "MACOSX_BUNDLE executable target \""_s,
                               target.GetName(), "\"."_s));
        }
        if (runtimeDependencySet) {
          if (!AddBundleExecutable(helper, runtimeDependencySet,
                                   bundleGenerator.get())) {
            error = helper.Status.GetError();
            return false;
          }
        }
      } else {
        // Executables use the RUNTIME properties.
        if (!runtimeArgs.GetDestination().empty()) {
          artifactsSpecified = true;
        }
        runtimeGenerator = CreateInstallTargetGenerator(
          target, runtimeArgs, false, helper.CaptureContext(),
          helper.GetRuntimeDestination(&runtimeArgs), false, false,
          configurations);
        if (runtimeDependencySet) {
          runtimeDependencySet->AddExecutable(runtimeGenerator.get());
        }
      }

      // On DLL platforms an executable may also have an import
      // library.  Install it to the archive destination if it
      // exists.
      if ((target.IsDLLPlatform() || target.IsAIX()) &&
          !archiveArgs.GetDestination().empty() &&
          target.IsExecutableWithExports()) {
        // The import library uses the ARCHIVE properties.
        artifactsSpecified = true;
        archiveGenerator = CreateInstallTargetGenerator(
          target, archiveArgs, true, helper.CaptureContext(), true, false,
          configurations);
      }
    } break;
    case cm::TargetType::INTERFACE_LIBRARY:
      // Nothing to do. An INTERFACE_LIBRARY can be installed, but the
      // only effect of that is to make it exportable. It installs no
      // other files itself.
    default:
      // This should never happen due to the above type check.
      // Ignore the case.
      break;
  }

  // These well-known sets of files are installed *automatically* for
  // FRAMEWORK SHARED library targets on the Mac as part of installing the
  // FRAMEWORK.  For other target types or on other platforms, they are not
  // installed automatically and so we need to create install files
  // generators for them.
  bool createInstallGeneratorsForTargetFileSets =
    runtimeOnly == RuntimeOnly::No;

  if (target.IsFrameworkOnApple()) {
    createInstallGeneratorsForTargetFileSets = false;
  }

  if (createInstallGeneratorsForTargetFileSets && !namelinkOnly) {
    cmValue files = target.GetProperty("PRIVATE_HEADER");
    if (cmNonempty(files)) {
      cmList relFiles{ *files };
      std::vector<std::string> absFiles;
      if (!helper.MakeFilesFullPath("PRIVATE_HEADER", relFiles, absFiles)) {
        error = helper.Status.GetError();
        return false;
      }

      // Create the files install generator.
      if (!artifactsSpecified || !privateHeaderArgs.GetDestination().empty()) {
        privateHeaderGenerator = CreateInstallFilesGenerator(
          helper.Makefile, absFiles, privateHeaderArgs, false,
          helper.GetIncludeDestination(&privateHeaderArgs),
          std::vector<std::string>(), configurations);
        privateHeaderGenerator->SetOwningTarget(target.GetName());
      } else {
        helper.Makefile->IssueDiagnostic(
          cmDiagnostics::CMD_AUTHOR,
          cmStrCat("Target "_s, target.GetName(),
                   " has PRIVATE_HEADER files"
                   " but no PRIVATE_HEADER DESTINATION."_s));
      }
    }

    files = target.GetProperty("PUBLIC_HEADER");
    if (cmNonempty(files)) {
      cmList relFiles{ *files };
      std::vector<std::string> absFiles;
      if (!helper.MakeFilesFullPath("PUBLIC_HEADER", relFiles, absFiles)) {
        error = helper.Status.GetError();
        return false;
      }

      // Create the files install generator.
      if (!artifactsSpecified || !publicHeaderArgs.GetDestination().empty()) {
        publicHeaderGenerator = CreateInstallFilesGenerator(
          helper.Makefile, absFiles, publicHeaderArgs, false,
          helper.GetIncludeDestination(&publicHeaderArgs),
          std::vector<std::string>(), configurations);
        publicHeaderGenerator->SetOwningTarget(target.GetName());
      } else {
        helper.Makefile->IssueDiagnostic(
          cmDiagnostics::CMD_AUTHOR,
          cmStrCat("Target "_s, target.GetName(),
                   " has PUBLIC_HEADER files"
                   " but no PUBLIC_HEADER DESTINATION."_s));
      }
    }

    files = target.GetProperty("RESOURCE");
    if (cmNonempty(files)) {
      cmList relFiles{ *files };
      std::vector<std::string> absFiles;
      if (!helper.MakeFilesFullPath("RESOURCE", relFiles, absFiles)) {
        error = helper.Status.GetError();
        return false;
      }

      // Create the files install generator.
      if (!resourceArgs.GetDestination().empty()) {
        resourceGenerator = CreateInstallFilesGenerator(
          helper.Makefile, absFiles, resourceArgs, false,
          resourceArgs.GetDestination(), std::vector<std::string>(),
          configurations);
        resourceGenerator->SetOwningTarget(target.GetName());
      } else if (!target.IsAppBundleOnApple()) {
        helper.Makefile->IssueDiagnostic(
          cmDiagnostics::CMD_AUTHOR,
          cmStrCat("Target "_s, target.GetName(),
                   " has RESOURCE files but no RESOURCE DESTINATION."_s));
      }
    }
  }

  if (runtimeOnly == RuntimeOnly::No && !namelinkOnly) {
    for (std::size_t i = 0; i < fileSetArgs.size(); i++) {
      fileSetGenerators.push_back(CreateInstallFileSetGenerator(
        helper, target, fileSetArgs[i], configurations));
      flags.FileSet[i] = true;
    }
  }

  if (runtimeOnly == RuntimeOnly::No &&
      !cxxModuleBmiArgs.GetDestination().empty()) {
    cxxModuleBmiGenerator = std::make_unique<cmInstallCxxModuleBmiGenerator>(
      target.GetName(), helper.GetCxxModulesBmiDestination(&cxxModuleBmiArgs),
      cxxModuleBmiArgs.GetPermissions(),
      SelectConfigurations(cxxModuleBmiArgs, configurations),
      cxxModuleBmiArgs.GetComponent(),
      cmInstallGenerator::SelectMessageLevel(target.GetMakefile()),
      cxxModuleBmiArgs.GetExcludeFromAll(), cxxModuleBmiArgs.GetOptional(),
      helper.CaptureContext());
    target.SetHaveInstallRule(true);
  }

  // Add this install rule to an export if one was specified.
  // Transitive runtime artifacts from RUNTIME_DEPENDENCY_TARGETS are
  // included; skip if this call created no runtime install generators.
  bool const hasRuntimeArtifact = libraryGenerator || runtimeGenerator ||
    frameworkGenerator || bundleGenerator;
  if ((runtimeOnly == RuntimeOnly::No || hasRuntimeArtifact) &&
      !addTargetExport()) {
    return false;
  }

  // Keep track of whether we're installing anything in each category
  flags.Archive = flags.Archive || archiveGenerator;
  flags.Library = flags.Library || libraryGenerator;
  flags.Namelink = flags.Namelink || namelinkGenerator;
  flags.Importlink = flags.Importlink || importlinkGenerator;
  flags.Runtime = flags.Runtime || runtimeGenerator;
  flags.Object = flags.Object || objectGenerator;
  flags.Framework = flags.Framework || frameworkGenerator;
  flags.Bundle = flags.Bundle || bundleGenerator;
  flags.PrivateHeader = flags.PrivateHeader || privateHeaderGenerator;
  flags.PublicHeader = flags.PublicHeader || publicHeaderGenerator;
  flags.Resource = flags.Resource || resourceGenerator;
  flags.CxxModuleBmi = flags.CxxModuleBmi || cxxModuleBmiGenerator;

  helper.Makefile->AddInstallGenerator(std::move(archiveGenerator));
  helper.Makefile->AddInstallGenerator(std::move(libraryGenerator));
  helper.Makefile->AddInstallGenerator(std::move(namelinkGenerator));
  helper.Makefile->AddInstallGenerator(std::move(importlinkGenerator));
  helper.Makefile->AddInstallGenerator(std::move(runtimeGenerator));
  helper.Makefile->AddInstallGenerator(std::move(objectGenerator));
  helper.Makefile->AddInstallGenerator(std::move(frameworkGenerator));
  helper.Makefile->AddInstallGenerator(std::move(bundleGenerator));
  helper.Makefile->AddInstallGenerator(std::move(privateHeaderGenerator));
  helper.Makefile->AddInstallGenerator(std::move(publicHeaderGenerator));
  helper.Makefile->AddInstallGenerator(std::move(resourceGenerator));
  for (auto& gen : fileSetGenerators) {
    helper.Makefile->AddInstallGenerator(std::move(gen));
  }
  helper.Makefile->AddInstallGenerator(std::move(cxxModuleBmiGenerator));
  return true;
}

bool InstallTargetsGroupedByConfig(
  Helper& helper, InstallContext const& ctx, InstallCategoryFlags& flags,
  cmLocalGenerator& lg,
  std::map<std::string, std::set<cmTarget*>> const& byConfig,
  std::vector<std::string> const& configs)
{
  std::map<cmTarget*, std::size_t> hits;
  for (std::pair<std::string const, std::set<cmTarget*>> const& e : byConfig) {
    for (cmTarget* t : e.second) {
      ++hits[t];
    }
  }
  std::set<cmTarget*> common;
  std::size_t const n = configs.size();
  for (std::pair<cmTarget* const, std::size_t> const& h : hits) {
    if (h.second == n) {
      common.insert(h.first);
    }
  }

  auto installDep =
    [&](cmTarget& dep,
        std::optional<std::vector<std::string>> configurations) -> bool {
    std::string error;
    if (!CreateInstallGeneratorsForTarget(helper, dep, ctx, flags, error,
                                          configurations, RuntimeOnly::Yes)) {
      lg.IssueMessage(MessageType::FATAL_ERROR, error);
      return false;
    }
    return true;
  };

  for (cmTarget* dep : common) {
    if (!installDep(*dep, std::nullopt)) {
      return false;
    }
  }

  std::map<cmTarget*, std::vector<std::string>> configSpecific;
  for (std::string const& config : configs) {
    auto it = byConfig.find(config);
    if (it == byConfig.end()) {
      continue;
    }
    for (cmTarget* dep : it->second) {
      if (!cm::contains(common, dep)) {
        configSpecific[dep].push_back(config);
      }
    }
  }
  return std::all_of(
    configSpecific.begin(), configSpecific.end(),
    [&](std::pair<cmTarget* const, std::vector<std::string>> const& e) {
      return installDep(*e.first, e.second);
    });
}

void CheckAbsoluteDestination(Helper& helper, std::string const& destination)
{
  // Check for an absolute destination.
  if (cmGeneratorExpression::Find(destination) == std::string::npos &&
      cmSystemTools::FileIsFullPath(destination)) {
    helper.Makefile->IssueDiagnostic(
      cmDiagnostics::CMD_INSTALL_ABSOLUTE_DESTINATION,
      cmStrCat("INSTALL command given absolute DESTINATION path:\n  "_s,
               destination));
  }
}

bool HandleScriptMode(std::vector<std::string> const& args,
                      cmExecutionStatus& status)
{
  struct Arguments : ArgumentParser::ParseResult
  {
    struct Script
    {
      std::string Value;
      bool IsCode;
    };

    ArgumentParser::Continue AddScript(std::string_view keyword,
                                       std::string_view value)
    {
      this->Scripts.push_back({ std::string(value), keyword == "CODE"_s });
      return ArgumentParser::Continue::No;
    }

    std::vector<Script> Scripts;
    std::optional<ArgumentParser::Maybe<std::string>> Component;
    ArgumentParser::MaybeEmpty<std::vector<std::string>> BuildDepends;
    bool ExcludeFromAll = false;
    bool AllComponents = false;
  };

  static auto const parser =
    cmArgumentParser<Arguments>{}
      .Bind("SCRIPT"_s, &Arguments::AddScript)
      .Bind("CODE"_s, &Arguments::AddScript)
      .Bind("COMPONENT"_s, &Arguments::Component)
      .Bind("EXCLUDE_FROM_ALL"_s, &Arguments::ExcludeFromAll)
      .Bind("BUILD_DEPENDS"_s, &Arguments::BuildDepends)
      .Bind("ALL_COMPONENTS"_s, &Arguments::AllComponents);

  std::vector<std::string> unknownArgs;
  Arguments arguments = parser.Parse(args, &unknownArgs);
  if (!arguments.Check(args[0], &unknownArgs, status)) {
    return false;
  }

  if (arguments.AllComponents && arguments.Component.has_value()) {
    status.SetError("ALL_COMPONENTS and COMPONENT are mutually exclusive");
    return false;
  }

  Helper helper(status);
  std::string const component = arguments.Component.has_value()
    ? *arguments.Component
    : helper.DefaultComponentName;

  for (Arguments::Script& script : arguments.Scripts) {
    if (!script.IsCode &&
        !cmHasLiteralPrefix(script.Value, "$<INSTALL_PREFIX>")) {
      if (!cmSystemTools::FileIsFullPath(script.Value)) {
        script.Value = cmStrCat(helper.Makefile->GetCurrentSourceDirectory(),
                                '/', script.Value);
      }
      if (cmSystemTools::FileIsDirectory(script.Value)) {
        status.SetError("given a directory as value of SCRIPT argument.");
        return false;
      }
    }
  }

  for (Arguments::Script& script : arguments.Scripts) {
    helper.Makefile->AddInstallGenerator(
      std::make_unique<cmInstallScriptGenerator>(
        std::move(script.Value), script.IsCode, component,
        arguments.ExcludeFromAll, arguments.AllComponents,
        arguments.BuildDepends, helper.Makefile->GetBacktrace()));
  }

  // Tell the global generator about any installation component names
  // specified.
  helper.Makefile->GetGlobalGenerator()->AddInstallComponent(component);

  return true;
}

bool HandleTargetsMode(std::vector<std::string> const& args,
                       cmExecutionStatus& status)
{
  Helper helper(status);

  // This is the TARGETS mode.
  std::vector<cmTarget*> targets;

  struct ArgVectors
  {
    ArgumentParser::MaybeEmpty<std::vector<std::string>> Archive;
    ArgumentParser::MaybeEmpty<std::vector<std::string>> Library;
    ArgumentParser::MaybeEmpty<std::vector<std::string>> Runtime;
    ArgumentParser::MaybeEmpty<std::vector<std::string>> Object;
    ArgumentParser::MaybeEmpty<std::vector<std::string>> Framework;
    ArgumentParser::MaybeEmpty<std::vector<std::string>> Bundle;
    ArgumentParser::MaybeEmpty<std::vector<std::string>> Includes;
    ArgumentParser::MaybeEmpty<std::vector<std::string>> PrivateHeader;
    ArgumentParser::MaybeEmpty<std::vector<std::string>> PublicHeader;
    ArgumentParser::MaybeEmpty<std::vector<std::string>> Resource;
    ArgumentParser::MaybeEmpty<std::vector<std::string>> CxxModulesBmi;
    ArgumentParser::MaybeEmpty<std::vector<std::vector<std::string>>> FileSets;
  };

  static auto const argHelper =
    cmArgumentParser<ArgVectors>{}
      .Bind("ARCHIVE"_s, &ArgVectors::Archive)
      .Bind("LIBRARY"_s, &ArgVectors::Library)
      .Bind("RUNTIME"_s, &ArgVectors::Runtime)
      .Bind("OBJECTS"_s, &ArgVectors::Object)
      .Bind("FRAMEWORK"_s, &ArgVectors::Framework)
      .Bind("BUNDLE"_s, &ArgVectors::Bundle)
      .Bind("INCLUDES"_s, &ArgVectors::Includes)
      .Bind("PRIVATE_HEADER"_s, &ArgVectors::PrivateHeader)
      .Bind("PUBLIC_HEADER"_s, &ArgVectors::PublicHeader)
      .Bind("RESOURCE"_s, &ArgVectors::Resource)
      .Bind("FILE_SET"_s, &ArgVectors::FileSets)
      .Bind("CXX_MODULES_BMI"_s, &ArgVectors::CxxModulesBmi);

  std::vector<std::string> genericArgVector;
  ArgVectors const argVectors = argHelper.Parse(args, &genericArgVector);

  // now parse the generic args (i.e. the ones not specialized on LIBRARY/
  // ARCHIVE, RUNTIME etc. (see above)
  // These generic args also contain the targets and the export stuff
  ArgumentParser::MaybeEmpty<std::vector<std::string>> targetList;
  std::string exports;
  std::optional<ArgumentParser::MaybeEmpty<std::vector<std::string>>>
    runtimeDependenciesArgVector;
  std::string runtimeDependencySetArg;
  bool installTransitiveDependencies = false;
  std::vector<std::string> unknownArgs;
  cmInstallCommandArguments genericArgs(helper.DefaultComponentName,
                                        *helper.Makefile);
  genericArgs.Bind("TARGETS"_s, targetList);
  genericArgs.Bind("EXPORT"_s, exports);
  genericArgs.Bind("RUNTIME_DEPENDENCIES"_s, runtimeDependenciesArgVector);
  genericArgs.Bind("RUNTIME_DEPENDENCY_SET"_s, runtimeDependencySetArg);
  genericArgs.Bind("RUNTIME_DEPENDENCY_TARGETS"_s,
                   installTransitiveDependencies);
  genericArgs.Parse(genericArgVector, &unknownArgs);
  bool success = genericArgs.Finalize();

  RuntimeDependenciesArgs runtimeDependenciesArgs =
    runtimeDependenciesArgVector
    ? RuntimeDependenciesArgHelper.Parse(*runtimeDependenciesArgVector,
                                         &unknownArgs)
    : RuntimeDependenciesArgs();

  cmInstallCommandArguments archiveArgs(helper.DefaultComponentName,
                                        *helper.Makefile);
  cmInstallCommandArguments libraryArgs(helper.DefaultComponentName,
                                        *helper.Makefile);
  cmInstallCommandArguments runtimeArgs(helper.DefaultComponentName,
                                        *helper.Makefile);
  cmInstallCommandArguments objectArgs(helper.DefaultComponentName,
                                       *helper.Makefile);
  cmInstallCommandArguments frameworkArgs(helper.DefaultComponentName,
                                          *helper.Makefile);
  cmInstallCommandArguments bundleArgs(helper.DefaultComponentName,
                                       *helper.Makefile);
  cmInstallCommandArguments privateHeaderArgs(helper.DefaultComponentName,
                                              *helper.Makefile);
  cmInstallCommandArguments publicHeaderArgs(helper.DefaultComponentName,
                                             *helper.Makefile);
  cmInstallCommandArguments resourceArgs(helper.DefaultComponentName,
                                         *helper.Makefile);
  cmInstallCommandIncludesArgument includesArgs;
  std::vector<cmInstallCommandFileSetArguments> fileSetArgs(
    argVectors.FileSets.size(),
    { cmInstallCommandFileSetArguments(helper.DefaultComponentName,
                                       *helper.Makefile) });
  cmInstallCommandArguments cxxModuleBmiArgs(helper.DefaultComponentName,
                                             *helper.Makefile);

  // now parse the args for specific parts of the target (e.g. LIBRARY,
  // RUNTIME, ARCHIVE etc.
  archiveArgs.Parse(argVectors.Archive, &unknownArgs);
  libraryArgs.Parse(argVectors.Library, &unknownArgs);
  runtimeArgs.Parse(argVectors.Runtime, &unknownArgs);
  objectArgs.Parse(argVectors.Object, &unknownArgs);
  frameworkArgs.Parse(argVectors.Framework, &unknownArgs);
  bundleArgs.Parse(argVectors.Bundle, &unknownArgs);
  privateHeaderArgs.Parse(argVectors.PrivateHeader, &unknownArgs);
  publicHeaderArgs.Parse(argVectors.PublicHeader, &unknownArgs);
  resourceArgs.Parse(argVectors.Resource, &unknownArgs);
  includesArgs.Parse(&argVectors.Includes, &unknownArgs);
  cxxModuleBmiArgs.Parse(argVectors.CxxModulesBmi, &unknownArgs);
  for (std::size_t i = 0; i < argVectors.FileSets.size(); i++) {
    // We have to create a separate object for the parsing because
    // cmArgumentParser<void>::Bind() binds to a specific address, but the
    // objects in the vector can move around. So we parse in an object with a
    // fixed address and then copy the data into the vector.
    cmInstallCommandFileSetArguments fileSetArg(helper.DefaultComponentName,
                                                *helper.Makefile);
    fileSetArg.Parse(argVectors.FileSets[i], &unknownArgs);
    fileSetArgs[i] = std::move(fileSetArg);
  }

  if (!unknownArgs.empty()) {
    // Unknown argument.
    status.SetError(cmStrCat("TARGETS given unknown argument \""_s,
                             unknownArgs[0], "\"."_s));
    return false;
  }

  // apply generic args
  archiveArgs.SetGenericArguments(&genericArgs);
  libraryArgs.SetGenericArguments(&genericArgs);
  runtimeArgs.SetGenericArguments(&genericArgs);
  objectArgs.SetGenericArguments(&genericArgs);
  frameworkArgs.SetGenericArguments(&genericArgs);
  bundleArgs.SetGenericArguments(&genericArgs);
  privateHeaderArgs.SetGenericArguments(&genericArgs);
  publicHeaderArgs.SetGenericArguments(&genericArgs);
  resourceArgs.SetGenericArguments(&genericArgs);
  for (auto& fileSetArg : fileSetArgs) {
    fileSetArg.SetGenericArguments(&genericArgs);
  }
  cxxModuleBmiArgs.SetGenericArguments(&genericArgs);

  success = success && archiveArgs.Finalize();
  success = success && libraryArgs.Finalize();
  success = success && runtimeArgs.Finalize();
  success = success && objectArgs.Finalize();
  success = success && frameworkArgs.Finalize();
  success = success && bundleArgs.Finalize();
  success = success && privateHeaderArgs.Finalize();
  success = success && publicHeaderArgs.Finalize();
  success = success && resourceArgs.Finalize();
  success = success && cxxModuleBmiArgs.Finalize();
  for (auto& fileSetArg : fileSetArgs) {
    success = success && fileSetArg.Finalize();
  }

  if (!success) {
    return false;
  }

  // Enforce argument rules too complex to specify for the
  // general-purpose parser.
  if (runtimeArgs.GetNamelinkOnly() || objectArgs.GetNamelinkOnly() ||
      frameworkArgs.GetNamelinkOnly() || bundleArgs.GetNamelinkOnly() ||
      privateHeaderArgs.GetNamelinkOnly() ||
      publicHeaderArgs.GetNamelinkOnly() || resourceArgs.GetNamelinkOnly() ||
      std::any_of(fileSetArgs.begin(), fileSetArgs.end(),
                  [](cmInstallCommandFileSetArguments const& fileSetArg)
                    -> bool { return fileSetArg.GetNamelinkOnly(); }) ||
      cxxModuleBmiArgs.GetNamelinkOnly()) {
    status.SetError(
      "TARGETS given NAMELINK_ONLY option not in LIBRARY or ARCHIVE group.  "
      "The NAMELINK_ONLY option may be specified only following LIBRARY or "
      "ARCHIVE.");
    return false;
  }
  if (runtimeArgs.GetNamelinkSkip() || objectArgs.GetNamelinkSkip() ||
      frameworkArgs.GetNamelinkSkip() || bundleArgs.GetNamelinkSkip() ||
      privateHeaderArgs.GetNamelinkSkip() ||
      publicHeaderArgs.GetNamelinkSkip() || resourceArgs.GetNamelinkSkip() ||
      std::any_of(fileSetArgs.begin(), fileSetArgs.end(),
                  [](cmInstallCommandFileSetArguments const& fileSetArg)
                    -> bool { return fileSetArg.GetNamelinkSkip(); }) ||
      cxxModuleBmiArgs.GetNamelinkSkip()) {
    status.SetError(
      "TARGETS given NAMELINK_SKIP option not in LIBRARY or ARCHIVE group.  "
      "The NAMELINK_SKIP option may be specified only following LIBRARY or "
      "ARCHIVE.");
    return false;
  }
  if (runtimeArgs.HasNamelinkComponent() ||
      objectArgs.HasNamelinkComponent() ||
      frameworkArgs.HasNamelinkComponent() ||
      bundleArgs.HasNamelinkComponent() ||
      privateHeaderArgs.HasNamelinkComponent() ||
      publicHeaderArgs.HasNamelinkComponent() ||
      resourceArgs.HasNamelinkComponent() ||
      std::any_of(fileSetArgs.begin(), fileSetArgs.end(),
                  [](cmInstallCommandFileSetArguments const& fileSetArg)
                    -> bool { return fileSetArg.HasNamelinkComponent(); }) ||
      cxxModuleBmiArgs.HasNamelinkComponent()) {
    status.SetError(
      "TARGETS given NAMELINK_COMPONENT option not in LIBRARY or ARCHIVE "
      "group.  The NAMELINK_COMPONENT option may be specified only following "
      "LIBRARY or ARCHIVE.");
    return false;
  }
  if (libraryArgs.GetNamelinkOnly() && libraryArgs.GetNamelinkSkip()) {
    status.SetError("TARGETS given NAMELINK_ONLY and NAMELINK_SKIP.  "
                    "At most one of these two options may be specified.");
    return false;
  }
  if (!genericArgs.GetType().empty() || !archiveArgs.GetType().empty() ||
      !libraryArgs.GetType().empty() || !runtimeArgs.GetType().empty() ||
      !objectArgs.GetType().empty() || !frameworkArgs.GetType().empty() ||
      !bundleArgs.GetType().empty() || !privateHeaderArgs.GetType().empty() ||
      !publicHeaderArgs.GetType().empty() || !resourceArgs.GetType().empty() ||
      std::any_of(fileSetArgs.begin(), fileSetArgs.end(),
                  [](cmInstallCommandFileSetArguments const& fileSetArg)
                    -> bool { return !fileSetArg.GetType().empty(); }) ||
      !cxxModuleBmiArgs.GetType().empty()) {
    status.SetError(
      "TARGETS given TYPE option. The TYPE option may only be specified in "
      " install(FILES) and install(DIRECTORIES).");
    return false;
  }
  if (std::any_of(fileSetArgs.begin(), fileSetArgs.end(),
                  [](cmInstallCommandFileSetArguments const& fileSetArg)
                    -> bool { return fileSetArg.GetFileSet().empty(); })) {
    status.SetError("TARGETS given FILE_SET option without file set name.");
    return false;
  }

  if (installTransitiveDependencies) {
    if (!exports.empty()) {
      status.SetError("TARGETS RUNTIME_DEPENDENCY_TARGETS cannot be used "
                      "with EXPORT.");
      return false;
    }
  }

  cmInstallRuntimeDependencySet* runtimeDependencySet = nullptr;
  if (runtimeDependenciesArgVector) {
    if (!runtimeDependencySetArg.empty()) {
      status.SetError("TARGETS cannot have both RUNTIME_DEPENDENCIES and "
                      "RUNTIME_DEPENDENCY_SET.");
      return false;
    }
    auto system = helper.Makefile->GetSafeDefinition("CMAKE_HOST_SYSTEM_NAME");
    if (!cmRuntimeDependencyArchive::PlatformSupportsRuntimeDependencies(
          system)) {
      status.SetError(cmStrCat(
        "TARGETS RUNTIME_DEPENDENCIES is not supported on system \""_s, system,
        '"'));
      return false;
    }
    if (helper.Makefile->IsOn("CMAKE_CROSSCOMPILING")) {
      status.SetError("TARGETS RUNTIME_DEPENDENCIES is not supported "
                      "when cross-compiling.");
      return false;
    }
    if (helper.Makefile->GetSafeDefinition("CMAKE_HOST_SYSTEM_NAME") ==
          "Darwin" &&
        frameworkArgs.GetDestination().empty()) {
      status.SetError(
        "TARGETS RUNTIME_DEPENDENCIES given no FRAMEWORK DESTINATION");
      return false;
    }
    runtimeDependencySet = helper.Makefile->GetGlobalGenerator()
                             ->CreateAnonymousRuntimeDependencySet();
  } else if (!runtimeDependencySetArg.empty()) {
    auto system = helper.Makefile->GetSafeDefinition("CMAKE_HOST_SYSTEM_NAME");
    if (!cmRuntimeDependencyArchive::PlatformSupportsRuntimeDependencies(
          system)) {
      status.SetError(cmStrCat(
        "TARGETS RUNTIME_DEPENDENCY_SET is not supported on system \""_s,
        system, '"'));
      return false;
    }
    runtimeDependencySet =
      helper.Makefile->GetGlobalGenerator()->GetNamedRuntimeDependencySet(
        runtimeDependencySetArg);
  }

  // Select the mode for installing symlinks to versioned shared libraries.
  cmInstallTargetGenerator::NamelinkModeType namelinkMode =
    cmInstallTargetGenerator::NamelinkModeNone;
  if (libraryArgs.GetNamelinkOnly()) {
    namelinkMode = cmInstallTargetGenerator::NamelinkModeOnly;
  } else if (libraryArgs.GetNamelinkSkip()) {
    namelinkMode = cmInstallTargetGenerator::NamelinkModeSkip;
  }
  // Select the mode for installing symlinks to versioned imported libraries.
  cmInstallTargetGenerator::NamelinkModeType importlinkMode =
    cmInstallTargetGenerator::NamelinkModeNone;
  if (archiveArgs.GetNamelinkOnly()) {
    importlinkMode = cmInstallTargetGenerator::NamelinkModeOnly;
  } else if (archiveArgs.GetNamelinkSkip()) {
    importlinkMode = cmInstallTargetGenerator::NamelinkModeSkip;
  }

  // Check if there is something to do.
  if (targetList.empty()) {
    return true;
  }

  for (std::string const& tgt : targetList) {

    // Lookup this target in the current directory.
    cmTarget* target = helper.Makefile->FindLocalNonAliasTarget(tgt);
    if (!target) {
      // If no local target has been found, find it in the global scope.
      cmTarget* const globalTarget =
        helper.Makefile->GetGlobalGenerator()->FindTarget(tgt);
      if (globalTarget && !globalTarget->IsImported()) {
        target = globalTarget;
      }
    }
    if (target) {
      // Found the target.  Check its type.
      if (target->GetType() != cm::TargetType::EXECUTABLE &&
          target->GetType() != cm::TargetType::STATIC_LIBRARY &&
          target->GetType() != cm::TargetType::SHARED_LIBRARY &&
          target->GetType() != cm::TargetType::MODULE_LIBRARY &&
          target->GetType() != cm::TargetType::OBJECT_LIBRARY &&
          target->GetType() != cm::TargetType::INTERFACE_LIBRARY) {
        status.SetError(
          cmStrCat("TARGETS given target \""_s, tgt,
                   "\" which is not an executable, library, or module."_s));
        return false;
      }
      // Store the target in the list to be installed.
      targets.push_back(target);
    } else {
      // Did not find the target.
      status.SetError(cmStrCat("TARGETS given target \""_s, tgt,
                               "\" which does not exist."_s));
      return false;
    }
  }

  auto ctx = std::make_shared<InstallContext>();
  ctx->GenericArgs =
    std::make_unique<cmInstallCommandArguments>(std::move(genericArgs));
  ctx->ArchiveArgs =
    std::make_unique<cmInstallCommandArguments>(std::move(archiveArgs));
  ctx->LibraryArgs =
    std::make_unique<cmInstallCommandArguments>(std::move(libraryArgs));
  ctx->RuntimeArgs =
    std::make_unique<cmInstallCommandArguments>(std::move(runtimeArgs));
  ctx->ObjectArgs =
    std::make_unique<cmInstallCommandArguments>(std::move(objectArgs));
  ctx->FrameworkArgs =
    std::make_unique<cmInstallCommandArguments>(std::move(frameworkArgs));
  ctx->BundleArgs =
    std::make_unique<cmInstallCommandArguments>(std::move(bundleArgs));
  ctx->PrivateHeaderArgs =
    std::make_unique<cmInstallCommandArguments>(std::move(privateHeaderArgs));
  ctx->PublicHeaderArgs =
    std::make_unique<cmInstallCommandArguments>(std::move(publicHeaderArgs));
  ctx->ResourceArgs =
    std::make_unique<cmInstallCommandArguments>(std::move(resourceArgs));
  ctx->CxxModuleBmiArgs =
    std::make_unique<cmInstallCommandArguments>(std::move(cxxModuleBmiArgs));
  ctx->IncludesArgs = std::move(includesArgs);
  ctx->FileSetArgs = std::move(fileSetArgs);
  ctx->NamelinkMode = namelinkMode;
  ctx->ImportlinkMode = importlinkMode;
  ctx->Exports = exports;
  ctx->RuntimeDependencySet = runtimeDependencySet;
  ctx->BindGenericArguments();

  if (installTransitiveDependencies) {
    std::vector<std::string> rootNames;
    rootNames.reserve(targets.size());
    for (cmTarget const* t : targets) {
      rootNames.push_back(t->GetName());
    }

    helper.Makefile->AddGeneratorAction(
      [ctx, rootNames](cmLocalGenerator& lg, cmListFileBacktrace const&) {
        std::vector<std::string> configs =
          lg.GetMakefile()->GetGeneratorConfigs(
            cmMakefile::IncludeEmptyConfig);

        std::map<std::string, std::set<cmTarget*>> transitiveTargetsByConfig;
        for (std::string const& config : configs) {
          CollectEvaluatedTransitiveSharedModuleTargets(
            lg, rootNames, transitiveTargetsByConfig[config], config);
        }

        cmExecutionStatus genStatus(*lg.GetMakefile());
        Helper genHelper(genStatus);
        InstallCategoryFlags flags;

        if (!InstallTargetsGroupedByConfig(genHelper, *ctx, flags, lg,
                                           transitiveTargetsByConfig,
                                           configs)) {
          return;
        }

        RegisterInstallComponents(lg.GetMakefile(), *ctx, flags);
      },
      cmMakefile::GeneratorActionWhen::AfterGeneratorTargets);
  }

  InstallCategoryFlags flags;
  flags.FileSet.resize(ctx->FileSetArgs.size(), false);

  // Generate install script code to install the given targets.
  for (cmTarget* ti : targets) {
    std::string error;
    if (!CreateInstallGeneratorsForTarget(helper, *ti, *ctx, flags, error)) {
      return false;
    }
  }

  if (runtimeDependenciesArgVector && !runtimeDependencySet->Empty()) {
    AddInstallRuntimeDependenciesGenerator(
      helper, runtimeDependencySet, *ctx->RuntimeArgs, *ctx->LibraryArgs,
      *ctx->FrameworkArgs, std::move(runtimeDependenciesArgs), flags.Runtime,
      flags.Library, flags.Framework);
  }

  RegisterInstallComponents(helper.Makefile, *ctx, flags);

  return true;
}

bool HandleImportedRuntimeArtifactsMode(std::vector<std::string> const& args,
                                        cmExecutionStatus& status)
{
  Helper helper(status);

  // This is the IMPORTED_RUNTIME_ARTIFACTS mode.
  std::vector<cmTarget*> targets;

  struct ArgVectors
  {
    ArgumentParser::MaybeEmpty<std::vector<std::string>> Library;
    ArgumentParser::MaybeEmpty<std::vector<std::string>> Runtime;
    ArgumentParser::MaybeEmpty<std::vector<std::string>> Framework;
    ArgumentParser::MaybeEmpty<std::vector<std::string>> Bundle;
  };

  static auto const argHelper = cmArgumentParser<ArgVectors>{}
                                  .Bind("LIBRARY"_s, &ArgVectors::Library)
                                  .Bind("RUNTIME"_s, &ArgVectors::Runtime)
                                  .Bind("FRAMEWORK"_s, &ArgVectors::Framework)
                                  .Bind("BUNDLE"_s, &ArgVectors::Bundle);

  std::vector<std::string> genericArgVector;
  ArgVectors const argVectors = argHelper.Parse(args, &genericArgVector);

  // now parse the generic args (i.e. the ones not specialized on LIBRARY,
  // RUNTIME etc. (see above)
  ArgumentParser::MaybeEmpty<std::vector<std::string>> targetList;
  std::string runtimeDependencySetArg;
  std::vector<std::string> unknownArgs;
  cmInstallCommandArguments genericArgs(helper.DefaultComponentName,
                                        *helper.Makefile);
  genericArgs.Bind("IMPORTED_RUNTIME_ARTIFACTS"_s, targetList)
    .Bind("RUNTIME_DEPENDENCY_SET"_s, runtimeDependencySetArg);
  genericArgs.Parse(genericArgVector, &unknownArgs);
  bool success = genericArgs.Finalize();

  cmInstallCommandArguments libraryArgs(helper.DefaultComponentName,
                                        *helper.Makefile);
  cmInstallCommandArguments runtimeArgs(helper.DefaultComponentName,
                                        *helper.Makefile);
  cmInstallCommandArguments frameworkArgs(helper.DefaultComponentName,
                                          *helper.Makefile);
  cmInstallCommandArguments bundleArgs(helper.DefaultComponentName,
                                       *helper.Makefile);

  // now parse the args for specific parts of the target (e.g. LIBRARY,
  // RUNTIME etc.
  libraryArgs.Parse(argVectors.Library, &unknownArgs);
  runtimeArgs.Parse(argVectors.Runtime, &unknownArgs);
  frameworkArgs.Parse(argVectors.Framework, &unknownArgs);
  bundleArgs.Parse(argVectors.Bundle, &unknownArgs);

  if (!unknownArgs.empty()) {
    // Unknown argument.
    status.SetError(
      cmStrCat("IMPORTED_RUNTIME_ARTIFACTS given unknown argument \""_s,
               unknownArgs[0], "\"."_s));
    return false;
  }

  // apply generic args
  libraryArgs.SetGenericArguments(&genericArgs);
  runtimeArgs.SetGenericArguments(&genericArgs);
  frameworkArgs.SetGenericArguments(&genericArgs);
  bundleArgs.SetGenericArguments(&genericArgs);

  success = success && libraryArgs.Finalize();
  success = success && runtimeArgs.Finalize();
  success = success && frameworkArgs.Finalize();
  success = success && bundleArgs.Finalize();

  if (!success) {
    return false;
  }

  cmInstallRuntimeDependencySet* runtimeDependencySet = nullptr;
  if (!runtimeDependencySetArg.empty()) {
    auto system = helper.Makefile->GetSafeDefinition("CMAKE_HOST_SYSTEM_NAME");
    if (!cmRuntimeDependencyArchive::PlatformSupportsRuntimeDependencies(
          system)) {
      status.SetError(
        cmStrCat("IMPORTED_RUNTIME_ARTIFACTS RUNTIME_DEPENDENCY_SET is not "
                 "supported on system \""_s,
                 system, '"'));
      return false;
    }
    runtimeDependencySet =
      helper.Makefile->GetGlobalGenerator()->GetNamedRuntimeDependencySet(
        runtimeDependencySetArg);
  }

  // Check if there is something to do.
  if (targetList.empty()) {
    return true;
  }

  for (std::string const& tgt : targetList) {
    // Lookup this target in the current directory.
    cmTarget* target = helper.Makefile->FindTargetToUse(tgt);
    if (!target || !target->IsImported()) {
      // If no local target has been found, find it in the global scope.
      cmTarget* const globalTarget =
        helper.Makefile->GetGlobalGenerator()->FindTarget(
          tgt, { cm::TargetDomain::NATIVE });
      if (globalTarget && globalTarget->IsImported()) {
        target = globalTarget;
      }
    }
    if (target) {
      // Found the target.  Check its type.
      if (target->GetType() != cm::TargetType::EXECUTABLE &&
          target->GetType() != cm::TargetType::SHARED_LIBRARY &&
          target->GetType() != cm::TargetType::MODULE_LIBRARY) {
        status.SetError(
          cmStrCat("IMPORTED_RUNTIME_ARTIFACTS given target \""_s, tgt,
                   "\" which is not an executable, library, or module."_s));
        return false;
      }
      // Store the target in the list to be installed.
      targets.push_back(target);
    } else {
      // Did not find the target.
      status.SetError(cmStrCat("IMPORTED_RUNTIME_ARTIFACTS given target \""_s,
                               tgt, "\" which does not exist."_s));
      return false;
    }
  }

  // Keep track of whether we will be performing an installation of
  // any files of the given type.
  bool installsLibrary = false;
  bool installsRuntime = false;
  bool installsFramework = false;
  bool installsBundle = false;

  auto const createInstallGenerator =
    [helper](cmTarget& target, cmInstallCommandArguments const& typeArgs,
             std::string const& destination)
    -> std::unique_ptr<cmInstallImportedRuntimeArtifactsGenerator> {
    return std::make_unique<cmInstallImportedRuntimeArtifactsGenerator>(
      target.GetName(), destination, typeArgs.GetPermissions(),
      typeArgs.GetConfigurations(), typeArgs.GetComponent(),
      cmInstallGenerator::SelectMessageLevel(helper.Makefile),
      typeArgs.GetExcludeFromAll(), typeArgs.GetOptional(),
      helper.CaptureContext());
  };

  // Generate install script code to install the given targets.
  for (cmTarget* ti : targets) {
    // Handle each target type.
    cmTarget& target = *ti;
    std::unique_ptr<cmInstallImportedRuntimeArtifactsGenerator>
      libraryGenerator;
    std::unique_ptr<cmInstallImportedRuntimeArtifactsGenerator>
      runtimeGenerator;
    std::unique_ptr<cmInstallImportedRuntimeArtifactsGenerator>
      frameworkGenerator;
    std::unique_ptr<cmInstallImportedRuntimeArtifactsGenerator>
      bundleGenerator;

    switch (target.GetType()) {
      case cm::TargetType::SHARED_LIBRARY:
        if (target.IsDLLPlatform()) {
          runtimeGenerator = createInstallGenerator(
            target, runtimeArgs, helper.GetRuntimeDestination(&runtimeArgs));
          if (runtimeDependencySet) {
            runtimeDependencySet->AddLibrary(runtimeGenerator.get());
          }
        } else if (target.IsFrameworkOnApple()) {
          if (frameworkArgs.GetDestination().empty()) {
            status.SetError(cmStrCat("IMPORTED_RUNTIME_ARTIFACTS given no "
                                     "FRAMEWORK DESTINATION for shared "
                                     "library FRAMEWORK target \""_s,
                                     target.GetName(), "\"."_s));
            return false;
          }
          frameworkGenerator = createInstallGenerator(
            target, frameworkArgs, frameworkArgs.GetDestination());
          if (runtimeDependencySet) {
            runtimeDependencySet->AddLibrary(frameworkGenerator.get());
          }
        } else {
          libraryGenerator = createInstallGenerator(
            target, libraryArgs, helper.GetLibraryDestination(&libraryArgs));
          if (runtimeDependencySet) {
            runtimeDependencySet->AddLibrary(libraryGenerator.get());
          }
        }
        break;
      case cm::TargetType::MODULE_LIBRARY:
        libraryGenerator = createInstallGenerator(
          target, libraryArgs, helper.GetLibraryDestination(&libraryArgs));
        if (runtimeDependencySet) {
          runtimeDependencySet->AddModule(libraryGenerator.get());
        }
        break;
      case cm::TargetType::EXECUTABLE:
        if (target.IsAppBundleOnApple()) {
          if (bundleArgs.GetDestination().empty()) {
            status.SetError(
              cmStrCat("IMPORTED_RUNTIME_ARTIFACTS given no BUNDLE "
                       "DESTINATION for MACOSX_BUNDLE executable target \""_s,
                       target.GetName(), "\"."_s));
            return false;
          }
          bundleGenerator = createInstallGenerator(
            target, bundleArgs, bundleArgs.GetDestination());
          if (runtimeDependencySet) {
            if (!AddBundleExecutable(helper, runtimeDependencySet,
                                     bundleGenerator.get())) {
              return false;
            }
          }
        } else {
          runtimeGenerator = createInstallGenerator(
            target, runtimeArgs, helper.GetRuntimeDestination(&runtimeArgs));
          if (runtimeDependencySet) {
            runtimeDependencySet->AddExecutable(runtimeGenerator.get());
          }
        }
        break;
      default:
        CM_UNREACHABLE;
        break;
    }

    // Keep track of whether we're installing anything in each category
    installsLibrary = installsLibrary || libraryGenerator;
    installsRuntime = installsRuntime || runtimeGenerator;
    installsFramework = installsFramework || frameworkGenerator;
    installsBundle = installsBundle || bundleGenerator;

    helper.Makefile->AddInstallGenerator(std::move(libraryGenerator));
    helper.Makefile->AddInstallGenerator(std::move(runtimeGenerator));
    helper.Makefile->AddInstallGenerator(std::move(frameworkGenerator));
    helper.Makefile->AddInstallGenerator(std::move(bundleGenerator));
  }

  // Tell the global generator about any installation component names
  // specified
  if (installsLibrary) {
    helper.Makefile->GetGlobalGenerator()->AddInstallComponent(
      libraryArgs.GetComponent());
  }
  if (installsRuntime) {
    helper.Makefile->GetGlobalGenerator()->AddInstallComponent(
      runtimeArgs.GetComponent());
  }
  if (installsFramework) {
    helper.Makefile->GetGlobalGenerator()->AddInstallComponent(
      frameworkArgs.GetComponent());
  }
  if (installsBundle) {
    helper.Makefile->GetGlobalGenerator()->AddInstallComponent(
      bundleArgs.GetComponent());
  }

  return true;
}

bool HandleFilesMode(std::vector<std::string> const& args,
                     cmExecutionStatus& status)
{
  Helper helper(status);

  // This is the FILES mode.
  bool programs = (args[0] == "PROGRAMS");
  cmInstallCommandArguments ica(helper.DefaultComponentName, *helper.Makefile);
  ArgumentParser::MaybeEmpty<std::vector<std::string>> files;
  ArgumentParser::MaybeEmpty<std::vector<std::string>> depends;
  ica.Bind(programs ? "PROGRAMS"_s : "FILES"_s, files);
  ica.Bind("BUILD_DEPENDS"_s, depends);
  std::vector<std::string> unknownArgs;
  ica.Parse(args, &unknownArgs);

  if (!unknownArgs.empty()) {
    // Unknown argument.
    status.SetError(cmStrCat(args[0], " given unknown argument \""_s,
                             unknownArgs[0], "\"."_s));
    return false;
  }

  std::string type = ica.GetType();
  if (!type.empty() && !cm::contains(allowedTypes, type)) {
    status.SetError(cmStrCat(args[0], " given non-type \""_s, type,
                             "\" with TYPE argument."_s));
    return false;
  }

  std::vector<std::string> const& filesVector = files;
  std::vector<std::string> const& buildDepends = depends;

  // Check if there is something to do.
  if (filesVector.empty()) {
    return true;
  }

  if (!ica.GetRename().empty() && filesVector.size() > 1) {
    // The rename option works only with one file.
    status.SetError(
      cmStrCat(args[0], " given RENAME option with more than one file."_s));
    return false;
  }

  std::vector<std::string> absFiles;
  if (!helper.MakeFilesFullPath(args[0].c_str(), filesVector, absFiles)) {
    return false;
  }

  cmGlobalGenerator* gg = helper.Makefile->GetGlobalGenerator();
  for (std::string const& file : filesVector) {
    if (gg->IsExportedTargetsFile(file)) {
      helper.Makefile->IssueMessage(
        MessageType::FATAL_ERROR,
        cmStrCat("The file\n  "_s, file,
                 "\n"
                 "was generated by the export() command.  "
                 "It may not be installed with the install() command.  "_s
                 "Use the install(EXPORT) mechanism instead.  "_s
                 "See the cmake-packages(7) manual for more."_s));
      return false;
    }
  }

  if (!ica.Finalize()) {
    return false;
  }

  if (!type.empty() && !ica.GetDestination().empty()) {
    status.SetError(cmStrCat(args[0],
                             " given both TYPE and DESTINATION arguments. "
                             "You may only specify one."_s));
    return false;
  }

  std::string destination = helper.GetDestinationForType(&ica, type);
  if (destination.empty()) {
    // A destination is required.
    status.SetError(cmStrCat(args[0], " given no DESTINATION!"_s));
    return false;
  }

  // Create the files install generator.
  helper.Makefile->AddInstallGenerator(CreateInstallFilesGenerator(
    helper.Makefile, absFiles, ica, programs, destination, buildDepends));

  // Tell the global generator about any installation component names
  // specified.
  helper.Makefile->GetGlobalGenerator()->AddInstallComponent(
    ica.GetComponent());

  return true;
}

bool HandleDirectoryMode(std::vector<std::string> const& args,
                         cmExecutionStatus& status)
{
  Helper helper(status);

  enum Doing
  {
    DoingNone,
    DoingDirs,
    DoingDestination,
    DoingPattern,
    DoingRegex,
    DoingPermsFile,
    DoingPermsDir,
    DoingPermsMatch,
    DoingConfigurations,
    DoingComponent,
    DoingBuildDepends,
    DoingType
  };
  Doing doing = DoingDirs;
  bool inMatchMode = false;
  bool optional = false;
  bool excludeFromAll = false;
  bool messageNever = false;
  std::vector<std::string> dirs;
  std::optional<std::string> destination;
  std::string permissionsFile;
  std::string permissionsDir;
  std::vector<std::string> configurations;
  std::string component = helper.DefaultComponentName;
  std::vector<std::string> buildDepends;
  std::string literalArgs;
  std::string type;
  for (unsigned int i = 1; i < args.size(); ++i) {
    if (args[i] == "DESTINATION") {
      if (inMatchMode) {
        status.SetError(cmStrCat(args[0], " does not allow \""_s, args[i],
                                 "\" after PATTERN or REGEX."_s));
        return false;
      }

      // Switch to setting the destination property.
      doing = DoingDestination;
    } else if (args[i] == "TYPE") {
      if (inMatchMode) {
        status.SetError(cmStrCat(args[0], " does not allow \""_s, args[i],
                                 "\" after PATTERN or REGEX."_s));
        return false;
      }

      // Switch to setting the type.
      doing = DoingType;
    } else if (args[i] == "OPTIONAL") {
      if (inMatchMode) {
        status.SetError(cmStrCat(args[0], " does not allow \""_s, args[i],
                                 "\" after PATTERN or REGEX."_s));
        return false;
      }

      // Mark the rule as optional.
      optional = true;
      doing = DoingNone;
    } else if (args[i] == "MESSAGE_NEVER") {
      if (inMatchMode) {
        status.SetError(cmStrCat(args[0], " does not allow \""_s, args[i],
                                 "\" after PATTERN or REGEX."_s));
        return false;
      }

      // Mark the rule as quiet.
      messageNever = true;
      doing = DoingNone;
    } else if (args[i] == "PATTERN") {
      // Switch to a new pattern match rule.
      doing = DoingPattern;
      inMatchMode = true;
    } else if (args[i] == "REGEX") {
      // Switch to a new regex match rule.
      doing = DoingRegex;
      inMatchMode = true;
    } else if (args[i] == "EXCLUDE") {
      // Add this property to the current match rule.
      if (!inMatchMode || doing == DoingPattern || doing == DoingRegex) {
        status.SetError(cmStrCat(args[0], " does not allow \""_s, args[i],
                                 "\" before a PATTERN or REGEX is given."_s));
        return false;
      }
      literalArgs += " EXCLUDE";
      doing = DoingNone;
    } else if (args[i] == "PERMISSIONS") {
      if (!inMatchMode) {
        status.SetError(cmStrCat(args[0], " does not allow \""_s, args[i],
                                 "\" before a PATTERN or REGEX is given."_s));
        return false;
      }

      // Switch to setting the current match permissions property.
      literalArgs += " PERMISSIONS";
      doing = DoingPermsMatch;
    } else if (args[i] == "FILE_PERMISSIONS") {
      if (inMatchMode) {
        status.SetError(cmStrCat(args[0], " does not allow \""_s, args[i],
                                 "\" after PATTERN or REGEX."_s));
        return false;
      }

      // Switch to setting the file permissions property.
      doing = DoingPermsFile;
    } else if (args[i] == "DIRECTORY_PERMISSIONS") {
      if (inMatchMode) {
        status.SetError(cmStrCat(args[0], " does not allow \""_s, args[i],
                                 "\" after PATTERN or REGEX."_s));
        return false;
      }

      // Switch to setting the directory permissions property.
      doing = DoingPermsDir;
    } else if (args[i] == "USE_SOURCE_PERMISSIONS") {
      if (inMatchMode) {
        status.SetError(cmStrCat(args[0], " does not allow \""_s, args[i],
                                 "\" after PATTERN or REGEX."_s));
        return false;
      }

      // Add this option literally.
      literalArgs += " USE_SOURCE_PERMISSIONS";
      doing = DoingNone;
    } else if (args[i] == "FILES_MATCHING") {
      if (inMatchMode) {
        status.SetError(cmStrCat(args[0], " does not allow \""_s, args[i],
                                 "\" after PATTERN or REGEX."_s));
        return false;
      }

      // Add this option literally.
      literalArgs += " FILES_MATCHING";
      doing = DoingNone;
    } else if (args[i] == "CONFIGURATIONS") {
      if (inMatchMode) {
        status.SetError(cmStrCat(args[0], " does not allow \""_s, args[i],
                                 "\" after PATTERN or REGEX."_s));
        return false;
      }

      // Switch to setting the configurations property.
      doing = DoingConfigurations;
    } else if (args[i] == "COMPONENT") {
      if (inMatchMode) {
        status.SetError(cmStrCat(args[0], " does not allow \""_s, args[i],
                                 "\" after PATTERN or REGEX."_s));
        return false;
      }

      // Switch to setting the component property.
      doing = DoingComponent;
    } else if (args[i] == "BUILD_DEPENDS") {
      if (inMatchMode) {
        status.SetError(cmStrCat(args[0], " does not allow \""_s, args[i],
                                 "\" after PATTERN or REGEX."_s));
        return false;
      }

      // Switch to adding build dependencies.
      doing = DoingBuildDepends;
    } else if (args[i] == "EXCLUDE_FROM_ALL") {
      if (inMatchMode) {
        status.SetError(cmStrCat(args[0], " does not allow \""_s, args[i],
                                 "\" after PATTERN or REGEX."_s));
        return false;
      }
      excludeFromAll = true;
      doing = DoingNone;
    } else if (doing == DoingDirs) {
      // If the given directory is not a full path, convert it to one by
      // assuming it's relative to the current source directory.
      std::string dir = args[i];
      std::string::size_type gpos = cmGeneratorExpression::Find(dir);
      if (!dir.empty() && gpos != 0 && !cmSystemTools::FileIsFullPath(dir)) {
        dir =
          cmStrCat(helper.Makefile->GetCurrentSourceDirectory(), '/', args[i]);
      }

      // Make sure the name is a directory.
      if (cmSystemTools::FileExists(dir, true)) {
        status.SetError(cmStrCat(args[0], " given non-directory \""_s, args[i],
                                 "\" to install."_s));
        return false;
      }

      // Store the directory for installation.
      dirs.push_back(std::move(dir));
    } else if (doing == DoingConfigurations) {
      configurations.push_back(args[i]);
    } else if (doing == DoingDestination) {
      // A trailing slash is meaningful for this form, but normalization
      // preserves it if present
      switch (status.GetMakefile().GetPolicyStatus(cmPolicies::CMP0177)) {
        case cmPolicies::NEW:
          destination = cmCMakePath(args[i]).Normal().String();
          break;
        case cmPolicies::WARN:
          // We can't be certain if a warning is appropriate if there are any
          // generator expressions
          if (cmGeneratorExpression::Find(args[i]) == std::string_view::npos &&
              args[i] != cmCMakePath(args[i]).Normal().String()) {
            status.GetMakefile().IssuePolicyWarning(cmPolicies::CMP0177);
          }
          [[fallthrough]];
        case cmPolicies::OLD:
          destination = args[i];
          break;
      }
      doing = DoingNone;
    } else if (doing == DoingType) {
      if (!cm::contains(allowedTypes, args[i])) {
        status.SetError(cmStrCat(args[0], " given non-type \""_s, args[i],
                                 "\" with TYPE argument."_s));
        return false;
      }

      type = args[i];
      doing = DoingNone;
    } else if (doing == DoingPattern) {
      // Convert the pattern to a regular expression.  Require a
      // leading slash and trailing end-of-string in the matched
      // string to make sure the pattern matches only whole file
      // names.
      literalArgs += " REGEX \"/";
      std::string regex = cmsys::Glob::PatternToRegex(args[i], false);
      cmSystemTools::ReplaceString(regex, "\\", "\\\\");
      literalArgs += regex;
      literalArgs += "$\"";
      doing = DoingNone;
    } else if (doing == DoingRegex) {
      literalArgs += " REGEX \"";
// Match rules are case-insensitive on some platforms.
#if defined(_WIN32) || defined(__APPLE__)
      std::string regex = cmSystemTools::LowerCase(args[i]);
#else
      std::string regex = args[i];
#endif
      cmSystemTools::ReplaceString(regex, "\\", "\\\\");
      literalArgs += regex;
      literalArgs += '\"';
      doing = DoingNone;
    } else if (doing == DoingComponent) {
      component = args[i];
      doing = DoingNone;
    } else if (doing == DoingBuildDepends) {
      buildDepends.push_back(args[i]);
    } else if (doing == DoingPermsFile) {
      // Check the requested permission.
      if (!cmInstallCommandArguments::CheckPermissions(args[i],
                                                       permissionsFile)) {
        status.SetError(cmStrCat(
          args[0], " given invalid file permission \""_s, args[i], "\"."_s));
        return false;
      }
    } else if (doing == DoingPermsDir) {
      // Check the requested permission.
      if (!cmInstallCommandArguments::CheckPermissions(args[i],
                                                       permissionsDir)) {
        status.SetError(cmStrCat(args[0],
                                 " given invalid directory permission \""_s,
                                 args[i], "\"."_s));
        return false;
      }
    } else if (doing == DoingPermsMatch) {
      // Check the requested permission.
      if (!cmInstallCommandArguments::CheckPermissions(args[i], literalArgs)) {
        status.SetError(cmStrCat(args[0], " given invalid permission \""_s,
                                 args[i], "\"."_s));
        return false;
      }
    } else {
      // Unknown argument.
      status.SetError(
        cmStrCat(args[0], " given unknown argument \""_s, args[i], "\"."_s));
      return false;
    }
  }

  // Support installing an empty directory.
  if (dirs.empty() && destination.has_value()) {
    dirs.emplace_back();
  }

  // Check if there is something to do.
  if (dirs.empty()) {
    return true;
  }
  if (!destination.has_value()) {
    if (type.empty()) {
      // A destination is required.
      status.SetError(cmStrCat(args[0], " given no DESTINATION!"_s));
      return false;
    }
    destination = helper.GetDestinationForType(nullptr, type);
  } else if (!type.empty()) {
    status.SetError(cmStrCat(args[0],
                             " given both TYPE and DESTINATION "
                             "arguments. You may only specify one."_s));
    return false;
  }

  cmInstallGenerator::MessageLevel message =
    cmInstallGenerator::SelectMessageLevel(helper.Makefile, messageNever);

  // Check for CMD_INSTALL_ABSOLUTE_DESTINATION diagnostics.
  CheckAbsoluteDestination(helper, *destination);

  // Create the directory install generator.
  helper.Makefile->AddInstallGenerator(
    std::make_unique<cmInstallDirectoryGenerator>(
      dirs, *destination, permissionsFile, permissionsDir, configurations,
      component, std::move(buildDepends), message, excludeFromAll, literalArgs,
      optional, helper.CaptureContext()));

  // Tell the global generator about any installation component names
  // specified.
  helper.Makefile->GetGlobalGenerator()->AddInstallComponent(component);

  return true;
}

bool HandleExportAndroidMKMode(std::vector<std::string> const& args,
                               cmExecutionStatus& status)
{
#ifndef CMAKE_BOOTSTRAP
  Helper helper(status);

  // This is the EXPORT mode.
  cmInstallCommandArguments ica(helper.DefaultComponentName, *helper.Makefile);

  std::string exp;
  std::string exportNamespace;
  bool exportOld = false;
  std::string filename;

  ica.Bind("EXPORT_ANDROID_MK"_s, exp);
  ica.Bind("NAMESPACE"_s, exportNamespace);
  ica.Bind("EXPORT_LINK_INTERFACE_LIBRARIES"_s, exportOld);
  ica.Bind("FILE"_s, filename);

  std::vector<std::string> unknownArgs;
  ica.Parse(args, &unknownArgs);

  if (!unknownArgs.empty()) {
    // Unknown argument.
    status.SetError(cmStrCat(args[0], " given unknown argument \""_s,
                             unknownArgs[0], "\"."_s));
    return false;
  }

  if (!ica.Finalize()) {
    return false;
  }

  // Make sure there is a destination.
  if (ica.GetDestination().empty()) {
    // A destination is required.
    status.SetError(cmStrCat(args[0], " given no DESTINATION!"_s));
    return false;
  }

  // Check for CMD_INSTALL_ABSOLUTE_DESTINATION diagnostics.
  CheckAbsoluteDestination(helper, ica.GetDestination());

  // Check the file name.
  std::string fname = filename;
  if (fname.find_first_of(":/\\") != std::string::npos) {
    status.SetError(
      cmStrCat(args[0], " given invalid export file name \""_s, fname,
               "\".  The FILE argument may not contain a path.  "
               "Specify the path in the DESTINATION argument."_s));
    return false;
  }

  // Check the file extension.
  if (!fname.empty() && !cmHasSuffix(fname, ".mk"_s)) {
    status.SetError(cmStrCat(
      args[0], " given invalid export file name \""_s, fname,
      R"(".  The FILE argument must specify a name ending in ".mk".)"_s));
    return false;
  }
  if (fname.find_first_of(":/\\") != std::string::npos) {
    status.SetError(
      cmStrCat(args[0], " given export name \""_s, exp,
               "\".  "
               "This name cannot be safely converted to a file name.  "
               "Specify a different export name or use the FILE option to set "
               "a file name explicitly."_s));
    return false;
  }
  // Use the default name
  if (fname.empty()) {
    fname = "Android.mk";
  }

  cmExportSet& exportSet =
    helper.Makefile->GetGlobalGenerator()->GetExportSets()[exp];

  cmInstallGenerator::MessageLevel message =
    cmInstallGenerator::SelectMessageLevel(helper.Makefile);

  // Tell the global generator about any installation component names
  // specified
  helper.Makefile->GetGlobalGenerator()->AddInstallComponent(
    ica.GetComponent());

  // Create the export install generator.
  helper.Makefile->AddInstallGenerator(
    std::make_unique<cmInstallAndroidMKExportGenerator>(
      &exportSet, ica.GetDestination(), ica.GetPermissions(),
      ica.GetConfigurations(), ica.GetComponent(), message,
      ica.GetExcludeFromAll(), std::move(fname), std::move(exportNamespace),
      helper.CaptureContext()));

  return true;
#else
  static_cast<void>(args);
  status.SetError("EXPORT_ANDROID_MK not supported in bootstrap cmake");
  return false;
#endif
}

#ifndef CMAKE_BOOTSTRAP
std::optional<std::string_view> MatchExport(std::string_view directive,
                                            std::string const& exportName)
{
  std::string::size_type const l = exportName.size();
  if (directive.substr(0, l) == exportName) {
    if (directive.size() > l && directive[l] == ':') {
      return directive.substr(l + 1);
    }
  }
  return std::nullopt;
}

void AssignValue(std::string& dest, std::string const& value)
{
  dest = value;
}

void AssignValue(std::vector<std::string>& dest, std::string const& value)
{
  dest = cmList{ value }.data();
}

template <typename T>
void GetExportArgumentFromVariable(cmMakefile const* makefile,
                                   cmExportSet const& exportSet,
                                   std::string_view suffix, T& variable)
{
  std::string const& name =
    cmStrCat(exportSet.GetName(), "_EXPORT_PACKAGE_INFO_"_s, suffix);
  if (cmValue const& value = makefile->GetDefinition(name)) {
    std::string realValue;
    makefile->ConfigureString(value, realValue, true, false);
    AssignValue(variable, realValue);
  }
}

bool HandleMappedPackageInfo(
  cmExportSet& exportSet, std::string_view directive, Helper& helper,
  cmInstallCommandArguments const& installCommandArgs,
  cmExecutionStatus& status, cmInstallGenerator::MessageLevel message,
  std::string const& cxxModulesDirectory)
{
  cmPackageInfoArguments arguments;

  // Extract information from the directive.
  std::string::size_type const n = directive.find('/');
  if (n != std::string::npos) {
    arguments.PackageName = std::string{ directive.substr(0, n) };
    directive = directive.substr(n + 1);

    if (!directive.empty() && directive[0] == 'l') {
      arguments.LowerCase = true;
      directive = directive.substr(1);
    }

    if (!directive.empty() && directive[0] == 'a') {
      std::string::size_type const d = directive.find('/');
      if (d != std::string::npos) {
        arguments.Appendix = std::string{ directive.substr(1, d - 1) };
        directive = directive.substr(d);
      } else {
        arguments.Appendix = std::string{ directive.substr(1) };
        directive = {};
      }

      if (arguments.Appendix.empty()) {
        status.SetError(cmStrCat(
          "CMAKE_INSTALL_EXPORTS_AS_PACKAGE_INFO given APPENDIX "
          R"(directive for export ")"_s,
          exportSet.GetName(), R"(", but no appendix name was provided.)"_s));
        return false;
      }
    }

    if (!directive.empty()) {
      if (directive[0] != '/') {
        status.SetError(
          cmStrCat("CMAKE_INSTALL_EXPORTS_AS_PACKAGE_INFO given unrecognized "
                   R"(directive  ")"_s,
                   directive, R"(".)"_s));
        return false;
      }

      directive = directive.substr(1);
    }
  } else {
    arguments.PackageName = std::string{ directive };
    directive = {};
  }

  if (arguments.PackageName.empty()) {
    status.SetError(
      cmStrCat("CMAKE_INSTALL_EXPORTS_AS_PACKAGE_INFO missing package name "
               R"(for export ")"_s,
               exportSet.GetName(), R"(".)"_s));
    return false;
  }

  // Build destination.
  std::string dest = std::string{ directive };
  if (dest.empty()) {
    if (helper.Makefile->GetSafeDefinition("CMAKE_SYSTEM_NAME") == "Windows") {
      dest = arguments.GetDefaultDestination();
    } else {
      dest =
        arguments.GetDefaultDestination(helper.GetLibraryDestination(nullptr));
    }
  }

  // Check for CMD_INSTALL_ABSOLUTE_DESTINATION diagnostics.
  CheckAbsoluteDestination(helper, dest);

  if (arguments.Appendix.empty()) {
    // Get additional export information from variables.
    GetExportArgumentFromVariable( // BR
      helper.Makefile, exportSet, "VERSION"_s, arguments.Version);
    GetExportArgumentFromVariable( // BR
      helper.Makefile, exportSet, "COMPAT_VERSION"_s, arguments.VersionCompat);
    GetExportArgumentFromVariable( // BR
      helper.Makefile, exportSet, "VERSION_SCHEMA"_s, arguments.VersionSchema);
    GetExportArgumentFromVariable( // BR
      helper.Makefile, exportSet, "LICENSE"_s, arguments.License);
    GetExportArgumentFromVariable( // BR
      helper.Makefile, exportSet, "DEFAULT_LICENSE"_s,
      arguments.DefaultLicense);
    GetExportArgumentFromVariable( // BR
      helper.Makefile, exportSet, "DEFAULT_CONFIGURATIONS"_s,
      arguments.DefaultConfigs);
  }

  // Sanity-check export information.
  if (!arguments.Check(status)) {
    return false;
  }

  // Create the package info generator.
  helper.Makefile->AddInstallGenerator(
    std::make_unique<cmInstallPackageInfoExportGenerator>(
      &exportSet, dest, installCommandArgs.GetPermissions(),
      installCommandArgs.GetConfigurations(),
      installCommandArgs.GetComponent(), message,
      installCommandArgs.GetExcludeFromAll(), std::move(arguments),
      cxxModulesDirectory, helper.CaptureContext()));

  return true;
}
#endif

bool HandleExportMode(std::vector<std::string> const& args,
                      cmExecutionStatus& status)
{
  Helper helper(status);

  // This is the EXPORT mode.
  cmInstallCommandArguments ica(helper.DefaultComponentName, *helper.Makefile);

  std::string exp;
  std::string exportNamespace;
  bool exportOld = false;
  std::string filename;
  std::string cxxModulesDirectory;
  bool exportPackageDependencies = false;

  ica.Bind("EXPORT"_s, exp);
  ica.Bind("NAMESPACE"_s, exportNamespace);
  ica.Bind("EXPORT_LINK_INTERFACE_LIBRARIES"_s, exportOld);
  ica.Bind("FILE"_s, filename);
  ica.Bind("CXX_MODULES_DIRECTORY"_s, cxxModulesDirectory);

  if (cmExperimental::HasSupportEnabled(
        status.GetMakefile(),
        cmExperimental::Feature::ExportPackageDependencies)) {
    ica.Bind("EXPORT_PACKAGE_DEPENDENCIES"_s, exportPackageDependencies);
  }

  std::vector<std::string> unknownArgs;
  ica.Parse(args, &unknownArgs);

  if (!unknownArgs.empty()) {
    // Unknown argument.
    status.SetError(cmStrCat(args[0], " given unknown argument \""_s,
                             unknownArgs[0], "\"."_s));
    return false;
  }

  if (!ica.Finalize()) {
    return false;
  }

  if (exp.empty()) {
    status.SetError(cmStrCat(args[0], " missing EXPORT."_s));
    return false;
  }

  // Make sure there is a destination.
  if (ica.GetDestination().empty()) {
    // A destination is required.
    status.SetError(cmStrCat(args[0], " given no DESTINATION!"_s));
    return false;
  }

  // Check the file name.
  std::string fname = filename;
  if (fname.find_first_of(":/\\") != std::string::npos) {
    status.SetError(
      cmStrCat(args[0], " given invalid export file name \""_s, fname,
               "\".  "
               "The FILE argument may not contain a path.  "
               "Specify the path in the DESTINATION argument."_s));
    return false;
  }

  // Check the file extension.
  if (!fname.empty() && !cmHasSuffix(fname, ".cmake"_s)) {
    status.SetError(cmStrCat(
      args[0], " given invalid export file name \""_s, fname,
      "\".  "
      "The FILE argument must specify a name ending in \".cmake\"."_s));
    return false;
  }

  // Construct the file name.
  if (fname.empty()) {
    fname = cmStrCat(exp, ".cmake"_s);

    if (fname.find_first_of(":/\\") != std::string::npos) {
      status.SetError(cmStrCat(
        args[0], " given export name \""_s, exp,
        "\".  "
        "This name cannot be safely converted to a file name.  "
        "Specify a different export name or use the FILE option to set "
        "a file name explicitly."_s));
      return false;
    }
  }

  cmExportSet& exportSet =
    helper.Makefile->GetGlobalGenerator()->GetExportSets()[exp];

  cmInstallGenerator::MessageLevel message =
    cmInstallGenerator::SelectMessageLevel(helper.Makefile);

  // Tell the global generator about any installation component names
  // specified
  helper.Makefile->GetGlobalGenerator()->AddInstallComponent(
    ica.GetComponent());

#ifndef CMAKE_BOOTSTRAP
  // Check if PACKAGE_INFO export has been requested for this export set.
  if (cmExperimental::HasSupportEnabled(
        status.GetMakefile(), cmExperimental::Feature::MappedPackageInfo)) {
    if (cmValue const& piExports = helper.Makefile->GetDefinition(
          "CMAKE_INSTALL_EXPORTS_AS_PACKAGE_INFO")) {
      for (auto const& pie : cmList{ piExports }) {
        std::optional<std::string_view> const directive =
          MatchExport(pie, exp);
        if (directive) {
          if (!HandleMappedPackageInfo(exportSet, *directive, helper, ica,
                                       status, message, cxxModulesDirectory)) {
            return false;
          }
        }
      }
    }
  }
#endif

  // Check for CMD_INSTALL_ABSOLUTE_DESTINATION diagnostics.
  CheckAbsoluteDestination(helper, ica.GetDestination());

  // Create the export install generator.
  helper.Makefile->AddInstallGenerator(
    std::make_unique<cmInstallCMakeConfigExportGenerator>(
      &exportSet, ica.GetDestination(), ica.GetPermissions(),
      ica.GetConfigurations(), ica.GetComponent(), message,
      ica.GetExcludeFromAll(), std::move(fname), std::move(exportNamespace),
      std::move(cxxModulesDirectory), exportOld, exportPackageDependencies,
      helper.CaptureContext()));

  return true;
}

bool HandlePackageInfoMode(std::vector<std::string> const& args,
                           cmExecutionStatus& status)
{
#ifndef CMAKE_BOOTSTRAP
  Helper helper(status);

  // This is the PACKAGE_INFO mode.
  cmInstallCommandArguments ica(helper.DefaultComponentName, *helper.Makefile);

  cmPackageInfoArguments arguments;
  ArgumentParser::NonEmpty<std::string> exportName;
  ArgumentParser::NonEmpty<std::string> cxxModulesDirectory;

  arguments.Bind(ica);
  ica.Bind("EXPORT"_s, exportName);
  ica.Bind("CXX_MODULES_DIRECTORY"_s, cxxModulesDirectory);

  std::vector<std::string> unknownArgs;
  ArgumentParser::ParseResult result = ica.Parse(args, &unknownArgs);

  if (!result.Check(args[0], &unknownArgs, status)) {
    return false;
  }

  if (!ica.Finalize()) {
    return false;
  }

  if (exportName.empty()) {
    status.SetError(cmStrCat(args[0], " missing EXPORT."_s));
    return false;
  }

  if (!arguments.Check(status) || !arguments.SetMetadataFromProject(status)) {
    return false;
  }

  // Get or construct the destination path.
  std::string dest = ica.GetDestination();
  if (dest.empty()) {
    if (helper.Makefile->GetSafeDefinition("CMAKE_SYSTEM_NAME") == "Windows") {
      dest = arguments.GetDefaultDestination();
    } else {
      dest =
        arguments.GetDefaultDestination(helper.GetLibraryDestination(nullptr));
    }
  }

  // Check for CMD_INSTALL_ABSOLUTE_DESTINATION diagnostics.
  CheckAbsoluteDestination(helper, dest);

  cmExportSet& exportSet =
    helper.Makefile->GetGlobalGenerator()->GetExportSets()[exportName];

  cmInstallGenerator::MessageLevel message =
    cmInstallGenerator::SelectMessageLevel(helper.Makefile);

  // Tell the global generator about any installation component names
  // specified
  helper.Makefile->GetGlobalGenerator()->AddInstallComponent(
    ica.GetComponent());

  // Create the export install generator.
  helper.Makefile->AddInstallGenerator(
    std::make_unique<cmInstallPackageInfoExportGenerator>(
      &exportSet, dest, ica.GetPermissions(), ica.GetConfigurations(),
      ica.GetComponent(), message, ica.GetExcludeFromAll(),
      std::move(arguments), std::move(cxxModulesDirectory),
      helper.CaptureContext()));

  return true;
#else
  static_cast<void>(args);
  status.SetError("PACKAGE_INFO not supported in bootstrap cmake");
  return false;
#endif
}

bool HandleRuntimeDependencySetMode(std::vector<std::string> const& args,
                                    cmExecutionStatus& status)
{
  Helper helper(status);

  auto system = helper.Makefile->GetSafeDefinition("CMAKE_HOST_SYSTEM_NAME");
  if (!cmRuntimeDependencyArchive::PlatformSupportsRuntimeDependencies(
        system)) {
    status.SetError(cmStrCat(
      "RUNTIME_DEPENDENCY_SET is not supported on system \""_s, system, '"'));
    return false;
  }

  // This is the RUNTIME_DEPENDENCY_SET mode.
  cmInstallRuntimeDependencySet* runtimeDependencySet;

  struct ArgVectors
  {
    ArgumentParser::MaybeEmpty<std::vector<std::string>> Library;
    ArgumentParser::MaybeEmpty<std::vector<std::string>> Runtime;
    ArgumentParser::MaybeEmpty<std::vector<std::string>> Framework;
  };

  static auto const argHelper = cmArgumentParser<ArgVectors>{}
                                  .Bind("LIBRARY"_s, &ArgVectors::Library)
                                  .Bind("RUNTIME"_s, &ArgVectors::Runtime)
                                  .Bind("FRAMEWORK"_s, &ArgVectors::Framework);

  std::vector<std::string> genericArgVector;
  ArgVectors const argVectors = argHelper.Parse(args, &genericArgVector);

  // now parse the generic args (i.e. the ones not specialized on LIBRARY,
  // RUNTIME, FRAMEWORK etc. (see above)
  // These generic args also contain the runtime dependency set
  std::string runtimeDependencySetArg;
  std::vector<std::string> runtimeDependencyArgVector;
  cmInstallCommandArguments genericArgs(helper.DefaultComponentName,
                                        *helper.Makefile);
  genericArgs.Bind("RUNTIME_DEPENDENCY_SET"_s, runtimeDependencySetArg);
  genericArgs.Parse(genericArgVector, &runtimeDependencyArgVector);
  bool success = genericArgs.Finalize();

  cmInstallCommandArguments libraryArgs(helper.DefaultComponentName,
                                        *helper.Makefile);
  cmInstallCommandArguments runtimeArgs(helper.DefaultComponentName,
                                        *helper.Makefile);
  cmInstallCommandArguments frameworkArgs(helper.DefaultComponentName,
                                          *helper.Makefile);

  // Now also parse the file(GET_RUNTIME_DEPENDENCY) args
  std::vector<std::string> unknownArgs;
  auto runtimeDependencyArgs = RuntimeDependenciesArgHelper.Parse(
    runtimeDependencyArgVector, &unknownArgs);

  // now parse the args for specific parts of the target (e.g. LIBRARY,
  // RUNTIME, FRAMEWORK etc.
  libraryArgs.Parse(argVectors.Library, &unknownArgs);
  runtimeArgs.Parse(argVectors.Runtime, &unknownArgs);
  frameworkArgs.Parse(argVectors.Framework, &unknownArgs);

  libraryArgs.SetGenericArguments(&genericArgs);
  runtimeArgs.SetGenericArguments(&genericArgs);
  frameworkArgs.SetGenericArguments(&genericArgs);

  success = success && libraryArgs.Finalize();
  success = success && runtimeArgs.Finalize();
  success = success && frameworkArgs.Finalize();

  if (!success) {
    return false;
  }

  if (!unknownArgs.empty()) {
    helper.SetError(
      cmStrCat("RUNTIME_DEPENDENCY_SET given unknown argument \""_s,
               unknownArgs.front(), "\"."_s));
    return false;
  }

  if (runtimeDependencySetArg.empty()) {
    helper.SetError(
      "RUNTIME_DEPENDENCY_SET not given a runtime dependency set.");
    return false;
  }

  runtimeDependencySet =
    helper.Makefile->GetGlobalGenerator()->GetNamedRuntimeDependencySet(
      runtimeDependencySetArg);

  bool installsRuntime = false;
  bool installsLibrary = false;
  bool installsFramework = false;

  AddInstallRuntimeDependenciesGenerator(
    helper, runtimeDependencySet, runtimeArgs, libraryArgs, frameworkArgs,
    std::move(runtimeDependencyArgs), installsRuntime, installsLibrary,
    installsFramework);

  // Tell the global generator about any installation component names
  // specified
  if (installsLibrary) {
    helper.Makefile->GetGlobalGenerator()->AddInstallComponent(
      libraryArgs.GetComponent());
  }
  if (installsRuntime) {
    helper.Makefile->GetGlobalGenerator()->AddInstallComponent(
      runtimeArgs.GetComponent());
  }
  if (installsFramework) {
    helper.Makefile->GetGlobalGenerator()->AddInstallComponent(
      frameworkArgs.GetComponent());
  }

  return true;
}

bool HandleSbomMode(std::vector<std::string> const& args,
                    cmExecutionStatus& status)
{
#ifndef CMAKE_BOOTSTRAP
  Helper helper(status);
  cmInstallCommandArguments ica(helper.DefaultComponentName, *helper.Makefile);

  cmSbomArguments arguments;
  ArgumentParser::NonEmpty<std::vector<std::string>> exportNames;

  arguments.Bind(ica);
  ica.Bind("EXPORTS"_s, exportNames);
  // ica.Bind("CXX_MODULES_DIRECTORY"_s, cxxModulesDirectory); TODO?

  std::vector<std::string> unknownArgs;
  ArgumentParser::ParseResult result = ica.Parse(args, &unknownArgs);
  if (!result.Check(args[0], &unknownArgs, status)) {
    return false;
  }

  if (!ica.Finalize()) {
    return false;
  }

  if (arguments.PackageName.empty()) {
    // TODO: Fix our use of the parser to enforce this.
    status.SetError(cmStrCat(args[0], " missing SBOM name."_s));
    return false;
  }

  if (exportNames.empty()) {
    status.SetError(cmStrCat(args[0], " missing EXPORTS."_s));
    return false;
  }

  if (!arguments.Check(status) || !arguments.SetMetadataFromProject(status)) {
    return false;
  }

  // Get or construct the destination path.
  std::string dest = ica.GetDestination();
  if (dest.empty()) {
    dest =
      arguments.GetDefaultDestination(helper.GetLibraryDestination(nullptr));
  }

  // Check for CMD_INSTALL_ABSOLUTE_DESTINATION diagnostics.
  CheckAbsoluteDestination(helper, dest);

  cmGlobalGenerator* gg = helper.Makefile->GetGlobalGenerator();

  std::string const fpath = cmStrCat(dest, '/', arguments.GetPackageName());
  if (gg->IsInstallSbomFile(fpath)) {
    status.SetError(cmStrCat("SBOM command already specified for the file "_s,
                             cmSystemTools::GetFilenameNameView(fpath), '.'));
    return false;
  }

  cmExportSetMap& allExportSets = gg->GetExportSets();
  std::vector<cmExportSet*> sets;
  sets.reserve(exportNames.size());
  for (std::string const& name : exportNames) {
    sets.push_back(&allExportSets[name]);
  }

  cmInstallGenerator::MessageLevel message =
    cmInstallGenerator::SelectMessageLevel(helper.Makefile);

  // Tell the global generator about any installation component names
  // specified.
  helper.Makefile->GetGlobalGenerator()->AddInstallComponent(
    ica.GetComponent());

  // Create the SBOM install generator.
  auto sbomGen = std::make_unique<cmInstallSbomGenerator>(
    sets, std::move(dest), ica.GetPermissions(), ica.GetConfigurations(),
    ica.GetComponent(), message, ica.GetExcludeFromAll(), arguments,
    helper.CaptureContext());
  cmInstallSbomGenerator const* rawPtr = sbomGen.get();
  helper.Makefile->AddInstallGenerator(std::move(sbomGen));
  helper.Makefile->GetGlobalGenerator()->AddInstallSbomGenerator(rawPtr);

  return true;
#else
  static_cast<void>(args);
  status.SetError("SBOM not supported in bootstrap cmake");
  return false;
#endif
}

bool Helper::MakeFilesFullPath(char const* modeName,
                               std::vector<std::string> const& relFiles,
                               std::vector<std::string>& absFiles)
{
  return this->MakeFilesFullPath(
    modeName, this->Makefile->GetCurrentSourceDirectory(), relFiles, absFiles);
}

bool Helper::MakeFilesFullPath(char const* modeName,
                               std::string const& basePath,
                               std::vector<std::string> const& relFiles,
                               std::vector<std::string>& absFiles)
{
  for (std::string const& relFile : relFiles) {
    std::string file = relFile;
    std::string::size_type gpos = cmGeneratorExpression::Find(file);
    if (gpos != 0 && !cmSystemTools::FileIsFullPath(file)) {
      file = cmStrCat(basePath, '/', relFile);
    }

    // Make sure the file is not a directory.
    if (gpos == std::string::npos && !cmSystemTools::FileIsSymlink(file) &&
        cmSystemTools::FileIsDirectory(file)) {
      this->SetError(cmStrCat(modeName, " given directory \""_s, relFile,
                              "\" to install."_s));
      return false;
    }
    // Store the file for installation.
    absFiles.push_back(std::move(file));
  }
  return true;
}

std::string Helper::GetRuntimeDestination(
  cmInstallCommandArguments const* args) const
{
  if (args && !args->GetDestination().empty()) {
    return args->GetDestination();
  }
  return cm::InstallDirs::GetRuntimeDirectory(this->Makefile);
}

std::string Helper::GetArchiveDestination(
  cmInstallCommandArguments const* args) const
{
  if (args && !args->GetDestination().empty()) {
    return args->GetDestination();
  }
  return cm::InstallDirs::GetArchiveDirectory(this->Makefile);
}

std::string Helper::GetLibraryDestination(
  cmInstallCommandArguments const* args) const
{
  if (args && !args->GetDestination().empty()) {
    return args->GetDestination();
  }
  return cm::InstallDirs::GetLibraryDirectory(this->Makefile);
}

std::string Helper::GetCxxModulesBmiDestination(
  cmInstallCommandArguments const* args) const
{
  if (args) {
    return args->GetDestination();
  }
  return {};
}

std::string Helper::GetIncludeDestination(
  cmInstallCommandArguments const* args) const
{
  if (args && !args->GetDestination().empty()) {
    return args->GetDestination();
  }
  return cm::InstallDirs::GetIncludeDirectory(this->Makefile);
}

std::string Helper::GetDestinationForType(
  cmInstallCommandArguments const* args, std::string const& type) const
{
  if (args && !args->GetDestination().empty()) {
    return args->GetDestination();
  }
  return cm::InstallDirs::GetDirectoryForType(this->Makefile, type);
}

} // namespace

bool cmInstallCommand(std::vector<std::string> const& args,
                      cmExecutionStatus& status)
{
  // Allow calling with no arguments so that arguments may be built up
  // using a variable that may be left empty.
  if (args.empty()) {
    return true;
  }

  // Enable the install target.
  status.GetMakefile().GetGlobalGenerator()->EnableInstallTarget();

  static cmSubcommandTable const subcommand{
    { "SCRIPT"_s, HandleScriptMode },
    { "CODE"_s, HandleScriptMode },
    { "TARGETS"_s, HandleTargetsMode },
    { "IMPORTED_RUNTIME_ARTIFACTS"_s, HandleImportedRuntimeArtifactsMode },
    { "FILES"_s, HandleFilesMode },
    { "PROGRAMS"_s, HandleFilesMode },
    { "DIRECTORY"_s, HandleDirectoryMode },
    { "EXPORT"_s, HandleExportMode },
    { "EXPORT_ANDROID_MK"_s, HandleExportAndroidMKMode },
    { "PACKAGE_INFO"_s, HandlePackageInfoMode },
    { "RUNTIME_DEPENDENCY_SET"_s, HandleRuntimeDependencySetMode },
    { "SBOM"_s, HandleSbomMode }
  };

  return subcommand(args[0], args, status);
}
