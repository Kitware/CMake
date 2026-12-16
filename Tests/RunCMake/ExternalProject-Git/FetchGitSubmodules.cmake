include(FetchGitCommon.cmake)

function(add_submodule_fetcher name repository)
  if(NOT name IN_LIST fetch)
    return()
  endif()
  ExternalProject_Add(${name}
    GIT_REPOSITORY ${repository}
    GIT_TAG ${${name}_TAG}
    GIT_REMOTE_UPDATE_STRATEGY CHECKOUT
    ${ARGN}
    CONFIGURE_COMMAND ""
    BUILD_COMMAND ""
    INSTALL_COMMAND ""
    STEP_TARGETS ${fetchStep}
  )
endfunction()

add_submodule_fetcher(plain ${repoDir})
add_submodule_fetcher(named ${repoDir}
  GIT_SUBMODULES dep
)
add_submodule_fetcher(super ${repos}/super.git)
add_submodule_fetcher(nomodules ${repos}/super.git)
