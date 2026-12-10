Unix Makefiles
--------------

Generates standard UNIX makefiles.

A hierarchy of makefiles compatible with any standard UNIX-style ``make``
program is generated into the build tree.

Generated Makefile Layout
^^^^^^^^^^^^^^^^^^^^^^^^^

The generated makefiles use nested ``make`` invocations to coordinate target-
and file-level dependencies. This approach allows the build to generate sources
and headers and update dependency information before a subsequent ``make``
invocation reads it. Using separate invocations for these steps supports
portability across ``make`` implementations.

The generated makefiles have three levels, as outlined below, regardless of the
depth of the project's directory tree.

1. ``Makefile`` provides the command-line interface entry points. A
   ``Makefile`` is generated in the top-level build directory and each
   configured build subdirectory. Each delegates entry points such as
   ``all`` to the shared ``CMakeFiles/Makefile2``.

2. ``CMakeFiles/Makefile2``, in the top-level build directory, handles
   inter-target dependencies and invokes each target's ``build.make`` in
   dependency order.

   For targets that compile sources, it schedules the ``depend`` and
   ``compile`` steps before the ``build`` step. Compilation can start once
   generated inputs and other ordering prerequisites are ready, while
   linking waits for the required dependency targets to finish.

3. ``CMakeFiles/<target>.dir/build.make`` (relative to the ``<target>``'s build
   subdirectory) contains file-level rules for an individual target. For an
   executable or library, the ``depend`` rule brings
   :command:`custom command <add_custom_command>` outputs up to date and
   updates dependency information. The ``compile`` rule builds the target's
   object files, and the ``build`` rule brings the target's final output up to
   date.

   .. versionadded:: 3.20

     See :variable:`CMAKE_DEPENDS_USE_COMPILER` for how source dependencies
     are discovered.

Built-In Targets
^^^^^^^^^^^^^^^^

For each subdirectory ``sub/dir`` of the project a UNIX makefile will
be created, containing the following targets:

``all``
  Depends on all targets required by the subdirectory.

``clean``
  Removes build outputs, including object files, linked binaries, and declared
  :command:`custom command <add_custom_command>` outputs and byproducts.
  Building this target retains the generated build system and CMake cache.

  .. versionadded:: 3.15

    Projects can specify additional files with the
    :prop_dir:`ADDITIONAL_CLEAN_FILES` directory property or the
    :prop_tgt:`ADDITIONAL_CLEAN_FILES` target property.

  Conventionally, a ``make distclean`` target also removes the generated build
  system. CMake does *not* generate such a target because configure-time
  scripts and commands can arbitrarily create files outside the set of outputs
  tracked by CMake. Instead, for a fresh build, one should configure into a new
  directory outside the source tree.

``install``
  Runs the install step for the directory when the project has install rules.
  Builds ``all`` first by default, unless
  :variable:`CMAKE_SKIP_INSTALL_ALL_DEPENDENCY` is enabled.

  One can also use the :envvar:`DESTDIR` environment variable to install to an
  absolute staging directory.

``install/local``
  Runs the install rules for the current directory only, skipping its
  subdirectories. Available when the ``install`` target exists.

``install/strip``
  Runs the install step for the directory with binary stripping enabled.
  Available when the ``install`` target exists and :variable:`CMAKE_STRIP`
  is set.

``test``
  Runs :manual:`ctest(1)` for the directory when testing is enabled. Does not
  build ``all`` first by default, unless
  :variable:`CMAKE_SKIP_TEST_ALL_DEPENDENCY` is disabled.

``package``
  Runs :manual:`cpack(1)` to generate binary packages. See the
  :ref:`packaging targets` section of the :module:`CPack` module for more
  details.

``package_source``
  Runs :manual:`cpack(1)` to generate source packages. See the
  :ref:`packaging targets` section of the :module:`CPack` module for more
  details.

``install_prep/<component>``

  .. versionadded:: 4.5

    Created if the project has install rules, unless the
    :variable:`CMAKE_SKIP_INSTALL_PREP_TARGETS` or
    :variable:`CMAKE_SKIP_INSTALL_RULES` variable is enabled. Builds all known
    build dependencies for the named install component. Components whose
    names cannot be represented safely are excluded. See
    :ref:`Install Preparation Targets` and :ref:`Target Names`.

``install_prep/all``

  .. versionadded:: 4.5

    Created if the project has install rules, unless the
    :variable:`CMAKE_SKIP_INSTALL_PREP_TARGETS` or
    :variable:`CMAKE_SKIP_INSTALL_RULES` variable is enabled. Builds all known
    build dependencies for an installation that does not select a component.
    See :ref:`Install Preparation Targets`.

``test_prep/<test-name>``

  .. versionadded:: 4.5

    Created unless the :variable:`CMAKE_SKIP_TEST_PREP_TARGETS` variable is
    enabled. Builds all known build dependencies for the named test, including
    the executable target invoked by the test, targets referenced by generator
    expressions in the test command, and explicit ``BUILD_DEPENDS`` entries.
    A ``BUILD_DEPENDS`` file is built by building the target whose build
    produces it.

    Tests with names that are not valid target names, and tests whose names
    contain a ``:`` character, are excluded. If multiple tests in different
    directories share the same name, their dependencies are merged into one
    ``test_prep/<test-name>`` target. See the :manual:`cmake-buildsystem(7)`
    manual for more details on :ref:`Target Names`.

    Individual ``test_prep/<test-name>`` targets are not created for tests
    discovered at test time, because their names are not known during
    generation.

``test_prep/all``

  .. versionadded:: 4.5

    Created unless the :variable:`CMAKE_SKIP_TEST_PREP_TARGETS` variable is
    enabled. Depends on every generated ``test_prep/<test-name>`` target. Also
    builds dependencies recorded by the :prop_dir:`CMAKE_TEST_BUILD_DEPENDS`
    directory property.
