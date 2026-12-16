include(${CMAKE_CURRENT_LIST_DIR}/CMP0238-check-common.cmake)

# The target properties have no effect.  Both options use
# CMAKE_Swift_NUM_THREADS.
foreach(target IN ITEMS
    wmo_default wmo_override wmo_single
    inc_default inc_override inc_zero_threads inc_zero_jobs file_default)
  check_swift_compile_command(${target}
    EXPECT " -j 3 -num-threads 3 ")
endforeach()
