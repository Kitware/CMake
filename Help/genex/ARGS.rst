ARGS
----

.. versionadded:: 4.5

.. |genex-family| replace:: :ref:`genex-family-support-expressions`

.. include:: ../manual/include/GENEX_FAMILY.rst

.. code-block:: cmake

  $<ARGS:cmake-list>

Transform a :ref:`semicolon-separated list <CMake Language Lists>` into a
comma-separated list as expected by many generator expressions.

.. code-block:: cmake

  # check if the current config is a debug one

  ## Converting a cmake list by hand does not give the expected result
  $<CONFIG:$<LIST:JOIN,$<GLOBAL_PROPERTY:DEBUG_CONFIGURATIONS>,$<COMMA>>>

  ## correct way to proceed
  $<CONFIG:$<ARGS:$<GLOBAL_PROPERTY:DEBUG_CONFIGURATIONS>>>

The enclosing generator expression's argument count requirements apply both
before and after ``$<ARGS>`` expansion. For example,
:genex:`$\<VERSION_EQUAL:v1,v2\> <VERSION_EQUAL>` requires exactly two
arguments. If list expansion leaves it with a different number, CMake reports
an error.
