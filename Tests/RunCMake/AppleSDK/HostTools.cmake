enable_language(C)
include(CheckCSourceCompiles)
check_c_source_compiles("int main(void) { return 0; }" HAVE_MAIN_1)
try_compile(HAVE_MAIN_2
  SOURCE_FROM_CONTENT main.c "int main(void) { return 0; }"
  CMAKE_FLAGS
    "-DCMAKE_PROJECT_INCLUDE=${CMAKE_CURRENT_LIST_DIR}/HostTools-check-tc.cmake"
    "-DHostTools_FAKE=${HostTools_FAKE}"
    "-Dparent_OSX_DEVELOPER_ROOT=${OSX_DEVELOPER_ROOT}"
    "-Dparent__CMAKE_APPLE_ARCHS_DEFAULT=${_CMAKE_APPLE_ARCHS_DEFAULT}"
    "-Dparent_CMAKE_SYSTEM_PREFIX_PATH=${CMAKE_SYSTEM_PREFIX_PATH}"
    "-Dparent_CMAKE_SYSTEM_FRAMEWORK_PATH=${CMAKE_SYSTEM_FRAMEWORK_PATH}"
  OUTPUT_VARIABLE out
  )
if(NOT HAVE_MAIN_2)
  message(FATAL_ERROR "try_compile failed:\n${out}")
endif()
