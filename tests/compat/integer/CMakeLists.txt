add_executable(compat_integer consumer.c)
novaclr_configure_target(compat_integer)
target_link_libraries(compat_integer PRIVATE novaclr)
add_test(NAME compat_integer COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:compat_integer>)
set_tests_properties(compat_integer PROPERTIES TIMEOUT 360)
