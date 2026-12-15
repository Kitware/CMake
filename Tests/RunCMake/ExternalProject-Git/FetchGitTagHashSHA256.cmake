include(FetchGitCommon.cmake)

add_fetcher(fetcher GIT_REPOSITORY ${repoUrl})
add_fetcher(cloner GIT_REPOSITORY ${repoUrl})
