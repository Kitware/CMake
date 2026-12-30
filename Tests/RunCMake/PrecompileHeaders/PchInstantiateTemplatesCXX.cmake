set(CMAKE_INTERMEDIATE_DIR_STRATEGY FULL CACHE STRING "" FORCE)

enable_language(CXX)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_executable(pch_on use_template_pch.cxx)
target_include_directories(pch_on PRIVATE include)
target_precompile_headers(pch_on PRIVATE include/template_pch.hxx)

add_executable(pch_off use_template_pch.cxx)
target_include_directories(pch_off PRIVATE include)
target_precompile_headers(pch_off PRIVATE include/template_pch.hxx)
set_target_properties(pch_off PROPERTIES PCH_INSTANTIATE_TEMPLATES OFF)

enable_testing()
add_test(NAME pch_off COMMAND pch_off)
