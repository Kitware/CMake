cmake_minimum_required(VERSION 4.0)
project(AutogenFuzz LANGUAGES CXX)
add_executable(app main.cpp)
target_include_directories(app PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
