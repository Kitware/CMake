Generate Interoperability Headers
---------------------------------

* The :command:`target_sources` command gained a ``GENERATE_INTEROP_HEADER``
  mode to generate C/C++ interoperability headers for other languages.
  It is currently implemented for the ``Swift`` language with
  :ref:`Ninja Generators` and the :generator:`Xcode` generator.
