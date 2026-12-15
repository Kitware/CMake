# Even a build that skips submodules must have traced its checkout.
set(commands "")
if(EXISTS ${trace})
  file(READ ${trace} commands)
endif()
if(NOT commands MATCHES "checkout")
  string(APPEND RunCMake_TEST_FAILED "No checkout in git trace:\n${commands}\n")
endif()

# Older versions of git quote each argument in the trace.
if(commands MATCHES "submodule'? '?update")
  if(step MATCHES "^plain")
    string(APPEND RunCMake_TEST_FAILED "Unexpected submodule update:\n${commands}\n")
  endif()
elseif(NOT step MATCHES "^plain")
  string(APPEND RunCMake_TEST_FAILED "Missing submodule update:\n${commands}\n")
endif()

if(step STREQUAL "super")
  check_files(super PRESENT dep/docs/firstFile.txt)
elseif(step STREQUAL "super-update")
  check_files(super PRESENT dep/secondFile.txt)
endif()
