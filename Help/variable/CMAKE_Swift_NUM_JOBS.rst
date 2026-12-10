CMAKE_Swift_NUM_JOBS
--------------------

.. versionadded:: 4.6

Number of jobs the Swift compiler driver runs concurrently.  This variable is
used to initialize the :prop_tgt:`Swift_NUM_JOBS` property on targets as they
are created.

If this variable is not set, it defaults to the number of logical CPUs on the
host.

This variable only has effect when policy :policy:`CMP0238` is set to ``NEW``
before the creation of the target and when :policy:`CMP0157` is set to ``NEW``
prior to the first :command:`project` or :command:`enable_language` command that
enables the Swift language. It is ignored by the :generator:`Xcode` generator.
