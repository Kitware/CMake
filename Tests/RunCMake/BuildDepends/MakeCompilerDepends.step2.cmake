# Only a.c is compiled again, so the dependencies of b.c come from
# compiler_depend.internal.  The removed header must not break the build.
file(REMOVE "${RunCMake_TEST_BINARY_DIR}/a.h")
file(WRITE "${RunCMake_TEST_BINARY_DIR}/a.c" "int a(void) { return 0; }\n")
