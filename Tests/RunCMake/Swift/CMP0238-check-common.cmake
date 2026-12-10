# Check the compile command of the Swift module `target` in `actual_stdout`.
# Arguments after the target are:
#   EXPECT <regex>...  Regular expressions the command must match.
#   FORBID <regex>...  Regular expressions the command must not match.
function(check_swift_compile_command target)
  cmake_parse_arguments(PARSE_ARGV 1 arg "" "" "EXPECT;FORBID")
  string(REGEX MATCH "[^\n]* -c [^\n]* -module-name ${target} [^\n]*"
    command "${actual_stdout}")
  if(NOT command)
    string(APPEND RunCMake_TEST_FAILED
      "No compile command found for target '${target}'.\n")
  endif()
  foreach(regex IN LISTS arg_EXPECT)
    if(NOT command MATCHES "${regex}")
      string(APPEND RunCMake_TEST_FAILED
        "Compile command for '${target}' does not match '${regex}':\n  ${command}\n")
    endif()
  endforeach()
  foreach(regex IN LISTS arg_FORBID)
    if(command MATCHES "${regex}")
      string(APPEND RunCMake_TEST_FAILED
        "Compile command for '${target}' unexpectedly matches '${regex}':\n  ${command}\n")
    endif()
  endforeach()
  set(RunCMake_TEST_FAILED "${RunCMake_TEST_FAILED}" PARENT_SCOPE)
endfunction()
