cmake_minimum_required(VERSION 4.5)
include(RunCMake)

# We do not contact any remote URLs, but may use a local one.
# Remove any proxy configuration that may change behavior.
unset(ENV{http_proxy})
unset(ENV{https_proxy})
# Make git config write to the test repositories rather than this file.
unset(ENV{GIT_CONFIG})

find_package(Git QUIET)
if(NOT Git_FOUND)
  message(FATAL_ERROR "Git not found!")
endif()

block()
  # Native build tools may place output on either stdout or stderr.
  # Merge them for consistency.
  set(RunCMake_TEST_OUTPUT_MERGE TRUE)
  run_cmake(FetchGitRefs)
  # GIT_CONFIG_COUNT needs git 2.31 or later.
  if(GIT_VERSION_STRING VERSION_GREATER_EQUAL 2.31)
    run_cmake(FetchGitRemoteName)
  endif()
  # Fetching a commit by its hash needs git 2.5 or later.
  if(GIT_VERSION_STRING VERSION_GREATER_EQUAL 2.5)
    run_cmake(FetchGitShallowHash)
  endif()
  # Cloning only that commit needs git 2.6 or later.
  if(GIT_VERSION_STRING VERSION_GREATER_EQUAL 2.6)
    run_cmake(FetchGitShallowCommit)
  endif()
  run_cmake(FetchGitSubmodules)
  run_cmake(FetchGitTagHash)
  # git checkout <tree-ish> -- needs git 1.8.5 or later.
  if(GIT_VERSION_STRING VERSION_GREATER_EQUAL 1.8.5)
    run_cmake(FetchGitUpdatePath)
  endif()
endblock()

run_cmake(TLSVersionBadArg)
run_cmake(TLSVersionBadVar)
run_cmake(TLSVersionBadEnv)

block()
  set(RunCMake_TEST_BINARY_DIR ${RunCMake_BINARY_DIR}/GitCloneRetry-build)
  run_cmake(GitCloneRetry)
  set(RunCMake_TEST_NO_CLEAN 1)
  set(RunCMake_TEST_OUTPUT_MERGE TRUE)
  run_cmake_command(GitCloneRetry-build ${CMAKE_COMMAND} --build . --target TestGitRetry)
endblock()
