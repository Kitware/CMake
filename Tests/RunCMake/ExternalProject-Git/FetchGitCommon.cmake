include(ExternalProject)

# Git ignores --depth when cloning a plain local path.
set(repoUrl file://${repoDir})

# Only generate projects selected by this step. Build through download
# when checking a clone, so an update cannot hide a wrong checkout.
string(REPLACE "," ";" fetch "${fetch}")
add_custom_target(fetch)
foreach(name IN LISTS fetch)
  add_dependencies(fetch ${name}-${fetchStep})
endforeach()

function(add_fetcher name)
  if(NOT name IN_LIST fetch)
    return()
  endif()

  ExternalProject_Add(${name}
    GIT_TAG ${${name}_TAG}
    ${ARGN}
    GIT_SUBMODULES ""
    CONFIGURE_COMMAND ""
    BUILD_COMMAND ""
    INSTALL_COMMAND ""
    STEP_TARGETS ${fetchStep}
  )
endfunction()

function(add_shallow_fetcher name repository)
  add_fetcher(${name}
    GIT_REPOSITORY ${repository}
    GIT_SHALLOW TRUE
    GIT_REMOTE_UPDATE_STRATEGY CHECKOUT
    ${ARGN}
  )
endfunction()
