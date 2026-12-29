add_executable(monitor_taken_test monitor_taken_test.cpp)
novaclr_configure_target(monitor_taken_test)
target_include_directories(monitor_taken_test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(monitor_taken_test PRIVATE novaclr Threads::Threads)
add_test(NAME monitor_taken_differential COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:monitor_taken_test>)
set_tests_properties(monitor_taken_differential PROPERTIES TIMEOUT 1200)
