set(CMAKE_FIND_USE_PACKAGE_ROOT_PATH OFF)
set(CMAKE_FIND_USE_CMAKE_ENVIRONMENT_PATH OFF)
set(CMAKE_FIND_USE_SYSTEM_ENVIRONMENT_PATH OFF)
set(CMAKE_FIND_USE_INSTALL_PREFIX OFF)

set(CMAKE_PREFIX_PATH
  "${CMAKE_CURRENT_SOURCE_DIR}/Try1"
  "${CMAKE_CURRENT_SOURCE_DIR}/Try2"
)

# CMake stops looking if an unsuitable (due to a read error) package is found.
set(CMAKE_FIND_PACKAGE_SEARCH_INTERRUPTS ERROR)

find_package(Retry)
if(TARGET Retry::Retry)
  message(SEND_ERROR "Package configuration was unexpectedly read")
endif()
