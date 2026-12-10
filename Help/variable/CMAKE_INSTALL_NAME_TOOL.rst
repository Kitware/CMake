CMAKE_INSTALL_NAME_TOOL
-----------------------

Path to the tool that edits Mach-O dynamic library install names, references to
dependent libraries, and runtime search paths, such as ``install_name_tool`` or
``llvm-install-name-tool``.

A :variable:`CMAKE_TOOLCHAIN_FILE` can specify the tool for the target platform.

CMake uses this tool during installation when it needs to update install names
or ``RPATH`` entries in installed binaries.

.. versionchanged:: 4.6

  CMake additionally looks for versioned ``llvm-install-name-tool-x`` tools.

See Also
^^^^^^^^

* :prop_tgt:`INSTALL_NAME_DIR`
* :prop_tgt:`INSTALL_RPATH`
