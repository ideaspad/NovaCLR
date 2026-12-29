add_executable(monitor_exit_test monitor_exit_test.cpp)
novaclr_configure_target(monitor_exit_test)
target_include_directories(monitor_exit_test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(monitor_exit_test PRIVATE novaclr Threads::Threads)
add_test(NAME monitor_exit_differential COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:monitor_exit_test>)
set_tests_properties(monitor_exit_differential PROPERTIES TIMEOUT 1200)
