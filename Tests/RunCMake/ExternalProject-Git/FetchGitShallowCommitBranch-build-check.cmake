if(step STREQUAL "clone")
  check_revs(work
    HEAD ${secondCommit}
    ${firstCommit} missing
    ${thirdCommit} missing
  )
  check_files(work
    PRESENT .git/shallow docs/firstFile.txt secondFile.txt
    ABSENT thirdFile.txt
  )

  check_revs(head refs/remotes/origin/HEAD missing)
  check_only_commit(tags ${thirdCommit})
  check_only_commit(default ${defaultBranchPin} master)
elseif(step STREQUAL "update")
  check_revs(work
    HEAD ${thirdCommit}
    refs/heads/work ${secondCommit}
  )

  check_revs(branch HEAD ${thirdCommit})
  execute_process(
    WORKING_DIRECTORY ${RunCMake_TEST_BINARY_DIR}/branch-prefix/src/branch
    COMMAND ${GIT_EXECUTABLE} --git-dir=.git symbolic-ref HEAD
    RESULT_VARIABLE result
    OUTPUT_VARIABLE current_branch
    ERROR_VARIABLE error
  )
  if(NOT result EQUAL 0 OR NOT current_branch STREQUAL "refs/heads/master\n")
    string(APPEND RunCMake_TEST_FAILED
      "Expected HEAD on master after pinning the current commit:\n${current_branch}${error}"
    )
  endif()

  check_revs(head HEAD ${thirdCommit})

  check_revs(tags ${firstCommit} missing)
  check_only_commit(tags ${secondCommit} annotated_tag other)

  check_revs(default HEAD ${defaultBranchTip})
elseif(step STREQUAL "tag")
  check_revs(branch HEAD ${secondCommit})

  check_only_commit(tags ${otherCommit} annotated_tag lightweight_tag other)
elseif(step STREQUAL "pin")
  check_revs(branch
    HEAD ${firstCommit}
    refs/remotes/origin/master ${thirdCommit}
  )
endif()

if(NOT step STREQUAL "clone")
  check_local_changes(branch)
endif()
