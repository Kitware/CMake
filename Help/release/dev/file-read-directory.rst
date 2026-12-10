file-read-directory
-------------------

* The :command:`file(READ)`, :command:`file(STRINGS)`, and
  :command:`file(GENERATE)` commands now report an error when given a
  directory instead of a file.  Previously, on some platforms, they
  silently produced empty or meaningless content.
