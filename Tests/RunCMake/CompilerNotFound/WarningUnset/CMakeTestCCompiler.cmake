# Exercise the missing-compiler fallback without a preceding fatal error.
message(WARNING "Nonfatal warning during compiler testing")
unset(CMAKE_C_COMPILER)
unset(CMAKE_C_COMPILER CACHE)
set(CMAKE_C_COMPILER_WORKS TRUE)
