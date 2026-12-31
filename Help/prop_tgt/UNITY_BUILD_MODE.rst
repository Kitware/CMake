UNITY_BUILD_MODE
----------------

.. versionadded:: 3.18

CMake provides different algorithms for selecting which sources are grouped
together into a *bucket*. Selection is decided by this property,
which has the following acceptable values:

``BATCH``
  When in this mode CMake determines which files are grouped together.
  The :prop_tgt:`UNITY_BUILD_BATCH_SIZE` property controls the upper limit on
  how many sources can be combined per unity source file.

  Example usage:

  .. code-block:: cmake

    add_library(example_library
                source1.cxx
                source2.cxx
                source3.cxx
                source4.cxx)

    set_target_properties(example_library PROPERTIES
                          UNITY_BUILD_MODE BATCH
                          UNITY_BUILD_BATCH_SIZE 2
                          )

``DIRECTORY``
  .. versionadded:: 4.6

  When in this mode CMake groups source files by directory.  The
  :prop_tgt:`UNITY_BUILD_BATCH_SIZE` property controls the upper limit on
  how many sources of a directory can be combined per unity source file.
  Sources in different directories, including subdirectories, are never
  combined.

  Adding or removing a source file normally affects only the unity source
  files of its directory, while in ``BATCH`` mode it affects those of all
  the sources that follow.  In exchange, there may be more unity source files
  than in ``BATCH`` mode.

  Example usage:

  .. code-block:: cmake

    add_library(example_library
                core/source1.cxx
                core/source2.cxx
                io/source1.cxx
                io/source2.cxx)

    set_target_properties(example_library PROPERTIES
                          UNITY_BUILD_MODE DIRECTORY
                          UNITY_BUILD_BATCH_SIZE 2
                          )

  This combines the sources in ``core`` into one unity source file and the
  sources in ``io`` into another.

``GROUP``
  When in this mode each target explicitly specifies how to group
  source files. Each source file that has the same
  :prop_sf:`UNITY_GROUP` value will be grouped together. Any sources
  that don't have this property will be compiled individually. The
  :prop_tgt:`UNITY_BUILD_BATCH_SIZE` property is ignored when using
  this mode.

  Example usage:

  .. code-block:: cmake

    add_library(example_library
                source1.cxx
                source2.cxx
                source3.cxx
                source4.cxx)

    set_target_properties(example_library PROPERTIES
                          UNITY_BUILD_MODE GROUP
                          )

    set_source_files_properties(source1.cxx source2.cxx source3.cxx
                                PROPERTIES UNITY_GROUP "bucket1"
                                )
    set_source_files_properties(source4.cxx
                                PROPERTIES UNITY_GROUP "bucket2"
                                )

If no explicit ``UNITY_BUILD_MODE`` has been specified, CMake will
default to ``BATCH``.
