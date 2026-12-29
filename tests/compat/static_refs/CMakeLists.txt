add_executable(compat_static_refs consumer.c)
novaclr_configure_target(compat_static_refs)
target_link_libraries(compat_static_refs PRIVATE novaclr)
add_test(NAME compat_static_refs COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:compat_static_refs>)
set_tests_properties(compat_static_refs PROPERTIES TIMEOUT 420)

add_executable(compat_static_box_copy box_copy_consumer.c)
novaclr_configure_target(compat_static_box_copy)
target_link_libraries(compat_static_box_copy PRIVATE novaclr)
