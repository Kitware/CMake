find_package(Git QUIET REQUIRED)

include(ExternalProject)

set(srcRepo ${CMAKE_CURRENT_BINARY_DIR}/srcRepo)
set(srcDir  ${CMAKE_CURRENT_BINARY_DIR}/src)
file(REMOVE_RECURSE ${srcRepo})
file(MAKE_DIRECTORY ${srcRepo})
file(MAKE_DIRECTORY ${srcDir})
configure_file(${CMAKE_CURRENT_LIST_DIR}/FetchGitTagHash/CMakeLists.txt
    ${srcDir}/CMakeLists.txt COPYONLY)

# Use a file:// URL. git ignores --depth when cloning a plain local path.
set(repoUrl "file://${srcRepo}")

function(execGitCommandIn dir)
  execute_process(
    WORKING_DIRECTORY ${dir}
    COMMAND ${GIT_EXECUTABLE} ${ARGN}
    COMMAND_ECHO STDOUT
    COMMAND_ERROR_IS_FATAL ANY
  )
endfunction()

function(execGitCommand)
  execGitCommandIn(${srcRepo} ${ARGN})
endfunction()

function(getHash rev out_var)
  execute_process(
    WORKING_DIRECTORY ${srcRepo}
    COMMAND ${GIT_EXECUTABLE} rev-parse ${rev}
    COMMAND_ERROR_IS_FATAL ANY
    OUTPUT_VARIABLE hash
    OUTPUT_STRIP_TRAILING_WHITESPACE
  )
  set(${out_var} ${hash} PARENT_SCOPE)
endfunction()

function(commitFile name out_var)
  file(TOUCH ${srcRepo}/${name})
  execGitCommand(add ${name})
  execGitCommand(commit -m "Add ${name}")
  getHash(HEAD commit_hash)
  set(${out_var} ${commit_hash} PARENT_SCOPE)
endfunction()

set(generatorArgs "")
if(CMAKE_GENERATOR_INSTANCE)
  list(APPEND generatorArgs -D "CMAKE_GENERATOR_INSTANCE=${CMAKE_GENERATOR_INSTANCE}")
endif()
if(CMAKE_MAKE_PROGRAM)
  list(APPEND generatorArgs -D "CMAKE_MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}")
endif()

# Configures binDir with the given GIT_TAG and builds the target. Sets
# build_result and build_output.
function(configureAndTryBuild target tag)
  execute_process(COMMAND ${CMAKE_COMMAND}
      -G ${CMAKE_GENERATOR} -T "${CMAKE_GENERATOR_TOOLSET}"
      -A "${CMAKE_GENERATOR_PLATFORM}"
      ${generatorArgs}
      -D repoUrl:STRING=${repoUrl}
      -D gitTag:STRING=${tag}
      -D shallow:BOOL=${shallow}
      -B ${binDir}
      -S ${srcDir}
    COMMAND_ECHO STDOUT
    COMMAND_ERROR_IS_FATAL ANY
  )

  execute_process(COMMAND ${CMAKE_COMMAND} --build ${binDir} --target ${target}-update
    WORKING_DIRECTORY ${binDir}
    COMMAND_ECHO STDOUT
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE output
  )
  set(build_result "${result}" PARENT_SCOPE)
  set(build_output "${output}" PARENT_SCOPE)
endfunction()

# Configures binDir with the given GIT_TAG, builds the target, and checks
# that the commit it checked out is the expected one.
function(configureAndBuild target tag expected)
  configureAndTryBuild(${target} ${tag})
  if(NOT build_result EQUAL 0)
    message(FATAL_ERROR "Build failed:\n${build_output}")
  endif()

  execute_process(
    WORKING_DIRECTORY ${binDir}/${target}-prefix/src/${target}
    COMMAND ${GIT_EXECUTABLE} rev-parse HEAD
    COMMAND_ERROR_IS_FATAL ANY
    OUTPUT_VARIABLE head
    OUTPUT_STRIP_TRAILING_WHITESPACE
  )
  if(NOT head STREQUAL expected)
    message(FATAL_ERROR "Checked out ${head}, expected ${expected}")
  endif()
endfunction()

# Configures binDir with the given GIT_TAG, builds the target, and checks
# that the build fails because the hash is not a commit hash in the
# repository.
function(configureAndBuildFails target tag)
  configureAndTryBuild(${target} ${tag})
  if(build_result EQUAL 0)
    message(FATAL_ERROR "Build at a hash that names a ref succeeded:\n${build_output}")
  endif()
  # The message is wrapped at a width that depends on the build tool.
  string(REGEX REPLACE "[ \r\n]+" " " unwrapped_output "${build_output}")
  if(NOT unwrapped_output MATCHES "GIT_TAG '${tag}' is not a commit hash in this repository")
    message(FATAL_ERROR "Build did not fail to resolve the hash:\n${build_output}")
  endif()
endfunction()

# Setup a fresh source repo with a predictable default branch across all
# git versions. Let it send commits that are not branch tips or tags, as
# git servers commonly do, even to clients using git protocol version 0.
set(objectFormatArgs "")
if(GIT_VERSION_STRING VERSION_GREATER_EQUAL 2.29)
  # The SHA-256 repository below needs a SHA-1 hash from this one, whatever
  # GIT_DEFAULT_HASH is.
  set(objectFormatArgs --object-format=sha1)
endif()
execGitCommand(-c init.defaultBranch=master init ${objectFormatArgs})
execGitCommand(config --add user.email "testauthor@cmake.org")
execGitCommand(config --add user.name testauthor)
execGitCommand(config commit.gpgsign "false")
execGitCommand(config tag.gpgsign "false")
execGitCommand(config uploadpack.allowReachableSHA1InWant "true")

commitFile(firstFile.txt firstCommit)
commitFile(secondFile.txt secondCommit)
commitFile(thirdFile.txt thirdCommit)

execGitCommand(tag -a -m "Annotated tag" annotated ${secondCommit})
getHash(annotated annotatedTagObject)

# Name the default branch and a tag after the first commit's hash, both at
# the third commit. Given that hash, git checkout prefers the local branch
# that git clone makes of the default branch.
execGitCommand(branch -m ${firstCommit})
execGitCommand(tag ${firstCommit})

set(shallowValues FALSE)
# Fetching a commit by its hash needs git 2.5 or later.
if(GIT_VERSION_STRING VERSION_GREATER_EQUAL 2.5)
  list(APPEND shallowValues TRUE)
endif()

foreach(shallow IN LISTS shallowValues)
  set(binDir ${CMAKE_CURRENT_BINARY_DIR}/build-shallow-${shallow})
  file(REMOVE_RECURSE ${binDir})

  message(STATUS "Configure-and-build, GIT_SHALLOW ${shallow}, clone at hash ${firstCommit}")
  configureAndBuild(fetcher ${firstCommit} ${firstCommit})

  message(STATUS "Configure-and-build, GIT_SHALLOW ${shallow}, clone at hash ${firstCommit} without an update step")
  configureAndBuild(cloner ${firstCommit} ${firstCommit})

  message(STATUS "Configure-and-build, GIT_SHALLOW ${shallow}, update to hash ${secondCommit}")
  configureAndBuild(fetcher ${secondCommit} ${secondCommit})

  # The clone has this commit, so the update has nothing to fetch, as it
  # would for the branch of that name. Take the remote away to show that.
  message(STATUS "Configure-and-build, GIT_SHALLOW ${shallow}, update to hash ${firstCommit}")
  file(RENAME ${srcRepo} ${srcRepo}-away)
  configureAndBuild(fetcher ${firstCommit} ${firstCommit})
  file(RENAME ${srcRepo}-away ${srcRepo})
endforeach()

# The hash of an annotated tag object is checked out as the tagged commit.
set(shallow FALSE)
set(binDir ${CMAKE_CURRENT_BINARY_DIR}/build-tag-object)
file(REMOVE_RECURSE ${binDir})

message(STATUS "Configure-and-build, clone at tag object hash ${annotatedTagObject}")
configureAndBuild(cloner ${annotatedTagObject} ${secondCommit})

message(STATUS "Configure-and-build, update to tag object hash ${annotatedTagObject}")
configureAndBuild(fetcher ${firstCommit} ${firstCommit})
configureAndBuild(fetcher ${annotatedTagObject} ${secondCommit})

# A branch that tracks a local branch named after the hash has that name for
# its upstream. The update must not rebase the branch onto the commit, which
# would leave the branch's own commit checked out.
set(fetcherDir ${binDir}/fetcher-prefix/src/fetcher)
execGitCommandIn(${fetcherDir} branch ${secondCommit} ${secondCommit}~0)
execGitCommandIn(${fetcherDir} checkout -b local ${secondCommit}~0)
execGitCommandIn(${fetcherDir} config branch.local.remote .)
execGitCommandIn(${fetcherDir} config branch.local.merge refs/heads/${secondCommit})
file(TOUCH ${fetcherDir}/localFile.txt)
execGitCommandIn(${fetcherDir} add localFile.txt)
execGitCommandIn(${fetcherDir}
  -c user.name=testauthor
  -c user.email=testauthor@cmake.org
  -c commit.gpgsign=false
  commit -m "Add localFile.txt"
)

message(STATUS "Configure-and-build, update to hash ${secondCommit} from a branch that tracks a branch of that name")
configureAndBuild(fetcher ${secondCommit} ${secondCommit})

# git takes a hash for an object only at the length of the repository's own
# hashes, and otherwise for a ref of that name. In a SHA-256 repository, a
# tag named after a SHA-1 hash must not be checked out for that hash.
# SHA-256 repositories need git 2.29.
if(GIT_VERSION_STRING VERSION_GREATER_EQUAL 2.29)
  set(srcRepo ${srcRepo}-sha256)
  set(repoUrl "file://${srcRepo}")
  set(binDir ${CMAKE_CURRENT_BINARY_DIR}/build-sha256)
  set(shallow FALSE)
  file(REMOVE_RECURSE ${srcRepo} ${binDir})
  file(MAKE_DIRECTORY ${srcRepo})

  execGitCommand(-c init.defaultBranch=master init --object-format=sha256)
  execGitCommand(config --add user.email "testauthor@cmake.org")
  execGitCommand(config --add user.name testauthor)
  execGitCommand(config commit.gpgsign "false")
  execGitCommand(config tag.gpgsign "false")
  commitFile(firstFile.txt firstCommit256)
  commitFile(secondFile.txt secondCommit256)

  message(STATUS "Configure-and-build, SHA-256 repository, clone at hash ${firstCommit256}")
  configureAndBuild(fetcher ${firstCommit256} ${firstCommit256})

  # A hash of another length may still be the start of one of the
  # repository's hashes.
  string(SUBSTRING "${secondCommit256}" 0 40 abbreviatedCommit256)
  message(STATUS "Configure-and-build, SHA-256 repository, update to abbreviated hash ${abbreviatedCommit256}")
  configureAndBuild(fetcher ${abbreviatedCommit256} ${secondCommit256})

  # The clone doesn't have the tag until the update fetches for the hash.
  message(STATUS "Configure-and-build, SHA-256 repository, update to SHA-1 hash ${firstCommit} that names a tag to fetch")
  execGitCommand(tag ${firstCommit})
  configureAndBuildFails(fetcher ${firstCommit})

  # With the tag's commit checked out, the update must not report that the
  # checkout is at the hash already.
  message(STATUS "Configure-and-build, SHA-256 repository, update to SHA-1 hash ${firstCommit} that names the tag checked out")
  configureAndBuild(fetcher ${secondCommit256} ${secondCommit256})
  configureAndBuildFails(fetcher ${firstCommit})

  message(STATUS "Configure-and-build, SHA-256 repository, clone at SHA-1 hash ${firstCommit} that names a tag")
  configureAndBuildFails(cloner ${firstCommit})
endif()
