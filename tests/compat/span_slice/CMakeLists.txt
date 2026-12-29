add_executable(compat_span_slice consumer.c)
novaclr_configure_target(compat_span_slice)
target_link_libraries(compat_span_slice PRIVATE novaclr)
add_test(NAME compat_span_slice COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:compat_span_slice>)
set_tests_properties(compat_span_slice PROPERTIES TIMEOUT 360)
