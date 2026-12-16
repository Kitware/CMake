cmake_minimum_required(VERSION 4.5)
include(RunCMake)

# We do not contact any remote URLs, but may use a local one.
# Remove any proxy configuration that may change behavior.
unset(ENV{http_proxy})
unset(ENV{https_proxy})
# Make git config write to the test repositories rather than this file.
unset(ENV{GIT_CONFIG})
# Provide an identity for stashing changes in the checkouts. Git before 2.21
# can't stash without one, and on some hosts it can't guess one.
set(ENV{GIT_AUTHOR_NAME} testauthor)
set(ENV{GIT_AUTHOR_EMAIL} testauthor@cmake.org)
set(ENV{GIT_COMMITTER_NAME} testauthor)
set(ENV{GIT_COMMITTER_EMAIL} testauthor@cmake.org)

find_package(Git QUIET)
if(NOT Git_FOUND)
  message(FATAL_ERROR "Git not found!")
endif()

# The cases clone the sample repositories in gitrepos.tgz, which
# gitrepos.bash generates along with this list of their commits.
include(${RunCMake_SOURCE_DIR}/gitrepos.cmake)
set(missingCommit 0123456789abcdef0123456789abcdef01234567)

# The first configure extracts the sample repositories, with ${remote}
# as the default repository for this case.
function(start_case case remote)
  set(repos ${RunCMake_BINARY_DIR}/${case}-repos)
  set(repo ${repos}/${remote})
  set(samples ${remote} ${ARGN})
  set(RunCMake_TEST_BINARY_DIR ${RunCMake_BINARY_DIR}/${case}-build)
  # Native build tools may place output on either stdout or stderr.
  # Merge them for consistency.
  set(RunCMake_TEST_OUTPUT_MERGE TRUE)

  return(PROPAGATE
    case repos repo samples RunCMake_TEST_BINARY_DIR RunCMake_TEST_OUTPUT_MERGE
  )
endfunction()

# Runs a step of a case: configures its project with the given options as
# <case>-<step>, then builds the target `fetch` as <case>-<step>-build. The
# first step of a case makes its build tree, and the later ones reuse it.
# TAGS gives pairs of project names and Git revisions. EXPECT_HEAD checks
# all selected projects at the same commit. More involved checks live in
# <case>-build-check.cmake.
function(run_fetch step fetchStep)
  cmake_parse_arguments(PARSE_ARGV 2 arg
    "" "EXPECT_HEAD;EXPECT_FAILURE" "TAGS"
  )
  set(projects "")
  while(arg_TAGS)
    list(POP_FRONT arg_TAGS project tag)
    if(NOT DEFINED tag)
      message(FATAL_ERROR "Missing Git revision for ${project}")
    endif()
    # Fetching a hash into a shallow clone needs git 2.5. SHA-256
    # repositories need git 2.29.
    if((project STREQUAL "shallow" AND GIT_VERSION_STRING VERSION_LESS 2.5) OR
       (project STREQUAL "sha256" AND GIT_VERSION_STRING VERSION_LESS 2.29))
      continue()
    endif()
    list(APPEND projects ${project})
    list(APPEND arg_UNPARSED_ARGUMENTS -D${project}_TAG=${tag})
  endwhile()
  list(JOIN projects "," fetch)

  if(NOT RunCMake_TEST_NO_CLEAN)
    set(RunCMake-prep-file FetchGit-prep.cmake)
    # Use the same git that we checked for this case. FetchGitWindowsCmd
    # overrides it with a wrapper around that git. Every build has an
    # explicit configure, so it need not check for regeneration.
    list(PREPEND arg_UNPARSED_ARGUMENTS
      -Drepos=${repos}
      -DrepoDir=${repo}
      -DGIT_EXECUTABLE:FILEPATH=${GIT_EXECUTABLE}
      -DGit_VERSION=${Git_VERSION}
      -DCMAKE_SUPPRESS_REGENERATION=ON
    )
  endif()
  set(RunCMake_TEST_VARIANT_DESCRIPTION "-${step}")
  run_cmake_with_options(${case}
    -DfetchStep=${fetchStep}
    -Dfetch=${fetch}
    ${arg_UNPARSED_ARGUMENTS}
  )
  unset(RunCMake_TEST_VARIANT_DESCRIPTION)

  set(RunCMake_TEST_NO_CLEAN 1)
  if(step MATCHES "-offline$")
    set(RunCMake-prep-file FetchGit-offline-prep.cmake)
  else()
    set(RunCMake-prep-file ${case}-build-prep.cmake)
  endif()
  if(arg_EXPECT_HEAD)
    set(RunCMake-check-file FetchGit-head-check.cmake)
  else()
    set(RunCMake-check-file ${case}-build-check.cmake)
  endif()
  if(arg_EXPECT_FAILURE)
    set(RunCMake_TEST_EXPECT_RESULT "[^0]")
    set(RunCMake_TEST_EXPECT_stdout "${arg_EXPECT_FAILURE}")
  endif()

  # These generators build independent projects serially by default.
  set(parallel "")
  if(fetch MATCHES "," AND NOT DEFINED ENV{CMAKE_BUILD_PARALLEL_LEVEL} AND
     RunCMake_GENERATOR MATCHES "^(Visual Studio|Unix Makefiles$)")
    set(parallel --parallel 4)
  endif()
  set(build ${CMAKE_COMMAND} --build . --target fetch ${parallel})
  if(build_env)
    list(PREPEND build ${CMAKE_COMMAND} -E env ${build_env})
  endif()
  run_cmake_command(${case}-${step}-build ${build})

  return(PROPAGATE RunCMake_TEST_NO_CLEAN)
endfunction()

# Runs git in a directory as <case>-<step>.
function(run_git step dir)
  set(RunCMake_TEST_COMMAND_WORKING_DIRECTORY ${dir})
  # Never let git find a parent repository if a clone failed or was
  # skipped by RunCMake_TEST_FILTER. The sample remotes are bare.
  if(dir MATCHES [[\.git$]])
    set(git_dir .)
  else()
    set(git_dir .git)
  endif()
  run_cmake_command(${case}-${step} ${GIT_EXECUTABLE} --git-dir=${git_dir} ${ARGN})
endfunction()

# Makes staged, unstaged and untracked changes in the checkout of an
# external project, for an update to stash and put back.
function(make_local_changes project)
  set(checkout ${RunCMake_TEST_BINARY_DIR}/${project}-prefix/src/${project})
  set(RunCMake-prep-file FetchGit-stage-prep.cmake)
  set(RunCMake-check-file FetchGit-stage-check.cmake)
  run_git(${project}-stage ${checkout} add docs/firstFile.txt)
endfunction()

# The functions below are for the build checks.
# Each one looks at the checkout of an external project of the case.

# Checks what revisions name in the checkout. Each revision is followed by
# the hash of the commit it should name, or by "missing".
function(check_revs project)
  set(revs "")
  set(expect "")
  while(ARGN)
    list(POP_FRONT ARGN rev hash)
    string(APPEND revs "${rev}\n")
    if(hash STREQUAL "missing")
      string(APPEND expect "${rev} missing\n")
    else()
      string(APPEND expect "${hash}\n")
    endif()
  endwhile()

  # git reads the revisions from a file, because the MSYS2 and Cygwin builds
  # of git expand braces in the arguments that a native Windows process
  # gives them, and cmd.exe, which runs a git.cmd, removes a caret.
  set(revs_file ${RunCMake_TEST_BINARY_DIR}/check_revs.txt)
  file(WRITE ${revs_file} "${revs}")
  set(checkout ${RunCMake_TEST_BINARY_DIR}/${project}-prefix/src/${project})
  execute_process(
    WORKING_DIRECTORY ${checkout}
    COMMAND ${GIT_EXECUTABLE} --git-dir=.git cat-file --batch-check
    INPUT_FILE ${revs_file}
    RESULT_VARIABLE result
    OUTPUT_VARIABLE actual
    ERROR_VARIABLE error
  )
  string(REGEX REPLACE " [a-z]+ [0-9]+\n" "\n" actual "${actual}")

  if(NOT result EQUAL 0 OR NOT actual STREQUAL expect)
    string(APPEND RunCMake_TEST_FAILED
      "In ${project}, the revisions\n${revs}are\n${actual}${error}"
      "and should be\n${expect}"
    )
  endif()
  return(PROPAGATE RunCMake_TEST_FAILED)
endfunction()

# Checks that the checkout has no branches, that its only tags are those
# named, and that it has only the commit checked out.
function(check_only_commit project commit)
  set(expect "")
  foreach(tag IN LISTS ARGN)
    string(APPEND expect "refs/tags/${tag}\n")
  endforeach()

  set(checkout ${RunCMake_TEST_BINARY_DIR}/${project}-prefix/src/${project})
  execute_process(
    WORKING_DIRECTORY ${checkout}
    COMMAND ${GIT_EXECUTABLE} --git-dir=.git for-each-ref "--format=%(refname)"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE refs
    ERROR_VARIABLE error
  )

  if(NOT result EQUAL 0 OR NOT refs STREQUAL expect)
    string(APPEND RunCMake_TEST_FAILED
      "${project} should have only the refs\n${expect}and has\n${refs}${error}"
    )
  endif()
  check_revs(${project} HEAD ${commit} HEAD~1 missing)
  return(PROPAGATE RunCMake_TEST_FAILED)
endfunction()

# Checks which files of the sample repositories the checkout has: those
# after PRESENT, and none of those after ABSENT.
function(check_files project)
  cmake_parse_arguments(PARSE_ARGV 1 arg "" "" "PRESENT;ABSENT")
  set(checkout ${RunCMake_TEST_BINARY_DIR}/${project}-prefix/src/${project})

  foreach(file IN LISTS arg_PRESENT)
    if(NOT EXISTS ${checkout}/${file})
      string(APPEND RunCMake_TEST_FAILED
        "The checkout of ${project} lacks ${file}\n"
      )
    endif()
  endforeach()
  foreach(file IN LISTS arg_ABSENT)
    if(EXISTS ${checkout}/${file})
      string(APPEND RunCMake_TEST_FAILED
        "The checkout of ${project} has ${file}\n"
      )
    endif()
  endforeach()
  return(PROPAGATE RunCMake_TEST_FAILED)
endfunction()

# Checks that an update kept the changes of make_local_changes().
function(check_local_changes project)
  set(checkout ${RunCMake_TEST_BINARY_DIR}/${project}-prefix/src/${project})
  execute_process(
    WORKING_DIRECTORY ${checkout}
    COMMAND ${GIT_EXECUTABLE} --git-dir=.git show :docs/firstFile.txt
    OUTPUT_VARIABLE staged
    ERROR_VARIABLE error
  )
  set(tracked "")
  if(EXISTS ${checkout}/docs/firstFile.txt)
    file(READ ${checkout}/docs/firstFile.txt tracked)
  endif()
  set(untracked "")
  if(EXISTS ${checkout}/local.txt)
    file(READ ${checkout}/local.txt untracked)
  endif()

  if(NOT staged STREQUAL "staged edit" OR
     NOT tracked STREQUAL "tracked edit" OR
     NOT untracked STREQUAL "untracked edit")
    string(APPEND RunCMake_TEST_FAILED
      "The update of ${project} lost a local edit\n${error}"
    )
  endif()
  return(PROPAGATE RunCMake_TEST_FAILED)
endfunction()

block()
  start_case(FetchGitRefs refs.git main.git)
  run_fetch(clone download TAGS fetcher master)

  # Give the remote a tagged commit that is not on any branch. With git 2.20
  # or later, this commit won't be fetched without the --tags option.
  run_git(tag-remote ${repo} fetch ${repos}/main.git tag annotated_tag)
  run_fetch(tag update TAGS fetcher annotated_tag EXPECT_HEAD ${secondCommit})

  # Do the same for another commit, named by the hash of its annotated tag
  # object.
  run_git(hash-tag ${repos}/main.git
    update-ref refs/tags/check_for_hash ${checkForHashTagObject}
  )
  run_git(hash-remote ${repo} fetch ${repos}/main.git tag check_for_hash)
  run_fetch(hash update
    TAGS fetcher ${checkForHashTagObject}
    EXPECT_HEAD ${otherCommit}
  )
endblock()

# Ask git to name the remote upstream instead of origin in the two
# builds that test the remote name. GIT_CONFIG_COUNT needs git 2.31.
set(remote_env
  GIT_CONFIG_COUNT=1
  GIT_CONFIG_KEY_0=clone.defaultRemoteName
  GIT_CONFIG_VALUE_0=upstream
)
if(GIT_VERSION_STRING VERSION_GREATER_EQUAL 2.31)
  block()
    start_case(FetchGitRemoteName plain.git)

    # Git names the remote of a clone after clone.defaultRemoteName, but the
    # update step fetches a branch from the remote named by GIT_REMOTE_NAME,
    # "origin" by default, so the clone must name it that.
    set(build_env ${remote_env})
    run_fetch(clone update TAGS fetcher master)

    # Look only at the clone's own configuration: the users may add remotes.
    run_git(origin
      ${RunCMake_TEST_BINARY_DIR}/fetcher-prefix/src/fetcher
      config --local --get remote.origin.url
    )
  endblock()
endif()

# Fetching/cloning a commit by its hash needs git 2.6 or later.
if(GIT_VERSION_STRING VERSION_GREATER_EQUAL 2.6)
  # One checkout pinned to a series of commits and refs.
  block()
    start_case(FetchGitShallowCommit main.git)
    set(checkout ${RunCMake_TEST_BINARY_DIR}/fetcher-prefix/src/fetcher)

    # The clone has only the commit and the tags that point at it, and names
    # its remote even if git would name it otherwise, for the update step to
    # fetch from.
    set(envConfig ${RunCMake_BINARY_DIR}/FetchGitShallowCommit-envConfig)
    set(build_env ${remote_env} GIT_CONFIG=${envConfig})
    run_fetch(clone update TAGS fetcher ${secondCommit})
    unset(build_env)
    # Look only at the clone's own configuration: the users may add remotes.
    run_git(origin ${checkout} config --local --get remote.origin.url)

    make_local_changes(fetcher)

    # A new pin needs no branches or other tags. A known pin can be checked
    # out offline, and an unknown name must fail without fetching or
    # recloning.
    run_fetch(pin update TAGS fetcher ${firstCommit})
    run_fetch(known-offline update_disconnected TAGS fetcher ${secondCommit})
    run_fetch(unknown-offline update_disconnected
      TAGS fetcher origin/other
      EXPECT_FAILURE "is not present locally"
    )

    # Fetch named refs into the existing clone. A branch and tag share the
    # name "other" but point at different commits. Returning to a pin keeps
    # both refs, even offline.
    run_fetch(branch update TAGS fetcher origin/other)
    run_fetch(tag update TAGS fetcher refs/tags/other)
    run_fetch(head update TAGS fetcher origin/HEAD)
    run_fetch(annotated update TAGS fetcher annotated_tag)
    run_fetch(pin-offline update_disconnected TAGS fetcher ${otherCommit})

    # A missing pin fails, and leaves the checkout and its local changes.
    run_fetch(missing update
      TAGS fetcher ${missingCommit}
      EXPECT_FAILURE "Failed to checkout: '${missingCommit}'"
    )
  endblock()

  # Checkouts that go from a commit to a branch, or from a branch to a
  # commit.
  block()
    start_case(FetchGitShallowCommitBranch main.git plain.git default-branch.git)
    run_fetch(clone download
      TAGS
        work ${secondCommit}
        branch master
        head ${secondCommit}
        tags ${thirdCommit}
        default ${defaultBranchPin}
    )

    run_git(work-branch
      ${RunCMake_TEST_BINARY_DIR}/work-prefix/src/work
      checkout -b work
    )
    # A developer may have switched to a local branch between builds.
    run_git(branch-switch
      ${RunCMake_TEST_BINARY_DIR}/branch-prefix/src/branch
      checkout master
    )
    make_local_changes(branch)

    run_fetch(update update
      TAGS
        work master
        branch ${thirdCommit}
        head origin/HEAD
        tags ${secondCommit}
        default master
    )
    run_fetch(tag update TAGS branch annotated_tag tags ${otherCommit})
    run_fetch(pin update TAGS branch ${firstCommit})
  endblock()

  # A server that only sends the commits that its refs point at.
  block()
    start_case(FetchGitShallowCommitStrict strict.git)

    # The server won't send a commit that only a tag points at by itself.
    # The branch tips and tags are cloned instead, without showing git's
    # error, which some build tools would report as a build error. The
    # server does send a branch tip by itself.
    set(RunCMake_TEST_NOT_EXPECT_stdout "(^|\n)[ \t]*(error|fatal):")
    run_fetch(clone download
      TAGS
        tagged ${secondCommit}
        tip ${thirdCommit}
        advance ${thirdCommit}
    )

    # An update to a commit that only a tag points at fetches the branch
    # tips and tags instead, again without showing git's error.
    run_fetch(tag update TAGS tip ${secondCommit})
    unset(RunCMake_TEST_NOT_EXPECT_stdout)

    # The clones can subsequently fetch the branch's history, including
    # commits between its previous tip and the new one, which the server
    # must supply with the ordinary branch fetch.
    make_local_changes(advance)
    run_git(advance-remote ${repo} update-ref refs/heads/master ${fifthCommit})
    run_fetch(advance update
      TAGS
        tagged ${fourthCommit}
        advance ${fourthCommit}
    )
  endblock()

  # Clones that are not updated.
  block()
    start_case(FetchGitShallowCommitClone main.git sha256.git)
    run_fetch(clone download
      TAGS
        local ${secondCommit}
        refspec ${secondCommit}
        included ${secondCommit}
        tls ${secondCommit}
        tls_refspec ${secondCommit}
        sha256 ${firstCommit256}
    )
    run_fetch(missing download
      TAGS missing ${missingCommit}
      EXPECT_FAILURE "Failed to checkout tag: '${missingCommit}'"
    )
  endblock()
endif()

block()
  start_case(FetchGitSubmodules plain.git super.git)
  # Allow a local submodule and record the git commands each build runs.
  set(trace ${RunCMake_BINARY_DIR}/FetchGitSubmodules-trace.txt)
  set(build_env GIT_ALLOW_PROTOCOL=file GIT_TRACE=${trace})

  # With no submodules, neither the clone nor an update needs to start
  # git submodule update, which is slow on some platforms.
  run_fetch(plain download TAGS plain ${firstCommit})
  run_fetch(plain-update update TAGS plain ${secondCommit})

  # A submodule named by GIT_SUBMODULES is still looked for, and reported
  # when the repository lacks it.
  run_fetch(named download
    TAGS named ${firstCommit}
    EXPECT_FAILURE "Failed to update submodules"
  )

  run_fetch(super download TAGS super ${superFirst})
  # git reads .gitmodules from the index when the work tree lacks it, with
  # git 2.20 or later. The update must not take the repository for one with
  # no submodules: the index still records one.
  if(GIT_VERSION_STRING VERSION_GREATER_EQUAL 2.20)
    # Leave the file out as a sparse checkout does, not as a local change:
    # the update would stash that, and git 2.24 empties the index in
    # git stash pop --quiet.
    set(checkout ${RunCMake_TEST_BINARY_DIR}/super-prefix/src/super)
    run_git(super-skip-worktree ${checkout}
      update-index --skip-worktree .gitmodules
    )
  endif()
  run_fetch(super-update update TAGS super ${superSecond})

  # git cannot clone a submodule that has no entry in .gitmodules. The index
  # records one, so the step must run git and fail, as it always has.
  run_fetch(nomodules download
    TAGS nomodules ${superNoModules}
    EXPECT_FAILURE "Failed to update submodules"
  )
endblock()

# The default branch and a tag of the remote are named after the hash of the
# first commit, and both are at the third. Given that hash, git checkout
# prefers the local branch that git clone makes of the default branch.
block()
  start_case(FetchGitTagHash taghash.git)
  set(checkout ${RunCMake_TEST_BINARY_DIR}/tagged-prefix/src/tagged)

  # The hash of an annotated tag object is checked out as the tagged commit.
  run_fetch(clone download
    TAGS
      full ${firstCommit}
      shallow ${firstCommit}
      tagged ${firstCommit}
      tagged_cloner ${annotatedTagObject}
  )
  run_fetch(update update
    TAGS
      full ${secondCommit}
      shallow ${secondCommit}
      tagged ${annotatedTagObject}
    EXPECT_HEAD ${secondCommit}
  )

  # The clones have the first commit, so the update has nothing to fetch, as
  # it would for the branch of that name. Take the remote away to show that.
  run_fetch(known-offline update
    TAGS full ${firstCommit} shallow ${firstCommit}
    EXPECT_HEAD ${firstCommit}
  )

  # A branch that tracks a local branch named after the hash has that name
  # for its upstream. The update must not rebase the branch onto the commit,
  # which would leave the branch's own commit checked out.
  run_git(tracked-branch ${checkout} branch ${secondCommit} ${secondCommit}~0)
  # The third commit puts local one commit ahead of its upstream.
  run_git(tracking-branch ${checkout} checkout -b local ${thirdCommit})
  run_git(tracking-remote ${checkout}
    config branch.local.remote .
  )
  run_git(tracking-merge ${checkout}
    config branch.local.merge refs/heads/${secondCommit}
  )
  run_fetch(tracking update
    TAGS tagged ${secondCommit}
    EXPECT_HEAD ${secondCommit}
  )
endblock()

# git takes a hash for an object only at the length of the repository's own
# hashes, and otherwise for a ref of that name. In a SHA-256 repository, a
# tag named after a SHA-1 hash must not be checked out for that hash.
# SHA-256 repositories need git 2.29.
if(GIT_VERSION_STRING VERSION_GREATER_EQUAL 2.29)
  block()
    start_case(FetchGitTagHashSHA256 sha256.git)
    run_fetch(clone download
      TAGS fetcher ${firstCommit256}
      EXPECT_HEAD ${firstCommit256}
    )

    # A hash of another length may still be the start of one of the
    # repository's hashes.
    string(SUBSTRING "${secondCommit256}" 0 40 abbreviatedCommit256)
    run_fetch(abbreviated update
      TAGS fetcher ${abbreviatedCommit256}
      EXPECT_HEAD ${secondCommit256}
    )

    # The clone doesn't have the tag until the update fetches for the hash.
    run_git(tag-remote ${repo}
      update-ref refs/tags/${firstCommit} ${secondCommit256}
    )
    # The build tool may wrap the diagnostic.
    string(REPLACE " " "[^a-z]+" badHash
      "GIT_TAG '${firstCommit}' is not a commit hash in this repository"
    )
    run_fetch(tag-fetched update
      TAGS fetcher ${firstCommit}
      EXPECT_FAILURE "${badHash}"
    )

    # With the tag's commit checked out, the update must not report that the
    # checkout is at the hash already.
    run_fetch(hash update
      TAGS fetcher ${secondCommit256}
      EXPECT_HEAD ${secondCommit256}
    )
    run_fetch(tag-checked-out update
      TAGS fetcher ${firstCommit}
      EXPECT_FAILURE "${badHash}"
    )

    run_fetch(tag-cloned download
      TAGS cloner ${firstCommit}
      EXPECT_FAILURE "${badHash}"
    )
  endblock()
endif()

# git checkout <tree-ish> -- needs git 1.8.5 or later.
if(GIT_VERSION_STRING VERSION_GREATER_EQUAL 1.8.5)
  block()
    start_case(FetchGitUpdatePath plain.git)
    run_fetch(clone download TAGS fetcher master)

    # A tag that is neither a branch nor a tag, but names a path in the
    # checkout, can't be checked out. The update step must not restore the
    # files at that path instead, leaving the checkout where it was. Local
    # changes it stashes are put back.
    run_fetch(path update
      TAGS fetcher docs
      EXPECT_FAILURE "Failed to checkout: 'docs'"
    )
  endblock()
endif()

if(CMAKE_HOST_WIN32)
  # Some distributions of git for Windows have a git.cmd, and FindGit prefers
  # it to a git.exe. cmd.exe runs it, and changes some of its arguments.
  block()
    start_case(FetchGitWindowsCmd main.git)
    set(gitCmd ${RunCMake_BINARY_DIR}/FetchGitWindowsCmd-wrap/git.cmd)

    run_fetch(clone download
      -DGIT_EXECUTABLE:FILEPATH=${gitCmd}
      TAGS full ${firstCommit} shallow ${firstCommit}
      EXPECT_HEAD ${firstCommit}
    )
    run_fetch(hash update
      TAGS full ${secondCommit} shallow ${secondCommit}
      EXPECT_HEAD ${secondCommit}
    )
    run_fetch(branch update
      TAGS full origin/master shallow origin/master
      EXPECT_HEAD ${thirdCommit}
    )
    run_fetch(tag update
      TAGS full annotated_tag shallow annotated_tag
      EXPECT_HEAD ${secondCommit}
    )
  endblock()
endif()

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
