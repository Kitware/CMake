# Stop before a compiler is selected.  Report this error without a later
# missing-compiler diagnostic obscuring its cause.
message(FATAL_ERROR "Intentional compiler determination failure")
