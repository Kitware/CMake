/* Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
   file LICENSE.rst or https://cmake.org/licensing for details.  */

#pragma once

#include "cmConfigure.h" // IWYU pragma: keep

#include <functional>
#include <map>
#include <string>

#include <cm/string_view>

#include "cmGeneratorOptions.h"
#include "cmPlaceholderExpander.h"

class cmOutputConverter;

class cmRulePlaceholderExpander : public cmPlaceholderExpander
{
public:
  enum class UseShortPaths
  {
    No,
    Yes,
  };

  cmRulePlaceholderExpander(
    cmBuildStep buildStep, std::map<std::string, std::string> const& compilers,
    std::map<std::string, std::string> const& variableMappings,
    std::string compilerSysroot, std::string linkerSysroot,
    UseShortPaths useShortPaths);

  void SetTargetImpLib(std::string const& targetImpLib)
  {
    this->TargetImpLib = targetImpLib;
  }

  // Create a struct to hold the variables passed into
  // ExpandRuleVariables
  struct RuleVariables
  {
    char const* CMTargetName = nullptr;
    char const* CMTargetType = nullptr;
    char const* TargetPDB = nullptr;
    char const* TargetCompilePDB = nullptr;
    char const* TargetVersionMajor = nullptr;
    char const* TargetVersionMinor = nullptr;
    char const* Language = nullptr;
    char const* AIXExports = nullptr;
    char const* Objects = nullptr;
    char const* Target = nullptr;
    char const* LinkLibraries = nullptr;
    char const* Source = nullptr;
    char const* AssemblySource = nullptr;
    char const* PreprocessedSource = nullptr;
    char const* DynDepFile = nullptr;
    char const* Output = nullptr;
    char const* FilePathWithOutput = nullptr;
    char const* Object = nullptr;
    char const* TargetSupportDir = nullptr;
    char const* ObjectDir = nullptr;
    char const* ObjectFileDir = nullptr;
    char const* Flags = nullptr;
    char const* ObjectsQuoted = nullptr;
    char const* SONameFlag = nullptr;
    char const* TargetSOName = nullptr;
    char const* TargetInstallNameDir = nullptr;
    char const* Linker = nullptr;
    char const* LinkFlags = nullptr;
    char const* Manifests = nullptr;
    char const* LanguageCompileFlags = nullptr;
    char const* Defines = nullptr;
    char const* Includes = nullptr;
    char const* DependencyFile = nullptr;
    char const* DependencyTarget = nullptr;
    char const* FilterPrefix = nullptr;
    char const* SwiftLibraryName = nullptr;
    char const* SwiftModule = nullptr;
    char const* SwiftModuleName = nullptr;
    char const* SwiftOutputFileMapOption = nullptr;
    char const* SwiftSources = nullptr;
    char const* RustEmit = nullptr;
    char const* RustMainCrateRoot = nullptr;
    char const* RustLinkCrates = nullptr;
    char const* RustNativeObjects = nullptr;
    char const* ISPCHeader = nullptr;
    char const* CudaCompileMode = nullptr;
    char const* Fatbinary = nullptr;
    char const* RegisterFile = nullptr;
    char const* Launcher = nullptr;
    char const* Role = nullptr;
    char const* Config = nullptr;
  };

  // Expand rule variables in CMake of the type found in language rules
  void ExpandRuleVariables(cmOutputConverter* outputConverter,
                           std::string& string,
                           RuleVariables const& replaceValues);

private:
  std::string ExpandVariable(std::string const& variable) override;

  std::string TargetImpLib;

  cmBuildStep BuildStep = cmBuildStep::Compile;
  // Owned by the local generator, which outlives every expander.
  std::map<std::string, std::string> const& Compilers;
  std::map<std::string, std::string> const& VariableMappings;
  std::string CompilerSysroot;
  std::string LinkerSysroot;
  std::function<std::string(cm::string_view)> ConvertToOutputForExisting;

  cmOutputConverter* OutputConverter = nullptr;
  RuleVariables const* ReplaceValues = nullptr;
};
