add_executable(compat_generic_exec consumer.c)
novaclr_configure_target(compat_generic_exec)
target_link_libraries(compat_generic_exec PRIVATE novaclr)
add_test(NAME compat_generic_exec COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:compat_generic_exec>)
set_tests_properties(compat_generic_exec PROPERTIES TIMEOUT 360)
