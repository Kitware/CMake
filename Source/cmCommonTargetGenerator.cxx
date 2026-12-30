/* Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
   file LICENSE.rst or https://cmake.org/licensing for details.  */
#include "cmCommonTargetGenerator.h"

#include <algorithm>
#include <cassert>
#include <string_view>
#include <utility>

#include <cm/filesystem>
#include <cmext/algorithm>
#include <cmext/string_view>

#include "cmComputeLinkInformation.h"
#include "cmGenExContext.h"
#include "cmGeneratorExpression.h"
#include "cmGeneratorExpressionDAGChecker.h"
#include "cmGeneratorFileSet.h"
#include "cmGeneratorTarget.h"
#include "cmGlobalCommonGenerator.h"
#include "cmGlobalGenerator.h"
#include "cmList.h"
#include "cmListFileCache.h"
#include "cmLocalCommonGenerator.h"
#include "cmLocalGenerator.h"
#include "cmMakefile.h"
#include "cmMessageType.h"
#include "cmOutputConverter.h"
#include "cmRange.h"
#include "cmSourceFile.h"
#include "cmState.h"
#include "cmStringAlgorithms.h"
#include "cmSystemTools.h"
#include "cmTargetTypes.h"
#include "cmValue.h"

namespace {
bool LinkedTargetHasModules(cmGeneratorTarget const* target,
                            std::string const& lang, std::string const& config,
                            cmGlobalCommonGenerator const* gg,
                            cmGeneratorTarget const* currentTarget)
{
  if (!target) {
    return false;
  }
  if (lang == "CXX"_s && target->HasCxxImportModuleErrors()) {
    return true;
  }
  if (target->IsImported()) {
    return false;
  }
  if (!gg->TargetOrderIndexLess(target, currentTarget)) {
    return false;
  }
  if (target->GetType() == cm::TargetType::INTERFACE_LIBRARY &&
      !target->IsSynthetic()) {
    return false;
  }
  if (lang == "CXX"_s && target->HaveCxx20ModuleSources()) {
    return true;
  }
  if (lang == "Fortran"_s && target->HaveFortranSources(config)) {
    return true;
  }
  return false;
}
}

cmCommonTargetGenerator::cmCommonTargetGenerator(cmGeneratorTarget* target)
  : GeneratorTarget(target)
  , Makefile(target->Makefile)
  , LocalCommonGenerator(
      static_cast<cmLocalCommonGenerator*>(target->LocalGenerator))
  , GlobalCommonGenerator(static_cast<cmGlobalCommonGenerator*>(
      target->LocalGenerator->GetGlobalGenerator()))
  , ConfigNames(this->LocalCommonGenerator->GetConfigNames())
{
}

cmCommonTargetGenerator::~cmCommonTargetGenerator() = default;

std::vector<std::string> const& cmCommonTargetGenerator::GetConfigNames() const
{
  return this->ConfigNames;
}

cmValue cmCommonTargetGenerator::GetFeature(std::string const& feature,
                                            std::string const& config)
{
  return this->GeneratorTarget->GetFeature(feature, config);
}

void cmCommonTargetGenerator::AppendFortranFormatFlags(
  std::string& flags, cmSourceFile const& source)
{
  cmValue const sourceFormat = source.GetProperty("Fortran_FORMAT");
  cmOutputConverter::FortranFormat format =
    cmOutputConverter::GetFortranFormat(*sourceFormat);
  if (format == cmOutputConverter::FortranFormatNone) {
    cmValue const targetFormat =
      this->GeneratorTarget->GetProperty("Fortran_FORMAT");
    format = cmOutputConverter::GetFortranFormat(*targetFormat);
  }
  char const* var = nullptr;
  switch (format) {
    case cmOutputConverter::FortranFormatFixed:
      var = "CMAKE_Fortran_FORMAT_FIXED_FLAG";
      break;
    case cmOutputConverter::FortranFormatFree:
      var = "CMAKE_Fortran_FORMAT_FREE_FLAG";
      break;
    default:
      break;
  }
  if (var) {
    this->LocalCommonGenerator->AppendFlags(
      flags, this->Makefile->GetSafeDefinition(var));
  }
}

cmOutputConverter::FortranPreprocess
cmCommonTargetGenerator::GetFortranPreprocess(cmSourceFile const& source) const
{
  cmValue const sourcePreprocess = source.GetProperty("Fortran_PREPROCESS");
  cmOutputConverter::FortranPreprocess preprocess =
    cmOutputConverter::GetFortranPreprocess(*sourcePreprocess);
  if (preprocess == cmOutputConverter::FortranPreprocess::Unset) {
    cmValue const targetPreprocess =
      this->GeneratorTarget->GetProperty("Fortran_PREPROCESS");
    preprocess = cmOutputConverter::GetFortranPreprocess(*targetPreprocess);
  }
  return preprocess;
}

void cmCommonTargetGenerator::AppendFortranPreprocessFlags(
  std::string& flags, cmSourceFile const& source,
  PreprocessFlagsRequired requiresPreprocessFlags)
{
  char const* var = nullptr;
  switch (this->GetFortranPreprocess(source)) {
    case cmOutputConverter::FortranPreprocess::Needed:
      if (requiresPreprocessFlags == PreprocessFlagsRequired::YES) {
        var = "CMAKE_Fortran_COMPILE_OPTIONS_PREPROCESS_ON";
      }
      break;
    case cmOutputConverter::FortranPreprocess::NotNeeded:
      var = "CMAKE_Fortran_COMPILE_OPTIONS_PREPROCESS_OFF";
      break;
    default:
      break;
  }
  if (var) {
    this->LocalCommonGenerator->AppendCompileOptions(
      flags, this->Makefile->GetSafeDefinition(var));
  }
}

std::string cmCommonTargetGenerator::GetPreprocessedFileName(
  cmSourceFile const& source) const
{
  // Choose an extension to compile already-preprocessed source.
  std::string ppExt = source.GetExtension();
  if (cmHasPrefix(ppExt, 'F')) {
    // Some Fortran compilers automatically enable preprocessing for
    // upper-case extensions.  Since the source is already preprocessed,
    // use a lower-case extension.
    ppExt = cmSystemTools::LowerCase(ppExt);
  }
  if (ppExt == "fpp") {
    // Some Fortran compilers automatically enable preprocessing for
    // the ".fpp" extension.  Since the source is already preprocessed,
    // use the ".f" extension.
    ppExt = "f";
  }

  // Take the object file name and replace the extension.
  std::string const& objName = this->GeneratorTarget->GetObjectName(&source);
  std::string const& objExt =
    this->GlobalCommonGenerator->GetLanguageOutputExtension(source);
  assert(objName.size() >= objExt.size());
  return cmStrCat(objName.substr(0, objName.size() - objExt.size()), "-pp."_s,
                  ppExt);
}

std::string cmCommonTargetGenerator::GetFlags(std::string const& lang,
                                              std::string const& config,
                                              std::string const& arch)
{
  std::string const key = cmStrCat(config, arch);

  auto i = this->Configs[key].FlagsByLanguage.find(lang);
  if (i == this->Configs[key].FlagsByLanguage.end()) {
    std::string flags;

    this->LocalCommonGenerator->GetTargetCompileFlags(
      this->GeneratorTarget, config, lang, flags, arch);

    ByLanguageMap::value_type entry(lang, flags);
    i = this->Configs[key].FlagsByLanguage.insert(entry).first;
  }
  return i->second;
}

std::string cmCommonTargetGenerator::GetDefines(std::string const& lang,
                                                std::string const& config)
{
  auto i = this->Configs[config].DefinesByLanguage.find(lang);
  if (i == this->Configs[config].DefinesByLanguage.end()) {
    std::set<std::string> defines;
    this->LocalCommonGenerator->GetTargetDefines(this->GeneratorTarget, config,
                                                 lang, defines);

    std::string definesString;
    this->LocalCommonGenerator->JoinDefines(defines, definesString, lang);

    ByLanguageMap::value_type entry(lang, definesString);
    i = this->Configs[config].DefinesByLanguage.insert(entry).first;
  }
  return i->second;
}

std::string cmCommonTargetGenerator::GetIncludes(std::string const& lang,
                                                 std::string const& config)
{
  auto i = this->Configs[config].IncludesByLanguage.find(lang);
  if (i == this->Configs[config].IncludesByLanguage.end()) {
    std::string includes;
    this->AddIncludeFlags(includes, lang, config);
    ByLanguageMap::value_type entry(lang, includes);
    i = this->Configs[config].IncludesByLanguage.insert(entry).first;
  }
  return i->second;
}

cmCommonTargetGenerator::LinkedTargetDirs
cmCommonTargetGenerator::GetLinkedTargetDirectories(
  std::string const& lang, std::string const& config) const
{
  LinkedTargetDirs dirs;
  std::set<cmGeneratorTarget const*> forwardEmitted;
  std::set<cmGeneratorTarget const*> directEmitted;
  cmGlobalCommonGenerator* const gg = this->GlobalCommonGenerator;

  enum class Forwarding
  {
    Yes,
    No
  };

  if (cmComputeLinkInformation* cli =
        this->GeneratorTarget->GetLinkInformation(config)) {

    auto findSyntheticTarget =
      [this, &config,
       cli](cmGeneratorTarget const* linkee) -> cmGeneratorTarget const* {
      if (!linkee) {
        return nullptr;
      }

      // Check the map of direct synthetic dependencies for a substitute
      auto const& synthDeps = this->GeneratorTarget->GetSyntheticDeps(config);
      auto it = synthDeps.find(linkee);
      if (it != synthDeps.end() && !it->second.empty()) {
        return *it->second.begin();
      }

      // Check linked targets to find synthetic targets for transitive deps
      std::vector<cmGeneratorTarget const*> pending;
      std::set<cmGeneratorTarget const*> visited;
      for (auto const& dep : synthDeps) {
        for (auto const* synth : dep.second) {
          if (synth && visited.insert(synth).second) {
            pending.push_back(synth);
          }
        }
      }

      // Also seed the search from direct linked targets that have
      // CXX20 module sources, in case they hold synthetic deps for
      // transitive dependencies that we need to inherit. Skip targets
      // that already have synthetic substitutes in our own synthDeps
      // (their transitive deps will be explored via the substitute).
      for (auto const& item : cli->GetItems()) {
        if (item.Target && item.Target->HaveCxx20ModuleSources() &&
            !cm::contains(synthDeps, item.Target) &&
            visited.insert(item.Target).second) {
          pending.push_back(item.Target);
        }
      }

      while (!pending.empty()) {
        auto const* current = pending.back();
        pending.pop_back();
        auto const& transitiveSynthDeps = current->GetSyntheticDeps(config);
        auto itLinkeeSynth = transitiveSynthDeps.find(linkee);
        if (itLinkeeSynth != transitiveSynthDeps.end() &&
            !itLinkeeSynth->second.empty()) {
          return *itLinkeeSynth->second.begin();
        }
        for (auto const& entry : transitiveSynthDeps) {
          for (auto const* synth : entry.second) {
            if (synth && visited.insert(synth).second) {
              pending.push_back(synth);
            }
          }
        }
      }

      return nullptr;
    };

    auto addLinkedTarget = [this, &lang, &config, &dirs, &directEmitted,
                            &forwardEmitted, &findSyntheticTarget,
                            gg](cmGeneratorTarget const* linkee,
                                Forwarding forward) {
      // Check if the linkee has a synthetic target to use for importing
      cmGeneratorTarget const* mappedLinkee = linkee;
      if (cmGeneratorTarget const* synth = findSyntheticTarget(linkee)) {
        mappedLinkee = synth;
      }

      if (mappedLinkee &&
          LinkedTargetHasModules(mappedLinkee, lang, config, gg,
                                 this->GeneratorTarget)) {
        cmLocalGenerator* lg = mappedLinkee->GetLocalGenerator();
        std::string directory = mappedLinkee->GetSupportDirectory();
        if (lg->GetGlobalGenerator()->IsMultiConfig()) {
          directory = cmStrCat(std::move(directory), '/', config);
        }
        if (forward == Forwarding::Yes &&
            forwardEmitted.insert(mappedLinkee).second) {
          dirs.Forward.push_back(directory);
        }
        if (directEmitted.insert(mappedLinkee).second) {
          dirs.Direct.emplace_back(directory);
        }
      }
    };
    for (cmComputeLinkInformation::Item const& item : cli->GetItems()) {
      if (item.Target) {
        addLinkedTarget(item.Target, Forwarding::No);
      } else if (item.ObjectSource && lang == "Fortran"_s
                 /* Object source files do not have a language associated with
                    them. */
                 /* && item.ObjectSource->GetLanguage() == "Fortran"_s*/) {
        // Fortran modules provided by `$<TARGET_OBJECTS>` as linked items
        // should be collated for use in this target.
        addLinkedTarget(this->LocalCommonGenerator->FindGeneratorTargetToUse(
                          item.ObjectSource->GetObjectLibrary()),
                        Forwarding::Yes);
      }
    }
    for (cmGeneratorTarget const* target : cli->GetExternalObjectTargets()) {
      addLinkedTarget(target, Forwarding::No);
    }
    if (lang == "Fortran"_s) {
      // Fortran modules provided by `$<TARGET_OBJECTS>` as sources should be
      // collated for use in this target.
      for (cmGeneratorTarget const* target :
           this->GeneratorTarget->GetSourceObjectLibraries(config)) {
        addLinkedTarget(target, Forwarding::Yes);
      }
    }
  }
  return dirs;
}

std::string cmCommonTargetGenerator::ComputeTargetCompilePDB(
  std::string const& config, cmSourceFile const* source) const
{
  std::string compilePdbPath;
  if (this->GeneratorTarget->GetType() > cm::TargetType::OBJECT_LIBRARY) {
    return compilePdbPath;
  }

  compilePdbPath = this->GeneratorTarget->GetCompilePDBPath(config, source);
  if (compilePdbPath.empty()) {
    // Match VS default: `$(IntDir)vc$(PlatformToolsetVersion).pdb`.
    // A trailing slash tells the toolchain to add its default file name.
    compilePdbPath = this->GeneratorTarget->GetSupportDirectory();
    if (this->GlobalCommonGenerator->IsMultiConfig()) {
      compilePdbPath = cmStrCat(std::move(compilePdbPath), '/', config);
    }
    compilePdbPath += '/';
    if (this->GeneratorTarget->GetType() == cm::TargetType::STATIC_LIBRARY) {
      // Match VS default for static libs: `$(IntDir)$(ProjectName).pdb`.
      compilePdbPath = cmStrCat(std::move(compilePdbPath),
                                this->GeneratorTarget->GetName(), ".pdb"_s);
    }
  }

  return compilePdbPath;
}

std::string cmCommonTargetGenerator::GetManifests(std::string const& config)
{
  std::vector<cmSourceFile const*> manifestSources;
  this->GeneratorTarget->GetManifests(manifestSources, config);

  std::vector<std::string> manifests;
  manifests.reserve(manifestSources.size());

  std::string const lang = this->GeneratorTarget->GetLinkerLanguage(config);
  std::string const manifestFlag = this->Makefile->GetDefinition(
    cmStrCat("CMAKE_"_s, lang, "_LINKER_MANIFEST_FLAG"_s));
  for (cmSourceFile const* manifestSource : manifestSources) {
    manifests.push_back(manifestFlag +
                        this->LocalCommonGenerator->ConvertToOutputFormat(
                          this->LocalCommonGenerator->MaybeRelativeToWorkDir(
                            manifestSource->GetFullPath()),
                          cmOutputConverter::SHELL));
  }

  return cmJoin(manifests, " "_s);
}

std::string cmCommonTargetGenerator::GetAIXExports()
{
  std::string aixExports;
  if (this->GeneratorTarget->IsAIX()) {
    if (cmValue exportAll =
          this->GeneratorTarget->GetProperty("AIX_EXPORT_ALL_SYMBOLS")) {
      if (exportAll.IsOff()) {
        aixExports = "-n";
      }
    }
  }
  return aixExports;
}

void cmCommonTargetGenerator::AppendOSXVerFlag(std::string& flags,
                                               std::string const& lang,
                                               char const* name,
                                               bool useSOVersion)
{
  // Lookup the flag to specify the version.
  std::string const flagVar =
    cmStrCat("CMAKE_"_s, lang, "_OSX_"_s, name, "_VERSION_FLAG"_s);
  cmValue flag = this->Makefile->GetDefinition(flagVar);

  // Skip if no such flag.
  if (!flag) {
    return;
  }

  // Lookup the target version information.
  int major;
  int minor;
  int patch;
  std::string const prop = cmStrCat("MACHO_"_s, name, "_VERSION"_s);
  std::string const fallbackProp = useSOVersion ? "SOVERSION" : "VERSION";
  this->GeneratorTarget->GetTargetVersionFallback(prop, fallbackProp, major,
                                                  minor, patch);
  if (major > 0 || minor > 0 || patch > 0) {
    // Append the flag since a non-zero version is specified.
    std::string versionFlag = cmStrCat(*flag, major, '.', minor, '.', patch);
    this->LocalCommonGenerator->AppendFlags(flags, versionFlag);
  }
}

std::vector<std::string> cmCommonTargetGenerator::GetCompilerLauncher(
  std::string const& lang, std::string const& config)
{
  std::vector<std::string> compilerLauncher;
  if (cmGeneratorTarget::CanUseCompilerLauncher(lang)) {
    // FIXME(#27402,#28110): The FASTBuild generator's limitations w.r.t.
    // shell escaping and command line ordering means we can't support
    // wrappers for now.
    if (!this->GlobalCommonGenerator->IsFastbuild()) {
      // Wrappers go outside of the launcher.
      compilerLauncher = this->ParseWrappers(
        this->GeneratorTarget->GetCompileWrappers(config, lang),
        "CMAKE_COMPILE_WRAPPER_"_s, "COMPILE_WRAPPERS"_s,
        this->GeneratorTarget->GetName(), config, lang);
    }

    std::string const propName = cmStrCat(lang, "_COMPILER_LAUNCHER"_s);
    cmValue cLauncherValue = this->GeneratorTarget->GetProperty(propName);
    std::string const evaluatedCLauncher = cmGeneratorExpression::Evaluate(
      *cLauncherValue, this->GeneratorTarget->GetLocalGenerator(), config,
      this->GeneratorTarget, nullptr, this->GeneratorTarget, lang);
    if (!evaluatedCLauncher.empty()) {
      cm::append(compilerLauncher,
                 cmList{ evaluatedCLauncher, cmList::EmptyElements::Yes });
    }
  }
  return compilerLauncher;
}

bool cmCommonTargetGenerator::SkipLinting(
  cmSourceFile const& source, cmGeneratorFileSet const* fileSet) const
{
  cmValue const fileSetValue =
    fileSet ? fileSet->GetProperty("SKIP_LINTING") : nullptr;
  if (fileSetValue.IsSet()) {
    return fileSetValue.IsOn();
  }
  cmValue const sourceValue = source.GetProperty("SKIP_LINTING");
  if (sourceValue.IsSet()) {
    return sourceValue.IsOn();
  }
  return this->GeneratorTarget->GetPropertyAsBool("SKIP_LINTING");
}

std::string cmCommonTargetGenerator::GenerateCodeCheckRules(
  cmSourceFile const& source, std::vector<std::string>& compilerLauncher,
  std::string const& cmakeCmd, std::string const& config,
  std::function<std::string(std::string const&)> const& pathConverter)
{
  std::string const lang =
    this->GeneratorTarget->GetSourceFileLanguage(&source, config);
  std::string tidy;
  std::string iwyu;
  std::string cpplint;
  std::string cppcheck;
  std::string icstat;
  std::string pvs;

  auto evaluateProp = [&](std::string const& prop) -> std::string {
    cmValue const value = this->GeneratorTarget->GetProperty(prop);
    if (!value) {
      return std::string{};
    }
    std::string evaluatedProp = cmGeneratorExpression::Evaluate(
      *value, this->GeneratorTarget->GetLocalGenerator(), config,
      this->GeneratorTarget, nullptr, this->GeneratorTarget, lang);
    return evaluatedProp;
  };
  std::string const tidyProp = cmStrCat(lang, "_CLANG_TIDY"_s);
  tidy = evaluateProp(tidyProp);

  if (lang == "C"_s || lang == "CXX"_s) {
    std::string const iwyuProp = cmStrCat(lang, "_INCLUDE_WHAT_YOU_USE"_s);
    iwyu = evaluateProp(iwyuProp);

    std::string const cpplintProp = cmStrCat(lang, "_CPPLINT"_s);
    cpplint = evaluateProp(cpplintProp);

    std::string const cppcheckProp = cmStrCat(lang, "_CPPCHECK"_s);
    cppcheck = evaluateProp(cppcheckProp);

    std::string const icstatProp = cmStrCat(lang, "_ICSTAT"_s);
    icstat = evaluateProp(icstatProp);

    std::string const pvsProp = cmStrCat(lang, "_PVS_STUDIO"_s);
    pvs = evaluateProp(pvsProp);
  }

  if (iwyu.empty() && tidy.empty() && cpplint.empty() && cppcheck.empty() &&
      icstat.empty() && pvs.empty()) {
    return {};
  }

  std::string codeCheck = cmStrCat(cmakeCmd, " -E __run_co_compile"_s);
  if (!compilerLauncher.empty()) {
    // In __run_co_compile case the launcher command is supplied
    // via --launcher=<list> and consumed
    for (std::string& arg : compilerLauncher) {
      cmSystemTools::ReplaceString(arg, ";", "\\;");
    }
    codeCheck =
      cmStrCat(std::move(codeCheck), " --launcher="_s,
               this->GeneratorTarget->GetLocalGenerator()->EscapeForShell(
                 cmJoin(compilerLauncher, ";"_s)));
    compilerLauncher.clear();
  }
  if (!iwyu.empty()) {
    // Only add --driver-mode if it is not already specified, as adding
    // it unconditionally might override a user-specified driver-mode
    if (iwyu.find("--driver-mode="_s) == std::string::npos) {
      cmValue const p = this->Makefile->GetDefinition(
        cmStrCat("CMAKE_"_s, lang, "_INCLUDE_WHAT_YOU_USE_DRIVER_MODE"_s));
      std::string driverMode;

      if (!p.IsEmpty()) {
        driverMode = *p;
      } else {
        driverMode = lang == "C"_s ? "gcc"_s : "g++"_s;
      }

      codeCheck =
        cmStrCat(std::move(codeCheck), " --iwyu="_s,
                 this->GeneratorTarget->GetLocalGenerator()->EscapeForShell(
                   cmStrCat(iwyu, ";--driver-mode="_s, driverMode)));
    } else {
      codeCheck = cmStrCat(
        std::move(codeCheck), " --iwyu="_s,
        this->GeneratorTarget->GetLocalGenerator()->EscapeForShell(iwyu));
    }
  }
  if (!tidy.empty()) {
    codeCheck += " --tidy="_s;
    cmValue const p = this->Makefile->GetDefinition(
      cmStrCat("CMAKE_"_s, lang, "_CLANG_TIDY_DRIVER_MODE"_s));
    std::string driverMode;
    if (!p.IsEmpty()) {
      driverMode = *p;
    } else {
      driverMode = lang == "C"_s ? "gcc"_s : "g++"_s;
    }

    std::string const generatorName = this->GlobalCommonGenerator->GetName();
    std::string const clangTidyExportFixesDir =
      this->GeneratorTarget->GetClangTidyExportFixesDirectory(lang);
    std::string fixesFile = this->GetClangTidyReplacementsFilePath(
      clangTidyExportFixesDir, source, config);
    std::string exportFixes;
    if (!clangTidyExportFixesDir.empty()) {
      this->GlobalCommonGenerator->AddClangTidyExportFixesDir(
        clangTidyExportFixesDir);
    }
    bool const isMake = generatorName.find("Make"_s) != std::string::npos;
    if (isMake || this->GlobalCommonGenerator->IsNinja() ||
        this->GlobalCommonGenerator->IsFastbuild()) {
      if (!clangTidyExportFixesDir.empty()) {
        this->GlobalCommonGenerator->AddClangTidyExportFixesFile(fixesFile);
        cmSystemTools::MakeDirectory(
          cmSystemTools::GetFilenamePath(fixesFile));
        if (isMake) {
          fixesFile =
            this->LocalCommonGenerator->MaybeRelativeToCurBinDir(fixesFile);
        } else if (pathConverter) {
          fixesFile = pathConverter(fixesFile);
        }
        exportFixes = cmStrCat(";--export-fixes="_s, fixesFile);
      }
      codeCheck += this->LocalCommonGenerator->EscapeForShell(
        cmStrCat(tidy, ";--extra-arg-before=--driver-mode="_s, driverMode,
                 exportFixes));
    }
  }
  if (!pvs.empty()) {
    cmMakefile* mf = this->GeneratorTarget->GetLocalGenerator()->GetMakefile();
    std::string extraPvsArgs;
    if (lang == "CXX"_s) {
      extraPvsArgs =
        cmStrCat(";--cxx;"_s, mf->GetDefinition("CMAKE_CXX_COMPILER"));
    } else if (lang == "C"_s) {
      extraPvsArgs =
        cmStrCat(";--cc;"_s, mf->GetDefinition("CMAKE_C_COMPILER"));
    }
    // cocompile args
    codeCheck = cmStrCat(
      std::move(codeCheck), " --pvs-studio="_s,
      this->GeneratorTarget->GetLocalGenerator()->EscapeForShell(
        cmStrCat(pvs, extraPvsArgs)),
      " --object="_s,
      this->GeneratorTarget->GetLocalGenerator()->ConvertToOutputFormat(
        cmSystemTools::CollapseFullPath(
          cmStrCat(this->GeneratorTarget->GetObjectDirectory(config), '/',
                   this->GeneratorTarget->GetObjectName(&source))),
        cmOutputConverter::SHELL));
  }
  if (!cpplint.empty()) {
    codeCheck = cmStrCat(
      std::move(codeCheck), " --cpplint="_s,
      this->GeneratorTarget->GetLocalGenerator()->EscapeForShell(cpplint));
  }
  if (!cppcheck.empty()) {
    codeCheck = cmStrCat(
      std::move(codeCheck), " --cppcheck="_s,
      this->GeneratorTarget->GetLocalGenerator()->EscapeForShell(cppcheck));
  }
  if (!icstat.empty()) {
    // Unless specified otherwise via CMAKE_<LANG>_ICSTAT,
    // populate the icstat command line using default options
    // for its mandatory parameters.
    std::string checksParam{};
    if (icstat.find("--checks="_s) == std::string::npos) {
      std::string const checksFile{ "cstat_sel_checks.txt" };
      checksParam = cmStrCat(";--checks="_s, checksFile);
    }
    std::string dbParam{};
    if (icstat.find("--db="_s) == std::string::npos) {
      std::string const dbFile{ "cstat.db" };
      dbParam = cmStrCat(";--db="_s, dbFile);
    }
    std::string_view const analyzeCmd = ";analyze"_s;
    codeCheck =
      cmStrCat(std::move(codeCheck), " --icstat="_s,
               this->GeneratorTarget->GetLocalGenerator()->EscapeForShell(
                 cmStrCat(icstat, checksParam, dbParam, analyzeCmd)));
  }
  if (!tidy.empty() || (!cpplint.empty()) || (!cppcheck.empty()) ||
      !pvs.empty() || !icstat.empty()) {
    codeCheck = cmStrCat(
      std::move(codeCheck), " --source="_s,
      this->GeneratorTarget->GetLocalGenerator()->ConvertToOutputFormat(
        source.GetFullPath(), cmOutputConverter::SHELL));
  }
  codeCheck += " -- "_s;
  return codeCheck;
}

std::vector<std::string> cmCommonTargetGenerator::GetLinkerLauncher(
  std::string const& config)
{
  std::vector<std::string> linkLauncher;
  std::string const lang = this->GeneratorTarget->GetLinkerLanguage(config);

  // FIXME(#27402,#28110): The FASTBuild generator's limitations w.r.t.
  // shell escaping and command line ordering means we can't support
  // wrappers for now.
  if (!this->GlobalCommonGenerator->IsFastbuild()) {
    // Wrappers go outside of the launcher.
    linkLauncher =
      this->ParseWrappers(this->GeneratorTarget->GetLinkWrappers(config, lang),
                          "CMAKE_LINK_WRAPPER_"_s, "LINK_WRAPPERS"_s,
                          this->GeneratorTarget->GetName(), config, lang);
  }

  std::string const propName = cmStrCat(lang, "_LINKER_LAUNCHER"_s);
  cmValue launcherProp = this->GeneratorTarget->GetProperty(propName);
  if (!launcherProp.IsEmpty()) {
    cm::GenEx::Context context(this->LocalCommonGenerator, config, lang);
    cmGeneratorExpressionDAGChecker dagChecker{ this->GeneratorTarget,
                                                propName, nullptr, nullptr,
                                                context };

    std::string const evaluatedLinkLauncher = cmGeneratorExpression::Evaluate(
      *launcherProp, context.LG, context.Config, this->GeneratorTarget,
      &dagChecker, this->GeneratorTarget, context.Language);
    if (!evaluatedLinkLauncher.empty()) {
      cm::append(linkLauncher,
                 cmList{ evaluatedLinkLauncher, cmList::EmptyElements::Yes });
    }
  }
  return linkLauncher;
}

std::string cmCommonTargetGenerator::ConvertLauncherToShell(
  std::vector<std::string> const& launcher) const
{
  if (launcher.empty()) {
    return std::string{};
  }

  std::vector<std::string> args = launcher;
  args[0] = this->LocalCommonGenerator->ConvertToOutputFormat(
    args[0], cmOutputConverter::SHELL);
  for (std::string& arg : cmMakeRange(args.begin() + 1, args.end())) {
    arg = this->LocalCommonGenerator->EscapeForShell(arg);
  }
  return cmJoin(args, " ");
}

bool cmCommonTargetGenerator::HaveRequiredLanguages(
  std::vector<cmSourceFile const*> const& sources, std::string const& config,
  std::set<std::string>& languagesNeeded) const
{
  for (cmSourceFile const* sf : sources) {
    languagesNeeded.insert(
      this->GeneratorTarget->GetSourceFileLanguage(sf, config));
  }

  cmMakefile* makefile = this->Makefile;
  cmState const* state = makefile->GetState();
  auto isLanguageEnabled = [&state,
                            &makefile](std::string const& lang) -> bool {
    bool const valid = state->GetLanguageEnabled(lang);
    if (!valid) {
      makefile->IssueMessage(
        MessageType::FATAL_ERROR,
        cmStrCat("The language "_s, lang,
                 " was requested for compilation but was not enabled."
                 " To enable a language it needs to be specified in a"
                 " 'project' or 'enable_language' command in the root"
                 " CMakeLists.txt"_s));
    }
    return valid;
  };
  return std::all_of(languagesNeeded.cbegin(), languagesNeeded.cend(),
                     isLanguageEnabled);
}

void cmCommonTargetGenerator::ComputeRustFlagsForObjects(
  std::string& linkCrates, std::string& nativeObjects,
  std::vector<std::string> const& objects)
{
  auto const processObject = [&](std::string const& obj) {
    cm::filesystem::path const objPath(obj);
    if (objPath.extension() == ".rlib") {
      // Drop the "lib..." prefix and the ".rs" suffix. The prefix is required
      // by Rust on the crate rlib file, but is hidden from the user when using
      // the crate from Rust source code, so we drop it to be consistent with
      // common usage in Rust.
      std::string objStem = objPath.stem().string();
      objStem = objStem.substr(3, objStem.length() - 6);
      linkCrates =
        cmStrCat(std::move(linkCrates), " --extern="_s, objStem, '=',
                 this->LocalCommonGenerator->ConvertToOutputFormat(
                   obj, cmOutputConverter::SHELL));
    } else {
      nativeObjects =
        cmStrCat(std::move(nativeObjects), " -Clink-arg="_s,
                 this->LocalCommonGenerator->ConvertToOutputFormat(
                   obj, cmOutputConverter::SHELL));
    }
  };
  for (std::string const& obj : objects) {
    processObject(obj);
  }
}

std::vector<std::string> cmCommonTargetGenerator::ParseWrappers(
  std::vector<BT<std::string>> const& wrappers, std::string_view prefix,
  std::string_view targetPropName, std::string const& targetName,
  std::string const& config, std::string const& lang) const
{
  std::vector<std::string> wrapperCommandLine;
  if (wrappers.empty()) {
    return wrapperCommandLine;
  }

  cm::GenEx::Context context(this->LocalCommonGenerator, config, lang);

  for (BT<std::string> const& wrapper : wrappers) {
    std::string const wrapperPropName = cmStrCat(prefix, wrapper.Value);
    cmValue globalPropValue =
      this->Makefile->GetState()->GetGlobalProperty(wrapperPropName);
    if (!globalPropValue.IsSet()) {
      this->Makefile->IssueMessage(
        MessageType::FATAL_ERROR,
        cmStrCat("Specified wrapper \'"_s, wrapper.Value, "\' for target \'"_s,
                 targetName, "\' does not exist. Set the GLOBAL property \'"_s,
                 wrapperPropName, "\'."_s),
        wrapper.Backtrace);
      return {};
    }

    cmGeneratorExpressionDAGChecker dagChecker{ this->GeneratorTarget,
                                                std::string(targetPropName),
                                                nullptr, nullptr, context };
    std::string const evaluatedWrapper = cmGeneratorExpression::Evaluate(
      *globalPropValue, context.LG, context.Config, this->GeneratorTarget,
      &dagChecker, this->GeneratorTarget, context.Language);
    // An empty definition is a no-op wrapper, but empty arguments within a
    // non-empty definition must reach the command line.
    if (!evaluatedWrapper.empty()) {
      cm::append(wrapperCommandLine,
                 cmList{ evaluatedWrapper, cmList::EmptyElements::Yes });
    }
  }

  return wrapperCommandLine;
}
