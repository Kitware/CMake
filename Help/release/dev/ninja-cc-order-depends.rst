ninja-cc-order-depends
----------------------

* The :ref:`Ninja Generators` now express the order-only dependencies of
  custom commands on the targets their targets depend on through one phony
  target per target, instead of listing every output of every such target
  on each custom command.  This makes the generated build files of
  projects with many custom commands much smaller and faster to generate
  and load.
