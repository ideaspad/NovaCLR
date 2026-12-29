add_executable(compat_module_cycles consumer.c)
novaclr_configure_target(compat_module_cycles)
target_link_libraries(compat_module_cycles PRIVATE novaclr)
add_executable(compat_module_cycles_checks checks.cpp)
novaclr_configure_target(compat_module_cycles_checks)
target_include_directories(compat_module_cycles_checks PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(compat_module_cycles_checks PRIVATE novaclr)
add_dependencies(compat_module_cycles compat_module_cycles_checks)
add_dependencies(compat_generic_static_exec compat_module_cycles)
add_test(NAME compat_module_cycles COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py"
    --native $<TARGET_FILE:compat_module_cycles>
    --checks $<TARGET_FILE:compat_module_cycles_checks>)
set_tests_properties(compat_module_cycles PROPERTIES TIMEOUT 900)
