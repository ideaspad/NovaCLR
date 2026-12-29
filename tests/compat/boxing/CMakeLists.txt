add_executable(compat_boxing consumer.c)
novaclr_configure_target(compat_boxing)
target_link_libraries(compat_boxing PRIVATE novaclr)
add_test(NAME compat_boxing COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:compat_boxing>)
set_tests_properties(compat_boxing PROPERTIES TIMEOUT 360)
