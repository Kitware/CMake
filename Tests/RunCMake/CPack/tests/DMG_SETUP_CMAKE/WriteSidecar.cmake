if(NOT CMAKE_CURRENT_BINARY_DIR MATCHES "/_CPack_Packages/([^/]+/)?DragNDrop$")
  message(FATAL_ERROR "Unexpected setup script working directory: ${CMAKE_CURRENT_BINARY_DIR}")
endif()

file(WRITE "${CPACK_DMG_MOUNT_POINT}/._DS_Store" "sidecar")
