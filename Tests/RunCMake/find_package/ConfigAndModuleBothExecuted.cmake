set(CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}")
set(CMAKE_PREFIX_PATH "${CMAKE_CURRENT_SOURCE_DIR}")
set(CMAKE_FIND_PACKAGE_PREFER_CONFIG ON)

# A CMake-Config that sets `<name>_FOUND` to false should not fall back to a
# find module.
find_package(Broken)
if(NOT TARGET Broken::Broken)
  message(SEND_ERROR "Package configuration was not read")
endif()
