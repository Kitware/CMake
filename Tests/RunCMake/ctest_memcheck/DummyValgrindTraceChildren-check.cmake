set(log_dir "${RunCMake_TEST_BINARY_DIR}/Testing/Temporary")
if(EXISTS "${log_dir}/MemoryChecker.1/MemoryChecker.999.log")
  string(APPEND RunCMake_TEST_FAILED "A stale Valgrind log was kept.\n")
endif()
if(NOT EXISTS "${log_dir}/MemoryChecker.1/MemoryChecker.111.log")
  string(APPEND RunCMake_TEST_FAILED "Expected a Valgrind log from the latest run.\n")
endif()
if(EXISTS "${log_dir}/MemoryChecker.1/MemoryChecker.222.log")
  string(APPEND RunCMake_TEST_FAILED "A child log from an earlier run was kept.\n")
endif()
if(NOT EXISTS "${log_dir}/MemoryChecker.10/MemoryChecker.999.log")
  string(APPEND RunCMake_TEST_FAILED "A Valgrind log from another test was removed.\n")
endif()
if(NOT EXISTS "${log_dir}/MemoryChecker.1/MemoryChecker.999-backup.log")
  string(APPEND RunCMake_TEST_FAILED "A file without a numeric PID was removed.\n")
endif()

set(show_only_dir "${RunCMake_TEST_BINARY_DIR}/ShowOnly")
execute_process(
  COMMAND "${CMAKE_CTEST_COMMAND}" -N -T MemCheck
          --test-dir "${RunCMake_TEST_BINARY_DIR}"
          --output-dir "${show_only_dir}"
  RESULT_VARIABLE result
  OUTPUT_VARIABLE output
  ERROR_VARIABLE output
  )
if(NOT result EQUAL 0 OR NOT output MATCHES "Total Tests: 1")
  string(APPEND RunCMake_TEST_FAILED "Could not list the MemCheck test:\n${output}\n")
endif()
file(GLOB show_only_logs "${show_only_dir}/Temporary/MemoryChecker.*")
if(show_only_logs)
  string(APPEND RunCMake_TEST_FAILED "Listing the MemCheck test created a log directory.\n")
endif()
