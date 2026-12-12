# The first configure runs each tool at most once.
# HostTools-rerun-check.cmake sets max to 0 for a later configure.
if(NOT DEFINED max)
  set(max 1)
endif()
set(calls "")
if(EXISTS "${RunCMake_BINARY_DIR}/HostTools.log")
  file(STRINGS "${RunCMake_BINARY_DIR}/HostTools.log" calls)
endif()
foreach(call IN ITEMS
    "brew --prefix"
    "sw_vers -productVersion"
    "sysctl -q hw.optional.arm64"
    "xcode-select -print-path"
    "xcrun --show-sdk-path"
    )
  set(n 0)
  foreach(line IN LISTS calls)
    if(line STREQUAL call)
      math(EXPR n "${n} + 1")
    endif()
  endforeach()
  if(n GREATER max)
    string(APPEND RunCMake_TEST_FAILED
      "'${call}' ran ${n} times, but expected at most ${max}.\n")
  elseif(n EQUAL 0 AND max EQUAL 1 AND call STREQUAL "xcode-select -print-path")
    string(APPEND RunCMake_TEST_FAILED
      "'${call}' did not run through the logging wrapper.\n")
  endif()
endforeach()
