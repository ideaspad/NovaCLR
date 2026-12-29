add_executable(compat_vectors consumer.c)
novaclr_configure_target(compat_vectors)
target_link_libraries(compat_vectors PRIVATE novaclr)
add_test(NAME compat_vectors COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:compat_vectors>)
set_tests_properties(compat_vectors PROPERTIES TIMEOUT 360)
