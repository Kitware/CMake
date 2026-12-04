file(WRITE "${RunCMake_TEST_BINARY_DIR}/a.h" "#define A 0\n")
file(WRITE "${RunCMake_TEST_BINARY_DIR}/a.c" "#include \"a.h\"\nint a(void) { return A; }\n")
file(WRITE "${RunCMake_TEST_BINARY_DIR}/b.h" "#define B 0\n")
file(WRITE "${RunCMake_TEST_BINARY_DIR}/b.c" "#include \"b.h\"\nint a(void);\nint main(void) { return a() + B; }\n")
