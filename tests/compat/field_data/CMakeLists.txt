add_executable(field_data_test field_data_test.cpp)
novaclr_configure_target(field_data_test)
target_include_directories(field_data_test PRIVATE ../../../src)
target_link_libraries(field_data_test PRIVATE novaclr)
add_test(NAME managed_field_data COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:field_data_test>)
set_tests_properties(managed_field_data PROPERTIES TIMEOUT 300 ENVIRONMENT "Platform=AnyCPU;LIB=")
