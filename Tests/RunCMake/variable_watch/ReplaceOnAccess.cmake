# replace_on_access(<watched> <access> <target>)
#
# Watch variable <watched>.  On an <access> to it, replace variable
# <target> in the scope of the access.
function(replace_on_access watched access target)
  set_property(GLOBAL PROPERTY _replace_on_access_${watched} "${access};${target}")
  variable_watch(${watched} _replace_on_access)
endfunction()

function(_replace_on_access variable access value)
  get_property(config GLOBAL PROPERTY _replace_on_access_${variable})
  list(GET config 0 expect_access)
  list(GET config 1 target)
  if(access STREQUAL expect_access)
    set(${target} "ZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZ" PARENT_SCOPE)
  endif()
endfunction()
