add_executable(monitor_test monitor_test.cpp ../../../src/threading/monitor.cpp
    ../../../src/threading/coordinator.cpp)
novaclr_configure_target(monitor_test)
target_include_directories(monitor_test PRIVATE ../../../src)
target_link_libraries(monitor_test PRIVATE Threads::Threads)
add_test(NAME monitor_differential COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:monitor_test>)
set_tests_properties(monitor_differential PROPERTIES TIMEOUT 360)
