find_package(Git QUIET REQUIRED)

include(ExternalProject)

set(plainRepo ${CMAKE_CURRENT_BINARY_DIR}/plainRepo)
set(subRepo   ${CMAKE_CURRENT_BINARY_DIR}/subRepo)
set(superRepo ${CMAKE_CURRENT_BINARY_DIR}/superRepo)
set(srcDir    ${CMAKE_CURRENT_BINARY_DIR}/src)
set(binDir    ${CMAKE_CURRENT_BINARY_DIR}/build)
set(traceFile ${CMAKE_CURRENT_BINARY_DIR}/trace.txt)
file(REMOVE_RECURSE
  ${plainRepo}
  ${subRepo}
  ${superRepo}
  ${binDir}-plain
  ${binDir}-named
  ${binDir}-super
  ${binDir}-nomodules
)
file(MAKE_DIRECTORY ${srcDir})
configure_file(${CMAKE_CURRENT_LIST_DIR}/FetchGitSubmodules/CMakeLists.txt
    ${srcDir}/CMakeLists.txt COPYONLY)

function(execGitCommand repo)
  execute_process(
    WORKING_DIRECTORY ${repo}
    COMMAND ${GIT_EXECUTABLE} ${ARGN}
    COMMAND_ECHO STDOUT
    COMMAND_ERROR_IS_FATAL ANY
  )
endfunction()

# Setup a fresh source repo with a predictable default branch across all
# git versions.
function(initRepo repo)
  file(MAKE_DIRECTORY ${repo})
  execGitCommand(${repo} -c init.defaultBranch=master init)
  execGitCommand(${repo} config commit.gpgsign "false")
endfunction()

function(commitAll repo message out_var)
  execGitCommand(${repo} commit -m "${message}")
  execute_process(
    WORKING_DIRECTORY ${repo}
    COMMAND ${GIT_EXECUTABLE} rev-parse HEAD
    COMMAND_ERROR_IS_FATAL ANY
    OUTPUT_VARIABLE commit_hash
    OUTPUT_STRIP_TRAILING_WHITESPACE
  )
  set(${out_var} ${commit_hash} PARENT_SCOPE)
endfunction()

function(commitFile repo name out_var)
  file(TOUCH ${repo}/${name})
  execGitCommand(${repo} add ${name})
  commitAll(${repo} "Add ${name}" commit_hash)
  set(${out_var} ${commit_hash} PARENT_SCOPE)
endfunction()

set(generatorArgs "")
if(CMAKE_GENERATOR_INSTANCE)
  list(APPEND generatorArgs -D "CMAKE_GENERATOR_INSTANCE=${CMAKE_GENERATOR_INSTANCE}")
endif()
if(CMAKE_MAKE_PROGRAM)
  list(APPEND generatorArgs -D "CMAKE_MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}")
endif()

# Configures and builds in dir at the given tag, and sets build_result and
# build_output. Records the git commands that the build runs in traceFile.
function(configureAndBuild repo tag dir)
  execute_process(COMMAND ${CMAKE_COMMAND}
      -G ${CMAKE_GENERATOR} -T "${CMAKE_GENERATOR_TOOLSET}"
      -A "${CMAKE_GENERATOR_PLATFORM}"
      ${generatorArgs}
      -D repoDir:PATH=${repo}
      -D gitTag:STRING=${tag}
      ${ARGN}
      -B ${dir}
      -S ${srcDir}
    COMMAND_ECHO STDOUT
    COMMAND_ERROR_IS_FATAL ANY
  )

  file(REMOVE ${traceFile})
  set(ENV{GIT_TRACE} ${traceFile})
  execute_process(COMMAND ${CMAKE_COMMAND} --build ${dir} --target fetcher-update
    WORKING_DIRECTORY ${dir}
    COMMAND_ECHO STDOUT
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE output
  )
  unset(ENV{GIT_TRACE})

  set(build_result "${result}" PARENT_SCOPE)
  set(build_output "${output}" PARENT_SCOPE)
endfunction()

function(checkBuilt)
  if(NOT build_result EQUAL 0)
    message(FATAL_ERROR "Build failed:\n${build_output}")
  endif()
endfunction()

# Checks whether the last build started git submodule update. Older versions
# of git quote each argument in the trace.
function(checkSubmoduleUpdate expected)
  file(READ ${traceFile} trace)
  string(REPLACE "\n" "\n  " trace "  ${trace}")
  if(NOT trace MATCHES "checkout")
    message(FATAL_ERROR "The build did not trace its git commands:\n${trace}")
  endif()

  if(trace MATCHES "submodule'? '?update")
    set(actual started)
  else()
    set(actual skipped)
  endif()
  if(NOT actual STREQUAL expected)
    message(FATAL_ERROR "git submodule update was ${actual}, expected ${expected}:\n${trace}")
  endif()
endfunction()

# Provide an identity for the commits, and for stashing changes in the
# checkouts. The submodule is cloned from a local path.
set(ENV{GIT_AUTHOR_NAME} testauthor)
set(ENV{GIT_AUTHOR_EMAIL} testauthor@cmake.org)
set(ENV{GIT_COMMITTER_NAME} testauthor)
set(ENV{GIT_COMMITTER_EMAIL} testauthor@cmake.org)
set(ENV{GIT_ALLOW_PROTOCOL} file)

# A repository with no submodules, one to be a submodule, and one that
# has it as the submodule "dep".
initRepo(${plainRepo})
commitFile(${plainRepo} firstFile.txt plainFirst)
commitFile(${plainRepo} secondFile.txt plainSecond)

initRepo(${subRepo})
commitFile(${subRepo} firstFile.txt subFirst)
commitFile(${subRepo} secondFile.txt subSecond)

initRepo(${superRepo})
file(WRITE ${superRepo}/.gitmodules "[submodule \"dep\"]
\tpath = dep
\turl = \"${subRepo}\"
")
execGitCommand(${superRepo} add .gitmodules)
execGitCommand(${superRepo} update-index --add --cacheinfo 160000 ${subFirst} dep)
commitAll(${superRepo} "Add submodule" superFirst)
execGitCommand(${superRepo} update-index --cacheinfo 160000 ${subSecond} dep)
commitAll(${superRepo} "Update submodule" superSecond)
execGitCommand(${superRepo} rm --quiet .gitmodules)
execGitCommand(${superRepo} update-index --cacheinfo 160000 ${subFirst} dep)
commitAll(${superRepo} "Remove .gitmodules" superNoModules)

# With no submodules, neither the clone nor an update needs to start
# git submodule update, which is slow on some platforms.
message(STATUS "Clone and update a repository with no submodules")
configureAndBuild(${plainRepo} ${plainFirst} ${binDir}-plain)
checkBuilt()
checkSubmoduleUpdate(skipped)
configureAndBuild(${plainRepo} ${plainSecond} ${binDir}-plain)
checkBuilt()
checkSubmoduleUpdate(skipped)

# A submodule named by GIT_SUBMODULES is still looked for, and reported
# when the repository lacks it.
message(STATUS "Clone a repository with no submodules, naming one")
configureAndBuild(${plainRepo} ${plainFirst} ${binDir}-named -D gitSubmodules=dep)
if(build_result EQUAL 0)
  message(FATAL_ERROR "Build with a missing submodule succeeded:\n${build_output}")
endif()
if(NOT build_output MATCHES "Failed to update submodules")
  message(FATAL_ERROR "Build did not report the missing submodule:\n${build_output}")
endif()

message(STATUS "Clone and update a repository with a submodule")
set(checkout ${binDir}-super/fetcher-prefix/src/fetcher)
configureAndBuild(${superRepo} ${superFirst} ${binDir}-super)
checkBuilt()
checkSubmoduleUpdate(started)
if(NOT EXISTS ${checkout}/dep/firstFile.txt)
  message(FATAL_ERROR "The clone did not check out the submodule")
endif()
# git reads .gitmodules from the index when the work tree lacks it, with
# git 2.20 or later. The update must not take the repository for one with
# no submodules: the index still records one.
if(GIT_VERSION_STRING VERSION_GREATER_EQUAL 2.20)
  # Leave the file out as a sparse checkout does, not as a local change:
  # the update would stash that, and git 2.24 empties the index in
  # git stash pop --quiet.
  execGitCommand(${checkout} update-index --skip-worktree .gitmodules)
  file(REMOVE ${checkout}/.gitmodules)
endif()
configureAndBuild(${superRepo} ${superSecond} ${binDir}-super)
checkBuilt()
checkSubmoduleUpdate(started)
if(NOT EXISTS ${checkout}/dep/secondFile.txt)
  message(FATAL_ERROR "The update did not update the submodule")
endif()

# git cannot clone a submodule that has no entry in .gitmodules. The index
# records one, so the step must run git and fail, as it always has.
message(STATUS "Clone a commit with a submodule and no .gitmodules file")
configureAndBuild(${superRepo} ${superNoModules} ${binDir}-nomodules)
if(build_result EQUAL 0)
  message(FATAL_ERROR "Clone of a submodule with no .gitmodules file succeeded:\n${build_output}")
endif()
checkSubmoduleUpdate(started)
