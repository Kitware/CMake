if(POLICY CMP0157)
  cmake_policy(SET CMP0157 NEW)
endif()
if(POLICY CMP0195)
  cmake_policy(SET CMP0195 NEW)
endif()
cmake_policy(SET CMP0216 NEW)
cmake_policy(SET CMP0238 NEW)

set(CMAKE_Swift_COMPILATION_MODE "singlefile")

enable_language(Swift)

add_compile_definitions(SWIFT_TEST_DEFINE)
include_directories("${CMAKE_CURRENT_BINARY_DIR}/SwiftTestIncludes")

add_library(CompileCommandLib STATIC E.swift L.swift)
set_target_properties(CompileCommandLib PROPERTIES
  EXPORT_COMPILE_COMMANDS YES
  Swift_SEPARATE_MODULE_EMISSION OFF)

add_library(WholeModuleLib STATIC E.swift L.swift)
set_target_properties(WholeModuleLib PROPERTIES
  EXPORT_COMPILE_COMMANDS YES
  Swift_COMPILATION_MODE wholemodule
  Swift_NUM_THREADS 0
  Swift_SEPARATE_MODULE_EMISSION ON)
