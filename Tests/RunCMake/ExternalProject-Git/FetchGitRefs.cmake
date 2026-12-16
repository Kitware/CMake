include(FetchGitCommon.cmake)

add_fetcher(fetcher
  GIT_REPOSITORY ${repoDir}
  GIT_REMOTE_UPDATE_STRATEGY CHECKOUT
)
