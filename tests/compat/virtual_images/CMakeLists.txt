add_test(NAME imported_virtual_slots COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:priority_plain>)
set_tests_properties(imported_virtual_slots PROPERTIES TIMEOUT 900)
