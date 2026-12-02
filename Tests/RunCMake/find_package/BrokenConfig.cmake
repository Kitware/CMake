if(TARGET Broken::Broken)
  message(SEND_ERROR "Package configuration was read twice!")
else()
  add_library(Broken::Broken IMPORTED INTERFACE)
endif()

set(Broken_FOUND FALSE)
