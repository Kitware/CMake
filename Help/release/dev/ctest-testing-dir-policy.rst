ctest-testing-dir-policy
------------------------

* The :module:`CTest` module no longer creates a ``Testing`` directory in
  the build tree at configure time.  :manual:`ctest(1)` creates the
  directories it needs when it runs.  See policy :policy:`CMP0237`.
