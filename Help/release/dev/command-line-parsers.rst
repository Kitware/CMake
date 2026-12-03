command-line-parsers
--------------------

* The :command:`get_filename_component` command's ``PROGRAM`` splitting
  operation on Windows hosts now parses input as Windows command-line syntax.
  See policy :policy:`CMP0236`.

* The :command:`separate_arguments` command's ``PROGRAM`` splitting operation
  now honors ``WINDOWS_COMMAND`` mode, and ``NATIVE_COMMAND`` mode on Windows.
  See policy :policy:`CMP0236`.
