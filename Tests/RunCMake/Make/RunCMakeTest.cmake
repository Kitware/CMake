include(RunCMake)

function(run_TargetMessages case)
  set(RunCMake_TEST_BINARY_DIR ${RunCMake_BINARY_DIR}/TargetMessages-${case}-build)
  set(RunCMake_TEST_NO_CLEAN 1)
  file(REMOVE_RECURSE "${RunCMake_TEST_BINARY_DIR}")
  file(MAKE_DIRECTORY "${RunCMake_TEST_BINARY_DIR}")
  set(RunCMake_TEST_OPTIONS "${ARGN}")
  run_cmake(TargetMessages-${case})
  run_cmake_command(TargetMessages-${case}-build ${CMAKE_COMMAND} --build .)
endfunction()

run_TargetMessages(ON)
run_TargetMessages(OFF)

run_TargetMessages(VAR-ON -DCMAKE_TARGET_MESSAGES=ON)
run_TargetMessages(VAR-OFF -DCMAKE_TARGET_MESSAGES=OFF)

function(run_VerboseBuild)
  run_cmake(VerboseBuild)
  set(RunCMake_TEST_NO_CLEAN 1)
  set(RunCMake_TEST_BINARY_DIR ${RunCMake_BINARY_DIR}/VerboseBuild-build)
  if(RunCMake_GENERATOR STREQUAL "Watcom WMake")
    # wmake does not actually show the verbose output.
    set(RunCMake-stdout-file VerboseBuild-build-watcom-stdout.txt)
  endif()
  run_cmake_command(VerboseBuild-build ${CMAKE_COMMAND} --build . -v --clean-first)
  unset(RunCMake-stdout-file)
  set(_backup_lang "$ENV{LANG}")
  set(_backup_lc_Messages "$ENV{LC_MESSAGES}")
  if(MAKE_IS_GNU)
    set(RunCMake-stdout-file VerboseBuild-nowork-gnu-stdout.txt)
    set(ENV{LANG} "C")
    set(ENV{LC_MESSAGES} "C")
  endif()
  run_cmake_command(VerboseBuild-nowork ${CMAKE_COMMAND} --build . --verbose)
  set(ENV{LANG} "${_backup_lang}")
  set(ENV{LC_MESSAGES} "${_backup_lc_messages}")
endfunction()
run_VerboseBuild()

function(run_VerboseBuildShort)
  run_cmake(VerboseBuildShort)
  set(RunCMake_TEST_NO_CLEAN 1)
  set(RunCMake_TEST_BINARY_DIR ${RunCMake_BINARY_DIR}/VerboseBuildShort-build)
  if(RunCMake_GENERATOR STREQUAL "Watcom WMake")
    # wmake does not actually show the verbose output.
    set(RunCMake-stdout-file VerboseBuildShort-build-watcom-stdout.txt)
  endif()
  run_cmake_command(VerboseBuildShort-build ${CMAKE_COMMAND} --build . -v --clean-first)
  unset(RunCMake-stdout-file)
  set(_backup_lang "$ENV{LANG}")
  set(_backup_lc_Messages "$ENV{LC_MESSAGES}")
  if(MAKE_IS_GNU)
    set(RunCMake-stdout-file VerboseBuildShort-nowork-gnu-stdout.txt)
    set(ENV{LANG} "C")
    set(ENV{LC_MESSAGES} "C")
  endif()
  run_cmake_command(VerboseBuildShort-nowork ${CMAKE_COMMAND} --build . --verbose)
  set(ENV{LANG} "${_backup_lang}")
  set(ENV{LC_MESSAGES} "${_backup_lc_messages}")
endfunction()
run_VerboseBuildShort()

run_cmake(IncludeRegexSubdir)

function(run_MakefileConflict)
  run_cmake(MakefileConflict)
  set(RunCMake_TEST_NO_CLEAN 1)
  set(RunCMake_TEST_BINARY_DIR ${RunCMake_BINARY_DIR}/MakefileConflict-build)
  run_cmake_command(MakefileConflict-build ${CMAKE_COMMAND} --build . --target Custom)
endfunction()
run_MakefileConflict()

function(run_CMP0113 val)
  set(RunCMake_TEST_BINARY_DIR ${RunCMake_BINARY_DIR}/CMP0113-${val}-build)
  run_cmake(CMP0113-${val})
  set(RunCMake_TEST_NO_CLEAN 1)
  set(_backup_lang "$ENV{LANG}")
  set(_backup_lc_Messages "$ENV{LC_MESSAGES}")
  if(MAKE_IS_GNU)
    set(RunCMake-stderr-file CMP0113-${val}-build-gnu-stderr.txt)
    set(ENV{LANG} "C")
    set(ENV{LC_MESSAGES} "C")
  endif()
  run_cmake_command(CMP0113-${val}-build ${CMAKE_COMMAND} --build .)
  set(ENV{LANG} "${_backup_lang}")
  set(ENV{LC_MESSAGES} "${_backup_lc_messages}")
endfunction()

if(NOT RunCMake_GENERATOR STREQUAL "Watcom WMake")
  run_CMP0113(WARN)
  run_CMP0113(OLD)
  run_CMP0113(NEW)
endif()

function(detect_jobserver_present)
  set(RunCMake_TEST_BINARY_DIR ${RunCMake_BINARY_DIR}/DetectJobServer-present-build)
  set(RunCMake_TEST_NO_CLEAN 1)
  set(RunCMake_TEST_OPTIONS "-DDETECT_JOBSERVER=${DETECT_JOBSERVER}")
  run_cmake(DetectJobServer-present)
  run_cmake_command(DetectJobServer-present-parallel-build ${CMAKE_COMMAND} --build . -j4)
endfunction()

function(run_make_rule case rule job_count)
  run_cmake_command(${case}-${rule}-j${job_count}
    ${RunCMake_MAKE_PROGRAM} -f "${RunCMake_SOURCE_DIR}/${case}.make" ${rule} -j${job_count}
    CMAKE_COMMAND="${CMAKE_COMMAND}" CMAKE_CTEST_COMMAND="${CMAKE_CTEST_COMMAND}"
    )
endfunction()

function(run_CTestJobServer)
  set(RunCMake_TEST_BINARY_DIR ${RunCMake_BINARY_DIR}/CTestJobServer-build)
  run_cmake(CTestJobServer)
  set(RunCMake_TEST_NO_CLEAN 1)
  # Spoof a number of processors to make sure jobserver integration is unbounded.
  set(ENV{__CTEST_FAKE_PROCESSOR_COUNT_FOR_TESTING} 1)
  run_make_rule(CTestJobServer NoPipe 2)
  run_make_rule(CTestJobServer NoTests 2)
  run_make_rule(CTestJobServer Tests 2)
  run_make_rule(CTestJobServer Tests 3)
  unset(ENV{__CTEST_FAKE_PROCESSOR_COUNT_FOR_TESTING})
endfunction()

# Jobservers are currently only supported by GNU makes, except MSYS2 make
if(MAKE_IS_GNU AND NOT RunCMake_GENERATOR MATCHES "MSYS Makefiles")
  detect_jobserver_present()
  if(UNIX)
    run_CTestJobServer()
  endif()
endif()

if(MAKE_IS_GNU)
  # In GNU makes, `JOB_SERVER_AWARE` support is implemented by prefixing
  # commands with the '+' operator.
  run_cmake(GNUMakeJobServerAware)
endif()


function(run_CompileBeforeDependencies)
  set(RunCMake_TEST_BINARY_DIR ${RunCMake_BINARY_DIR}/CompileBeforeDependencies-build)
  run_cmake(CompileBeforeDependencies)
  set(RunCMake_TEST_NO_CLEAN 1)
  set(RunCMake_TEST_OUTPUT_MERGE 1)

  # A full build must still link both libraries.
  run_cmake_command(CompileBeforeDependencies-build ${CMAKE_COMMAND} --build .)

  # A non-CODEGEN generated header consumed through a link edge must exist
  # before the dependent compiles, without waiting for the dependency link.
  # Building only the dependent exercises the ordering deterministically.
  run_cmake_command(CompileBeforeDependencies-gen ${CMAKE_COMMAND} --build . --target gen_main --parallel 4)
endfunction()
run_CompileBeforeDependencies()

function(run_CompileBeforeDependenciesFortran)
  set(RunCMake_TEST_BINARY_DIR ${RunCMake_BINARY_DIR}/CompileBeforeDependenciesFortran-build)
  run_cmake(CompileBeforeDependenciesFortran)
  set(RunCMake_TEST_NO_CLEAN 1)
  set(RunCMake_TEST_OUTPUT_MERGE 1)
  run_cmake_command(CompileBeforeDependenciesFortran-build ${CMAKE_COMMAND} --build . --parallel 4)
endfunction()
if(CMake_TEST_Fortran)
  run_CompileBeforeDependenciesFortran()
endif()

run_cmake(InstallNameDir)

if(CMAKE_HOST_WIN32 AND RunCMake_GENERATOR MATCHES "^(Borland|MinGW|NMake|Watcom)")
  set(windows_shell 1)
endif()

function(run_MakefileShell)
  set(shell "/x/my\\ sh --opt $(V)")
  if(windows_shell)
    set(ignored_shell "${shell}")
    set(RunCMake-stderr-file MakefileShell-ignored-stderr.txt)
  else()
    set(expect_shell "${shell}")
  endif()
  # Nothing is built, so this shell never runs.
  set(RunCMake_TEST_OPTIONS "-DCMAKE_MAKEFILE_SHELL=${shell}" -Wunused-cli)
  run_cmake(MakefileShell)
  unset(RunCMake-stderr-file)

  set(RunCMake_TEST_VARIANT_DESCRIPTION "-empty")
  set(RunCMake_TEST_OPTIONS -DCMAKE_MAKEFILE_SHELL=)
  if(windows_shell)
    set(ignored_shell "")
  else()
    set(expect_shell "/bin/sh")
  endif()
  run_cmake(MakefileShell)
endfunction()
run_MakefileShell()

function(run_MakefileShellBuild)
  set(RunCMake_TEST_BINARY_DIR ${RunCMake_BINARY_DIR}/MakefileShellBuild-build)
  set(wrapper ${RunCMake_BINARY_DIR}/MakefileShellBuild-wrapper.sh)
  file(WRITE "${wrapper}" "#!/bin/sh
echo \"$*\" >> '${RunCMake_TEST_BINARY_DIR}/shell.log'
exec /bin/sh \"$@\"
")
  file(CHMOD "${wrapper}" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
  # The value is written to SHELL as-is, so escape spaces for GNU Make.
  string(REPLACE " " "\\ " shell "${wrapper}")
  set(RunCMake_TEST_OPTIONS "-DCMAKE_MAKEFILE_SHELL=${shell}")
  run_cmake(MakefileShellBuild)
  set(RunCMake_TEST_NO_CLEAN 1)
  run_cmake_command(MakefileShellBuild-build ${CMAKE_COMMAND} --build .)
endfunction()
if(MAKE_IS_GNU AND NOT windows_shell)
  run_MakefileShellBuild()
endif()
