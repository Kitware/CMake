include(RunCMake)

run_cmake(NotEnabledLanguage)
run_cmake(NonExistentLanguage)
run_cmake(UnknownArgument)

run_cmake(RequiredFlags)
run_cmake(Issue27893)

run_cmake(CheckCSourceRuns)
run_cmake(CheckCXXSourceRuns)
run_cmake(CheckSourceRunsC)
run_cmake(CheckSourceRunsCXX)

function(run_cross_result variant)
  set(RunCMake_TEST_VARIANT_DESCRIPTION "-${variant}")
  run_cmake_with_options(CrossRunResult ${ARGN})
endfunction()

run_cross_result(Emulator -DMISSING_EMULATOR=ON)
run_cross_result(Preseeded -DRESULT_EXITCODE=FAILED_TO_RUN)
run_cross_result(Success -DRESULT_EXITCODE=0 -DEXPECT_SUCCESS=ON)

block()
  set(RunCMake_TEST_BINARY_DIR "${RunCMake_BINARY_DIR}/CrossRunPending-build")
  run_cmake(CrossRunPending)
  set(RunCMake_TEST_NO_CLEAN ON)
  run_cross_result(Answered -DRESULT_EXITCODE=0 -DEXPECT_SUCCESS=ON)
endblock()

if (CMake_TEST_OBJC)
  run_cmake(CheckOBJCSourceRuns)
  run_cmake(CheckOBJCXXSourceRuns)
  run_cmake(CheckSourceRunsOBJC)
  run_cmake(CheckSourceRunsOBJCXX)
endif()

if (CMAKE_Fortran_COMPILER_ID)
  run_cmake(CheckSourceRunsFortran)
endif()

if (CMake_TEST_CUDA)
  run_cmake(CheckSourceRunsCUDA)
endif()

if (CMake_TEST_SYCL)
  run_cmake_with_options(CheckSourceRunsSYCL -Wno-experimental)
endif()

if (CMake_TEST_HIP)
  run_cmake(CheckSourceRunsHIP)
endif()
