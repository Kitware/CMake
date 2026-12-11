include(RunCMake)

block()
  set(RunCMake_TEST_BINARY_DIR ${RunCMake_BINARY_DIR}/IncludeRepeat-build)
  run_cmake(IncludeRepeat)
  set(RunCMake_TEST_NO_CLEAN 1)
  set(RunCMake_TEST_OUTPUT_MERGE 1)
  # A parallel build may try to compile the main
  # source file before the module source file if
  # the module dependency is not discovered.
  run_cmake_command(IncludeRepeat-build ${CMAKE_COMMAND} --build . --config Debug --parallel 8)
endblock()
