include(${CMAKE_CURRENT_LIST_DIR}/CMP0238-check-common.cmake)

# Whole-module: only -num-threads, from Swift_NUM_THREADS.
check_swift_compile_command(wmo_default
  EXPECT " -num-threads 3 " FORBID " -j ")
check_swift_compile_command(wmo_override
  EXPECT " -num-threads 7 " FORBID " -j ")
# -num-threads 0 produces a single object without an output-file-map.
check_swift_compile_command(wmo_single
  EXPECT " -num-threads 0 " " -o [^ ]*wmo_single\\.o"
  FORBID " -j " " -output-file-map ")
# An invalid thread count should fall back to `CMAKE_Swift_NUM_THREADS`
check_swift_compile_command(invalid_thread_count
  EXPECT " -num-threads 3 "
  FORBID " -num-threads 2 " " -j ")

# Other modes: only -j, from Swift_NUM_JOBS.
check_swift_compile_command(inc_default
  EXPECT " -j 2 " FORBID " -num-threads ")
check_swift_compile_command(inc_override
  EXPECT " -j 5 " FORBID " -num-threads ")
check_swift_compile_command(file_default
  EXPECT " -j 2 " FORBID " -num-threads ")
# A thread count of zero must not leak into -j, and -j 0 is invalid.
check_swift_compile_command(inc_zero_threads
  EXPECT " -j 2 " FORBID " -num-threads ")
check_swift_compile_command(inc_zero_jobs
  EXPECT " -j 1 " FORBID " -j 0 " " -num-threads ")
# An invalid job count should fall back to `CMAKE_Swift_NUM_JOBS`
check_swift_compile_command(invalid_job_count
  EXPECT " -j 2 " FORBID " -j 3 " " -num-threads ")
