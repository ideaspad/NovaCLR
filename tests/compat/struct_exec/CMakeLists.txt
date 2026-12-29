add_executable(compat_struct_exec consumer.c)
novaclr_configure_target(compat_struct_exec)
target_link_libraries(compat_struct_exec PRIVATE novaclr)
add_test(NAME compat_struct_exec COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:compat_struct_exec>)
set_tests_properties(compat_struct_exec PROPERTIES TIMEOUT 360)
