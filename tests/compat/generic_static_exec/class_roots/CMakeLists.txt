add_executable(compat_static_class_roots consumer.c)
novaclr_configure_target(compat_static_class_roots)
target_link_libraries(compat_static_class_roots PRIVATE novaclr)
add_executable(compat_static_class_checks checks.cpp)
novaclr_configure_target(compat_static_class_checks)
target_include_directories(compat_static_class_checks PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(compat_static_class_checks PRIVATE novaclr)
add_dependencies(compat_static_class_roots compat_static_class_checks)
add_dependencies(compat_generic_static_exec compat_static_class_roots)
add_test(NAME compat_static_class_roots COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py"
    --plain --native $<TARGET_FILE:compat_static_class_roots>
    --checks $<TARGET_FILE:compat_static_class_checks>)
set_tests_properties(compat_static_class_roots PROPERTIES TIMEOUT 480)
