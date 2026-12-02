cmake_minimum_required(VERSION 3.29)
project(cxx_modules_import_std CXX)

include("${CMAKE_SOURCE_DIR}/../cxx-modules-rules.cmake")

add_executable(main
  main.cxx)
target_compile_features(main PRIVATE cxx_std_23)

# Global warning requirements must not cause standard library modules to fail
# during scanning or BMI generation
if (CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
  string(APPEND CMAKE_CXX_FLAGS " -W4 -WX")
else ()
  string(APPEND CMAKE_CXX_FLAGS " -Wall -Wextra -Wundef -Werror")
endif ()

add_test(NAME main COMMAND main)
