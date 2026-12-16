include(FetchGitCommon.cmake)

add_fetcher(full GIT_REPOSITORY ${repoUrl})
add_fetcher(shallow GIT_REPOSITORY ${repoUrl} GIT_SHALLOW TRUE)
add_fetcher(tagged GIT_REPOSITORY ${repoUrl})
add_fetcher(tagged_cloner GIT_REPOSITORY ${repoUrl})
