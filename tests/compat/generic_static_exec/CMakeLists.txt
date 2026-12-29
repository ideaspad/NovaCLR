add_executable(compat_generic_static_exec consumer.c)
novaclr_configure_target(compat_generic_static_exec)
target_link_libraries(compat_generic_static_exec PRIVATE novaclr)
add_executable(compat_generic_thread_statics thread_statics.cpp)
novaclr_configure_target(compat_generic_thread_statics)
target_include_directories(compat_generic_thread_statics PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(compat_generic_thread_statics PRIVATE novaclr Threads::Threads)
add_dependencies(compat_generic_static_exec compat_generic_thread_statics)
add_test(NAME compat_generic_static_exec COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:compat_generic_static_exec>
    --threads $<TARGET_FILE:compat_generic_thread_statics>)
set_tests_properties(compat_generic_static_exec PROPERTIES TIMEOUT 360)

add_executable(compat_generic_thread_vectors vectors/thread_vectors.cpp vectors/vector_owner.c)
novaclr_configure_target(compat_generic_thread_vectors)
target_include_directories(compat_generic_thread_vectors PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(compat_generic_thread_vectors PRIVATE novaclr Threads::Threads)
add_dependencies(compat_generic_static_exec compat_generic_thread_vectors)
add_test(NAME compat_generic_thread_vectors COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/vectors/verify.py" --native $<TARGET_FILE:compat_generic_thread_vectors>)
set_tests_properties(compat_generic_thread_vectors PROPERTIES TIMEOUT 420)

add_executable(compat_generic_static_imports imports/consumer.c)
novaclr_configure_target(compat_generic_static_imports)
target_link_libraries(compat_generic_static_imports PRIVATE novaclr)
add_executable(compat_generic_static_import_checks imports/checks.cpp)
novaclr_configure_target(compat_generic_static_import_checks)
target_include_directories(compat_generic_static_import_checks PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(compat_generic_static_import_checks PRIVATE novaclr Threads::Threads)
add_dependencies(compat_generic_static_exec compat_generic_static_imports compat_generic_static_import_checks)
add_test(NAME compat_generic_static_imports COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/imports/verify.py"
    --native $<TARGET_FILE:compat_generic_static_imports>
    --checks $<TARGET_FILE:compat_generic_static_import_checks>)
set_tests_properties(compat_generic_static_imports PROPERTIES TIMEOUT 300)

add_subdirectory(initializer_guards)
add_subdirectory(roots)
add_subdirectory(class_roots)
add_subdirectory(class_graph)
add_subdirectory(class_arrays)
add_subdirectory(class_initializers)
add_subdirectory(thread_class_vectors)
add_subdirectory(module_initializers)
add_subdirectory(thread_value_slots)
add_subdirectory(thread_class_roots)

add_subdirectory(module_cycles)
add_subdirectory(module_chain)
add_subdirectory(initializer_aliases)
add_subdirectory(imported_value_slots)

add_subdirectory(third_value_slots)
add_subdirectory(third_value_initializers)


add_executable(compat_readonly_literals readonly_literals/consumer.c)
novaclr_configure_target(compat_readonly_literals)
target_link_libraries(compat_readonly_literals PRIVATE novaclr)
add_dependencies(compat_generic_static_exec compat_readonly_literals)
add_test(NAME compat_readonly_literals COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/readonly_literals/verify.py"
    --native $<TARGET_FILE:compat_readonly_literals>)
set_tests_properties(compat_readonly_literals PROPERTIES TIMEOUT 300)

add_executable(compat_readonly_strings readonly_strings/consumer.c)
novaclr_configure_target(compat_readonly_strings)
target_link_libraries(compat_readonly_strings PRIVATE novaclr)
add_dependencies(compat_generic_static_exec compat_readonly_strings)
add_test(NAME compat_readonly_strings COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/readonly_strings/verify.py"
    --native $<TARGET_FILE:compat_readonly_strings>)
set_tests_properties(compat_readonly_strings PROPERTIES TIMEOUT 300)

add_executable(compat_nested_readonly nested_readonly/consumer.c)
novaclr_configure_target(compat_nested_readonly)
target_link_libraries(compat_nested_readonly PRIVATE novaclr)
add_executable(compat_nested_readonly_checks nested_readonly/checks.cpp)
novaclr_configure_target(compat_nested_readonly_checks)
target_include_directories(compat_nested_readonly_checks PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(compat_nested_readonly_checks PRIVATE novaclr)
add_dependencies(compat_generic_static_exec compat_nested_readonly compat_nested_readonly_checks)
if(TARGET priority_plain)
    add_dependencies(compat_nested_readonly priority_plain)
endif()
add_test(NAME compat_nested_readonly COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/nested_readonly/verify.py"
    --native $<TARGET_FILE:compat_nested_readonly>
    --plain $<TARGET_FILE:priority_plain>
    --checks $<TARGET_FILE:compat_nested_readonly_checks>)
set_tests_properties(compat_nested_readonly PROPERTIES TIMEOUT 360)
