enable_language(C)

set_property(GLOBAL PROPERTY GLOBAL_DEPENDS_DEBUG_MODE 1)

add_custom_command(OUTPUT mylibcc.c
  COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_SOURCE_DIR}/mylib.c ${CMAKE_BINARY_DIR}/mylibcc.c)
add_library(StaticCc STATIC mylibcc.c)
add_library(StaticTop STATIC mylib.c)
target_link_libraries(StaticTop PRIVATE StaticCc)
