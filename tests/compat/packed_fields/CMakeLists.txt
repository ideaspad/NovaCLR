add_test(NAME packed_value_fields COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:priority_plain>)
set_tests_properties(packed_value_fields PROPERTIES TIMEOUT 600)
