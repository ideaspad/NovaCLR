add_executable(compat_linq_exec consumer.c)
novaclr_configure_target(compat_linq_exec)
target_link_libraries(compat_linq_exec PRIVATE novaclr)
add_test(NAME compat_linq_exec COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:compat_linq_exec>)
set_tests_properties(compat_linq_exec PROPERTIES TIMEOUT 360)
