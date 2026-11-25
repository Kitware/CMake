if(EXISTS "${RunCMake_TEST_BINARY_DIR}/Testing")
  set(RunCMake_TEST_FAILED
    "Output directory should not exist after configuring:\n  ${RunCMake_TEST_BINARY_DIR}/Testing\n")
endif()
