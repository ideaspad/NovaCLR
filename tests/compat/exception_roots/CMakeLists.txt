add_executable(exception_root_workers workers.cpp)
target_include_directories(exception_root_workers PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(exception_root_workers PRIVATE novaclr Threads::Threads)
novaclr_configure_target(exception_root_workers)

# The regression verifies actual nested collection points on the managed event stream.
add_dependencies(exception_root_workers bcl_audit_host)
add_test(NAME compat_exception_roots COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py"
    --plain $<TARGET_FILE:priority_plain> --audit $<TARGET_FILE:bcl_audit_host>
    --workers $<TARGET_FILE:exception_root_workers>)
set_tests_properties(compat_exception_roots PROPERTIES TIMEOUT 600)
