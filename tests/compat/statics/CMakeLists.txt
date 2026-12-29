add_executable(compat_statics consumer.c)
novaclr_configure_target(compat_statics)
target_link_libraries(compat_statics PRIVATE novaclr)
add_executable(compat_initializer_limits initializer_limits.cpp)
novaclr_configure_target(compat_initializer_limits)
target_include_directories(compat_initializer_limits PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(compat_initializer_limits PRIVATE novaclr)
add_dependencies(compat_statics compat_initializer_limits)
add_test(NAME compat_statics COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:compat_statics>
    --limits $<TARGET_FILE:compat_initializer_limits>)
set_tests_properties(compat_statics PROPERTIES TIMEOUT 360)
