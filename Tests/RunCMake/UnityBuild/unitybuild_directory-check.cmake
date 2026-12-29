# Check which sources each unity source of a target combines.
function(check_unity tgt)
  file(GLOB unity_files "${RunCMake_TEST_BINARY_DIR}/CMakeFiles/${tgt}.dir/Unity/unity_*.c")
  set(actual "")
  foreach(unity_file IN LISTS unity_files)
    # The path to the build tree may contain non-ASCII characters, and their
    # encoding depends on the generator.  Match only the rest of the path.
    file(STRINGS "${unity_file}" includes REGEX "/unitybuild_directory-build/.*\"$")
    list(TRANSFORM includes REPLACE "^.*/unitybuild_directory-build/(.*)\"$" "\\1")
    list(JOIN includes " " includes)
    list(APPEND actual "${includes}")
    cmake_path(GET unity_file FILENAME name)
    set(${tgt}_${includes} "${name}" PARENT_SCOPE)
  endforeach()
  list(SORT actual)
  if(NOT actual STREQUAL ARGN)
    string(APPEND RunCMake_TEST_FAILED "Target '${tgt}' combines\n  ${actual}\nbut expected\n  ${ARGN}\n")
    set(RunCMake_TEST_FAILED "${RunCMake_TEST_FAILED}" PARENT_SCOPE)
  endif()
endfunction()

check_unity(batch
  "a/b/s1.c a/b/s2.c" "a/b/s3.c a/b/s4.c"
  "a/s1.c a/s2.c" "a/s3.c a/s4.c"
  "s1.c s2.c" "s3.c s4.c"
  )
check_unity(more
  "a/b/s1.c a/b/s2.c" "a/b/s3.c a/b/s4.c"
  "a/s1.c a/s2.c" "a/s3.c a/s4.c" "a/s5.c a/s6.c"
  "new/s1.c new/s2.c"
  "s1.c s2.c" "s3.c s4.c"
  )
check_unity(unlimited
  "a/b/s1.c a/b/s2.c a/b/s3.c a/b/s4.c"
  "a/s1.c a/s2.c a/s3.c a/s4.c"
  "s1.c s2.c s3.c s4.c"
  )

# Sources added to other directories must not rename a unity source.
foreach(srcs IN ITEMS "a/b/s1.c a/b/s2.c" "a/b/s3.c a/b/s4.c" "s1.c s2.c" "s3.c s4.c")
  set(before "${batch_${srcs}}")
  set(after "${more_${srcs}}")
  if(NOT before OR NOT before STREQUAL after)
    string(APPEND RunCMake_TEST_FAILED "'${srcs}' moved from '${before}' to '${after}'\n")
  endif()
endforeach()
