find_package-interrupts
-----------------------

* The :variable:`CMAKE_FIND_PACKAGE_SEARCH_INTERRUPTS` variable was added
  to tell the :command:`find_package` command to stop searching, rather than
  continue to other locations, when it finds a package that cannot be used
  because of an error, such as a malformed |CPS| file.

.. |CPS| replace:: Common Package Specification
