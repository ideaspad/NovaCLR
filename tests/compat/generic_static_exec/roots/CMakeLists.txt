add_executable(compat_generic_reference_statics consumer.c)
novaclr_configure_target(compat_generic_reference_statics)
target_link_libraries(compat_generic_reference_statics PRIVATE novaclr)
add_executable(compat_generic_reference_checks checks.cpp)
novaclr_configure_target(compat_generic_reference_checks)
target_include_directories(compat_generic_reference_checks PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(compat_generic_reference_checks PRIVATE novaclr Threads::Threads)
add_dependencies(compat_generic_reference_statics compat_generic_reference_checks)
add_dependencies(compat_generic_static_exec compat_generic_reference_statics)
add_test(NAME compat_generic_reference_statics COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py"
    --native $<TARGET_FILE:compat_generic_reference_statics>
    --checks $<TARGET_FILE:compat_generic_reference_checks>)
set_tests_properties(compat_generic_reference_statics PROPERTIES TIMEOUT 480)
