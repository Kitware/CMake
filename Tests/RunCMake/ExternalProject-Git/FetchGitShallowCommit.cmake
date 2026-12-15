include(FetchGitCommon.cmake)

# With UPDATE_DISCONNECTED the "update" step can still fetch. Build the
# separate "update_disconnected" step for offline updates.
if(fetchStep STREQUAL "update_disconnected")
  set(disconnected ON)
else()
  set(disconnected OFF)
endif()

add_shallow_fetcher(fetcher ${repoUrl}
  UPDATE_DISCONNECTED ${disconnected}
)

# Run each disconnected update even if its new script and the previous
# stamp have the same timestamp on a coarse file system.
if(disconnected)
  ExternalProject_Get_Property(fetcher stamp_dir)
  file(REMOVE ${stamp_dir}/fetcher-update_disconnected)
  foreach(config IN LISTS CMAKE_CONFIGURATION_TYPES)
    file(REMOVE ${stamp_dir}/${config}/fetcher-update_disconnected)
  endforeach()
endif()
