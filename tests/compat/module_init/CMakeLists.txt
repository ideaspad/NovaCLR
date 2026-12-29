add_executable(compat_module_init consumer.c)
novaclr_configure_target(compat_module_init)
target_link_libraries(compat_module_init PRIVATE novaclr)
add_test(NAME compat_module_init COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:compat_module_init>)
set_tests_properties(compat_module_init PROPERTIES TIMEOUT 480)
