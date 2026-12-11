CMAKE_FIND_PACKAGE_SEARCH_INTERRUPTS
------------------------------------

.. versionadded:: 4.6

Specify whether the :command:`find_package` command stops searching when it
finds an unsuitable candidate package.

By default, when :command:`find_package` encounters a package configuration
file which is unsuitable (e.g., does not satisfy the version or component
requirements), it will continue looking for a suitable package as described by
the :ref:`search procedure`.  This variable may be set to tell CMake to instead
stop the search if the candidate was rejected for one of the reasons as
specified in the variable's value, rather than passing over the unsuitable
candidate and potentially silently accepting another package found later.

The following values are recognized:

``ERROR``
  An error was encountered while attempting to read the package configuration
  file.  For CMake-script packages, this is always fatal, so this only applies
  to |CPS|_ (CPS) packages; for example, because CMake does not understand the
  specified CPS schema version, or because the package description file
  contains errors or is malformed.

Candidates that are rejected reasons not enumerated in this variable's value,
and which are rejected before attempting to import the package, do not
interrupt the search.

If :variable:`CMAKE_FIND_PACKAGE_PREFER_CONFIG` is enabled, an interrupted
search will not fall back to Module mode.

If ``<PackageName>_DIR`` names a directory whose package configuration file
cannot be used because of a reason enumerated in the value of this variable,
:command:`find_package` will not search any other locations and the package
will be considered not found.

.. _CPS: https://cps-org.github.io/cps/
.. |CPS| replace:: Common Package Specification
