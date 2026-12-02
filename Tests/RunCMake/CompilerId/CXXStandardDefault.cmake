enable_language(CXX)
include(${CMAKE_ROOT}/Modules/CMakeDetermineCompilerId.cmake)

set(CMAKE_CXX_COMPILER_ID_CONTENT "#define COMPILER_ID \"Test\"")
set(CMAKE_CXX_COMPILER_ID_PLATFORM_CONTENT
  "const char* info_platform = \"\";\nconst char* info_arch = \"\";")
set(CMAKE_CXX_COMPILER_ID_ERROR_FOR_TEST "")
file(READ "${CMAKE_ROOT}/Modules/CMakeCXXCompilerId.cpp.in" source)
string(CONFIGURE "${source}" source @ONLY)

function(check_standard value expected unknown)
  string(REPLACE "const char* info_language_standard_default ="
    "#undef CXX_STD\n#define CXX_STD ${value}\nconst char* info_language_standard_default ="
    test_source "${source}")
  set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
  try_compile(compiled
    SOURCE_FROM_CONTENT standard.cpp "${test_source}"
    COPY_FILE "${CMAKE_CURRENT_BINARY_DIR}/standard.bin"
    OUTPUT_VARIABLE output
    )
  if(NOT compiled)
    message(FATAL_ERROR "Could not compile identification source:\n${output}")
  endif()
  set(CMAKE_CXX_COMPILER_ID "")
  set(CMAKE_CXX_STANDARD_COMPUTED_DEFAULT "")
  set(CMAKE_CXX_STANDARD_COMPUTED_DEFAULT_UNKNOWN "")
  CMAKE_DETERMINE_COMPILER_ID_CHECK(CXX "${CMAKE_CURRENT_BINARY_DIR}/standard.bin")
  if(NOT CMAKE_CXX_STANDARD_COMPUTED_DEFAULT STREQUAL expected OR
      NOT CMAKE_CXX_STANDARD_COMPUTED_DEFAULT_UNKNOWN STREQUAL unknown)
    message(FATAL_ERROR
      "${value}: expected ${expected}/${unknown}, got "
      "${CMAKE_CXX_STANDARD_COMPUTED_DEFAULT}/${CMAKE_CXX_STANDARD_COMPUTED_DEFAULT_UNKNOWN}")
  endif()
endfunction()

check_standard(202002L 20 OFF)
check_standard(202302L 23 OFF)
check_standard(202603L 26 OFF)
check_standard(202900L 26 ON)
