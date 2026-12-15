.. _`Visual Studio Generators`:

Visual Studio Generators
------------------------

CMake provides separate generators for individual Visual Studio versions.
Use :option:`cmake -G` to select one of the supported generators below.

.. toctree::
   :maxdepth: 1

   Visual Studio 15 2017
   Visual Studio 16 2019
   Visual Studio 17 2022
   Visual Studio 18 2026

The following generators for older versions of Visual Studio are no longer
supported and have been removed.

.. toctree::
   :maxdepth: 1

   Visual Studio 6
   Visual Studio 7
   Visual Studio 7 .NET 2003
   Visual Studio 8 2005
   Visual Studio 9 2008
   Visual Studio 10 2010
   Visual Studio 11 2012
   Visual Studio 12 2013
   Visual Studio 14 2015

Project Types
^^^^^^^^^^^^^

Only Visual C++ and C# projects may be generated (and Fortran with
Intel compiler integration).  Other types of projects (JavaScript,
Powershell, Python, etc.) are not supported.

Instance Selection
^^^^^^^^^^^^^^^^^^

.. versionadded:: 3.11

  Visual Studio 2017 and later support multiple installations on the same
  machine.  The :variable:`CMAKE_GENERATOR_INSTANCE` variable may be used to
  select one.

Platform and Toolset Selection
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

.. versionadded:: 3.14.3

  With Visual Studio 2019 and later, the default target platform name
  (architecture) is that of the host and is provided in the
  :variable:`CMAKE_VS_PLATFORM_NAME_DEFAULT` variable.

The :variable:`CMAKE_GENERATOR_PLATFORM` variable may be set, perhaps via the
:option:`cmake -A` option, to specify a target platform name (architecture),
such as ``Win32``, ``x64``, ``ARM``, or ``ARM64``.  For example:

* ``cmake -G "Visual Studio 18 2026" -A Win32``
* ``cmake -G "Visual Studio 18 2026" -A x64``
* ``cmake -G "Visual Studio 18 2026" -A ARM``
* ``cmake -G "Visual Studio 18 2026" -A ARM64``

The :variable:`CMAKE_GENERATOR_TOOLSET` variable may be set, perhaps via the
:option:`cmake -T` option, to specify a toolset, indicating a preference of
compiler selection to the native build system.

The host tools' architecture is independent of the architecture they target.

.. versionadded:: 3.8

  Additionally, for each toolset, there are variants that are themselves
  compiled for 32-bit (``x86``) and 64-bit (``x64``) hosts (independent of the
  architecture they target).  One may explicitly request use of either the
  32-bit or 64-bit host tools by adding either ``host=x86`` or ``host=x64`` to
  the toolset specification.

.. versionadded:: 3.14

  One may select the 32-bit host tools explicitly with ``host=x86``.

Building
^^^^^^^^

Visual Studio generators are multi-config generators.  The available
configurations are listed in :variable:`CMAKE_CONFIGURATION_TYPES`.  One may
select one with which to build using :cmake-build-option:`--config`.

.. code-block:: console

  cmake --build build --config Release

See :ref:`Build Configurations` for more details.

Built-In Targets
^^^^^^^^^^^^^^^^

The Visual Studio generators use the following reserved target names.  See
:ref:`Target Names` for more details.

``ALL_BUILD``
  Builds the default set of project targets.

``ZERO_CHECK``
  Checks whether CMake needs to regenerate the build system.  See
  :variable:`CMAKE_SUPPRESS_REGENERATION`.

``INSTALL``
  Runs the install step when the project has install rules.  Builds
  ``ALL_BUILD`` first by default, unless
  :variable:`CMAKE_SKIP_INSTALL_ALL_DEPENDENCY` is enabled.

``RUN_TESTS``
  Runs :manual:`ctest(1)` when testing is enabled.  Does not build ``ALL_BUILD``
  first, unless :variable:`CMAKE_SKIP_TEST_ALL_DEPENDENCY` is disabled.

``PACKAGE``
  Runs :manual:`cpack(1)` to generate binary packages.  See the
  :ref:`packaging targets` section of the :module:`CPack` module for details.
