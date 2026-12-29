set(CMAKE_INTERMEDIATE_DIR_STRATEGY FULL CACHE STRING "" FORCE)

project(unitybuild_directory C)

# Sources of the same name conflict if combined in one unity source.
function(add_sources var dir)
  foreach(s IN LISTS ARGN)
    set(src "${CMAKE_CURRENT_BINARY_DIR}/${dir}/s${s}.c")
    string(MAKE_C_IDENTIFIER "f_${dir}_${s}" func)
    file(WRITE "${src}" "static int s${s}(void) { return 0; }\nint ${func}(void) { return s${s}(); }\n")
    list(APPEND ${var} "${src}")
  endforeach()
  set(${var} "${${var}}" PARENT_SCOPE)
endfunction()

foreach(dir IN ITEMS . a a/b)
  add_sources(srcs ${dir} 1 2 3 4)
endforeach()
# Directories are not combined even if they are too small for a batch, so
# these sources are compiled without a unity source.
add_sources(small_srcs a/b/c 5)
add_sources(small_srcs a/b/d 6)
add_sources(more_srcs new 1 2)
add_sources(more_srcs a 5 6)

set(CMAKE_UNITY_BUILD ON)
add_library(batch STATIC ${srcs} ${small_srcs})
add_library(more STATIC ${more_srcs} ${srcs} ${small_srcs})
add_library(unlimited STATIC ${srcs})
set_target_properties(batch more unlimited PROPERTIES UNITY_BUILD_MODE DIRECTORY)
set_target_properties(batch more PROPERTIES UNITY_BUILD_BATCH_SIZE 2)
set_target_properties(unlimited PROPERTIES UNITY_BUILD_BATCH_SIZE 0)
