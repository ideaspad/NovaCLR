add_executable(novaclr_calli_test consumer.c)
novaclr_configure_target(novaclr_calli_test)
target_link_libraries(novaclr_calli_test PRIVATE novaclr)
add_test(NAME typed_calli_exec COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:novaclr_calli_test>)
set_tests_properties(typed_calli_exec PROPERTIES TIMEOUT 360)
