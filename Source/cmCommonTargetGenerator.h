/* Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
   file LICENSE.rst or https://cmake.org/licensing for details.  */
#pragma once

#include "cmConfigure.h" // IWYU pragma: keep

#include <functional>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "cmOutputConverter.h"
#include "cmValue.h"

template <typename T>
class BT;
class cmGeneratorFileSet;
class cmGeneratorTarget;
class cmGlobalCommonGenerator;
class cmLocalCommonGenerator;
class cmMakefile;
class cmSourceFile;

/** \class cmCommonTargetGenerator
 * \brief Common infrastructure for Makefile and Ninja per-target generators
 */
class cmCommonTargetGenerator
{
public:
  cmCommonTargetGenerator(cmGeneratorTarget* target);
  virtual ~cmCommonTargetGenerator();

  std::vector<std::string> const& GetConfigNames() const;

protected:
  // Feature query methods.
  cmValue GetFeature(std::string const& feature, std::string const& config);

  cmGeneratorTarget* GeneratorTarget;
  cmMakefile* Makefile;
  cmLocalCommonGenerator* LocalCommonGenerator;
  cmGlobalCommonGenerator* GlobalCommonGenerator;
  std::vector<std::string> ConfigNames;
  bool UseLWYU = false;

  void AppendFortranFormatFlags(std::string& flags,
                                cmSourceFile const& source);

  cmOutputConverter::FortranPreprocess GetFortranPreprocess(
    cmSourceFile const& source) const;

  enum class PreprocessFlagsRequired
  {
    YES,
    NO
  };
  void AppendFortranPreprocessFlags(
    std::string& flags, cmSourceFile const& source,
    PreprocessFlagsRequired requiresPreprocessFlags =
      PreprocessFlagsRequired::YES);

  std::string GetPreprocessedFileName(cmSourceFile const& source) const;

  virtual void AddIncludeFlags(std::string& flags, std::string const& lang,
                               std::string const& config) = 0;
  virtual std::string GetClangTidyReplacementsFilePath(
    std::string const& directory, cmSourceFile const& source,
    std::string const& config) const = 0;

  void AppendOSXVerFlag(std::string& flags, std::string const& lang,
                        char const* name, bool useSOVersion);

  std::string GetFlags(std::string const& lang, std::string const& config,
                       std::string const& arch = std::string());
  std::string GetDefines(std::string const& lang, std::string const& config);
  std::string GetIncludes(std::string const& lang, std::string const& config);
  std::string GetManifests(std::string const& config);
  std::string GetAIXExports();
  bool SkipLinting(cmSourceFile const& source,
                   cmGeneratorFileSet const* fileSet) const;
  std::string GenerateCodeCheckRules(
    cmSourceFile const& source, std::vector<std::string>& compilerLauncher,
    std::string const& cmakeCmd, std::string const& config,
    std::function<std::string(std::string const&)> const& pathConverter);

  std::vector<std::string> GetCompilerLauncher(std::string const& lang,
                                               std::string const& config);

  struct LinkedTargetDirs
  {
    std::vector<std::string> Direct;
    std::vector<std::string> Forward;
  };

  LinkedTargetDirs GetLinkedTargetDirectories(std::string const& lang,
                                              std::string const& config) const;
  std::string ComputeTargetCompilePDB(
    std::string const& config, cmSourceFile const* source = nullptr) const;

  std::vector<std::string> GetLinkerLauncher(std::string const& config);

  std::string ConvertLauncherToShell(
    std::vector<std::string> const& launcher) const;

  bool HaveRequiredLanguages(std::vector<cmSourceFile const*> const& sources,
                             std::string const& config,
                             std::set<std::string>& languagesNeeded) const;

  void ComputeRustFlagsForObjects(std::string& linkCrates,
                                  std::string& nativeObjects,
                                  std::vector<std::string> const& objects);

  std::vector<std::string> ParseWrappers(
    std::vector<BT<std::string>> const& wrappers, std::string_view prefix,
    std::string_view targetPropName, std::string const& targetName,
    std::string const& config, std::string const& lang) const;

private:
  using ByLanguageMap = std::map<std::string, std::string>;
  struct ByConfig
  {
    ByLanguageMap FlagsByLanguage;
    ByLanguageMap DefinesByLanguage;
    ByLanguageMap IncludesByLanguage;
  };
  std::map<std::string, ByConfig> Configs;
};
