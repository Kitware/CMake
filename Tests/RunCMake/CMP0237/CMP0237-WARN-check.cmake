# The policy is silent, so the unset state must behave exactly like OLD.
if(NOT EXISTS "${RunCMake_TEST_BINARY_DIR}/Testing/Temporary")
  set(RunCMake_TEST_FAILED
    "Expected ${RunCMake_TEST_BINARY_DIR}/Testing/Temporary to exist.")
endif()
