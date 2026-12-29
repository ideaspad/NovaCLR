add_executable(compat_native_ref frames.cpp)
novaclr_configure_target(compat_native_ref)
target_include_directories(compat_native_ref PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(compat_native_ref PRIVATE novaclr Threads::Threads)
add_dependencies(compat_native_ref priority_plain)

add_test(NAME compat_native_ref COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native "$<TARGET_FILE:priority_plain>"
    --verifier "$<TARGET_FILE:compat_native_ref>")
set_tests_properties(compat_native_ref PROPERTIES TIMEOUT 360)
