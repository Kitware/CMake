if(RunCMake_SUBTEST_SUFFIX STREQUAL "success")
  set(EXPECTED_FILES_COUNT "1")
  set(EXPECTED_FILE_CONTENT_1_LIST
    "/.DS_Store;/.background;/.background/background.ppm;/Applications;/payload;/payload/payload.txt")
else()
  set(EXPECTED_FILES_COUNT "0")
endif()
