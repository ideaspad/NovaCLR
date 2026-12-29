# The fixture's fourth MethodDef branches at IL_0002. A missing DLL,
# broken CoreLib or arbitrary nonzero process exit must not satisfy this test.
execute_process(
    COMMAND "${refc}" "${dll}" "${corelib}" rejected.cpp Arrays Unsupported "i32(i32)"
    RESULT_VARIABLE status ERROR_VARIABLE diagnostic ERROR_STRIP_TRAILING_WHITESPACE
    TIMEOUT 60)
if(NOT "${status}" STREQUAL "5" OR
   NOT "${diagnostic}" STREQUAL "IR 100663300 IL 2: unsupported array operation" OR
   EXISTS "rejected.cpp")
    message(FATAL_ERROR "Unexpected rejection ${status}: ${diagnostic}")
endif()
message(STATUS "Verified first error: ${diagnostic}")
