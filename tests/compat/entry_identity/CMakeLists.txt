add_test(NAME loading_entry_identity COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:priority_plain>)
set_tests_properties(loading_entry_identity PROPERTIES TIMEOUT 360)
