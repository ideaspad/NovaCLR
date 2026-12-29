add_executable(compat_boxed_dispatch ../struct_exec/consumer.c)
novaclr_configure_target(compat_boxed_dispatch)
target_link_libraries(compat_boxed_dispatch PRIVATE novaclr)
add_test(NAME compat_boxed_dispatch COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:compat_boxed_dispatch>)
set_tests_properties(compat_boxed_dispatch PROPERTIES TIMEOUT 360)
