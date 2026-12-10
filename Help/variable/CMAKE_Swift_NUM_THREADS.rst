CMAKE_Swift_NUM_THREADS
-----------------------

.. versionadded:: 3.15.1

Number of threads for parallel compilation for Swift targets.

This variable controls the number of parallel threads that the swift driver
creates for building targets.  If not specified, it will default to the number
of logical CPUs on the host.

.. versionchanged:: 4.6

  When policy :policy:`CMP0238` is set to ``NEW``, this variable is used to
  initialize the :prop_tgt:`Swift_NUM_THREADS` property on targets as they are
  created.  The property controls the number of code generation threads used to
  build modules in ``wholemodule`` compilation mode, and does not affect the
  number of jobs used for other compilation modes.  Use
  :variable:`CMAKE_Swift_NUM_JOBS` to set the parallel job count in other
  compilation modes.

  When the policy is not ``NEW``, this variable sets both the number of jobs
  and the number of threads.
