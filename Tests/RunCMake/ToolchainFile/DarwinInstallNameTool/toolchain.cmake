# Hide host tools so each case finds only the tools supplied by the test.
if(NOT TestVersionedTool)
  find_program(CMAKE_C_COMPILER NAMES cc clang REQUIRED)
endif()
if(TestVersionedTool OR TestEnableMultipleLanguages)
  find_program(CMAKE_CXX_COMPILER NAMES c++ clang++ REQUIRED)
endif()
set(CMAKE_FIND_ROOT_PATH "${CMAKE_CURRENT_BINARY_DIR}")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM ONLY)

# Use executable stand-ins because the test only checks tool discovery.
set(_CMAKE_TOOLCHAIN_PREFIX "cmake-test-")
set(_CMAKE_TOOLCHAIN_LOCATION "${CMAKE_CURRENT_BINARY_DIR}/toolchain")
file(MAKE_DIRECTORY "${_CMAKE_TOOLCHAIN_LOCATION}")
if(TestUnprefixedTool)
  file(CREATE_LINK "${CMAKE_COMMAND}"
    "${_CMAKE_TOOLCHAIN_LOCATION}/install_name_tool" COPY_ON_ERROR)
elseif(NOT TestVersionedTool OR TestUnversionedTool)
  file(CREATE_LINK "${CMAKE_COMMAND}"
    "${_CMAKE_TOOLCHAIN_LOCATION}/llvm-install-name-tool" COPY_ON_ERROR)
endif()
if(TestVersionedTool)
  set(CMAKE_CXX_COMPILER_ID_RUN 1)
  set(CMAKE_CXX_COMPILER_ID Clang)
  set(CMAKE_CXX_COMPILER_VERSION 99.0.1)
  set(CMAKE_CXX_COMPILER_FORCED TRUE)
  set(_CMAKE_TOOLCHAIN_SUFFIX "${TestToolchainSuffix}")
  file(CREATE_LINK "${CMAKE_COMMAND}"
    "${_CMAKE_TOOLCHAIN_LOCATION}/llvm-install-name-tool${TestVersionedTool}" COPY_ON_ERROR)
endif()

if(TestPlatformFallback)
  set(CMAKE_PROGRAM_PATH "${CMAKE_CURRENT_BINARY_DIR}/test-system")
  file(MAKE_DIRECTORY "${CMAKE_PROGRAM_PATH}")
  file(CREATE_LINK "${CMAKE_COMMAND}"
    "${CMAKE_PROGRAM_PATH}/install_name_tool" COPY_ON_ERROR)
endif()
