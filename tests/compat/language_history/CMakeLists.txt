add_test(NAME csharp_language_history COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" "$<TARGET_FILE:language_host>"
    "${CMAKE_CURRENT_BINARY_DIR}/runs" --new-run)
set_tests_properties(csharp_language_history PROPERTIES TIMEOUT 600)
add_test(NAME csharp_history_checks COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/test_history.py")
set_tests_properties(csharp_history_checks PROPERTIES TIMEOUT 30)

add_test(NAME csharp_early_history COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/early/verify_early.py"
    --native $<TARGET_FILE:compat_priority> --plain $<TARGET_FILE:priority_plain>
    --output "${CMAKE_CURRENT_BINARY_DIR}/runs" --new-run)
set_tests_properties(csharp_early_history PROPERTIES TIMEOUT 720)

add_test(NAME csharp_member_history COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/members/verify_members.py" "$<TARGET_FILE:language_host>"
    "${CMAKE_CURRENT_BINARY_DIR}/runs" --new-run)
set_tests_properties(csharp_member_history PROPERTIES TIMEOUT 600)

add_test(NAME csharp_managed_pointers COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/pointers/verify_pointers.py" "$<TARGET_FILE:language_host>"
    "${CMAKE_CURRENT_BINARY_DIR}/runs" --new-run)
set_tests_properties(csharp_managed_pointers PROPERTIES TIMEOUT 600)
