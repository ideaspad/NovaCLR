add_executable(compat_tail_exec consumer.c)
novaclr_configure_target(compat_tail_exec)
target_link_libraries(compat_tail_exec PRIVATE novaclr)
add_test(NAME compat_tail_exec COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:compat_tail_exec>)
set_tests_properties(compat_tail_exec PROPERTIES TIMEOUT 360)
