Ninja
-----

Generates a ``build.ninja`` file into the build tree.

Built-In Targets
^^^^^^^^^^^^^^^^

The install targets below are also available with
:generator:`Ninja Multi-Config`.

``all``

  Depends on all targets required by the project, except those with
  :prop_tgt:`EXCLUDE_FROM_ALL` set to true.

``install``

  Runs the install step when the project has install rules. Builds ``all``
  first by default, unless :variable:`CMAKE_SKIP_INSTALL_ALL_DEPENDENCY` is
  enabled.

``install/local``

  Runs the install rules for the top-level directory only, skipping its
  subdirectories. Available when the ``install`` target exists.

``install/strip``

  .. versionadded:: 3.7

    Runs the install step with binary stripping enabled. Available when the
    ``install`` target exists and :variable:`CMAKE_STRIP` is set.

``install/parallel``

  .. versionadded:: 3.30

    Created only if the :prop_gbl:`INSTALL_PARALLEL` global property is ``ON``.
    Runs the install step for each subdirectory independently and in parallel.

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

``package``
  Runs :manual:`cpack(1)` to generate binary packages. See the
  :ref:`packaging targets` section of the :module:`CPack` module for more
  details.

``package_source``
  Runs :manual:`cpack(1)` to generate source packages. See the
  :ref:`packaging targets` section of the :module:`CPack` module for more
  details.

``test``
  Runs :manual:`ctest(1)` when testing is enabled. Does not build ``all`` first
  by default, unless :variable:`CMAKE_SKIP_TEST_ALL_DEPENDENCY` is disabled.

``test_prep/<test-name>``

  .. versionadded:: 4.4

    Created unless the :variable:`CMAKE_SKIP_TEST_PREP_TARGETS` variable is
    enabled. Builds all known build dependencies for the named test, including
    the executable target invoked by the test, targets referenced by generator
    expressions in the test command, and explicit ``BUILD_DEPENDS`` entries.

    Tests with names that are not valid target names are excluded. If multiple
    tests in different directories share the same name, their dependencies are
    merged into one ``test_prep/<test-name>`` target. See the
    :manual:`cmake-buildsystem(7)` manual for more details on
    :ref:`Target Names`.

    Individual ``test_prep/<test-name>`` targets are not created for tests
    discovered at test time, because their names are not known during
    generation.

  .. versionchanged:: 4.5

    These targets are created by default. In CMake 4.4, they were created only
    if the :variable:`CMAKE_TEST_BUILD_DEPENDS` variable was enabled.

``test_prep/all``

  .. versionadded:: 4.4

    Created unless the :variable:`CMAKE_SKIP_TEST_PREP_TARGETS` variable is
    enabled. Depends on every generated ``test_prep/<test-name>`` target. Also
    builds dependencies recorded by the :prop_dir:`CMAKE_TEST_BUILD_DEPENDS`
    directory property.

  .. versionchanged:: 4.5

    This target is created by default. In CMake 4.4, it was created only if
    the :variable:`CMAKE_TEST_BUILD_DEPENDS` variable was enabled.

For each subdirectory ``sub/dir`` of the project, additional targets
are generated:

``sub/dir/all``

  .. versionadded:: 3.6

    Depends on all targets required by the subdirectory.

``sub/dir/install``

  .. versionadded:: 3.7

    Runs the install step for the subdirectory when the project has install
    rules.

``sub/dir/install/local``

  .. versionadded:: 3.7

    Runs the install rules for ``sub/dir`` only, skipping its subdirectories.
    Available when ``sub/dir/install`` exists.

``sub/dir/install/strip``

  .. versionadded:: 3.7

    Runs the install step for the subdirectory with binary stripping enabled.
    Available when ``sub/dir/install`` exists and :variable:`CMAKE_STRIP` is
    set.

``sub/dir/test``

  .. versionadded:: 3.7

    Runs :manual:`ctest(1)` for the subdirectory when testing is enabled.

``sub/dir/package``

  .. versionadded:: 3.7

    Runs :manual:`cpack(1)` to generate binary packages in the subdirectory, if
    any. See the :ref:`packaging targets` section of the :module:`CPack` module
    for more details.

``sub/dir/package_source``

  .. versionadded:: 3.7

    Runs :manual:`cpack(1)` to generate source packages in the subdirectory, if
    any. See the :ref:`packaging targets` section of the :module:`CPack` module
    for more details.

Fortran Support
^^^^^^^^^^^^^^^

.. versionadded:: 3.7

The ``Ninja`` generator conditionally supports Fortran when the ``ninja``
tool is at least version 1.10 (which has the required features).

Swift Support
^^^^^^^^^^^^^

.. versionadded:: 3.15

When using the ``Ninja`` generator, one may enable the ``Swift`` language with
the :command:`enable_language` command or the :command:`project` command.
It is also supported using the :generator:`Ninja Multi-Config` generator since
it was added in CMake 3.17.

See Also
^^^^^^^^

.. versionadded:: 3.17
  The :generator:`Ninja Multi-Config` generator is similar to the ``Ninja``
  generator, but generates multiple configurations at once.
