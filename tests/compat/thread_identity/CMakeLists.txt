add_executable(thread_identity_test thread_identity_test.cpp ../../../src/threading/task.cpp)
novaclr_configure_target(thread_identity_test)
target_include_directories(thread_identity_test PRIVATE ../../../src)
target_link_libraries(thread_identity_test PRIVATE novaclr Threads::Threads)
add_test(NAME thread_identity_differential COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:thread_identity_test>)
set_tests_properties(thread_identity_differential PROPERTIES TIMEOUT 720)
