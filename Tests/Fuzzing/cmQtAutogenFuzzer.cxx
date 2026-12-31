/* Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
   file LICENSE.rst or https://cmake.org/licensing for details.  */

/*
 * Fuzzer for the Qt autogen machinery (AUTOMOC/AUTOUIC/AUTORCC) in CMake's
 * project-mode configure and generate steps.
 *
 * It runs the CMake CLI workflow in-process with fresh source and build
 * directories and a fixed C/C++ toolchain. A stub Qt 6 package provides the Qt
 * targets and moc/uic/rcc executables (which simply print a version).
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
 *   byte 0 bit 1: prepend set(CMAKE_AUTOMOC ON)
 *   byte 0 bit 2: prepend set(CMAKE_AUTORCC ON)
 *   byte 0 bit 3: prepend set(CMAKE_AUTOUIC ON)
 *   bytes 1..   : CMakeLists.txt
 *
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

// A minimal stand-in for Qt6Config.cmake with the targets and variables
// that autogen reads.
static constexpr char kQt6Config[] = R"cmake(
get_filename_component(_qt6_prefix "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
set(Qt6_VERSION 6.5.0)
set(Qt6Core_VERSION_MAJOR 6)
set(Qt6Core_VERSION_MINOR 5)
foreach(_qt6_tool IN ITEMS moc uic rcc)
  if(NOT TARGET Qt6::${_qt6_tool})
    add_executable(Qt6::${_qt6_tool} IMPORTED)
    set_target_properties(Qt6::${_qt6_tool} PROPERTIES
      IMPORTED_LOCATION "${_qt6_prefix}/bin/${_qt6_tool}")
  endif()
endforeach()
if(NOT TARGET Qt6::Core)
  add_library(Qt6::Core INTERFACE IMPORTED)
  set_target_properties(Qt6::Core PROPERTIES
    INTERFACE_QT_MAJOR_VERSION 6
    COMPATIBLE_INTERFACE_STRING QT_MAJOR_VERSION)
endif()
if(NOT TARGET Qt6::Widgets)
  add_library(Qt6::Widgets INTERFACE IMPORTED)
  set_target_properties(Qt6::Widgets PROPERTIES
    INTERFACE_LINK_LIBRARIES Qt6::Core)
endif()
foreach(_qt6_comp IN LISTS Qt6_FIND_COMPONENTS)
  set(Qt6${_qt6_comp}_FOUND TRUE)
endforeach()
set(Qt6_FOUND TRUE)
)cmake";

static constexpr char kQtTool[] = "#!/bin/sh\necho \"${0##*/} 6.5.0\"\n";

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
  WriteFile(srcDir + "/include/qobject_sample.h",
            "#pragma once\n#include <QObject>\nclass QObj : public QObject { "
            "Q_OBJECT };\n");
  WriteFile(srcDir + "/widget.cpp",
            "#include \"ui_form.h\"\n#include \"widget.moc\"\n");
  WriteFile(srcDir + "/form.ui",
            "<ui version=\"4.0\"><class>Form</class>"
            "<widget class=\"QWidget\" name=\"Form\"/></ui>\n");
  WriteFile(srcDir + "/resource.qrc",
            "<!DOCTYPE RCC><RCC><qresource "
            "prefix=\"/\"><file>include/fuzz.h</file></qresource></RCC>\n");
  WriteFile(srcDir + "/config.h.in",
            "#define FUZZ_VERSION \"@FUZZ_VERSION@\"\n"
            "#cmakedefine FUZZ_ENABLE 1\n");
}

static void WriteQtStub(std::string const& qtDir)
{
  cmSystemTools::MakeDirectory(qtDir + "/bin");
  cmSystemTools::MakeDirectory(qtDir + "/lib/cmake/Qt6");
  WriteFile(qtDir + "/lib/cmake/Qt6/Qt6Config.cmake", kQt6Config);
  for (char const* tool : { "moc", "uic", "rcc" }) {
    std::string const path = qtDir + "/bin/" + tool;
    WriteFile(path, kQtTool);
    if (!cmSystemTools::SetPermissions(path, 0755)) {
      fprintf(stderr, "could not make fuzz fixture executable: %s\n",
              path.c_str());
      abort();
    }
  }
}

extern "C" int LLVMFuzzerInitialize(int* /*argc*/, char*** argv)
{
  cmSystemTools::InitializeCMake((*argv)[0]);
  if (!cmSystemTools::FileExists(cmSystemTools::GetCMakeRoot() +
                                 "/Modules/CMake.cmake")) {
    fprintf(stderr, "CMake modules unavailable for autogen fuzzer\n");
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

  char tmpl[] = "/tmp/cmake_fuzz_autogen_XXXXXX";
  char const* dir = mkdtemp(tmpl);
  if (!dir) {
    perror("could not create autogen fuzz fixture");
    abort();
  }

  uint8_t const opts = data[0];
  std::string const rootDir = dir;
  std::string const srcDir = rootDir + "/src";
  std::string const binDir = rootDir + "/build";
  std::string const qtDir = rootDir + "/qt";
  std::string const toolchain = rootDir + "/toolchain.cmake";
  std::string const findQt = rootDir + "/find-qt.cmake";
  // CMake requires the compiler path to exist. The fixture is not executable.
  WriteFile(rootDir + "/compiler", "");
  WriteFile(toolchain, kToolchain);
  WriteFile(findQt, "find_package(Qt6 COMPONENTS Core Widgets)\n");
  WriteFixture(srcDir);
  WriteQtStub(qtDir);
  WriteFile(srcDir + "/CMakeLists.txt",
            std::string(reinterpret_cast<char const*>(data + 1), size - 1));

  cmSystemTools::ResetErrorOccurredFlag();
  std::string const cwd = cmSystemTools::GetCurrentWorkingDirectory();
  std::string const generator = (opts & 1) != 0 ? "Unix Makefiles" : "Ninja";
  {
    cmSystemTools::SaveRestoreEnvironment const environment;
    cmake cm(cmState::Role::Project);
    std::vector<std::string> args{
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
      "-DCMAKE_PREFIX_PATH:PATH=" + qtDir,
    };
    if ((opts & 2) != 0) {
      args.emplace_back("-DCMAKE_AUTOMOC:BOOL=ON");
    }
    if ((opts & 4) != 0) {
      args.emplace_back("-DCMAKE_AUTORCC:BOOL=ON");
    }
    if ((opts & 8) != 0) {
      args.emplace_back("-DCMAKE_AUTOUIC:BOOL=ON");
    }
    if ((opts & 16) != 0) {
      args.emplace_back("-DCMAKE_PROJECT_INCLUDE:FILEPATH=" + findQt);
    }
    (void)cm.Run(args);
  }

  cmSystemTools::ChangeDirectory(cwd);
  cmSystemTools::RemoveADirectory(rootDir);
  return 0;
}
