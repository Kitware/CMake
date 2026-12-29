set(CMAKE_INTERMEDIATE_DIR_STRATEGY FULL CACHE STRING "" FORCE)

project(unitybuild_singleton CXX)

# A target with a single source file compiles it directly instead of
# generating a unity source that merely includes it.
set(single_src "${CMAKE_CURRENT_BINARY_DIR}/single.cxx")
file(WRITE "${single_src}" "int single(void) { return 0; }\n")
add_library(single STATIC "${single_src}")
set_target_properties(single PROPERTIES UNITY_BUILD ON)

# Likewise, a leftover batch containing a single source file (9 sources
# with a batch size of 8) is compiled directly.
set(batch_srcs "")
foreach(s RANGE 1 9)
  set(src "${CMAKE_CURRENT_BINARY_DIR}/batch${s}.cxx")
  file(WRITE "${src}" "int batch${s}(void) { return 0; }\n")
  list(APPEND batch_srcs "${src}")
endforeach()
add_library(batch STATIC ${batch_srcs})
set_target_properties(batch PROPERTIES
  UNITY_BUILD ON
  UNITY_BUILD_BATCH_SIZE 8
)

# Likewise, a group containing a single source file is compiled directly.
set(group_srcs "")
foreach(s solo pair1 pair2)
  set(src "${CMAKE_CURRENT_BINARY_DIR}/${s}.cxx")
  file(WRITE "${src}" "int ${s}(void) { return 0; }\n")
  list(APPEND group_srcs "${src}")
endforeach()
add_library(grouped STATIC ${group_srcs})
set_target_properties(grouped PROPERTIES
  UNITY_BUILD ON
  UNITY_BUILD_MODE GROUP
)
set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/solo.cxx"
  PROPERTIES UNITY_GROUP "solo"
)
set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/pair1.cxx"
                            "${CMAKE_CURRENT_BINARY_DIR}/pair2.cxx"
  PROPERTIES UNITY_GROUP "pair"
)
