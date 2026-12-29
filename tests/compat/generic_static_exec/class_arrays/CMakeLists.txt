add_executable(compat_class_arrays consumer.c)
novaclr_configure_target(compat_class_arrays)
target_link_libraries(compat_class_arrays PRIVATE novaclr)
add_executable(compat_class_arrays_checks checks.cpp)
novaclr_configure_target(compat_class_arrays_checks)
target_include_directories(compat_class_arrays_checks PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(compat_class_arrays_checks PRIVATE novaclr)
add_dependencies(compat_class_arrays compat_class_arrays_checks)
add_dependencies(compat_generic_static_exec compat_class_arrays)
add_test(NAME compat_class_arrays COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py"
    --native $<TARGET_FILE:compat_class_arrays>
    --checks $<TARGET_FILE:compat_class_arrays_checks>)
set_tests_properties(compat_class_arrays PROPERTIES TIMEOUT 480)
