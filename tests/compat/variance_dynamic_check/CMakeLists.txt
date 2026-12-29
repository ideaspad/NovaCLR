add_executable(variance_dynamic_checks checks.cpp)
novaclr_configure_target(variance_dynamic_checks)
add_dependencies(variance_dynamic_checks bcl_audit_host)
target_link_libraries(variance_dynamic_checks PRIVATE novaclr)
target_include_directories(variance_dynamic_checks PRIVATE "${PROJECT_SOURCE_DIR}/src" "${PROJECT_SOURCE_DIR}/docs/contracts")

add_test(NAME variance_dynamic_check COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py"
    --plain $<TARGET_FILE:priority_plain>
    --native $<TARGET_FILE:compat_priority>
    --audit $<TARGET_FILE:bcl_audit_host>
    --checks $<TARGET_FILE:variance_dynamic_checks>)
set_tests_properties(variance_dynamic_check PROPERTIES TIMEOUT 900)
