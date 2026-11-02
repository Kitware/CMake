# Reuse the failed build tree with normal detection.  A fatal failure must
# not cache a successful compiler selection or prevent a subsequent configure.
enable_language(C CXX)
get_property(languages GLOBAL PROPERTY ENABLED_LANGUAGES)
if(NOT "C" IN_LIST languages OR NOT "CXX" IN_LIST languages)
  message(FATAL_ERROR "Recovered languages missing: ${languages}")
endif()
