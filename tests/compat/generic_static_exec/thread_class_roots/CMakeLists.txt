add_executable(compat_thread_class_roots checks.cpp)
novaclr_configure_target(compat_thread_class_roots)
target_include_directories(compat_thread_class_roots PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(compat_thread_class_roots PRIVATE novaclr Threads::Threads)
add_test(NAME compat_thread_class_roots COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py"
    --native $<TARGET_FILE:compat_thread_class_roots>
    --plain $<TARGET_FILE:priority_plain>
    --audit $<TARGET_FILE:bcl_audit_host>)
set_tests_properties(compat_thread_class_roots PROPERTIES TIMEOUT 360)
