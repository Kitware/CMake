CMAKE_STRIP
-----------

Path to the tool that strips symbol or debugging information from binaries,
such as ``strip`` or ``llvm-strip``.

CMake looks for this tool when enabling a language with the :command:`project`
command or :command:`enable_language` command on toolchains that provide it. A
:variable:`CMAKE_TOOLCHAIN_FILE` can specify the tool for the target platform.

CMake uses this tool when stripping eligible binaries during installation,
for example with :cmake-install-option:`--strip` or the ``install/strip``
build target on generators that provide it.
