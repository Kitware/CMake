include(CMP0195-OLD.cmake)

file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/custom")
target_compile_options(L PRIVATE "SHELL:-emit-module-path custom/El.swiftmodule")
