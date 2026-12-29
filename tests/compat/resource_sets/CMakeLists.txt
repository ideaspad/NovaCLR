add_test(NAME load_context_resource_sets COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/check.py" --native $<TARGET_FILE:priority_plain>)
set_tests_properties(load_context_resource_sets PROPERTIES TIMEOUT 420)
