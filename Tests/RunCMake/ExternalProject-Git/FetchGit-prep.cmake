# Prepare fixtures only when RunCMake selects the first configure.
file(REMOVE_RECURSE ${repos})
file(ARCHIVE_EXTRACT
  INPUT ${RunCMake_SOURCE_DIR}/gitrepos.tgz
  DESTINATION ${repos}
  PATTERNS ${samples}
)

if(case STREQUAL "FetchGitShallowCommit")
  file(WRITE ${envConfig} "")
elseif(case STREQUAL "FetchGitWindowsCmd")
  string(REPLACE "/" "\\" gitNative "${GIT_EXECUTABLE}")
  file(WRITE ${gitCmd} "@\"${gitNative}\" %*\r\n")
endif()
