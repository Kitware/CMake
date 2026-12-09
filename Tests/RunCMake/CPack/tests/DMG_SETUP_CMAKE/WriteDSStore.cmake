if(NOT EXISTS "${CPACK_DMG_MOUNT_POINT}/.background/background.ppm")
  message(FATAL_ERROR "The background was not staged before the setup script ran.")
endif()

file(COPY_FILE "${CMAKE_CURRENT_LIST_DIR}/Layout.ds_store"
  "${CPACK_DMG_MOUNT_POINT}/.DS_Store")
