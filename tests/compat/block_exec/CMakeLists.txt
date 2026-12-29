add_executable(compat_block_exec consumer.c)
novaclr_configure_target(compat_block_exec)
target_link_libraries(compat_block_exec PRIVATE novaclr)
add_test(NAME compat_block_exec COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:compat_block_exec>)
set_tests_properties(compat_block_exec PROPERTIES TIMEOUT 360)
