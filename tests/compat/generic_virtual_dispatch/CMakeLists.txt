add_executable(generic_virtual_dispatch_checks checks.cpp)
novaclr_configure_target(generic_virtual_dispatch_checks)
target_include_directories(generic_virtual_dispatch_checks PRIVATE
    "${PROJECT_SOURCE_DIR}/src"
    "${PROJECT_SOURCE_DIR}/docs/contracts"
)
target_link_libraries(generic_virtual_dispatch_checks PRIVATE novaclr)
add_test(NAME compat_generic_virtual_dispatch COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py"
    --plain $<TARGET_FILE:priority_plain>
    --audit $<TARGET_FILE:bcl_audit_host>
    --checks $<TARGET_FILE:generic_virtual_dispatch_checks>)
set_tests_properties(compat_generic_virtual_dispatch PROPERTIES TIMEOUT 360)
