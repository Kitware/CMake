include(FetchGitCommon.cmake)

# GIT_EXECUTABLE names a git.cmd.
add_fetcher(full GIT_REPOSITORY ${repoUrl} GIT_SHALLOW FALSE)
add_fetcher(shallow GIT_REPOSITORY ${repoUrl} GIT_SHALLOW TRUE)
