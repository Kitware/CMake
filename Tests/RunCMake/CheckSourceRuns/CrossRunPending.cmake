enable_language(C)
set(CMAKE_CROSSCOMPILING TRUE)
# A developer environment can initialize a cached emulator.
unset(CMAKE_CROSSCOMPILING_EMULATOR CACHE)
unset(CMAKE_CROSSCOMPILING_EMULATOR)

include(CheckCSourceRuns)
check_c_source_runs("int main(void) { return 0; }" RESULT)
if(DEFINED CACHE{RESULT} OR NOT RESULT_EXITCODE STREQUAL "PLEASE_FILL_OUT-FAILED_TO_RUN")
  message(FATAL_ERROR "An unanswered try_run() must leave the check result uncached.")
endif()
