set(log "${CMAKE_CURRENT_BINARY_DIR}/pkg-config.log")
set(ENV{FAKE_PKG_CONFIG_LOG} "${log}")

macro(find_fake)
  # A failed query leaves an empty normal variable.
  unset(PKG_CONFIG_EXECUTABLE)
  set(PKG_CONFIG_EXECUTABLE "${CMAKE_COMMAND}" CACHE FILEPATH "" FORCE)
  set(PKG_CONFIG_ARGN
    "-P;${CMAKE_CURRENT_SOURCE_DIR}/pkg-config-static-requery.cmake;--;${ARGN}"
    CACHE STRING "" FORCE)
  find_package(PkgConfig)
endmacro()

function(check expect_version expect_queries)
  if(NOT "${PkgConfig_VERSION}" STREQUAL "${expect_version}")
    message(SEND_ERROR "Expected version \"${expect_version}\", got \"${PkgConfig_VERSION}\"")
  endif()
  file(STRINGS "${log}" queries REGEX " --version")
  list(LENGTH queries count)
  if(NOT count EQUAL expect_queries)
    message(SEND_ERROR "Expected ${expect_queries} version queries, got ${count}")
  endif()
endfunction()

# A failed query is not stored.
set(ENV{FAKE_PKG_CONFIG_FLAVOR} "fail")
find_fake()
check("" 1)

set(ENV{FAKE_PKG_CONFIG_FLAVOR} "")
find_fake()
check("1.0" 2)

find_fake()
check("1.0" 2)

# Different arguments are queried separately.
set(ENV{FAKE_PKG_CONFIG_FLAVOR} "pkgconf")
find_fake(--static)
check("2.1.0" 3)

find_fake()
check("1.0" 3)
