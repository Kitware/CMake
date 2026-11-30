set(CMake_TEST_GUI "ON" CACHE BOOL "")
if (NOT "$ENV{CMAKE_CI_NIGHTLY}" STREQUAL "")
  set(CMake_TEST_CPACK_APPIMAGE "ON" CACHE STRING "")
  set(CMake_TEST_CPACK_APPIMAGE_RUNTIME_FILE "$ENV{CI_PROJECT_DIR}/.gitlab/appimagetool/lib/appimagetool/runtime" CACHE FILEPATH "")
  set(CMake_TEST_ISPC "ON" CACHE STRING "")
  set(CMake_TEST_SYCL "ON" CACHE BOOL "")
endif()

string(JOIN " " flags
  "-fdiagnostics-show-option"
  "-Wall"
  "-Wextra"
  "-Wshadow"
  "-Wpointer-arith"
  "-Winvalid-pch"
  "-Wcast-align"
  "-Wdisabled-optimization"
  "-Wwrite-strings"
  "-fstack-protector-all"
  "-Wconversion"
  "-Wno-error=sign-conversion"
  "-Wno-error=conversion"
)

set(CMAKE_C_FLAGS "${flags}" CACHE STRING "")
set(CMAKE_CXX_FLAGS "${flags} -Woverloaded-virtual -Wstrict-null-sentinel" CACHE STRING "")

# "Release" flags without "-DNDEBUG" so we get assertions.
set(CMAKE_C_FLAGS_RELEASE "-O3" CACHE STRING "")
set(CMAKE_CXX_FLAGS_RELEASE "-O3" CACHE STRING "")

# Cover compilation with C++17 only and not higher standards.
set(CMAKE_CXX_STANDARD "17" CACHE STRING "")

# Cover compilation of cmake-gui against Qt5.
set(CMake_QT_MAJOR_VERSION "5" CACHE STRING "")

include("${CMAKE_CURRENT_LIST_DIR}/configure_fedora45_ninja_common.cmake")
