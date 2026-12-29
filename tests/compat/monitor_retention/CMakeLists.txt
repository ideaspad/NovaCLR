add_executable(monitor_retention_test monitor_retention_test.cpp)
novaclr_configure_target(monitor_retention_test)
target_include_directories(monitor_retention_test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(monitor_retention_test PRIVATE novaclr Threads::Threads)
add_test(NAME monitor_retention_differential COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:monitor_retention_test>)
set_tests_properties(monitor_retention_differential PROPERTIES TIMEOUT 1200)
