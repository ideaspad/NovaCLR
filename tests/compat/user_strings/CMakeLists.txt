add_executable(user_string_test user_string_test.cpp)
novaclr_configure_target(user_string_test)
target_include_directories(user_string_test PRIVATE ../../../src)
target_link_libraries(user_string_test PRIVATE novaclr)
add_test(NAME managed_user_strings COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:user_string_test>)
set_tests_properties(managed_user_strings PROPERTIES TIMEOUT 300 ENVIRONMENT "Platform=AnyCPU;LIB=")
