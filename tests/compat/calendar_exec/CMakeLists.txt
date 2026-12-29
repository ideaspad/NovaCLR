add_executable(compat_calendar_exec consumer.c)
novaclr_configure_target(compat_calendar_exec)
target_link_libraries(compat_calendar_exec PRIVATE novaclr)
add_test(NAME compat_calendar_exec COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:compat_calendar_exec>)
set_tests_properties(compat_calendar_exec PROPERTIES TIMEOUT 360)
