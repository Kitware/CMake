if(RunCMake_SUBTEST_SUFFIX STREQUAL "success")
  set(expected_result "0")
else()
  set(expected_result "1")
endif()

if(NOT PACKAGING_RESULT STREQUAL expected_result)
  message(FATAL_ERROR "Expected CPack to exit with ${expected_result}.\n${output_error_message}")
endif()
