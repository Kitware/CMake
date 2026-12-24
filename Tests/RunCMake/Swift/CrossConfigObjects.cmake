cmake_policy(SET CMP0157 NEW)
cmake_policy(SET CMP0238 NEW)
enable_language(Swift)

# Each link must receive its objects once across all Ninja files.
add_executable(hello hello.swift)
set_target_properties(hello PROPERTIES
  Swift_COMPILATION_MODE "$<IF:$<CONFIG:Release>,wholemodule,incremental>"
  Swift_NUM_THREADS 0)
