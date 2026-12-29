add_executable(compat_typed_strings consumer.c)
novaclr_configure_target(compat_typed_strings)
target_link_libraries(compat_typed_strings PRIVATE novaclr)
add_test(NAME compat_typed_strings COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:compat_typed_strings>)
set_tests_properties(compat_typed_strings PROPERTIES TIMEOUT 360)
