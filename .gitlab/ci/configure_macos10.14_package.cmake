set(CPACK_SYSTEM_NAME "macos10.14-universal" CACHE STRING "")
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.14" CACHE STRING "")
set(CMAKE_C_STANDARD "11" CACHE STRING "")
set(CMAKE_CXX_STANDARD "17" CACHE STRING "")

# macOS 10.14 does not have std::filesystem in /usr/lib/libc++.1.dylib
set(CMake_HAVE_CXX_FILESYSTEM OFF CACHE BOOL "")

include("${CMAKE_CURRENT_LIST_DIR}/configure_macos_package_common.cmake")
