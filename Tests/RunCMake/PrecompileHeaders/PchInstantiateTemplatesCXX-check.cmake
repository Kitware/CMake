file(STRINGS ${RunCMake_TEST_BINARY_DIR}/compile_commands.json pch_on_commands
     REGEX "command.*-fpch-instantiate-templates.*pch_on\\.dir/([^ ]*/)?cmake_pch[A-Za-z0-9_.]*\\.hxx")
file(STRINGS ${RunCMake_TEST_BINARY_DIR}/compile_commands.json pch_off_commands
     REGEX "command.*-fpch-instantiate-templates.*pch_off\\.dir/([^ ]*/)?cmake_pch[A-Za-z0-9_.]*\\.hxx")

list(LENGTH pch_on_commands pch_on_commands_size)
list(LENGTH pch_off_commands pch_off_commands_size)

if (pch_on_commands_size EQUAL 0)
  set(RunCMake_TEST_FAILED "pch_on target should have -fpch-instantiate-templates compile option present")
  return()
endif()

if (pch_off_commands_size GREATER 0)
  set(RunCMake_TEST_FAILED "pch_off target should not have -fpch-instantiate-templates compile option present")
  return()
endif()
