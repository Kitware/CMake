enable_language(C)

include(CTest)

set(CMAKE_FIND_FRAMEWORK FIRST)

find_package(Python QUIET COMPONENTS NumPy)

if (NOT CMAKE_FIND_FRAMEWORK STREQUAL "FIRST")
  message (FATAL_ERROR "Environment broken: \"CMAKE_FIND_FRAMEWORK\" holds \"${CMAKE_FIND_FRAMEWORK}\" rather than \"FIRST\"")
endif()
