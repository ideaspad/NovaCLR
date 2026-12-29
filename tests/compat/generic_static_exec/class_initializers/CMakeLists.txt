add_executable(compat_class_initializers consumer.c)
novaclr_configure_target(compat_class_initializers)
target_link_libraries(compat_class_initializers PRIVATE novaclr)
add_executable(compat_class_initializers_checks checks.cpp)
novaclr_configure_target(compat_class_initializers_checks)
target_include_directories(compat_class_initializers_checks PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(compat_class_initializers_checks PRIVATE novaclr)
add_dependencies(compat_class_initializers compat_class_initializers_checks)
add_dependencies(compat_generic_static_exec compat_class_initializers)
add_test(NAME compat_class_initializers COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py"
    --native $<TARGET_FILE:compat_class_initializers>
    --checks $<TARGET_FILE:compat_class_initializers_checks>)
set_tests_properties(compat_class_initializers PROPERTIES TIMEOUT 480)
