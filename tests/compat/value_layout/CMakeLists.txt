add_executable(value_layout_test value_layout_test.cpp)
novaclr_configure_target(value_layout_test)
target_include_directories(value_layout_test PRIVATE ../../../src)
target_link_libraries(value_layout_test PRIVATE novaclr)
add_executable(value_array_calls_test array_calls_test.cpp)
novaclr_configure_target(value_array_calls_test)
target_link_libraries(value_array_calls_test PRIVATE novaclr)
add_dependencies(value_layout_test value_array_calls_test)
add_test(NAME managed_value_layout COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:value_layout_test>
    --calls $<TARGET_FILE:value_array_calls_test>)
set_tests_properties(managed_value_layout PROPERTIES TIMEOUT 300 ENVIRONMENT "Platform=AnyCPU;LIB=")
