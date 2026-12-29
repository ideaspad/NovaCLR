add_executable(compat_module_chain_checks checks.cpp)
novaclr_configure_target(compat_module_chain_checks)
target_include_directories(compat_module_chain_checks PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(compat_module_chain_checks PRIVATE novaclr)
add_dependencies(compat_module_chain_checks priority_plain)
add_dependencies(compat_generic_static_exec compat_module_chain_checks)
add_test(NAME compat_module_chain COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py"
    --output "${CMAKE_CURRENT_BINARY_DIR}/samples/$<CONFIG>"
    --native $<TARGET_FILE:priority_plain> --checks $<TARGET_FILE:compat_module_chain_checks>)
set_tests_properties(compat_module_chain PROPERTIES TIMEOUT 900)
