include(RunCMake)

function(run_cmake_toolchain t)
  set(RunCMake_TEST_OPTIONS -DCMAKE_TOOLCHAIN_FILE=${RunCMake_SOURCE_DIR}/${t}-toolchain.cmake)
  run_cmake(${t})
endfunction()

run_cmake_toolchain(CallEnableLanguage)
run_cmake_toolchain(CallProject)
run_cmake_toolchain(CheckLanguage)
run_cmake_toolchain(FlagsInit)
run_cmake_toolchain(LangVars)
run_cmake_toolchain(LinkFlagsInit)
run_cmake_toolchain(CMP0126-NEW)
run_cmake_toolchain(CMP0126-OLD)
run_cmake_toolchain(CMP0126-WARN)
run_cmake_toolchain(CMP0181-NEW)
run_cmake_toolchain(CMP0181-OLD)
run_cmake_toolchain(CMP0181-WARN)
run_cmake_toolchain(CMP0210-NEW)
run_cmake_toolchain(CMP0210-OLD)
run_cmake_toolchain(CMP0210-WARN)
run_cmake_toolchain(SetCompilerLoaded)
run_cmake_toolchain(SetCrossCompiling)

function(run_DarwinInstallNameTool name)
  set(RunCMake_TEST_SOURCE_DIR "${RunCMake_SOURCE_DIR}/DarwinInstallNameTool")
  set(RunCMake_TEST_BINARY_DIR "${RunCMake_BINARY_DIR}/${name}-build")
  run_cmake_with_options(${name}
    "-DCMAKE_TOOLCHAIN_FILE=${RunCMake_TEST_SOURCE_DIR}/toolchain.cmake"
    ${ARGN})
  set(RunCMake_TEST_NO_CLEAN 1)
  # Clear the cached tool to exercise the platform fallback on reconfigure.
  run_cmake_with_options(${name}-CachedTool
    -U CMAKE_INSTALL_NAME_TOOL -DTestPlatformFallback=ON ${ARGN})
endfunction()
if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
  run_DarwinInstallNameTool(DarwinInstallNameToolProject)
  run_DarwinInstallNameTool(DarwinInstallNameToolEnableLanguage
    -DTestUseEnableLanguage=ON)
  run_DarwinInstallNameTool(DarwinInstallNameToolNoLanguages
    -DTestNoLanguages=ON -DTestPlatformFallback=ON)
  run_DarwinInstallNameTool(DarwinInstallNameToolMultipleLanguages
    -DTestEnableMultipleLanguages=ON -DTestPlatformFallback=ON)
  run_DarwinInstallNameTool(DarwinInstallNameToolVersioned
    -DTestUseEnableLanguage=ON -DTestVersionedTool=-99)
  run_DarwinInstallNameTool(DarwinInstallNameToolToolchainSuffix
    -DTestVersionedTool=-98 -DTestToolchainSuffix=-98 -DTestUnversionedTool=ON)
  run_DarwinInstallNameTool(DarwinInstallNameToolPrecedence
    -DTestVersionedTool=-99 -DTestUnversionedTool=ON)
  run_DarwinInstallNameTool(DarwinInstallNameToolUnprefixed
    -DTestUnprefixedTool=ON)
endif()

function(run_IncludeDirectories)
  run_cmake_toolchain(IncludeDirectories)
  set(RunCMake_TEST_BINARY_DIR ${RunCMake_BINARY_DIR}/IncludeDirectories-build)
  set(RunCMake_TEST_NO_CLEAN 1)
  run_cmake_command(IncludeDirectories-build ${CMAKE_COMMAND} --build . --config Debug)
endfunction()
run_IncludeDirectories()
