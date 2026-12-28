set(CMAKE_VERSION ${version})
find_package(${package} REQUIRED CONFIG NO_DEFAULT_PATH)

# Check for the exported value, except on an INTERFACE library in versions of
# CMake older than that in which it accepts the property.
function(check_property target property since exported default)
  get_property(actual TARGET ${package}::${target} PROPERTY ${property})
  get_property(type TARGET ${package}::${target} PROPERTY TYPE)
  if(type STREQUAL "INTERFACE_LIBRARY" AND version VERSION_LESS since)
    set(expected "${default}")
  else()
    set(expected "${exported}")
  endif()
  if(NOT "${actual}" STREQUAL "${expected}")
    message(SEND_ERROR
      "${package}::${target} with CMake ${version}: expected ${property} "
      "to be '${expected}' but got '${actual}'")
  endif()
endfunction()

check_property(deprecated DEPRECATION 3.17 "Deprecated" "")
check_property(licensed SPDX_LICENSE 3.19 "BSD-3-Clause" "")
check_property(licensed_object SPDX_LICENSE 3.19 "BSD-3-Clause" "")
check_property(no_system SYSTEM 3.19 "0" "ON")
check_property(imported_no_system IMPORTED_NO_SYSTEM 3.19 "1" "")
check_property(transitive_compile TRANSITIVE_COMPILE_PROPERTIES 3.19
  "CUSTOM_A;CUSTOM_B" "")
check_property(transitive_link TRANSITIVE_LINK_PROPERTIES 3.19
  "CUSTOM_C;CUSTOM_D" "")

check_property(static DEPRECATION 3.17 "Deprecated" "")
check_property(static SPDX_LICENSE 3.19 "BSD-3-Clause" "")
check_property(static SYSTEM 3.19 "0" "ON")
check_property(static IMPORTED_NO_SYSTEM 3.19 "1" "")
check_property(static TRANSITIVE_COMPILE_PROPERTIES 3.19
  "CUSTOM_A;CUSTOM_B" "")
check_property(static TRANSITIVE_LINK_PROPERTIES 3.19
  "CUSTOM_C;CUSTOM_D" "")

# Properties accepted by all versions of CMake are always exported.
check_property(transitive_compile INTERFACE_CUSTOM_A 3.0 "a" "")
check_property(transitive_link INTERFACE_CUSTOM_C 3.0 "c" "")
