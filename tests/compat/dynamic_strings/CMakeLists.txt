add_executable(dynamic_string_pool_test pool_test.cpp)
novaclr_configure_target(dynamic_string_pool_test)
target_include_directories(dynamic_string_pool_test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(dynamic_string_pool_test PRIVATE novaclr)
add_test(NAME dynamic_string_pool_test COMMAND dynamic_string_pool_test)

add_executable(compat_dynamic_strings consumer.c)
novaclr_configure_target(compat_dynamic_strings)
target_link_libraries(compat_dynamic_strings PRIVATE novaclr)
add_test(NAME compat_dynamic_strings COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:compat_dynamic_strings>)
set_tests_properties(compat_dynamic_strings PROPERTIES TIMEOUT 360)
