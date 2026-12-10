/* Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
   file LICENSE.rst or https://cmake.org/licensing for details.  */
#pragma once

#include "cmConfigure.h" // IWYU pragma: keep

#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <cm/string_view>

#include "cmArgumentParser.h"
#include "cmArgumentParserTypes.h"
#include "cmList.h"

class cmConfigureLog;
class cmMakefile;
template <typename Iter>
class cmRange;

namespace cm {
enum class TargetType;
} // namespace cm

struct cmTryCompileResult
{
  std::optional<std::string> LogDescription;
  std::map<std::string, std::string> CMakeVariables;

  std::string SourceDirectory;
  std::string BinaryDirectory;

  bool VariableCached = true;
  std::string Variable;

  std::string Output;
  int ExitCode = 1;
};

/** \class cmCoreTryCompile
 * \brief Base class for cmTryCompileCommand and cmTryRunCommand
 *
 * cmCoreTryCompile implements the functionality to build a program.
 * It is the base class for cmTryCompileCommand and cmTryRunCommand.
 */
class cmCoreTryCompile
{
public:
  cmCoreTryCompile(cmMakefile* mf)
    : Makefile(mf)
  {
  }

  struct Arguments : public ArgumentParser::ParseResult
  {
    Arguments(cmMakefile const* mf)
      : Makefile(mf)
    {
    }

    cmMakefile const* Makefile;

    enum class SourceType
    {
      Normal,
      CxxModule,
      Directory,
    };

    std::optional<std::string> CompileResultVariable;
    std::optional<std::string> BinaryDirectory;
    std::optional<std::string> SourceDirectoryOrFile;
    std::optional<std::string> ProjectName;
    std::optional<std::string> TargetName;
    std::optional<ArgumentParser::NonEmpty<
      std::vector<std::pair<std::string, SourceType>>>>
      Sources;
    std::optional<ArgumentParser::NonEmpty<
      std::vector<std::pair<std::string, SourceType>>>>
      SourceFromContent;
    std::optional<ArgumentParser::NonEmpty<
      std::vector<std::pair<std::string, SourceType>>>>
      SourceFromVar;
    std::optional<ArgumentParser::NonEmpty<
      std::vector<std::pair<std::string, SourceType>>>>
      SourceFromFile;
    ArgumentParser::MaybeEmpty<std::vector<std::string>> CMakeFlags{
      1, "CMAKE_FLAGS"
    }; // fake argv[0]
    cmList CompileDefs;
    std::optional<ArgumentParser::MaybeEmpty<std::vector<std::string>>>
      LinkLibraries;
    ArgumentParser::MaybeEmpty<std::vector<std::string>> LinkOptions;
    std::optional<std::string> LinkerLanguage;
    std::map<std::string, std::string> LangProps;
    std::string CMakeInternal;
    std::optional<std::string> OutputVariable;
    std::optional<std::string> CopyFileTo;
    std::optional<std::string> CopyFileError;
    std::optional<ArgumentParser::NonEmpty<std::string>> LogDescription;
    bool NoCache = false;
    bool NoLog = false;

    ArgumentParser::Continue SetSourceType(cm::string_view sourceType);
    SourceType SourceTypeContext = SourceType::Normal;
    std::string SourceTypeError;

    // Argument for try_run only.
    // Keep in sync with warnings in cmCoreTryCompile::ParseArgs.
    std::optional<std::string> CompileOutputVariable;
    std::optional<std::string> RunOutputVariable;
    std::optional<std::string> RunOutputStdOutVariable;
    std::optional<std::string> RunOutputStdErrVariable;
    std::optional<std::string> RunWorkingDirectory;
    std::optional<ArgumentParser::MaybeEmpty<std::vector<std::string>>>
      RunArgs;
  };

  Arguments ParseArgs(cmRange<std::vector<std::string>::const_iterator> args,
                      bool isTryRun);

  /**
   * This is the core code for try compile. It is here so that other commands,
   * such as TryRun can access the same logic without duplication.
   *
   * This function requires at least two \p arguments and will crash if given
   * fewer.
   */
  std::optional<cmTryCompileResult> TryCompileCode(Arguments& arguments,
                                                   cm::TargetType targetType);

  /**
   * Returns \c true if \p path resides within a CMake temporary directory,
   * otherwise returns \c false.
   */
  static bool IsTemporary(std::string const& path);

  /**
   * This deletes all the files created by TryCompileCode.
   * This way we do not have to rely on the timing and
   * dependencies of makefiles.
   */
  void CleanupFiles(std::string const& binDir);

  /**
   * This tries to find the (executable) file created by
  TryCompileCode. The result is stored in OutputFile. If nothing is found,
  the error message is stored in FindErrorMessage.
   */
  void FindOutputFile(std::string const& targetName);

  static void WriteTryCompileEventFields(
    cmConfigureLog& log, cmTryCompileResult const& compileResult);

  std::string BinaryDirectory;
  std::string OutputFile;
  std::string FindErrorMessage;
  bool SrcFileSignature = false;
  cmMakefile* Makefile;

private:
  std::string WriteSource(std::string const& name, std::string const& content,
                          char const* command) const;

  Arguments ParseArgs(cmRange<std::vector<std::string>::const_iterator> args,
                      cmArgumentParser<Arguments> const& parser,
                      std::vector<std::string>& unparsedArguments);
};
