add_executable(compat_sizeof_exec consumer.c)
novaclr_configure_target(compat_sizeof_exec)
target_link_libraries(compat_sizeof_exec PRIVATE novaclr)
add_test(NAME compat_sizeof_exec COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:compat_sizeof_exec>)
set_tests_properties(compat_sizeof_exec PROPERTIES TIMEOUT 360)
