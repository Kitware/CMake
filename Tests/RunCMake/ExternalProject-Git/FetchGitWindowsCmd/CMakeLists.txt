cmake_minimum_required(VERSION 3.19)
project(FetchGitWindowsCmd LANGUAGES NONE)

include(ExternalProject)

# repoUrl, gitTag and shallow are expected to be set as cache variables, and
# GIT_EXECUTABLE to name a git.cmd.

ExternalProject_Add(fetcher
    GIT_REPOSITORY ${repoUrl}
    GIT_TAG ${gitTag}
    GIT_SHALLOW ${shallow}
    GIT_SUBMODULES ""
    CONFIGURE_COMMAND ""
    BUILD_COMMAND ""
    INSTALL_COMMAND ""
    STEP_TARGETS update
)
