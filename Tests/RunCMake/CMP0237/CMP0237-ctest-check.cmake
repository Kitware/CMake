# Configuring under NEW left no output directory behind, so ctest must have
# created the one it needs itself.
if(NOT EXISTS "${RunCMake_TEST_BINARY_DIR}/Testing/Temporary")
  set(RunCMake_TEST_FAILED
    "Expected ctest to create ${RunCMake_TEST_BINARY_DIR}/Testing/Temporary.")
endif()
