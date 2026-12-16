cmake_minimum_required(VERSION 3.29)
cmake_policy(SET CMP0157 NEW)
cmake_policy(SET CMP0238 ${CMP0238_POLICY})

set(CMAKE_Swift_NUM_THREADS 3)
set(CMAKE_Swift_NUM_JOBS 2)
enable_language(Swift)

function(add_swift_library name mode)
  add_library(${name} STATIC L.swift)
  set_target_properties(${name} PROPERTIES
    Swift_COMPILATION_MODE "${mode}"
    ${ARGN})
endfunction()

# Whole-module builds: `-num-threads` is used and `-j` is not.
add_swift_library(wmo_default wholemodule)
add_swift_library(wmo_override wholemodule
  Swift_NUM_THREADS 7
  Swift_NUM_JOBS 9)
add_swift_library(wmo_single wholemodule
  Swift_NUM_THREADS 0)
add_swift_library(invalid_thread_count wholemodule
  Swift_NUM_THREADS abc)

# Other compilation modes: `-j` is used and `-num-threads` is not.
add_swift_library(inc_default incremental)
add_swift_library(inc_override incremental
  Swift_NUM_THREADS 8
  Swift_NUM_JOBS 5)
add_swift_library(inc_zero_threads incremental
  Swift_NUM_THREADS 0)
add_swift_library(inc_zero_jobs incremental
  Swift_NUM_JOBS 0)
add_swift_library(file_default singlefile)
add_swift_library(invalid_job_count incremental
  Swift_NUM_JOBS def)
