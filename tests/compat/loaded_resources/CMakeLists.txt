add_executable(loaded_resources_host consumer.c)
novaclr_configure_target(loaded_resources_host)
target_link_libraries(loaded_resources_host PRIVATE novaclr)
add_test(NAME load_context_registry_resources COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:loaded_resources_host>)
set_tests_properties(load_context_registry_resources PROPERTIES TIMEOUT 420)
add_test(NAME load_context_resource_lifetime COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/lifetime.py" --native $<TARGET_FILE:priority_plain>)
set_tests_properties(load_context_resource_lifetime PROPERTIES TIMEOUT 420)
