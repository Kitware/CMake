if(step STREQUAL "clone")
  check_revs(tagged HEAD ${secondCommit})
  # Before git 2.12, a fetch of the commit asks the server for the tags that
  # point at it instead, and so gets the commit with them.
  if(GIT_VERSION_STRING VERSION_GREATER_EQUAL 2.12)
    if(NOT actual_stdout MATCHES "Cloning commit ${secondCommit}" OR
       NOT actual_stdout MATCHES "Cloning the branch tips and tags instead")
      string(APPEND RunCMake_TEST_FAILED
        "The build did not clone the branch tips and tags\n"
      )
    endif()
    check_revs(tagged refs/remotes/origin/other ${otherCommit})
  endif()

  # Before git 2.14, git doesn't ask this server for a commit hash, even that
  # of a branch tip, so the branch tips and tags are cloned.
  if(GIT_VERSION_STRING VERSION_GREATER_EQUAL 2.14)
    check_only_commit(tip ${thirdCommit})
    check_only_commit(advance ${thirdCommit})
  endif()
elseif(step STREQUAL "tag")
  check_revs(tip
    HEAD ${secondCommit}
    refs/remotes/origin/master ${thirdCommit}
  )
elseif(step STREQUAL "advance")
  check_revs(tagged HEAD ${fourthCommit})

  check_revs(advance HEAD ${fourthCommit})
  check_local_changes(advance)
endif()
