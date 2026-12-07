cmake_policy(SET CMP0139 NEW)
cmake_policy(SET CMP0222 NEW)
cmake_policy(SET CMP0223 NEW)

include(${CMAKE_CURRENT_LIST_DIR}/ReplaceOnAccess.cmake)

# Reading the right operand fires a watch that replaces the left operand
# variable.  The comparison must use the left value read before that.
replace_on_access(rhs READ_ACCESS lhs)

function(check_compare op lhs_value rhs_value)
  set(lhs "${lhs_value}")
  set(rhs "${rhs_value}")
  if(NOT lhs ${op} rhs)
    message(SEND_ERROR "'${lhs_value}' ${op} '${rhs_value}' is false")
  endif()
endfunction()

set(num "1234567890123456789012345678901234567890")
set(ver "1.2.3.4.5.6.7.8.9.10.11.12.13.14.15.16.17.18.19.20")
set(path "/aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa/bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb")

check_compare(EQUAL "${num}" "${num}")
check_compare(STREQUAL "${path}" "${path}")
check_compare(VERSION_EQUAL "${ver}" "${ver}")
check_compare(IN_LIST "${path}" "${path};${ver}")
check_compare(PATH_EQUAL "${path}" "${path}")
check_compare(PATH_IS_PREFIX "${path}" "${path}/c")
