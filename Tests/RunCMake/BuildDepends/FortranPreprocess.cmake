enable_language(Fortran)

if("${CMAKE_Fortran_COMPILER_ID};${CMAKE_Fortran_SIMULATE_ID}" MATCHES "^Intel(LLVM)?;MSVC$")
  string(APPEND CMAKE_Fortran_FLAGS_DEBUG " -Z7")
  string(APPEND CMAKE_Fortran_FLAGS_RELWITHDEBINFO " -Z7")
endif()

add_executable(preprocess
  ${FortranPreprocess_SOURCE}
  FortranPreprocessDependency.f90
  FortranPreprocessPhantom.f90
  )
if(FortranPreprocess_CONSUMER)
  target_sources(preprocess PRIVATE FortranPreprocessConsumer.f90)
endif()
set_property(TARGET preprocess PROPERTY Fortran_PREPROCESS ON)

file(GENERATE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/check-$<LOWER_CASE:$<CONFIG>>.cmake CONTENT "
set(check_exes \"$<TARGET_FILE:preprocess>\")
")
