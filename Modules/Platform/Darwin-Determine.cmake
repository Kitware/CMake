# Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
# file LICENSE.rst or https://cmake.org/licensing for details.

# Probe the host and the Xcode installation once per build tree.
# CMakeSystem.cmake saves the results, so later configure runs and
# try_compile projects reuse them.

set(_CMAKE_DARWIN_PROBE_VARS "")

# cpack and ctest -S load this file, but not Platform/Darwin-Initialize,
# which is the only user of these results.  They have no build tree.
if(CMAKE_BINARY_DIR)
  # Ask xcode-select where to find /Developer or fall back to ancient location.
  execute_process(COMMAND xcode-select -print-path
    OUTPUT_VARIABLE _stdout
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_VARIABLE _stderr
    RESULT_VARIABLE _failed)
  if(NOT _failed AND IS_DIRECTORY "${_stdout}")
    set(_CMAKE_OSX_DEVELOPER_ROOT "${_stdout}")
  elseif(IS_DIRECTORY "/Developer")
    set(_CMAKE_OSX_DEVELOPER_ROOT "/Developer")
  else()
    set(_CMAKE_OSX_DEVELOPER_ROOT "")
  endif()
  unset(_stdout)
  unset(_stderr)
  unset(_failed)
  list(APPEND _CMAKE_DARWIN_PROBE_VARS _CMAKE_OSX_DEVELOPER_ROOT)

  if(NOT CMAKE_CROSSCOMPILING AND
     CMAKE_SYSTEM_NAME STREQUAL "Darwin" AND
     CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "^(arm64|x86_64)$")
    execute_process(COMMAND sysctl -q hw.optional.arm64
      OUTPUT_VARIABLE _sysctl_stdout
      ERROR_VARIABLE _sysctl_stderr
      RESULT_VARIABLE _sysctl_result
      )
    if(_sysctl_result EQUAL 0 AND _sysctl_stdout MATCHES "hw.optional.arm64: 1")
      set(_CMAKE_APPLE_SILICON_HOST 1)
    else()
      set(_CMAKE_APPLE_SILICON_HOST 0)
    endif()
    unset(_sysctl_result)
    unset(_sysctl_stderr)
    unset(_sysctl_stdout)
    list(APPEND _CMAKE_DARWIN_PROBE_VARS _CMAKE_APPLE_SILICON_HOST)
  endif()
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
  # Without any explicit SDK, Platform/Darwin-Initialize uses the
  # toolchain default.  Query it here if it will be needed.
  set(_sdkroot "")
  if(DEFINED ENV{SDKROOT})
    set(_sdkroot "$ENV{SDKROOT}")
  endif()
  if(CMAKE_BINARY_DIR AND NOT CMAKE_OSX_SYSROOT AND
     ("x${_sdkroot}" STREQUAL "x" OR
      ("x${_sdkroot}" MATCHES "/" AND NOT IS_DIRECTORY "${_sdkroot}")))
    if(CMAKE_GENERATOR STREQUAL "Xcode")
      set(_sdk_macosx --sdk macosx)
    else()
      set(_sdk_macosx)
    endif()
    execute_process(
      COMMAND xcrun ${_sdk_macosx} --show-sdk-path
      OUTPUT_VARIABLE _CMAKE_OSX_SYSROOT_PATH_DEFAULT
      OUTPUT_STRIP_TRAILING_WHITESPACE
      ERROR_VARIABLE _stderr
      RESULT_VARIABLE _result
    )
    unset(_sdk_macosx)
    unset(_stderr)
    unset(_result)
    list(APPEND _CMAKE_DARWIN_PROBE_VARS _CMAKE_OSX_SYSROOT_PATH_DEFAULT)
  endif()
  unset(_sdkroot)

  # Platform/Darwin.cmake uses the Homebrew prefix, also in cpack and ctest -S.
  execute_process(
    COMMAND brew --prefix
    OUTPUT_VARIABLE _CMAKE_HOMEBREW_PREFIX
    RESULT_VARIABLE _brew_result
    OUTPUT_STRIP_TRAILING_WHITESPACE
  )
  if(NOT _brew_result EQUAL 0 OR NOT IS_DIRECTORY "${_CMAKE_HOMEBREW_PREFIX}")
    set(_CMAKE_HOMEBREW_PREFIX "")
  endif()
  unset(_brew_result)
  list(APPEND _CMAKE_DARWIN_PROBE_VARS _CMAKE_HOMEBREW_PREFIX)
endif()

# Save the results in CMakeSystem.cmake.  Start on a new line in case
# a toolchain file set CMAKE_SYSTEM_CUSTOM_CODE without a final newline.
string(APPEND CMAKE_SYSTEM_CUSTOM_CODE "\n")
foreach(_var IN LISTS _CMAKE_DARWIN_PROBE_VARS)
  string(APPEND CMAKE_SYSTEM_CUSTOM_CODE
    "set(${_var} [==[${${_var}}]==])\n")
endforeach()
unset(_var)
unset(_CMAKE_DARWIN_PROBE_VARS)
