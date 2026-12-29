add_executable(compat_instances consumer.c)
novaclr_configure_target(compat_instances)
target_link_libraries(compat_instances PRIVATE novaclr)
add_test(NAME compat_instances COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:compat_instances>)
set_tests_properties(compat_instances PROPERTIES TIMEOUT 360)
