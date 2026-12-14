# Nothing may be written relative to an empty output directory.
if("${actual_stdout}${actual_stderr}" MATCHES "/Temporary|Cannot create")
  set(RunCMake_TEST_FAILED "ctest_test tried to write to an unset output directory.")
endif()
