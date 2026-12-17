cmake_policy(SET CMP0157 NEW)
cmake_policy(SET CMP0238 NEW)
enable_language(C Swift)

add_library(objs OBJECT WholeModule.swift C.c L.swift)
set_target_properties(objs PROPERTIES
  Swift_MODULE_NAME Core
  Swift_COMPILATION_MODE wholemodule
  Swift_NUM_THREADS 0)
set_property(SOURCE C.c PROPERTY OBJECT_NAME Core)
