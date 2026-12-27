cmake_minimum_required(VERSION 3.21)
project(BashCompletion NONE)

set(TEST_BASH_COMPLETION_BOOL ON CACHE BOOL "Cache entry for completion tests")
add_custom_target(bash-completion-target)

enable_testing()
add_test(bash-completion-test "${CMAKE_COMMAND}" -E true)
set_tests_properties(bash-completion-test PROPERTIES
  LABELS completion-label)
