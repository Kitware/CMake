cmake_minimum_required(VERSION 4.5)
cmake_policy(SET CMP0236 NEW)

set(cmd " \"${CMAKE_COMMAND}\" \"--version\" ")
get_filename_component(program "${cmd}" PROGRAM PROGRAM_ARGS args)
message(STATUS "cmd='${cmd}'")
message(STATUS "program='${program}'")
message(STATUS "args='${args}'")

string(REPLACE "/" "\\" cmd "${cmd}")
get_filename_component(program "${cmd}" PROGRAM PROGRAM_ARGS args)
message(STATUS "cmd='${cmd}'")
message(STATUS "program='${program}'")
message(STATUS "args='${args}'")
