if(NOT EXISTS "${RunCMake_TEST_BINARY_DIR}/cxx-enabled.txt")
  string(APPEND RunCMake_TEST_FAILED "Independent CXX language was not enabled before the C failure.\n")
endif()
file(GLOB c_info "${RunCMake_TEST_BINARY_DIR}/CMakeFiles/*/CMakeCCompiler.cmake")
file(GLOB cxx_info "${RunCMake_TEST_BINARY_DIR}/CMakeFiles/*/CMakeCXXCompiler.cmake")
if(c_info)
  string(APPEND RunCMake_TEST_FAILED "Failed C determination left a compiler information file.\n")
endif()
if(NOT cxx_info)
  string(APPEND RunCMake_TEST_FAILED "Independent CXX compiler information was lost.\n")
endif()
if(RunCMake_TEST_FAILED)
  return()
endif()

set(recovery_command "${RunCMake_TEST_COMMAND}")
list(TRANSFORM recovery_command REPLACE "^-DRunCMake_TEST=FatalDetermineAfterCXX$"
  "-DRunCMake_TEST=FatalDetermineRecovery")
execute_process(
  COMMAND ${recovery_command} ${RunCMake_TEST_OPTIONS}
  WORKING_DIRECTORY "${RunCMake_TEST_COMMAND_WORKING_DIRECTORY}"
  RESULT_VARIABLE recovery_result
  OUTPUT_VARIABLE recovery_stdout
  ERROR_VARIABLE recovery_stderr
  )
if(NOT recovery_result STREQUAL "0")
  set(RunCMake_TEST_FAILED "Recovery failed (${recovery_result}).\n${recovery_stdout}${recovery_stderr}")
endif()
