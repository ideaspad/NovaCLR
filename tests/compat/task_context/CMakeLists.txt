add_executable(task_context_test embedding.cpp ../../../src/threading/task.cpp)
novaclr_configure_target(task_context_test)
target_include_directories(task_context_test PRIVATE ../../../src)
target_link_libraries(task_context_test PRIVATE novaclr Threads::Threads)
add_test(NAME task_context_differential COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py"
    --native $<TARGET_FILE:compat_priority> --plain $<TARGET_FILE:priority_plain>
    --embedded $<TARGET_FILE:task_context_test>)
set_tests_properties(task_context_differential PROPERTIES TIMEOUT 1200)
