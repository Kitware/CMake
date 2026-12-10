include(RunCPack) # Uses sample projects from `../RunCPack/*`

set(env_PATH "$ENV{PATH}")

set(RunCPack_GENERATORS WIX)
set(RunCPack_GLOB *.msi)
set(RunCPack_VERIFY powershell -ExecutionPolicy Bypass -File ${CMAKE_CURRENT_LIST_DIR}/print-msi.ps1)

# Support non-interactive sessions (like CI).
if(NOT CMake_TEST_CPACK_WIX_VALIDATE)
  set(RunCMake_TEST_OPTIONS -DCPACK_WIX_LIGHT_EXTRA_FLAGS=-sval)
endif()

function(run_cpack_wix v)
  list(APPEND RunCMake_TEST_OPTIONS -DCPACK_WIX_VERSION=${v})
  run_cpack(${v}-AppWiX SAMPLE AppWiX BUILD)
endfunction()

function(run_cpack_wix_scope v scope)
  list(APPEND RunCMake_TEST_OPTIONS -DCPACK_WIX_VERSION=${v} -DCPACK_WIX_INSTALL_SCOPE=${scope})
  run_cpack(${v}-AppWiX-${scope} SAMPLE AppWiX BUILD)
endfunction()

function(run_cpack_wix_start_menu v case)
  set(case "${v}-StartMenu-${case}")
  set(RunCMake_TEST_OPTIONS -DCPACK_WIX_VERSION=${v} ${ARGN})
  run_cpack(${case} SAMPLE StartMenuShortcuts NO_CPACK NO_VERIFY)

  set(RunCMake_TEST_BINARY_DIR "${RunCMake_BINARY_DIR}/${case}-build")
  set(RunCMake_TEST_NO_CLEAN 1)
  set(RunCMake-check-file "start-menu-check.cmake")
  run_cmake_command(${case}-cpack-WIX "${CMAKE_CPACK_COMMAND}" -G WIX)
endfunction()

function(run_cpack_wix_start_menus v)
  run_cpack_wix_start_menu(${v} default)
  run_cpack_wix_start_menu(${v} OFF -DCPACK_OMIT_START_MENU_UNINSTALL_SHORTCUT=OFF)
  run_cpack_wix_start_menu(${v} ON -DCPACK_OMIT_START_MENU_UNINSTALL_SHORTCUT=ON)
  run_cpack_wix_start_menu(${v} root
    -DCPACK_WIX_PROGRAM_MENU_FOLDER=.
    -DCPACK_OMIT_START_MENU_UNINSTALL_SHORTCUT=OFF)
  run_cpack_wix_start_menu(${v} no-shortcuts
    -DCPACK_PACKAGE_EXECUTABLES=
    -DCPACK_OMIT_START_MENU_UNINSTALL_SHORTCUT=OFF)
endfunction()

if(CMake_TEST_CPACK_WIX3)
  set(ENV{PATH} "${CMake_TEST_CPACK_WIX3};${env_PATH}")
  run_cpack_wix(3)
  run_cpack_wix_scope(3 perUser)
  run_cpack_wix_scope(3 perUserOrMachine)
  run_cpack_wix_start_menus(3)
endif()

if(CMake_TEST_CPACK_WIX4)
  set(ENV{PATH} "${CMake_TEST_CPACK_WIX4};${env_PATH}")
  set(ENV{WIX_EXTENSIONS} "${CMake_TEST_CPACK_WIX4}")
  run_cpack_wix(4)
  run_cpack_wix_scope(4 perUser)
  run_cpack_wix_scope(4 perUserOrMachine)
  run_cpack_wix_start_menus(4)
  unset(ENV{WIX_EXTENSIONS})
endif()

block()
  list(APPEND RunCMake_TEST_OPTIONS -DCPACK_WIX_INSTALL_SCOPE=perUserOrMachine -DCPACK_WIX_ROOT_FOLDER_ID=LocalAppDataFolder)
  run_cpack(AppWiX-perUserOrMachine-ProfileRoot SAMPLE AppWiX NO_VERIFY)
endblock()
