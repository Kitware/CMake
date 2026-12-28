enable_language(C)

add_library(deprecated INTERFACE)
set_property(TARGET deprecated PROPERTY DEPRECATION "Deprecated")

add_library(licensed INTERFACE)
set_property(TARGET licensed PROPERTY SPDX_LICENSE "BSD-3-Clause")

# This is installed without its objects, and so exported as INTERFACE there.
add_library(licensed_object OBJECT foo.c)
set_property(TARGET licensed_object PROPERTY SPDX_LICENSE "BSD-3-Clause")

add_library(no_system INTERFACE)
set_property(TARGET no_system PROPERTY EXPORT_NO_SYSTEM 1)

add_library(imported_no_system INTERFACE)
set_property(TARGET imported_no_system PROPERTY IMPORTED_NO_SYSTEM 1)

add_library(symbolic INTERFACE SYMBOLIC)

add_library(transitive_compile INTERFACE)
set_property(TARGET transitive_compile PROPERTY
  TRANSITIVE_COMPILE_PROPERTIES "CUSTOM_A;CUSTOM_B")
set_property(TARGET transitive_compile PROPERTY INTERFACE_CUSTOM_A "a")

add_library(transitive_link INTERFACE)
set_property(TARGET transitive_link PROPERTY
  TRANSITIVE_LINK_PROPERTIES "CUSTOM_C;CUSTOM_D")
set_property(TARGET transitive_link PROPERTY INTERFACE_CUSTOM_C "c")

# Other types of libraries accept all properties in all versions of CMake.
add_library(static STATIC foo.c)
set_target_properties(static PROPERTIES
  DEPRECATION "Deprecated"
  EXPORT_NO_SYSTEM 1
  IMPORTED_NO_SYSTEM 1
  SPDX_LICENSE "BSD-3-Clause"
  TRANSITIVE_COMPILE_PROPERTIES "CUSTOM_A;CUSTOM_B"
  TRANSITIVE_LINK_PROPERTIES "CUSTOM_C;CUSTOM_D"
  )

set(targets
  deprecated
  licensed
  licensed_object
  no_system
  imported_no_system
  static
  symbolic
  transitive_compile
  transitive_link
  )
export(TARGETS ${targets} NAMESPACE build:: FILE build-config.cmake)
install(TARGETS ${targets} EXPORT install)
install(EXPORT install NAMESPACE install:: DESTINATION lib/cmake/install
  FILE install-config.cmake)
