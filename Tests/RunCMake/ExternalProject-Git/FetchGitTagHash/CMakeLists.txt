cmake_minimum_required(VERSION 3.19)
project(FetchGitTagHash LANGUAGES NONE)

include(ExternalProject)

# repoUrl, gitTag and shallow are expected to be set as cache variables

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

# fetcher's update step runs right after its download step, and would hide
# a wrong checkout by the download step. This project has no update step,
# so the test sees what the download step checked out.
ExternalProject_Add(cloner
    GIT_REPOSITORY ${repoUrl}
    GIT_TAG ${gitTag}
    GIT_SHALLOW ${shallow}
    GIT_SUBMODULES ""
    UPDATE_COMMAND ""
    CONFIGURE_COMMAND ""
    BUILD_COMMAND ""
    INSTALL_COMMAND ""
    STEP_TARGETS update
)
