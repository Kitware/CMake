file(READ
  ${RunCMake_TEST_BINARY_DIR}/fetcher-prefix/src/fetcher/docs/firstFile.txt
  localContent
)
if(NOT localContent STREQUAL "local change\n")
  string(APPEND RunCMake_TEST_FAILED
    "The local change was not put back:\n${localContent}"
  )
endif()
