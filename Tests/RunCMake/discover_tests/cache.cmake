enable_testing()

set(CACHE_TEST_PREFIX original CACHE STRING "")
set(CACHE_LISTING one CACHE STRING "")
if(CACHE_DISCOVERY)
  set(input "${CMAKE_CURRENT_BINARY_DIR}/input.dep")
  if(NOT EXISTS "${input}")
    file(WRITE "${input}" "discovery input")
  endif()
  add_library(cache_input UNKNOWN IMPORTED)
  set_property(TARGET cache_input PROPERTY IMPORTED_LOCATION "${input}")
  set(cache_dependencies DISCOVERY_DEPENDS "$<1:cache_input>")
endif()

discover_tests(COMMAND "${CMAKE_COMMAND}"
  DISCOVERY_ARGS "-Dlog=${CMAKE_CURRENT_BINARY_DIR}/discovery.log"
    "-Dlisting=${CACHE_LISTING}" -P "${CMAKE_CURRENT_LIST_DIR}/cache-list.cmake"
  DISCOVERY_MATCH "^-- (.+)$"
  TEST_NAME "${CACHE_TEST_PREFIX}.\\1"
  TEST_ARGS "\\1"
  ${cache_dependencies}
)
