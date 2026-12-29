add_test(NAME imported_virtual_bindings COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py"
    --plain $<TARGET_FILE:priority_plain> --native $<TARGET_FILE:compat_priority>)
set_tests_properties(imported_virtual_bindings PROPERTIES TIMEOUT 900)
