enable_language(C)
set(CMAKE_CROSSCOMPILING TRUE)
# A developer environment can initialize a cached emulator.
unset(CMAKE_CROSSCOMPILING_EMULATOR CACHE)
unset(CMAKE_CROSSCOMPILING_EMULATOR)
if(MISSING_EMULATOR)
  set(CMAKE_CROSSCOMPILING_EMULATOR
    "${CMAKE_CURRENT_BINARY_DIR}/missing-emulator${CMAKE_EXECUTABLE_SUFFIX}")
endif()

include(CheckCSourceRuns)
check_c_source_runs("int main(void) { return 0; }" RESULT)

if(NOT RESULT_COMPILED)
  message(FATAL_ERROR "The source did not compile.")
endif()
if(EXPECT_SUCCESS)
  if(NOT RESULT OR NOT RESULT_EXITCODE STREQUAL "0")
    message(FATAL_ERROR "Expected success, got '${RESULT}' with exit code '${RESULT_EXITCODE}'.")
  endif()
elseif(NOT RESULT_EXITCODE STREQUAL "FAILED_TO_RUN" OR RESULT
    OR NOT DEFINED CACHE{RESULT})
  message(FATAL_ERROR "Expected a cached false result for FAILED_TO_RUN, got '${RESULT}' with exit code '${RESULT_EXITCODE}'.")
endif()
