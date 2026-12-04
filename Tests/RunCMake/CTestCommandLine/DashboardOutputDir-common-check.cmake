# Shared checks for the dashboard --output-dir cases.  Each case sets:
#   DASHBOARD_OUTPUT_DIR  -- the expected output directory
#   DASHBOARD_ABSENT_DIRS -- directories that must not exist
#   DASHBOARD_EMPTY_DIRS  -- directories that must contain no files
#   DASHBOARD_EXPECT      -- globs, relative to the output directory, that
#                            must each match at least one file

foreach(dir IN LISTS DASHBOARD_ABSENT_DIRS)
  if(EXISTS "${dir}")
    string(APPEND RunCMake_TEST_FAILED
      "Directory should not exist:\n  ${dir}\n")
  endif()
endforeach()

# include(CTest) creates an empty Testing/Temporary at configure time; the
# run itself must put nothing there.
foreach(dir IN LISTS DASHBOARD_EMPTY_DIRS)
  file(GLOB_RECURSE leftover "${dir}/*")
  if(leftover)
    string(REPLACE ";" "\n  " leftover "${leftover}")
    string(APPEND RunCMake_TEST_FAILED
      "Directory should contain no files:\n  ${dir}\nIt contains:\n  ${leftover}\n")
  endif()
endforeach()

if(NOT IS_DIRECTORY "${DASHBOARD_OUTPUT_DIR}")
  string(APPEND RunCMake_TEST_FAILED
    "Expected output directory does not exist:\n  ${DASHBOARD_OUTPUT_DIR}\n")
  return()
endif()

foreach(pattern IN LISTS DASHBOARD_EXPECT)
  file(GLOB found "${DASHBOARD_OUTPUT_DIR}/${pattern}")
  if(NOT found)
    string(APPEND RunCMake_TEST_FAILED
      "Expected a file matching:\n  ${DASHBOARD_OUTPUT_DIR}/${pattern}\n")
  endif()
endforeach()
