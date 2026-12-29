add_executable(compat_native_direction frames.cpp)
novaclr_configure_target(compat_native_direction)
target_include_directories(compat_native_direction PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(compat_native_direction PRIVATE novaclr Threads::Threads)
add_dependencies(compat_native_direction priority_plain)

add_test(NAME compat_native_direction COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native "$<TARGET_FILE:priority_plain>"
    --verifier "$<TARGET_FILE:compat_native_direction>")
set_tests_properties(compat_native_direction PROPERTIES TIMEOUT 360)
