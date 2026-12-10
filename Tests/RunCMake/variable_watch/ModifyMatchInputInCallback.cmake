include(${CMAKE_CURRENT_LIST_DIR}/ReplaceOnAccess.cmake)

# A watch on CMAKE_MATCH_0 that replaces the matched input variable must
# not affect the match.  The watch fires when the old CMAKE_MATCH_0 is
# cleared before matching, and when the new one is stored after matching.
replace_on_access(CMAKE_MATCH_0 MODIFIED_ACCESS input)

function(check_match case)
  set(input "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaabbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb")
  if(NOT input MATCHES "(a+)(b+)")
    message(SEND_ERROR "${case}: input does not match")
  endif()

  set(expect_1 "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa")
  set(expect_2 "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb")
  foreach(n 1 2)
    if(NOT CMAKE_MATCH_${n} STREQUAL expect_${n})
      message(SEND_ERROR "${case}: CMAKE_MATCH_${n} is\n  '${CMAKE_MATCH_${n}}'\nnot\n  '${expect_${n}}'")
    endif()
  endforeach()
  if(NOT CMAKE_MATCH_COUNT EQUAL 2)
    message(SEND_ERROR "${case}: CMAKE_MATCH_COUNT is '${CMAKE_MATCH_COUNT}', not '2'")
  endif()
endfunction()

# CMAKE_MATCH_0 is empty, so only storing the new match fires the watch.
if("" MATCHES "x")
endif()
check_match("store")

# CMAKE_MATCH_0 is set, so clearing it fires the watch before matching.
if("x" MATCHES "x")
endif()
check_match("clear")
