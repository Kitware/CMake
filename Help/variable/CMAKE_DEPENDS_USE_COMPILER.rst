CMAKE_DEPENDS_USE_COMPILER
--------------------------

.. versionadded:: 3.20

By default, the :ref:`Makefile Generators` use compiler-generated dependencies
for toolchains and languages where CMake supports this. The compiler reports
dependencies, such as included headers, while compiling each source file.

Set this variable to ``FALSE`` to use CMake's own dependency scanner.
For C and C++, CMake's own scanner reads include directives without evaluating
preprocessor conditionals, so it can record dependencies on headers included
only in inactive branches.
