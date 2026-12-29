add_executable(compat_native_indirect frames.cpp)
novaclr_configure_target(compat_native_indirect)
target_include_directories(compat_native_indirect PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(compat_native_indirect PRIVATE novaclr Threads::Threads)
add_dependencies(compat_native_indirect priority_plain)

add_test(NAME compat_native_indirect COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native "$<TARGET_FILE:priority_plain>"
    --verifier "$<TARGET_FILE:compat_native_indirect>")
set_tests_properties(compat_native_indirect PROPERTIES TIMEOUT 360)
