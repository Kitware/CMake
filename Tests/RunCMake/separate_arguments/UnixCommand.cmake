set(unix_cmd "a \"b c\" 'd e' \";\" \\ \\'\\\" '\\'' \"\\\"\"")
set(unix_exp "a;b c;d e;\;; '\";';\"")
separate_arguments(unix_out UNIX_COMMAND "${unix_cmd}")

if(NOT "${unix_out}" STREQUAL "${unix_exp}")
  message(FATAL_ERROR "separate_arguments unix-style failed.  "
    "Given\n"
    "  [${unix_cmd}]\n"
    "Expect\n"
    "  [${unix_exp}]\n"
    "Actual\n"
    "  [${unix_out}]\n")
endif()

separate_arguments(empty_out UNIX_COMMAND)
if(NOT empty_out STREQUAL "")
  message(FATAL_ERROR "separate_arguments unix-style failed on no arguments")
endif()
