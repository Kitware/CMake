if(step STREQUAL "super-update" AND GIT_VERSION_STRING VERSION_GREATER_EQUAL 2.20)
  file(REMOVE ${checkout}/.gitmodules)
endif()
file(REMOVE ${trace})
