enable_language(Fortran)

if("${CMAKE_Fortran_COMPILER_ID};${CMAKE_Fortran_SIMULATE_ID}" MATCHES "^Intel(LLVM)?;MSVC$")
  string(APPEND CMAKE_Fortran_FLAGS_DEBUG " -Z7")
  string(APPEND CMAKE_Fortran_FLAGS_RELWITHDEBINFO " -Z7")
endif()

add_custom_command(
  OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/FortranPreprocessGenerated.h
  COMMAND ${CMAKE_COMMAND} -E copy FortranPreprocessGenerated.h.in FortranPreprocessGenerated.h
  DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/FortranPreprocessGenerated.h.in
  WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
  )
add_executable(generated
  FortranPreprocessGenerated.f90
  FortranPreprocessGeneratedOne.f90
  FortranPreprocessGeneratedTwo.f90
  ${CMAKE_CURRENT_BINARY_DIR}/FortranPreprocessGenerated.h
  )
target_include_directories(generated PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
set_property(TARGET generated PROPERTY EXPORT_COMPILE_COMMANDS ON)

set(check_content "
set(check_exes \"$<TARGET_FILE:generated>\")
set(source [==[${CMAKE_CURRENT_SOURCE_DIR}/FortranPreprocessGenerated.f90]==])
set(preprocess_on [==[${CMAKE_Fortran_COMPILE_OPTIONS_PREPROCESS_ON}]==])
")
string(APPEND check_content [[
file(READ "${RunCMake_TEST_BINARY_DIR}/compile_commands.json" compile_commands)
string(JSON n LENGTH "${compile_commands}")
math(EXPR last "${n} - 1")
set(command "")
foreach(i RANGE ${last})
  string(JSON file GET "${compile_commands}" ${i} file)
  if(file STREQUAL source)
    string(JSON command GET "${compile_commands}" ${i} command)
  endif()
endforeach()
if(NOT command MATCHES " ${preprocess_on} ")
  string(APPEND RunCMake_TEST_FAILED "Exported command for\n  ${source}\nlacks '${preprocess_on}':\n  ${command}\n")
endif()
]])
file(GENERATE
  OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/check-$<LOWER_CASE:$<CONFIG>>.cmake
  CONTENT "${check_content}"
  )
