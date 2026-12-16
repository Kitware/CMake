Swift_NUM_THREADS
-----------------

.. versionadded:: 4.6

Number of threads the Swift compiler uses to generate code for a target built
in ``wholemodule`` mode.  This is passed to the compiler as ``-num-threads``.
A value of ``0`` makes the compiler generate the entire module together and
emit a single object file.

The property is initialized from the value of the
:variable:`CMAKE_Swift_NUM_THREADS` variable, which defaults to the number of
logical CPUs on the host.

The property has no effect on targets where the
:prop_tgt:`Swift_COMPILATION_MODE` is not ``wholemodule``. Use
:prop_tgt:`Swift_NUM_JOBS` to control parallelism for those targets.

.. note::

   This property only has effect when policy :policy:`CMP0238` is set to ``NEW``
   before the target is created and :policy:`CMP0157` is set to ``NEW`` prior to
   the first :command:`project` or :command:`enable_language` command that
   enables the Swift language. It is ignored by the :generator:`Xcode`
   generator.
