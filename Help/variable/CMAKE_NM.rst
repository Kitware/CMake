CMAKE_NM
--------

Path to the tool that lists symbols from object files and libraries, such as
``nm`` or ``llvm-nm``.

CMake looks for this tool when enabling a language with the :command:`project`
command or :command:`enable_language` command on toolchains that provide it. A
:variable:`CMAKE_TOOLCHAIN_FILE` can specify the tool for the target platform.

CMake can use this tool to read symbols when generating a module definition
(``.def``) file for :prop_tgt:`WINDOWS_EXPORT_ALL_SYMBOLS`.
