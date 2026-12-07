cmake_minimum_required(VERSION 3.19)
project(FetchGitShallowHash LANGUAGES NONE)

include(ExternalProject)

option(disconnected "Disallow fetching during updates" OFF)

# UPDATE_DISCONNECTED gives the update step another name, and leaves
# "update" as a step that may still fetch.
if(disconnected)
  set(updateStep update_disconnected)
else()
  set(updateStep update)
endif()

ExternalProject_Add(fetcher
    GIT_REPOSITORY ${repoUrl}
    GIT_TAG ${gitTag}
    GIT_SHALLOW TRUE
    UPDATE_DISCONNECTED ${disconnected}
    GIT_PROGRESS ${progress}
    GIT_CONFIG ${gitConfig}
    GIT_REMOTE_UPDATE_STRATEGY CHECKOUT
    GIT_SUBMODULES ""
    CONFIGURE_COMMAND ""
    BUILD_COMMAND ""
    INSTALL_COMMAND ""
    STEP_TARGETS ${updateStep}
)

add_custom_target(fetch)
add_dependencies(fetch fetcher-${updateStep})
