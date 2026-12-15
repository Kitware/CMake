Visual Studio 15 2017
---------------------

.. versionadded:: 3.7.1

Generates Visual Studio 15 (VS 2017) project files.

Platform Selection
^^^^^^^^^^^^^^^^^^

The default target platform name (architecture) is ``Win32``.

.. versionchanged:: 4.0

  Previously, for compatibility with CMake versions prior to 3.1,
  one could specify a target platform name optionally at the
  end of the generator name.  This has been removed.
  This was supported only for:

  ``Visual Studio 15 2017 Win64``
    Specify target platform ``x64``.

  ``Visual Studio 15 2017 ARM``
    Specify target platform ``ARM``.

Toolset Selection
^^^^^^^^^^^^^^^^^

The ``v141`` toolset that comes with Visual Studio 15 2017 is selected by
default.  The :variable:`CMAKE_GENERATOR_TOOLSET` option may be set, perhaps
via the :option:`cmake -T` option, to specify another toolset.

By default this generator uses the 32-bit variant of the host tools, even on
x64 hosts.  See the :variable:`CMAKE_VS_PLATFORM_TOOLSET_HOST_ARCHITECTURE` for
more details.

.. versionadded:: 3.8

  One may select the 64-bit host tools with ``host=x64``.

.. versionadded:: 3.14

  One may select the 32-bit host tools explicitly with ``host=x86``.

See Also
^^^^^^^^

* :ref:`Visual Studio Generators`
