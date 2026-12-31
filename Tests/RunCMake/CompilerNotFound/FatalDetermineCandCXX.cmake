list(PREPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}/FatalDetermine")
enable_language(C CXX)
message(FATAL_ERROR "This error should not be reached.")
