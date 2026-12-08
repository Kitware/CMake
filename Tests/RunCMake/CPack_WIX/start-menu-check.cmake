include(${RunCMake_SOURCE_DIR}/cpack-check-common.cmake)

include("${RunCMake_TEST_BINARY_DIR}/CPackConfig.cmake")
file(GLOB files_sources "${RunCMake_TEST_BINARY_DIR}/_CPack_Packages/*/WIX/files.wxs")
if(NOT files_sources)
  string(APPEND RunCMake_TEST_FAILED "WiX files.wxs was not generated.\n")
  return()
endif()
file(READ "${files_sources}" files_source)

if(CPACK_OMIT_START_MENU_UNINSTALL_SHORTCUT OR
    CPACK_WIX_PROGRAM_MENU_FOLDER STREQUAL "." OR
    NOT CPACK_PACKAGE_EXECUTABLES)
  if(files_source MATCHES [[<Shortcut Id="UNINSTALL"]])
    string(APPEND RunCMake_TEST_FAILED "Unexpected uninstaller shortcut.\n")
  endif()
elseif(NOT files_source MATCHES [[<Shortcut Id="UNINSTALL"]])
  string(APPEND RunCMake_TEST_FAILED "Missing uninstaller shortcut.\n")
endif()

foreach(shortcut IN ITEMS CM_SP_bin.app.exe CM_DSP_bin.app.exe)
  string(FIND "${files_source}" "<Shortcut Id=\"${shortcut}\"" shortcut_pos)
  if(CPACK_PACKAGE_EXECUTABLES AND shortcut_pos EQUAL -1)
    string(APPEND RunCMake_TEST_FAILED "Missing application shortcut: ${shortcut}.\n")
  elseif(NOT CPACK_PACKAGE_EXECUTABLES AND NOT shortcut_pos EQUAL -1)
    string(APPEND RunCMake_TEST_FAILED "Unexpected application shortcut: ${shortcut}.\n")
  endif()
endforeach()
