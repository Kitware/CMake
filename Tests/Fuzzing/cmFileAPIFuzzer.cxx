/* Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
   file LICENSE.rst or https://cmake.org/licensing for details.  */

/*
 * Fuzzer for the CMake file API (query/reply) pipeline on top of the
 * project-mode generate cycle.
 *
 * cmScriptFuzzer runs in script mode, where no generator ever exists, and
 * cmGeneratorExpressionEvalFuzzer builds a project-mode fixture but stops
 * before CreateGenerationObjects/Generate, so build-file generation
 * (cmGlobalGenerator::Generate, cmLocalGenerator/cmGeneratorTarget layout,
 * the Ninja and Unix Makefile target generators, install/export script
 * writing) is not exercised by any existing target. This fuzzer runs the
 * real fixture + Generate cycle in-process.
 *
 * Threat model: the fuzzed bytes are the top-level CMakeLists.txt of an
 * untrusted project - the input a developer consumes when building a
 * cloned or unpacked third-party project. The supporting tree (sources, a
 * stub find_package package, config.h.in) is fixed; the attacker controls
 * the listfile. Expected bug classes: memory safety in target/layout
 * handling of hostile project files, logic errors, pathological blowups.
 *
 * Layout:
 *   byte 0 bit 0: generator, Ninja (0) or Unix Makefiles (1)
 *   byte 0 bit 1: query codemodel-v2
 *   byte 0 bit 2: query cache-v2
 *   byte 0 bit 3: query cmakeFiles-v1
 *   byte 0 bit 4: query toolchains-v1
 *   byte 0 bit 5: client-fuzz query dir (request JSON)
 *   bytes 1..   : CMakeLists.txt
 *
 * The fixture is cmGeneratorExpressionEvalFuzzer's project-mode
 * construction plus the real file-API entry points: InitializeFileAPI(),
 * ReadQueries() on the query files chosen by the option bits, and
 * WriteReplies(IndexFor::Success) after Generate(). Reply objects are
 * written into the temp binary dir; malformed queries and hostile
 * listfiles produce normal, expected errors.
 */

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

#include <unistd.h>

#include "cmFileAPI.h"
#include "cmGlobalGenerator.h"
#include "cmGlobalNinjaGenerator.h"
#include "cmGlobalUnixMakefileGenerator3.h"
#include "cmMakefile.h"
#include "cmMessageMetadata.h"
#include "cmState.h"
#include "cmStateDirectory.h"
#include "cmStateSnapshot.h"
#include "cmSystemTools.h"
#include "cmake.h"

static constexpr size_t kMaxInputSize = 48 * 1024;

static std::string g_rootDir;
static std::string g_srcDir;
static std::string g_binDir;

static constexpr char kToolchain[] = R"cmake(
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR x86_64)
foreach(lang IN ITEMS C CXX)
  set(CMAKE_${lang}_COMPILER /usr/bin/cc)
  set(CMAKE_${lang}_COMPILER_ID GNU)
  set(CMAKE_${lang}_COMPILER_VERSION 13.2.0)
  set(CMAKE_${lang}_COMPILER_WORKS 1)
  set(CMAKE_${lang}_OUTPUT_EXTENSION .o)
endforeach()
)cmake";

static bool WriteFile(std::string const& path, std::string const& content)
{
  FILE* fp = fopen(path.c_str(), "wb");
  if (!fp) {
    return false;
  }
  bool const ok =
    fwrite(content.data(), 1, content.size(), fp) == content.size();
  fclose(fp);
  return ok;
}

extern "C" int LLVMFuzzerInitialize(int* argc, char*** argv)
{
  (void)argc;
  (void)argv;

  // Suppress output during fuzzing (set once at init)
  cmSystemTools::SetMessageCallback(
    [](std::string const&, cmMessageMetadata const&) {});
  cmSystemTools::SetStdoutCallback([](std::string const&) {});
  cmSystemTools::SetStderrCallback([](std::string const&) {});

  char tmpl[] = "/tmp/cmake_fuzz_configure_XXXXXX";
  char* dir = mkdtemp(tmpl);
  g_rootDir = dir ? dir : "/tmp/cmake_fuzz_configure";
  g_srcDir = g_rootDir + "/src";
  g_binDir = g_rootDir + "/build";
  cmSystemTools::MakeDirectory(g_srcDir);
  cmSystemTools::MakeDirectory(g_binDir);

  // Fixed supporting tree the fuzzed listfile may reference.
  WriteFile(g_srcDir + "/main.cpp", "int main() { return 0; }\n");
  WriteFile(g_srcDir + "/main.c", "int main(void) { return 0; }\n");
  WriteFile(g_srcDir + "/lib.cpp", "int fuzz_lib(void) { return 1; }\n");
  WriteFile(g_srcDir + "/include/fuzz.h", "#pragma once\n");
  WriteFile(g_srcDir + "/config.h.in",
            "#define FUZZ_VERSION \"@FUZZ_VERSION@\"\n"
            "#cmakedefine FUZZ_ENABLE 1\n");

  // A config-mode find_package() stub package.
  std::string const stubDir = g_srcDir + "/stub/lib/cmake/Stub";
  cmSystemTools::MakeDirectory(g_srcDir + "/stub/include");
  cmSystemTools::MakeDirectory(stubDir);
  WriteFile(g_srcDir + "/stub/include/stub.h", "#pragma once\n");
  WriteFile(stubDir + "/StubConfig.cmake",
            "if(NOT TARGET Stub::Lib)\n"
            "  add_library(Stub::Lib INTERFACE IMPORTED)\n"
            "  set_target_properties(Stub::Lib PROPERTIES\n"
            "    INTERFACE_INCLUDE_DIRECTORIES\n"
            "    \"${CMAKE_CURRENT_LIST_DIR}/../../../include\")\n"
            "endif()\n"
            "set(STUB_VERSION 1.2.3)\n");
  WriteFile(stubDir + "/StubConfigVersion.cmake",
            "set(PACKAGE_VERSION 1.2.3)\n"
            "set(PACKAGE_VERSION_COMPATIBLE TRUE)\n");

  // A broken fixture would make every input a no-op, so fail loudly here.
  if (!cmSystemTools::FileExists(g_srcDir + "/main.cpp") ||
      !cmSystemTools::FileExists(stubDir + "/StubConfig.cmake")) {
    fprintf(stderr, "fuzz fixture setup failed\n");
    abort();
  }

  return 0;
}

extern "C" int LLVMFuzzerTestOneInput(uint8_t const* data, size_t size)
{
  if (size < 8 || size > kMaxInputSize) {
    return 0;
  }

  uint8_t const opts = data[0];

  WriteFile(g_srcDir + "/CMakeLists.txt",
            std::string(reinterpret_cast<char const*>(data + 1), size - 1));

  std::string cwd = cmSystemTools::GetCurrentWorkingDirectory();

  cmake cm(cmState::Role::Project);
  cm.SetHomeDirectory(g_srcDir);
  cm.SetHomeOutputDirectory(g_binDir);
  if ((opts & 1) != 0) {
    cm.SetGlobalGenerator(
      std::make_unique<cmGlobalUnixMakefileGenerator3>(&cm));
  } else {
    cm.SetGlobalGenerator(std::make_unique<cmGlobalNinjaGenerator>(&cm));
  }
  cmGlobalGenerator* gg = cm.GetGlobalGenerator();

  // File-API queries must exist before the configure starts; the real
  // cmake reads them at the top of ConfigureProject.
  cm.InitializeFileAPI();
  std::string const queryDir = g_binDir + "/.cmake/api/v1/query";
  if (opts & 2) {
    WriteFile(queryDir + "/codemodel-v2", "");
  }
  if (opts & 4) {
    WriteFile(queryDir + "/cache-v2", "");
  }
  if (opts & 8) {
    WriteFile(queryDir + "/cmakeFiles-v1", "");
  }
  if (opts & 16) {
    WriteFile(queryDir + "/toolchains-v1", "");
  }
  if (opts & 32) {
    std::string const clientDir = queryDir + "/client-fuzz";
    cmSystemTools::MakeDirectory(clientDir);
    WriteFile(clientDir + "/codemodel-v2",
              "[{\"kind\": \"codemodel\", \"version\": {\"major\": 2}}]");
    WriteFile(clientDir + "/configureLog-v1",
              "[{\"kind\": \"configureLog\", \"version\": {\"major\": 1}}]");
  }
  cm.GetFileAPI()->ReadQueries();

  cmStateSnapshot snapshot = cm.GetCurrentSnapshot();
  snapshot.GetDirectory().SetCurrentSource(g_srcDir);
  snapshot.GetDirectory().SetCurrentBinary(g_binDir);
  snapshot.SetDefaultDefinitions();

  auto mf = std::make_unique<cmMakefile>(gg, snapshot);
  cmMakefile* mfp = mf.get();
  gg->AddMakefile(std::move(mf));

  if (!mfp->ReadListFileAsString(kToolchain, "fuzz_toolchain.cmake")) {
    cmSystemTools::ChangeDirectory(cwd);
    return 0;
  }
  gg->SetLanguageEnabled("C", mfp);
  gg->SetLanguageEnabled("CXX", mfp);

  // The fuzzed project: full command interpretation in project mode.
  (void)mfp->ReadListFileAsString(
    std::string(reinterpret_cast<char const*>(data + 1), size - 1),
    "CMakeLists.txt");
  if (cmSystemTools::GetFatalErrorOccurred()) {
    cmSystemTools::ChangeDirectory(cwd);
    return 0;
  }

  // Layout computation and build-file generation (writes build.ninja or
  // Makefiles into the temp binary dir; no external tools are invoked).
  gg->CreateGenerationObjects();
  if (gg->GetLocalGenerators().empty()) {
    cmSystemTools::ChangeDirectory(cwd);
    return 0;
  }
  (void)gg->Generate();

  // Reply generation for everything the queries above requested.
  cm.GetFileAPI()->WriteReplies(cmFileAPI::IndexFor::Success);

  cmSystemTools::ChangeDirectory(cwd);
  cmSystemTools::RemoveADirectory(g_binDir);
  cmSystemTools::MakeDirectory(g_binDir);
  return 0;
}
