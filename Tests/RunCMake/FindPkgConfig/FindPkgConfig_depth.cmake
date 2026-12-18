file(TO_NATIVE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/pc-depth/lib/pkgconfig" PC_PATH)
if(UNIX)
  string(REPLACE "\\ " " " PC_PATH "${PC_PATH}")
endif()
set(ENV{PKG_CONFIG_PATH} "${PC_PATH}")

find_package(PkgConfig REQUIRED)
pkg_search_module(Depth REQUIRED depth IMPORTED_TARGET)
