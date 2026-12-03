ExternalProject-git-tag-commit-hash
-----------------------------------

* The :module:`ExternalProject` module's ``GIT_TAG`` option, also used by the
  :module:`FetchContent` module, now treats any value that looks like a full
  commit hash, which is a string of exactly 40 or 64 hexadecimal digits, as a
  commit ID.  Previously, a branch of the repository whose name is that hash
  could be checked out instead of the commit.  A branch or tag with such a
  name can be specified by a longer name, such as ``origin/<name>`` or
  ``refs/tags/<name>``.
