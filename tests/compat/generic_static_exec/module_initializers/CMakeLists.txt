add_executable(compat_module_initializers consumer.c)
novaclr_configure_target(compat_module_initializers)
target_link_libraries(compat_module_initializers PRIVATE novaclr)
add_executable(compat_module_initializers_checks checks.cpp)
novaclr_configure_target(compat_module_initializers_checks)
target_include_directories(compat_module_initializers_checks PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(compat_module_initializers_checks PRIVATE novaclr)
add_dependencies(compat_module_initializers compat_module_initializers_checks)
add_dependencies(compat_generic_static_exec compat_module_initializers)
add_test(NAME compat_module_initializers COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py"
    --native $<TARGET_FILE:compat_module_initializers>
    --checks $<TARGET_FILE:compat_module_initializers_checks>)
set_tests_properties(compat_module_initializers PROPERTIES TIMEOUT 900)
