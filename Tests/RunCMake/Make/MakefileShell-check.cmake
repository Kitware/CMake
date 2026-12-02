file(GLOB_RECURSE build_makes "${RunCMake_TEST_BINARY_DIR}/build.make")
if(NOT build_makes)
  set(RunCMake_TEST_FAILED "No build.make files generated")
  return()
endif()

foreach(f IN ITEMS
    "${RunCMake_TEST_BINARY_DIR}/Makefile"
    "${RunCMake_TEST_BINARY_DIR}/CMakeFiles/Makefile2"
    "${RunCMake_TEST_BINARY_DIR}/MakefileShell-sub/Makefile"
    ${build_makes}
    )
  file(STRINGS "${f}" shell REGEX "^SHELL = ")
  if(DEFINED expect_shell)
    if(NOT shell STREQUAL "SHELL = ${expect_shell}")
      string(APPEND RunCMake_TEST_FAILED
        "${f}\n  expected: SHELL = ${expect_shell}\n  actual:   ${shell}\n")
    endif()
  elseif(NOT shell MATCHES "^SHELL = " OR shell STREQUAL "SHELL = ${ignored_shell}")
    string(APPEND RunCMake_TEST_FAILED
      "${f}\n  expected the generator's default SHELL\n  actual:   ${shell}\n")
  endif()
endforeach()
