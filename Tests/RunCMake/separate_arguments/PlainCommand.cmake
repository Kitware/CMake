set(old_out [[a b  c]])
set(old_exp [[a;b;;c]])
separate_arguments(old_out)

if(NOT "${old_out}" STREQUAL "${old_exp}")
  message(FATAL_ERROR "separate_arguments old-style failed.  "
    "Given\n"
    "  [${old_cmd}]\n"
    "Expect\n"
    "  [${old_exp}]\n"
    "Actual\n"
    "  [${old_out}]\n")
endif()
