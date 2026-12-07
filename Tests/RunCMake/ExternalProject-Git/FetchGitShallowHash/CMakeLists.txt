cmake_minimum_required(VERSION 3.19)
project(FetchGitShallowHash LANGUAGES NONE)

include(ExternalProject)

option(disconnected "Disallow fetching during updates" OFF)

ExternalProject_Add(fetcher
    GIT_REPOSITORY ${repoUrl}
    GIT_TAG ${gitTag}
    GIT_SHALLOW TRUE
    UPDATE_DISCONNECTED ${disconnected}
    GIT_PROGRESS ${progress}
    GIT_CONFIG ${gitConfig}
    GIT_REMOTE_UPDATE_STRATEGY CHECKOUT
    CONFIGURE_COMMAND ""
    BUILD_COMMAND ""
    INSTALL_COMMAND ""
)
