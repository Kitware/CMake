swift-num-threads
-----------------

* Swift targets built with the :ref:`Ninja Generators` can now control the
  ``-num-threads`` and ``-j`` compiler options independently.  This makes
  ``-num-threads 0`` usable for whole-module builds.  See policy
  :policy:`CMP0238`.
