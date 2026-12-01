ExternalProject-git-shallow-fetch-commit
----------------------------------------

* The :module:`ExternalProject` module's ``GIT_SHALLOW`` option, also used
  by the :module:`FetchContent` module, now tries to download only the
  pinned commit when ``GIT_TAG`` is a full commit hash.  This requires
  Git 2.6 or later.  Such a clone has no branches, and only the tags that
  point at the commit, until an update has to fetch them.
