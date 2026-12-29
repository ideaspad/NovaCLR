file(STRINGS "${selected}" tokens)
list(LENGTH tokens count)
# All 50 wrappers remain in the oracle. Twelve require an external image.
if(NOT count EQUAL 38)
    message(FATAL_ERROR "Unexpected single-image AOT entry count: ${count}")
endif()
execute_process(COMMAND "${compiler}" "${dll}" "${generated}" native ${tokens}
    COMMAND_ERROR_IS_FATAL ANY)
