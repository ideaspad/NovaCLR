add_test(NAME load_context_retention COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:priority_plain>)
set_tests_properties(load_context_retention PROPERTIES TIMEOUT 900)
add_test(NAME load_context_implicit_unload COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/implicit.py" --native $<TARGET_FILE:priority_plain>)
set_tests_properties(load_context_implicit_unload PROPERTIES TIMEOUT 900)
add_test(NAME load_context_inherited_unload COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/implicit.py" --inherited --native $<TARGET_FILE:priority_plain>)
set_tests_properties(load_context_inherited_unload PROPERTIES TIMEOUT 900)

add_executable(compat_generation_recovery generation_recovery.c)
novaclr_configure_target(compat_generation_recovery)
target_link_libraries(compat_generation_recovery PRIVATE novaclr)
add_test(NAME load_context_generations COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/generations.py" --native $<TARGET_FILE:priority_plain>
    --recovery $<TARGET_FILE:compat_generation_recovery>)
set_tests_properties(load_context_generations PROPERTIES TIMEOUT 900)

add_executable(compat_private_budget private_budget.cpp)
novaclr_configure_target(compat_private_budget)
target_include_directories(compat_private_budget PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(compat_private_budget PRIVATE novaclr)
add_test(NAME load_context_private_calls COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/private_calls.py" --native $<TARGET_FILE:priority_plain>
    --budget $<TARGET_FILE:compat_private_budget>)
set_tests_properties(load_context_private_calls PROPERTIES TIMEOUT 900)

add_test(NAME load_context_private_invoke COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/private_invoke.py" --native $<TARGET_FILE:priority_plain>
    --budget $<TARGET_FILE:compat_private_budget>)
set_tests_properties(load_context_private_invoke PROPERTIES TIMEOUT 900)

add_test(NAME load_context_private_initializers COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/private_initializers/verify_initializers.py"
    --output "${CMAKE_CURRENT_BINARY_DIR}/private_initializers/$<CONFIG>"
    --native $<TARGET_FILE:priority_plain> --budget $<TARGET_FILE:compat_private_budget>)
set_tests_properties(load_context_private_initializers PROPERTIES TIMEOUT 900)

add_test(NAME load_context_private_array_names COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/private_array_names/verify_array_names.py"
    --output "${CMAKE_CURRENT_BINARY_DIR}/private_array_names/$<CONFIG>"
    --native $<TARGET_FILE:priority_plain>)
set_tests_properties(load_context_private_array_names PROPERTIES TIMEOUT 900)

add_test(NAME load_context_private_versions COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/private_versions/verify_versions.py"
    --output "${CMAKE_CURRENT_BINARY_DIR}/private_versions/$<CONFIG>"
    --native $<TARGET_FILE:priority_plain>)
set_tests_properties(load_context_private_versions PROPERTIES TIMEOUT 900)

add_test(NAME load_context_private_generics COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/private_generics/verify_generics.py"
    --output "${CMAKE_CURRENT_BINARY_DIR}/private_generics/$<CONFIG>"
    --native $<TARGET_FILE:priority_plain>)
set_tests_properties(load_context_private_generics PROPERTIES TIMEOUT 900)

add_test(NAME load_context_private_chain COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/private_chain/verify_chain.py"
    --output "${CMAKE_CURRENT_BINARY_DIR}/private_chain/$<CONFIG>"
    --native $<TARGET_FILE:priority_plain>)
set_tests_properties(load_context_private_chain PROPERTIES TIMEOUT 900)

add_test(NAME load_context_private_types COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/private_types/verify_types.py"
    --output "${CMAKE_CURRENT_BINARY_DIR}/private_types/$<CONFIG>"
    --native $<TARGET_FILE:priority_plain>)
set_tests_properties(load_context_private_types PROPERTIES TIMEOUT 900)

add_test(NAME load_context_private_nested_types COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/private_nested_types/verify_nested_types.py"
    --output "${CMAKE_CURRENT_BINARY_DIR}/private_nested_types/$<CONFIG>"
    --native $<TARGET_FILE:priority_plain>)
set_tests_properties(load_context_private_nested_types PROPERTIES TIMEOUT 900)

add_test(NAME load_context_delegate_tokens COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/delegate_tokens/verify.py"
    --native $<TARGET_FILE:priority_plain>)
set_tests_properties(load_context_delegate_tokens PROPERTIES TIMEOUT 900)

add_test(NAME load_context_empty_calls COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/empty_calls.py" --native $<TARGET_FILE:priority_plain>
    --budget $<TARGET_FILE:compat_private_budget>)
set_tests_properties(load_context_empty_calls PROPERTIES TIMEOUT 900)

add_test(NAME load_context_weak_private_calls COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/weak_private_calls.py"
    --plain $<TARGET_FILE:priority_plain> --audit $<TARGET_FILE:compat_priority>)
set_tests_properties(load_context_weak_private_calls PROPERTIES TIMEOUT 900)

add_executable(compat_array_scope array_scope.cpp)
novaclr_configure_target(compat_array_scope)
target_include_directories(compat_array_scope PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(compat_array_scope PRIVATE novaclr)
add_test(NAME load_context_array_scope COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/array_scope.py" --native $<TARGET_FILE:compat_array_scope>)
set_tests_properties(load_context_array_scope PROPERTIES TIMEOUT 900)

add_executable(compat_array_external array_external.cpp)
novaclr_configure_target(compat_array_external)
target_include_directories(compat_array_external PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(compat_array_external PRIVATE novaclr)
add_test(NAME load_context_array_external COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/array_external.py" --native $<TARGET_FILE:compat_array_external>)
set_tests_properties(load_context_array_external PROPERTIES TIMEOUT 900)

add_test(NAME load_context_array_lineage COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/array_lineage.py" --plain $<TARGET_FILE:priority_plain>)
set_tests_properties(load_context_array_lineage PROPERTIES TIMEOUT 900)

add_executable(compat_array_borrow_checks borrow_checks.cpp)
novaclr_configure_target(compat_array_borrow_checks)
target_include_directories(compat_array_borrow_checks PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(compat_array_borrow_checks PRIVATE novaclr)
add_test(NAME load_context_array_borrow COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/array_borrow.py" --plain $<TARGET_FILE:priority_plain>
    --checks $<TARGET_FILE:compat_array_borrow_checks>)
set_tests_properties(load_context_array_borrow PROPERTIES TIMEOUT 900)

add_executable(compat_reference_matrix_checks matrix_checks.cpp)
novaclr_configure_target(compat_reference_matrix_checks)
target_include_directories(compat_reference_matrix_checks PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(compat_reference_matrix_checks PRIVATE novaclr)
add_test(NAME load_context_reference_matrix COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/reference_matrix.py" --plain $<TARGET_FILE:priority_plain>
    --checks $<TARGET_FILE:compat_reference_matrix_checks>)
set_tests_properties(load_context_reference_matrix PROPERTIES TIMEOUT 900)
