execute_process(
    COMMAND "${aotc}" "${dll}" rejected.cpp native 0600ffff
    RESULT_VARIABLE status ERROR_VARIABLE diagnostic ERROR_STRIP_TRAILING_WHITESPACE
    TIMEOUT 20)
if(NOT "${status}" STREQUAL "1" OR
   NOT "${diagnostic}" STREQUAL "missing or unsupported AOT entry" OR
   EXISTS "rejected.cpp")
    message(FATAL_ERROR "Unexpected rejection ${status}: ${diagnostic}")
endif()
