cmake_policy(SET CMP0157 NEW)
cmake_policy(SET CMP0238 NEW)
enable_language(C Swift)

# The same sources produce one Swift object in Release and two in Debug.
add_library(objs OBJECT WholeModule.swift L.swift C.c)
set_target_properties(objs PROPERTIES
  Swift_MODULE_NAME Core
  Swift_COMPILATION_MODE wholemodule
  Swift_NUM_THREADS "$<IF:$<CONFIG:Release>,0,2>")

add_library(archive STATIC $<TARGET_OBJECTS:objs>)
add_library(linked STATIC)
target_link_libraries(linked PRIVATE objs)
install(TARGETS objs OBJECTS DESTINATION lib)
export(TARGETS objs FILE "${CMAKE_CURRENT_BINARY_DIR}/objs.cmake")

set(first "${CMAKE_CURRENT_SOURCE_DIR}/WholeModule.swift")
set(second "${CMAKE_CURRENT_SOURCE_DIR}/L.swift")
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/objects-$<CONFIG>.cmake" CONTENT "
set(all [[$<TARGET_OBJECTS:objs>]])
set(second [[$<TARGET_OBJECTS:objs,SOURCE_FILES:${second}>]])
set(both [[$<TARGET_OBJECTS:objs,SOURCE_FILES:${second};${first};${second}>]])
set(c_only [[$<TARGET_OBJECTS:objs,SOURCE_FILES:${CMAKE_CURRENT_SOURCE_DIR}/C.c>]])
")
