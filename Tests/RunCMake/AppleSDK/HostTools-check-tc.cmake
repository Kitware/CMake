# Included by the try_compile project in HostTools.cmake.
foreach(var IN ITEMS
    OSX_DEVELOPER_ROOT
    _CMAKE_APPLE_ARCHS_DEFAULT
    CMAKE_SYSTEM_PREFIX_PATH
    CMAKE_SYSTEM_FRAMEWORK_PATH
    )
  if(NOT "${${var}}" STREQUAL "${parent_${var}}")
    message(FATAL_ERROR "${var} in try_compile is\n  '${${var}}'\n"
      "but in the parent project it is\n  '${parent_${var}}'")
  endif()
endforeach()
if(NOT "${HostTools_FAKE}/brew" IN_LIST CMAKE_SYSTEM_PREFIX_PATH)
  message(FATAL_ERROR "CMAKE_SYSTEM_PREFIX_PATH does not contain the brew "
    "prefix:\n  '${CMAKE_SYSTEM_PREFIX_PATH}'")
endif()
set(frameworks "${HostTools_FAKE}/dev/Library/Frameworks")
if(NOT "${frameworks}" IN_LIST CMAKE_SYSTEM_FRAMEWORK_PATH)
  message(FATAL_ERROR "CMAKE_SYSTEM_FRAMEWORK_PATH does not contain the "
    "xcode-select frameworks:\n  '${CMAKE_SYSTEM_FRAMEWORK_PATH}'")
endif()
