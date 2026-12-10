project(AutogenFuzz3 LANGUAGES CXX)
add_library(fuzz_obj OBJECT lib.cpp)
set_target_properties(fuzz_obj PROPERTIES AUTOMOC ON AUTORCC ON)
add_executable(final main.cpp)
target_link_libraries(final PRIVATE fuzz_obj)
