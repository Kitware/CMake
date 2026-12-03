enable_language(C)

add_custom_command(
  OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/command.h"
  COMMAND "${CMAKE_COMMAND}" -E touch "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/command.h"
)

add_library(dep1 STATIC empty.c)
add_library(dep2 STATIC empty.c)
add_library(mid STATIC empty.c)
target_link_libraries(mid PRIVATE dep1 dep2)
add_library(top STATIC empty.c "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/command.h")
target_link_libraries(top PRIVATE mid dep1)
