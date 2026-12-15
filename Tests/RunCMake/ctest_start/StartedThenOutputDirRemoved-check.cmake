# The handler must not recreate or write into the removed directory.
if(EXISTS "${RunCMake_TEST_BINARY_DIR}/Testing")
  set(RunCMake_TEST_FAILED "ctest_test recreated the removed output directory.")
endif()
