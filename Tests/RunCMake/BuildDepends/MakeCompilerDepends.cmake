enable_language(C)

add_executable(main ${CMAKE_CURRENT_BINARY_DIR}/a.c ${CMAKE_CURRENT_BINARY_DIR}/b.c)

file(GENERATE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/check-$<LOWER_CASE:$<CONFIG>>.cmake CONTENT "
if(check_step EQUAL 3)
  set(check_pairs
    \"$<TARGET_FILE:main>|${CMAKE_CURRENT_BINARY_DIR}/b.h\"
    )
  file(STRINGS \"${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/main.dir/compiler_depend.internal\" lines)
  list(FIND lines \" ${CMAKE_CURRENT_BINARY_DIR}/b.h\" index)
  if(index EQUAL -1)
    set(RunCMake_TEST_FAILED \"compiler_depend.internal has no line for b.h\")
  endif()
endif()
")
