add_executable(compat_third_value_initializers checks.cpp)
novaclr_configure_target(compat_third_value_initializers)
target_include_directories(compat_third_value_initializers PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(compat_third_value_initializers PRIVATE novaclr Threads::Threads)
add_test(NAME compat_third_value_initializers COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:compat_third_value_initializers>)
set_tests_properties(compat_third_value_initializers PROPERTIES TIMEOUT 420)
