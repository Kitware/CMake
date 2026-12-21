/* Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
   file LICENSE.rst or https://cmake.org/licensing for details.  */
#include "cmCTestDiscoverTests.h"

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include <cmext/algorithm>
#include <cmext/string_view>

#include "cmsys/FStream.hxx"
#include <cmsys/RegularExpression.hxx>

#include "cmArgumentParserTypes.h"
#include "cmCTestTestHandler.h"
#include "cmCryptoHash.h"
#include "cmDuration.h"
#include "cmEnvironment.h"
#include "cmExecutionStatus.h"
#include "cmGeneratedFileStream.h"
#include "cmList.h"
#include "cmProcessOutput.h"
#include "cmStringAlgorithms.h"
#include "cmSystemTools.h"
#include "cmTestDiscovery.h"

namespace {

struct DiscoveryProperties
{
  DiscoveryProperties(std::vector<std::string> const& props);

  std::vector<std::string> Environment;
  std::vector<std::string> EnvironmentModification;
  cmDuration Timeout = cmDuration(5.0);
  std::string WorkingDirectory;
};

DiscoveryProperties::DiscoveryProperties(std::vector<std::string> const& props)
{
  for (std::size_t i = 0; i < props.size(); i += 2) {
    auto const& key = props[i];
    auto const& val = props[i + 1];
    if (key == "ENVIRONMENT") {
      cmExpandList(val, this->Environment);
    } else if (key == "ENVIRONMENT_MODIFICATION") {
      cmExpandList(val, this->EnvironmentModification);
    } else if (key == "TIMEOUT") {
      this->Timeout = cmDuration(atof(val.c_str()));
    } else if (key == "WORKING_DIRECTORY") {
      this->WorkingDirectory = val;
    }
  }
}

std::string AddAnchors(std::string str)
{
  if (str.empty() || str.front() != '^') {
    str.insert(str.begin(), '^');
  }
  if (str.size() < 2 || str.back() != '$') {
    str.push_back('$');
  }
  return str;
}

class RegexReplacer
{
public:
  RegexReplacer(cmsys::RegularExpression& regex)
    : RegEx(regex)
  {
  }

  std::string operator()(std::string str)
  {
    for (int i = 0; i <= this->RegEx.num_groups(); ++i) {
      cmsys::SystemTools::ReplaceString(str, cmStrCat('\\', i),
                                        this->RegEx.match(i));
    }
    return str;
  }

private:
  cmsys::RegularExpression& RegEx;
};

std::string DiscoveryCacheFile(cmTestDiscoveryArgs const& args)
{
  if (args.DiscoveryDepends.empty()) {
    return "";
  }

  cmCryptoHash hash(cmCryptoHash::AlgoSHA256);
  hash.Initialize();
  auto append = [&](std::vector<std::string> const& fields) {
    for (auto const& field : fields) {
      hash.Append(field);
      hash.Append("\0"_s);
    }
    hash.Append("\0\0"_s);
  };
  append(args.Command);
  append(args.DiscoveryArgs);
  append(args.DiscoveryProperties);
  append(args.DiscoveryDepends);
  return cmStrCat(cmSystemTools::GetLogicalWorkingDirectory(),
                  "/CMakeFiles/DiscoverTests/"_s, hash.FinalizeHex(),
                  ".out"_s);
}

bool ReadDiscoveryCache(std::string const& file,
                        std::vector<std::string> const& dependencies,
                        std::string& output)
{
  for (auto const& dep : dependencies) {
    int order;
    if (!cmSystemTools::FileTimeCompare(dep, file, &order) || order > 0) {
      return false;
    }
  }

  cmsys::ifstream stream(file.c_str(), std::ios::binary);
  if (!stream) {
    return false;
  }
  output.assign(std::istreambuf_iterator<char>(stream),
                std::istreambuf_iterator<char>());
  return true;
}

bool GetDiscoveryOutput(cmTestDiscoveryArgs const& args, std::string& output,
                        cmExecutionStatus& status)
{
  auto const props = DiscoveryProperties{ args.DiscoveryProperties };

  auto env = cmEnvironment{ cmSystemTools::GetEnvironmentVariables() };
  env.Update(props.Environment);
  if (!props.EnvironmentModification.empty()) {
    auto diff = cmEnvironmentModification{};
    if (!diff.Add(props.EnvironmentModification)) {
      return false;
    }
    diff.ApplyTo(env);
  }

  auto const cacheFile = DiscoveryCacheFile(args);
  if (!cacheFile.empty() &&
      ReadDiscoveryCache(cacheFile, args.DiscoveryDepends, output)) {
    return true;
  }

  auto runCommand = std::vector<std::string>(args.Command);
  cm::append(runCommand, args.DiscoveryArgs);

  std::string stdErr;
  bool const res = cmSystemTools::RunSingleCommand(
    runCommand, &output, &stdErr, nullptr, props.WorkingDirectory.c_str(),
    cmSystemTools::OUTPUT_NONE, props.Timeout, cmProcessOutput::Auto,
    env.GetVariables());
  if (!res) {
    status.SetError(cmStrCat(" failed to run command:\n  "_s,
                             cmSystemTools::PrintSingleCommand(runCommand),
                             '\n', stdErr));
    return false;
  }

  if (!cacheFile.empty()) {
    cmGeneratedFileStream stream;
    stream.Open(cacheFile, true, true) << output;
  }

  return true;
}

} // namespace

bool cmCTestDiscoverTests(cmTestDiscoveryArgs const& args,
                          cmCTestTestHandler* handler,
                          std::vector<std::string>& testList,
                          cmExecutionStatus& status)
{
  if (args.DiscoveryProperties.size() % 2 != 0) {
    status.SetError(" DISCOVERY_PROPERTIES must be key-value pairs.");
    return false;
  }

  if (args.TestProperties.size() % 2 != 0) {
    status.SetError(" TEST_PROPERTIES must be key-value pairs.");
    return false;
  }

  cmsys::RegularExpression re;
  if (!re.compile(AddAnchors(args.DiscoveryMatch))) {
    std::string e = cmStrCat("DISCOVERY_MATCH failed to compile regex \""_s,
                             args.DiscoveryMatch, "\"."_s);
    status.SetError(e);
    return false;
  }

  std::string stdOut;
  if (!GetDiscoveryOutput(args, stdOut, status)) {
    return false;
  }

  auto replace = RegexReplacer{ re };

  std::vector<std::string> lines;
  cmSystemTools::Split(stdOut, lines);
  for (std::string& line : lines) {
    // A program writing CRLF through a text-mode stream on Windows ends its
    // lines with "\r\r\n". We split on "\r\n" or '\n'. Remove trailing '\r'.
    while (!line.empty() && line.back() == '\r') {
      line.pop_back();
    }
    if (!re.find(line)) {
      continue;
    }

    auto testName = replace(args.TestName);
    auto testArgs = std::vector<std::string>{ testName };
    testArgs.reserve(1 + args.Command.size() + args.TestArgs.size());
    std::copy(args.Command.begin(), args.Command.end(),
              std::back_inserter(testArgs));
    std::transform(args.TestArgs.begin(), args.TestArgs.end(),
                   std::back_inserter(testArgs), replace);

    if (!handler->AddTest(testArgs)) {
      return false;
    }

    auto testProperties = std::vector<std::string>{ testName, "PROPERTIES" };
    testProperties.reserve(2 + args.TestProperties.size() +
                           (args.BuildDepends.empty() ? 0 : 2));
    for (std::size_t i = 0; i < args.TestProperties.size(); i += 2) {
      testProperties.push_back(args.TestProperties[i]);
      testProperties.push_back(replace(args.TestProperties[i + 1]));
    }
    if (!args.BuildDepends.empty()) {
      testProperties.emplace_back("_CMAKE_TEST_BUILD_DEPENDS");
      testProperties.push_back(cmList::to_string(args.BuildDepends));
    }
    if (!handler->SetTestsProperties(testProperties)) {
      return false;
    }

    testList.push_back(std::move(testName));
  }

  return true;
}
