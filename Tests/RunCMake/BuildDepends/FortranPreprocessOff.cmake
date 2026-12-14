set(FortranPreprocess_SOURCE FortranPreprocessOff.f90)
include(FortranPreprocess.cmake)
set_property(TARGET preprocess PROPERTY Fortran_PREPROCESS OFF)
target_compile_definitions(preprocess PRIVATE dependency=phantom)
