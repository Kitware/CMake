if(step MATCHES "-offline$")
  file(RENAME ${repo}-offline ${repo})
endif()

if(step STREQUAL "clone")
  file(READ ${envConfig} envConfigContents)
  if(NOT envConfigContents STREQUAL "")
    string(APPEND RunCMake_TEST_FAILED
      "The clone wrote to GIT_CONFIG:\n${envConfigContents}\n"
    )
  endif()

  check_revs(fetcher
    ${firstCommit} missing
    ${thirdCommit} missing
    ${otherCommit} missing
  )
  check_only_commit(fetcher ${secondCommit} annotated_tag other)
  check_files(fetcher
    PRESENT .git/shallow docs/firstFile.txt secondFile.txt
    ABSENT thirdFile.txt
  )
elseif(step STREQUAL "pin")
  check_revs(fetcher
    ${thirdCommit} missing
    ${otherCommit} missing
  )
  check_only_commit(fetcher ${firstCommit} annotated_tag other)
  check_files(fetcher
    PRESENT .git/shallow docs/firstFile.txt
    ABSENT secondFile.txt
  )
elseif(step STREQUAL "unknown-offline")
  check_only_commit(fetcher ${secondCommit} annotated_tag other)
elseif(step STREQUAL "branch")
  # The branch tips are fetched without their history, as for an ordinary
  # shallow clone, though a fresh one would lack our old pin.
  check_revs(fetcher
    HEAD ${otherCommit}
    refs/remotes/origin/master^ missing
    ${firstCommit} ${firstCommit}
  )
elseif(step STREQUAL "pin-offline")
  check_revs(fetcher
    HEAD ${otherCommit}
    refs/remotes/origin/other ${otherCommit}
    refs/tags/other^{commit} ${secondCommit}
  )
elseif(step STREQUAL "head")
  check_revs(fetcher HEAD ${thirdCommit})
elseif(step STREQUAL "missing")
  check_revs(fetcher HEAD ${otherCommit})
elseif(step MATCHES "^(known-offline|tag|annotated)$")
  check_revs(fetcher HEAD ${secondCommit})
endif()

if(NOT step STREQUAL "clone")
  check_local_changes(fetcher)
endif()
