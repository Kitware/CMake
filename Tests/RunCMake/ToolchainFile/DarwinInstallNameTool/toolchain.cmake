# Hide host tools so each case finds only the tools supplied by the test.
find_program(CMAKE_C_COMPILER NAMES cc clang REQUIRED)
set(CMAKE_FIND_ROOT_PATH "${CMAKE_CURRENT_BINARY_DIR}")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM ONLY)

# Use executable stand-ins because the test only checks tool discovery.
set(_CMAKE_TOOLCHAIN_PREFIX "cmake-test-")
set(_CMAKE_TOOLCHAIN_LOCATION "${CMAKE_CURRENT_BINARY_DIR}/toolchain")
file(MAKE_DIRECTORY "${_CMAKE_TOOLCHAIN_LOCATION}")
file(CREATE_LINK "${CMAKE_COMMAND}"
  "${_CMAKE_TOOLCHAIN_LOCATION}/llvm-install-name-tool" COPY_ON_ERROR)

if(TestPlatformFallback)
  set(CMAKE_PROGRAM_PATH "${CMAKE_CURRENT_BINARY_DIR}/test-system")
  file(MAKE_DIRECTORY "${CMAKE_PROGRAM_PATH}")
  file(CREATE_LINK "${CMAKE_COMMAND}"
    "${CMAKE_PROGRAM_PATH}/install_name_tool" COPY_ON_ERROR)
endif()
