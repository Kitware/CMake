Swift_NUM_JOBS
--------------

.. versionadded:: 4.6

Number of jobs the Swift compiler driver runs concurrently when building a
module.  The value passed to the compiler must be at least ``1``. A value of
``0`` is implicitly treated as ``1``.

The property is initialized from the value of the
:variable:`CMAKE_Swift_NUM_JOBS` variable, which defaults to the number of
logical CPUs on the host.

The property has no effect on targets where the
:prop_tgt:`Swift_COMPILATION_MODE` is set to ``wholemodule``. The compiler does
not run separate jobs in this mode. Use :prop_tgt:`Swift_NUM_THREADS` to control
parallelism for those targets.

.. note::

   This property only has effect when policy :policy:`CMP0238` is set to ``NEW``
   before the target is created and :policy:`CMP0157` is set to ``NEW`` prior to
   the first :command:`project` or :command:`enable_language` command that
   enables the Swift language. It is ignored by the :generator:`Xcode`
   generator.
