CMAKE_OBJCOPY
-------------

Path to the tool that copies or modifies object files, such as ``objcopy`` or
``llvm-objcopy``.

CMake looks for this tool when enabling a language with the :command:`project`
command or :command:`enable_language` command on toolchains that provide it. A
:variable:`CMAKE_TOOLCHAIN_FILE` can specify the tool for the target platform.

The :module:`CPack` module uses this value as the default for
:variable:`CPACK_OBJCOPY_EXECUTABLE`.
