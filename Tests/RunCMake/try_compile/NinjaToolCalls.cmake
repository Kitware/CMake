enable_language(C)

try_compile(RESULT SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/src.c)

# The second run finds the .ninja_log of the first run.
foreach(i 1 2)
  try_compile(RESULT PROJECT TestProject
    SOURCE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/proj_vars
    BINARY_DIR ${CMAKE_CURRENT_BINARY_DIR}/proj
    )
endforeach()
