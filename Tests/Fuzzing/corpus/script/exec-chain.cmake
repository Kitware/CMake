execute_process(COMMAND /bin/echo hello OUTPUT_VARIABLE out RESULT_VARIABLE res TIMEOUT 10)
execute_process(COMMAND /bin/echo world OUTPUT_QUIET ERROR_QUIET TIMEOUT 10)
message(STATUS "out=${out} res=${res}")
