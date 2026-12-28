enable_language(C)

# Before CMake 3.19, INTERFACE libraries reject properties they do not know.
# Emulate older versions to verify that packages do not set such properties.
foreach(package IN ITEMS build install)
  foreach(version IN ITEMS 3.16.0 3.18.0 ${CMAKE_VERSION})
    add_subdirectory(UnsupportedProperties ${package}-${version})
  endforeach()
endforeach()
