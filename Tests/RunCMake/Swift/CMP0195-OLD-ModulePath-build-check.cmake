set(module "${RunCMake_TEST_BINARY_DIR}/custom/El.swiftmodule")
if(NOT EXISTS "${module}" OR IS_DIRECTORY "${module}")
  set(RunCMake_TEST_FAILED "Swift module file was not emitted at ${module}")
endif()
