unity-skip-singleton
--------------------

* The :prop_tgt:`UNITY_BUILD` target property no longer generates a unity
  source for a batch or group containing only a single source file.  Such
  sources are compiled directly instead.  This does not apply when
  :prop_tgt:`UNITY_BUILD_CODE_BEFORE_INCLUDE`,
  :prop_tgt:`UNITY_BUILD_CODE_AFTER_INCLUDE`, or
  :prop_tgt:`UNITY_BUILD_UNIQUE_ID` is set.
