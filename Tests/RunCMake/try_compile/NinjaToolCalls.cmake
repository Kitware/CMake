# Modules/Linker/GNU.cmake would run 'ninja --version' to check this.
set(CMAKE_C_LINKER_DEPFILE_SUPPORTED FALSE)
enable_language(C)

try_compile(RESULT SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/src.c)

# The second run finds the .ninja_log of the first run.
foreach(i 1 2)
  try_compile(RESULT PROJECT TestProject
    SOURCE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/proj_vars
    BINARY_DIR ${CMAKE_CURRENT_BINARY_DIR}/proj
    )
endforeach()
