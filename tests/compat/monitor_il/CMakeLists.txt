add_executable(monitor_il_test monitor_il_test.cpp)
novaclr_configure_target(monitor_il_test)
target_include_directories(monitor_il_test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(monitor_il_test PRIVATE novaclr Threads::Threads)
add_dependencies(monitor_il_test priority_plain)
add_test(NAME monitor_il_differential COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:monitor_il_test>
    --ordinary $<TARGET_FILE:priority_plain>)
set_tests_properties(monitor_il_differential PROPERTIES TIMEOUT 1200)
