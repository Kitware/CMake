ctest-tests-from-file-stdin
---------------------------

* :manual:`ctest(1)` options :option:`--tests-from-file <ctest
  --tests-from-file>` and :option:`--exclude-from-file <ctest
  --exclude-from-file>` now accept ``-`` as the file name to read the list
  of test names from standard input.  Standard input may be used with at
  most one of these options.  The :command:`ctest_test` command's
  ``INCLUDE_FROM_FILE`` and ``EXCLUDE_FROM_FILE`` options are unchanged and
  treat ``-`` as a literal file name.
