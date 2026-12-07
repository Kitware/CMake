cmake_minimum_required(VERSION 3.19)
project(FetchGitSubmodules LANGUAGES NONE)

include(ExternalProject)

# repoDir and gitTag are expected to be set as cache variables, and
# gitSubmodules may be.
set(submodulesArgs "")
if(DEFINED gitSubmodules)
  set(submodulesArgs GIT_SUBMODULES ${gitSubmodules})
endif()

ExternalProject_Add(fetcher
    GIT_REPOSITORY ${repoDir}
    GIT_TAG ${gitTag}
    GIT_REMOTE_UPDATE_STRATEGY CHECKOUT
    ${submodulesArgs}
    CONFIGURE_COMMAND ""
    BUILD_COMMAND ""
    INSTALL_COMMAND ""
    # The test builds fetcher-update, as the later steps do nothing.
    STEP_TARGETS update
)
