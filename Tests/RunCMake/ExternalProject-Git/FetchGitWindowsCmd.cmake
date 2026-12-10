find_package(Git QUIET REQUIRED)

include(ExternalProject)

set(srcRepo ${CMAKE_CURRENT_BINARY_DIR}/srcRepo)
set(srcDir  ${CMAKE_CURRENT_BINARY_DIR}/src)
set(binDir  ${CMAKE_CURRENT_BINARY_DIR}/build)
set(gitCmd  ${CMAKE_CURRENT_BINARY_DIR}/wrap/git.cmd)
file(REMOVE_RECURSE ${srcRepo})
file(MAKE_DIRECTORY ${srcRepo})
file(MAKE_DIRECTORY ${srcDir})
configure_file(${CMAKE_CURRENT_LIST_DIR}/FetchGitWindowsCmd/CMakeLists.txt
    ${srcDir}/CMakeLists.txt COPYONLY)

# Some distributions of git for Windows have a git.cmd, and FindGit prefers
# it to a git.exe. cmd.exe runs it, and changes some of its arguments.
string(REPLACE "/" "\\" gitNative "${GIT_EXECUTABLE}")
file(WRITE ${gitCmd} "@\"${gitNative}\" %*\r\n")

# Use a file:// URL. git ignores --depth when cloning a plain local path.
set(repoUrl "file://${srcRepo}")

function(execGitCommand)
  execute_process(
    WORKING_DIRECTORY ${srcRepo}
    COMMAND ${GIT_EXECUTABLE} ${ARGN}
    COMMAND_ECHO STDOUT
    COMMAND_ERROR_IS_FATAL ANY
  )
endfunction()

function(commitFile name out_var)
  file(TOUCH ${srcRepo}/${name})
  execGitCommand(add ${name})
  execGitCommand(commit -m "Add ${name}")
  execute_process(
    WORKING_DIRECTORY ${srcRepo}
    COMMAND ${GIT_EXECUTABLE} rev-parse HEAD
    COMMAND_ERROR_IS_FATAL ANY
    OUTPUT_VARIABLE commit_hash
    OUTPUT_STRIP_TRAILING_WHITESPACE
  )
  set(${out_var} ${commit_hash} PARENT_SCOPE)
endfunction()

set(generatorArgs "")
if(CMAKE_GENERATOR_INSTANCE)
  list(APPEND generatorArgs -D "CMAKE_GENERATOR_INSTANCE=${CMAKE_GENERATOR_INSTANCE}")
endif()
if(CMAKE_MAKE_PROGRAM)
  list(APPEND generatorArgs -D "CMAKE_MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}")
endif()

# Configures and builds in dir at the given tag with the git.cmd, and checks
# that the expected commit is checked out.
function(configureAndBuild dir shallow tag expected)
  execute_process(COMMAND ${CMAKE_COMMAND}
      -G ${CMAKE_GENERATOR} -T "${CMAKE_GENERATOR_TOOLSET}"
      -A "${CMAKE_GENERATOR_PLATFORM}"
      ${generatorArgs}
      -D GIT_EXECUTABLE:FILEPATH=${gitCmd}
      -D repoUrl:STRING=${repoUrl}
      -D gitTag:STRING=${tag}
      -D shallow:BOOL=${shallow}
      -B ${dir}
      -S ${srcDir}
    COMMAND_ECHO STDOUT
    COMMAND_ERROR_IS_FATAL ANY
  )

  execute_process(COMMAND ${CMAKE_COMMAND} --build ${dir} --target fetcher-update
    WORKING_DIRECTORY ${dir}
    COMMAND_ECHO STDOUT
    COMMAND_ERROR_IS_FATAL ANY
  )

  execute_process(
    WORKING_DIRECTORY ${dir}/fetcher-prefix/src/fetcher
    COMMAND ${GIT_EXECUTABLE} rev-parse HEAD
    COMMAND_ERROR_IS_FATAL ANY
    OUTPUT_VARIABLE head
    OUTPUT_STRIP_TRAILING_WHITESPACE
  )
  if(NOT head STREQUAL expected)
    message(FATAL_ERROR "Checked out '${head}', expected '${expected}'")
  endif()
endfunction()

# Setup a fresh source repo with a predictable default branch across all
# git versions. Let it send commits that are not branch tips or tags, as
# git servers commonly do, even to clients using git protocol version 0.
execGitCommand(-c init.defaultBranch=master init)
execGitCommand(config --add user.email "testauthor@cmake.org")
execGitCommand(config --add user.name testauthor)
execGitCommand(config commit.gpgsign "false")
execGitCommand(config uploadpack.allowReachableSHA1InWant "true")

commitFile(firstFile.txt firstCommit)
execGitCommand(tag first)
commitFile(secondFile.txt secondCommit)
commitFile(thirdFile.txt thirdCommit)

# Fetching a commit by its hash into a shallow clone needs git 2.5 or later.
set(shallowValues FALSE)
if(GIT_VERSION_STRING VERSION_GREATER_EQUAL 2.5)
  list(APPEND shallowValues TRUE)
endif()

foreach(shallow IN LISTS shallowValues)
  set(dir ${binDir}-${shallow})
  file(REMOVE_RECURSE ${dir})

  message(STATUS "GIT_SHALLOW ${shallow}: clone at commit hash ${secondCommit}")
  configureAndBuild(${dir} ${shallow} ${secondCommit} ${secondCommit})

  message(STATUS "GIT_SHALLOW ${shallow}: update to commit hash ${firstCommit}")
  configureAndBuild(${dir} ${shallow} ${firstCommit} ${firstCommit})

  message(STATUS "GIT_SHALLOW ${shallow}: update to the branch origin/master")
  configureAndBuild(${dir} ${shallow} origin/master ${thirdCommit})

  message(STATUS "GIT_SHALLOW ${shallow}: update to the tag first")
  configureAndBuild(${dir} ${shallow} first ${firstCommit})
endforeach()
