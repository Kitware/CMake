find_package(Git QUIET REQUIRED)
include(FetchContent)

set(srcRepo ${CMAKE_CURRENT_BINARY_DIR}/srcRepo)
file(REMOVE_RECURSE ${srcRepo})
file(MAKE_DIRECTORY ${srcRepo})

function(execGitCommand)
  execute_process(
    WORKING_DIRECTORY ${srcRepo}
    COMMAND ${GIT_EXECUTABLE} ${ARGN}
    OUTPUT_QUIET
    COMMAND_ERROR_IS_FATAL ANY
  )
endfunction()

execGitCommand(-c init.defaultBranch=master init)
execGitCommand(config --add user.email "testauthor@cmake.org")
execGitCommand(config --add user.name testauthor)
execGitCommand(config commit.gpgsign "false")

file(TOUCH ${srcRepo}/firstFile.txt)
execGitCommand(add firstFile.txt)
execGitCommand(commit -m "First file")
execute_process(
  WORKING_DIRECTORY ${srcRepo}
  COMMAND ${GIT_EXECUTABLE} rev-parse HEAD
  OUTPUT_VARIABLE pinnedCommit
  OUTPUT_STRIP_TRAILING_WHITESPACE
  COMMAND_ERROR_IS_FATAL ANY
)
file(TOUCH ${srcRepo}/secondFile.txt)
execGitCommand(add secondFile.txt)
execGitCommand(commit -m "Second file")

# Name the default branch after the pinned commit's hash, at the second
# commit. Given that hash, git checkout prefers the local branch that git
# clone makes of the default branch. The hash is in upper case, which is
# the same commit, for both: a file system may not ignore case.
string(TOUPPER "${pinnedCommit}" pinnedCommitUpper)
execGitCommand(branch -m ${pinnedCommitUpper})

FetchContent_Declare(hashdep
  GIT_REPOSITORY ${srcRepo}
  GIT_TAG ${pinnedCommitUpper}
)
FetchContent_MakeAvailable(hashdep)

execute_process(
  WORKING_DIRECTORY ${hashdep_SOURCE_DIR}
  COMMAND ${GIT_EXECUTABLE} rev-parse HEAD
  OUTPUT_VARIABLE head
  OUTPUT_STRIP_TRAILING_WHITESPACE
  COMMAND_ERROR_IS_FATAL ANY
)
if(NOT head STREQUAL pinnedCommit)
  message(FATAL_ERROR "Checked out ${head}, expected ${pinnedCommit}")
endif()
