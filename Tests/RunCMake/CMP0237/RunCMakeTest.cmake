include(RunCMake)

run_cmake(CMP0237-OLD)
run_cmake(CMP0237-NEW)
# The policy does not warn, so the unset case expects no stderr at all.
run_cmake(CMP0237-WARN)

# Under NEW nothing creates the output directory at configure time, so check
# that a real ctest run still creates what it needs.
block()
  set(RunCMake_TEST_BINARY_DIR ${RunCMake_BINARY_DIR}/CMP0237-ctest-build)
  run_cmake(CMP0237-NEW)
  set(RunCMake_TEST_NO_CLEAN 1)
  run_cmake_command(CMP0237-ctest ${CMAKE_CTEST_COMMAND} -C Debug)
endblock()
