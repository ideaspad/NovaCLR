add_test(NAME imported_closed_generic_derived COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --plain $<TARGET_FILE:priority_plain>)
set_tests_properties(imported_closed_generic_derived PROPERTIES TIMEOUT 600)
