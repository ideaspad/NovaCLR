add_test(NAME task_flow_differential COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py"
    --native $<TARGET_FILE:compat_priority> --plain $<TARGET_FILE:priority_plain>)
set_tests_properties(task_flow_differential PROPERTIES TIMEOUT 1200)
