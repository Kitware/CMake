/* Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
   file LICENSE.rst or https://cmake.org/licensing for details.  */

/*
 * Fuzzer for CMake's project-mode configure and generate steps. It runs the
 * CLI workflow in-process with fresh source and build directories and a
 * fixed C and C++ toolchain. Generator and project commands may run tools.
 *
 * Bit 0 of the first byte selects Ninja (0) or Unix Makefiles (1).
 * The remaining bytes are the top-level CMakeLists.txt.
 */

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "cmMessageMetadata.h"
#include "cmState.h"
#include "cmSystemTools.h"
#include "cmake.h"

static constexpr size_t kMaxInputSize = 48 * 1024;

static constexpr char kToolchain[] = R"cmake(
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR x86_64)
set(CMAKE_HOST_SYSTEM_NAME "${CMAKE_SYSTEM_NAME}")
set(CMAKE_HOST_SYSTEM_PROCESSOR "${CMAKE_SYSTEM_PROCESSOR}")
set(CMAKE_CROSSCOMPILING FALSE)
foreach(lang IN ITEMS C CXX)
  set(CMAKE_${lang}_COMPILER "${CMAKE_CURRENT_LIST_DIR}/compiler")
  set(CMAKE_${lang}_COMPILER_ID GNU)
  set(CMAKE_${lang}_COMPILER_VERSION 13.2.0)
  set(CMAKE_${lang}_COMPILER_WORKS 1)
  set(CMAKE_${lang}_OUTPUT_EXTENSION .o)
  set(CMAKE_${lang}_COMPILER_ID_RUN TRUE)
  set(CMAKE_${lang}_COMPILER_FORCED TRUE)
endforeach()
)cmake";

static void WriteFile(std::string const& path, std::string const& content)
{
  FILE* fp = fopen(path.c_str(), "wb");
  if (!fp) {
    fprintf(stderr, "could not open fuzz fixture: %s\n", path.c_str());
    abort();
  }
  bool const ok =
    fwrite(content.data(), 1, content.size(), fp) == content.size();
  if (fclose(fp) != 0 || !ok) {
    fprintf(stderr, "could not write fuzz fixture: %s\n", path.c_str());
    abort();
  }
}

static void WriteFixture(std::string const& srcDir)
{
  cmSystemTools::MakeDirectory(srcDir + "/include");
  // Fixed supporting tree the fuzzed listfile may reference.
  WriteFile(srcDir + "/main.cpp", "int main() { return 0; }\n");
  WriteFile(srcDir + "/main.c", "int main(void) { return 0; }\n");
  WriteFile(srcDir + "/lib.cpp", "int fuzz_lib(void) { return 1; }\n");
  WriteFile(srcDir + "/include/fuzz.h", "#pragma once\n");
  WriteFile(srcDir + "/config.h.in",
            "#define FUZZ_VERSION \"@FUZZ_VERSION@\"\n"
            "#cmakedefine FUZZ_ENABLE 1\n");

  // A config-mode find_package() stub package.
  std::string const stubDir = srcDir + "/stub/lib/cmake/Stub";
  cmSystemTools::MakeDirectory(srcDir + "/stub/include");
  cmSystemTools::MakeDirectory(stubDir);
  WriteFile(srcDir + "/stub/include/stub.h", "#pragma once\n");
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
}

extern "C" int LLVMFuzzerInitialize(int* /*argc*/, char*** argv)
{
  cmSystemTools::InitializeCMake((*argv)[0]);
  if (!cmSystemTools::FileExists(cmSystemTools::GetCMakeRoot() +
                                 "/Modules/CMake.cmake")) {
    fprintf(stderr, "CMake modules unavailable for configure fuzzer\n");
    abort();
  }

  cmSystemTools::SetMessageCallback(
    [](std::string const&, cmMessageMetadata const&) {});
  cmSystemTools::SetStdoutCallback([](std::string const&) {});
  cmSystemTools::SetStderrCallback([](std::string const&) {});
  return 0;
}

extern "C" int LLVMFuzzerTestOneInput(uint8_t const* data, size_t size)
{
  if (size < 8 || size > kMaxInputSize) {
    return 0;
  }

  char tmpl[] = "/tmp/cmake_fuzz_configure_XXXXXX";
  char const* dir = mkdtemp(tmpl);
  if (!dir) {
    perror("could not create configure fuzz fixture");
    abort();
  }

  std::string const rootDir = dir;
  std::string const srcDir = rootDir + "/src";
  std::string const binDir = rootDir + "/build";
  std::string const toolchain = rootDir + "/toolchain.cmake";
  // CMake requires the compiler path to exist. The fixture is not executable.
  WriteFile(rootDir + "/compiler", "");
  WriteFile(toolchain, kToolchain);
  WriteFixture(srcDir);
  WriteFile(srcDir + "/CMakeLists.txt",
            std::string(reinterpret_cast<char const*>(data + 1), size - 1));

  cmSystemTools::ResetErrorOccurredFlag();
  std::string const cwd = cmSystemTools::GetCurrentWorkingDirectory();
  std::string const generator =
    (data[0] & 1) != 0 ? "Unix Makefiles" : "Ninja";
  {
    cmSystemTools::SaveRestoreEnvironment const environment;
    cmake cm(cmState::Role::Project);
    std::vector<std::string> const args{
      cmSystemTools::GetCMakeCommand(),
      "-S",
      srcDir,
      "-B",
      binDir,
      "-G",
      generator,
      // We've already seeded the CMAKE_{HOST_}SYSTEM_NAME above.
      "-DCMAKE_UNAME:FILEPATH=",
      "-DCMAKE_TOOLCHAIN_FILE:FILEPATH=" + toolchain,
    };
    (void)cm.Run(args);
  }

  cmSystemTools::ChangeDirectory(cwd);
  cmSystemTools::RemoveADirectory(rootDir);
  return 0;
}
