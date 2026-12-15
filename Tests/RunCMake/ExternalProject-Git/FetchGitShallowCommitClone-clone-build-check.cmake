check_revs(local ${otherCommit} missing)
check_only_commit(local ${secondCommit} annotated_tag other)

foreach(project IN ITEMS refspec included tls_refspec)
  check_revs(${project}
    HEAD ${secondCommit}
    refs/remotes/origin/master ${thirdCommit}
  )
  # Before git 2.21, git clone fetches only the branches and tags, and leaves
  # the requested refs to later fetches.
  if(GIT_VERSION_STRING VERSION_GREATER_EQUAL 2.21)
    check_revs(${project} refs/vendor/other ${otherCommit})
  endif()
endforeach()

check_only_commit(tls ${secondCommit} annotated_tag other)
foreach(project IN ITEMS tls tls_refspec)
  set(checkout ${RunCMake_TEST_BINARY_DIR}/${project}-prefix/src/${project})
  execute_process(
    WORKING_DIRECTORY ${checkout}
    COMMAND ${GIT_EXECUTABLE} --git-dir=.git config --local --get-regexp "^http\\.ssl"
    OUTPUT_VARIABLE tlsConfig
    ERROR_VARIABLE tlsConfig
  )
  if(NOT tlsConfig MATCHES "http\\.sslversion tlsv1\\.2\n" OR
     NOT tlsConfig MATCHES "http\\.sslverify false\n")
    string(APPEND RunCMake_TEST_FAILED
      "${project} lacks the TLS settings:\n${tlsConfig}"
    )
  endif()
endforeach()

if(sha256 IN_LIST projects)
  check_revs(sha256 ${secondCommit256} missing)
  check_only_commit(sha256 ${firstCommit256})
endif()
