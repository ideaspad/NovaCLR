add_executable(typed_negative_host host.c)
novaclr_configure_target(typed_negative_host)
target_link_libraries(typed_negative_host PRIVATE novaclr)
add_test(NAME typed_negative COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" "$<TARGET_FILE:typed_negative_host>")
set_tests_properties(typed_negative PROPERTIES TIMEOUT 240)
