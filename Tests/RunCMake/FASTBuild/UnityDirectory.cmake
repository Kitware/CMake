# Test that UNITY_BUILD_MODE DIRECTORY groups files by directory.
set(CMAKE_UNITY_BUILD ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})

# Files of the same name conflict if combined in one unity source, or if
# compiled to the same object file.
foreach(file IN ITEMS dir1/f1 dir1/f2 dir1/f3 dir1/sub/f4 dir2/f1 dir2/f2 dir2/f3)
  set(src ${CMAKE_CURRENT_BINARY_DIR}/${file}.cpp)
  cmake_path(GET src STEM name)
  string(MAKE_C_IDENTIFIER ${file} func)
  file(WRITE ${src} "static int ${name}() { return 0; }\nint ${func}() { return ${name}(); }\n")
  list(APPEND srcs ${src})
  string(APPEND decls "int ${func}();\n")
  string(APPEND calls " + ${func}()")
endforeach()
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/main.cpp "${decls}int main() { return 0${calls}; }\n")

foreach(size IN ITEMS 0 1 2)
  add_executable(size${size} ${CMAKE_CURRENT_BINARY_DIR}/main.cpp ${srcs})
  set_target_properties(size${size} PROPERTIES
    UNITY_BUILD_MODE DIRECTORY
    UNITY_BUILD_BATCH_SIZE ${size}
    )
endforeach()
