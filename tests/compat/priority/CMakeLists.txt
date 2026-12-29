add_executable(compat_priority consumer.c "${PROJECT_SOURCE_DIR}/src/vm/typed/execute.cpp")
target_compile_definitions(compat_priority PRIVATE NOVACLR_PRIORITY_TRACE NOVACLR_PRIORITY_IMAGE_TRACE)
target_include_directories(compat_priority PRIVATE "${PROJECT_SOURCE_DIR}/src")
novaclr_configure_target(compat_priority)
target_link_libraries(compat_priority PRIVATE novaclr)

# TASK-054 has its own trace stream. Keep the archived priority trace unchanged.
add_executable(bcl_audit_host EXCLUDE_FROM_ALL consumer.c "${PROJECT_SOURCE_DIR}/src/vm/typed/execute.cpp"
    "${PROJECT_SOURCE_DIR}/src/vm/typed/linked_conversion.cpp"
    "${PROJECT_SOURCE_DIR}/src/interp/execute.cpp")
target_compile_definitions(bcl_audit_host PRIVATE NOVACLR_PRIORITY_TRACE NOVACLR_BCL_AUDIT)
target_include_directories(bcl_audit_host PRIVATE "${PROJECT_SOURCE_DIR}/src")
novaclr_configure_target(bcl_audit_host)
target_link_libraries(bcl_audit_host PRIVATE novaclr)

foreach(check IN ITEMS limits scalar_limits linked_services linked_mutations
                       decimal_mutations scale_mutations core_field_data core_signature linked_span linked_byte_table
                       linked_spec_test static_interface_target_test linked_conversion_test try_span_binding
                       sequence_test list_add_binding list_item_binding list_write_binding builder_append_binding
                       tracked_array_binding class_array_binding matrix_binding numeric_matrix_binding matrix_clear_binding
                       decimal_magnitude_locals linked_category linked_category_arguments
                       decimal_object_guards list_trim_binding list_trim_timing
                       list_capacity_binding list_search_binding constrained_order_probe half_conversions half_abi
                       checked_conversion_map_test checked_cross constrained_conversions integer_calls
                       linked_span_order half_shapes integer_operator_projection_probe integer_bit_contracts_probe
                       integer_ranges_probe integer_create_values_probe value_interfaces_probe
                       decimal_statics_probe time_span_parts_budget boxed_delegates boxed_method thread_id_context
                       thread_yield_context thread_spin_context
                       linked_convertible_test convertible_calls convert_dependencies)
    add_executable(bcl_${check} EXCLUDE_FROM_ALL "../bcl_audit/${check}.cpp")
    target_include_directories(bcl_${check} PRIVATE "${PROJECT_SOURCE_DIR}/src")
    novaclr_configure_target(bcl_${check})
    target_link_libraries(bcl_${check} PRIVATE novaclr)
endforeach()

foreach(check IN ITEMS checked_cross constrained_conversions integer_calls half_conversions half_abi)
    add_executable(bcl_${check}_audit EXCLUDE_FROM_ALL "../bcl_audit/${check}.cpp"
        "${PROJECT_SOURCE_DIR}/src/vm/typed/linked_conversion.cpp")
    target_compile_definitions(bcl_${check}_audit PRIVATE NOVACLR_BCL_AUDIT)
    target_include_directories(bcl_${check}_audit PRIVATE "${PROJECT_SOURCE_DIR}/src")
    novaclr_configure_target(bcl_${check}_audit)
    target_link_libraries(bcl_${check}_audit PRIVATE novaclr)
endforeach()

# ABI calls enter the typed interpreter before the numeric conversion graph.
# Record both levels so every conversion event has its actual caller edge.
target_sources(bcl_integer_calls_audit PRIVATE "${PROJECT_SOURCE_DIR}/src/vm/typed/execute.cpp")
target_compile_definitions(bcl_integer_calls_audit PRIVATE NOVACLR_PRIORITY_TRACE)
target_sources(bcl_half_abi_audit PRIVATE "${PROJECT_SOURCE_DIR}/src/vm/typed/execute.cpp"
    "${PROJECT_SOURCE_DIR}/src/interp/execute.cpp")
target_compile_definitions(bcl_half_abi_audit PRIVATE NOVACLR_PRIORITY_TRACE)

# Same-handle recovery is run by bcl_audit/json_iteration.py using the
# caller sites and answers emitted by its independent reference process.
add_executable(bcl_json_skip_recovery EXCLUDE_FROM_ALL "../bcl_audit/json_skip_recovery.c")
novaclr_configure_target(bcl_json_skip_recovery)
target_link_libraries(bcl_json_skip_recovery PRIVATE novaclr)
add_test(NAME compat_priority_trace_images COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/test_trace_images.py")

add_executable(bcl_exit_context EXCLUDE_FROM_ALL "../bcl_audit/exit_context.c")
novaclr_configure_target(bcl_exit_context)
target_link_libraries(bcl_exit_context PRIVATE novaclr)

# Rename only the consumer entry point for replay in successive contexts.
add_library(bcl_memory_view_consumer OBJECT EXCLUDE_FROM_ALL consumer.c)
target_compile_definitions(bcl_memory_view_consumer PRIVATE
    NOVACLR_PRIORITY_TRACE NOVACLR_BCL_AUDIT main=memory_view_consumer)
target_include_directories(bcl_memory_view_consumer PRIVATE "${PROJECT_SOURCE_DIR}/src")
novaclr_configure_target(bcl_memory_view_consumer)
target_link_libraries(bcl_memory_view_consumer PRIVATE novaclr)
add_executable(bcl_memory_view_reload EXCLUDE_FROM_ALL "../bcl_audit/memory_view_reload.c"
    "${PROJECT_SOURCE_DIR}/src/vm/typed/execute.cpp"
    "${PROJECT_SOURCE_DIR}/src/vm/typed/linked_conversion.cpp"
    "${PROJECT_SOURCE_DIR}/src/interp/execute.cpp")
target_compile_definitions(bcl_memory_view_reload PRIVATE NOVACLR_PRIORITY_TRACE NOVACLR_BCL_AUDIT)
target_include_directories(bcl_memory_view_reload PRIVATE "${PROJECT_SOURCE_DIR}/src")
novaclr_configure_target(bcl_memory_view_reload)
target_link_libraries(bcl_memory_view_reload PRIVATE bcl_memory_view_consumer novaclr)

add_executable(string_search_recovery EXCLUDE_FROM_ALL "../bcl_audit/string_search_recovery.c")
novaclr_configure_target(string_search_recovery)
target_link_libraries(string_search_recovery PRIVATE novaclr)

add_executable(priority_plain consumer.c)
novaclr_configure_target(priority_plain)
target_link_libraries(priority_plain PRIVATE novaclr)

add_executable(generation_store_test generational_finalizers/generation_store_test.cpp)
target_include_directories(generation_store_test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(generation_store_test PRIVATE novaclr Threads::Threads)
novaclr_configure_target(generation_store_test)
add_test(NAME compat_generation_store COMMAND generation_store_test)

add_executable(weak_field_store_test weak_field_lifetime/field_store_test.cpp)
target_include_directories(weak_field_store_test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(weak_field_store_test PRIVATE novaclr Threads::Threads)
novaclr_configure_target(weak_field_store_test)
add_test(NAME compat_weak_field_lifetime COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/weak_field_lifetime/verify.py"
    --native $<TARGET_FILE:compat_priority> --plain $<TARGET_FILE:priority_plain>
    --storage $<TARGET_FILE:weak_field_store_test>)
set_tests_properties(compat_weak_field_lifetime PROPERTIES TIMEOUT 1200)

add_test(NAME compat_priority_static_bytes COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/static_bytes/verify.py"
    --native $<TARGET_FILE:compat_priority> --plain $<TARGET_FILE:priority_plain>)
set_tests_properties(compat_priority_static_bytes PROPERTIES TIMEOUT 300)

add_test(NAME compat_priority COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:compat_priority>
    --plain $<TARGET_FILE:priority_plain> --verifier $<TARGET_FILE:priority_verify>)
set_tests_properties(compat_priority PROPERTIES TIMEOUT 1500)

add_executable(priority_verify ../typed_verify/verify_test.cpp)
target_include_directories(priority_verify PRIVATE "${PROJECT_SOURCE_DIR}/src")
novaclr_configure_target(priority_verify)
target_link_libraries(priority_verify PRIVATE novaclr)
add_test(NAME compat_priority_delegate_refs COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/delegate_refs/verify.py" --native $<TARGET_FILE:compat_priority>
    --plain $<TARGET_FILE:priority_plain>)
add_test(NAME compat_priority_native_ops COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/native_ops/verify.py" --native $<TARGET_FILE:priority_plain>
    --trace-host $<TARGET_FILE:compat_priority>)
add_test(NAME compat_priority_index COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/../coverage/test_priority.py")
add_test(NAME compat_priority_object_refs COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/object_refs/verify.py" --native $<TARGET_FILE:compat_priority>
    --plain $<TARGET_FILE:priority_plain>)
add_test(NAME compat_priority_span_refs COMMAND Python3::Interpreter -B
    "${PROJECT_SOURCE_DIR}/tools/compat/coverage/span_refs.py"
    --native $<TARGET_FILE:compat_priority> --plain $<TARGET_FILE:priority_plain>)
add_test(NAME compat_priority_delegate_linked COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/delegate_linked/verify.py" --native $<TARGET_FILE:compat_priority>
    --plain $<TARGET_FILE:priority_plain>)
set_tests_properties(compat_priority_delegate_linked PROPERTIES TIMEOUT 900)

add_test(NAME compat_priority_delegate_multicast COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/delegate_multicast/verify.py" --native $<TARGET_FILE:compat_priority>
    --plain $<TARGET_FILE:priority_plain>)
set_tests_properties(compat_priority_delegate_multicast PROPERTIES TIMEOUT 900)

add_test(NAME compat_priority_delegate_open COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/delegate_refs/verify_open.py"
    --native $<TARGET_FILE:compat_priority> --plain $<TARGET_FILE:priority_plain>)
add_test(NAME compat_priority_narrow_slots COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/narrow/verify_slots.py"
    --native $<TARGET_FILE:compat_priority> --plain $<TARGET_FILE:priority_plain>)

# Component stress tests for the priority group are separate from the managed case index.
add_executable(compat_rune_roundtrip ../rune_roundtrip/roundtrip.cpp)
novaclr_configure_target(compat_rune_roundtrip)
target_include_directories(compat_rune_roundtrip PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(compat_rune_roundtrip PRIVATE novaclr)
add_test(NAME compat_rune_roundtrip COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/../rune_roundtrip/verify.py" --native $<TARGET_FILE:compat_rune_roundtrip>)
set_tests_properties(compat_rune_roundtrip PROPERTIES TIMEOUT 240)

add_executable(typed_storage_stale ../typed_storage/stale.cpp)
novaclr_configure_target(typed_storage_stale)
target_include_directories(typed_storage_stale PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(typed_storage_stale PRIVATE novaclr)
add_test(NAME typed_storage_stale COMMAND typed_storage_stale)

add_test(NAME compat_priority_combinations COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/combinations/verify_mixed.py"
    --native $<TARGET_FILE:compat_priority> --plain $<TARGET_FILE:priority_plain>)
add_test(NAME compat_priority_async_cases COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/async_cases/verify_async.py"
    --native $<TARGET_FILE:compat_priority> --plain $<TARGET_FILE:priority_plain>)
set_tests_properties(compat_priority_combinations compat_priority_async_cases PROPERTIES TIMEOUT 420)

add_test(NAME compat_priority_native_null COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/native_null/verify.py"
    --native $<TARGET_FILE:priority_plain> --trace-host $<TARGET_FILE:compat_priority>)
add_test(NAME compat_priority_assembly_bytes COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/assembly_bytes/verify.py"
    --native $<TARGET_FILE:priority_plain>)
set_tests_properties(compat_priority_native_null compat_priority_assembly_bytes PROPERTIES TIMEOUT 420)

add_test(NAME compat_priority_tuple_refs COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/tuple_refs/verify.py"
    --native $<TARGET_FILE:compat_priority> --plain $<TARGET_FILE:priority_plain>)
set_tests_properties(compat_priority_tuple_refs PROPERTIES TIMEOUT 420)

add_test(NAME compat_priority_literal_storage COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/literal_access/verify.py" --storage
    --native $<TARGET_FILE:compat_priority> --plain $<TARGET_FILE:priority_plain>)
set_tests_properties(compat_priority_literal_storage PROPERTIES TIMEOUT 420)

add_test(NAME compat_priority_join_exit COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/async_depth/verify_join.py"
    --native $<TARGET_FILE:compat_priority> --plain $<TARGET_FILE:priority_plain>)
set_tests_properties(compat_priority_join_exit PROPERTIES TIMEOUT 420)

foreach(ref_group IN ITEMS hardware literal_info wide_catalog decimal_operator_refs platform_refs value_refs text_refs memory_refs dynamic_refs exception_refs attribute_refs binder_refs vararg_frames search_refs
                           base_refs domain_refs delegate_protected delegate_byref interop16 literal_access date_refs contract_rejection async_depth decimal_refs taskexec_rejection
                           member_scopes using_scopes nested_object_fields event_closures async_callbacks member_imports weak_event_targets
                           generational_finalizers member_accessors async_deferred async_resume async_join async_race
                           async_loop async_value_chain async_boolean async_boolean_source async_wrapped
                           weak_wrapper_handles weak_wrapper_containers nested_references
                           generic_value_roots closed_interior_refs nullable_struct_roots
                           closed_weak_targets delegate_array_targets delegate_class_targets)
    add_test(NAME compat_priority_${ref_group} COMMAND Python3::Interpreter -B
        "${CMAKE_CURRENT_SOURCE_DIR}/${ref_group}/verify.py"
        --native $<TARGET_FILE:compat_priority> --plain $<TARGET_FILE:priority_plain>)
    set_tests_properties(compat_priority_${ref_group} PROPERTIES TIMEOUT 420)
endforeach()

foreach(borrow_group IN ITEMS generic_borrows linked_integer_borrows linked_float_borrows linked_float_arrays)
    add_test(NAME compat_priority_${borrow_group} COMMAND Python3::Interpreter -B
        "${CMAKE_CURRENT_SOURCE_DIR}/${borrow_group}/verify.py"
        --plain $<TARGET_FILE:priority_plain> --audit $<TARGET_FILE:bcl_audit_host>)
    set_tests_properties(compat_priority_${borrow_group} PROPERTIES TIMEOUT 600)
endforeach()

find_program(COMPAT_PRIORITY_DOTNET dotnet REQUIRED)
get_filename_component(priority_dotnet "${COMPAT_PRIORITY_DOTNET}" REALPATH)
get_filename_component(priority_dotnet_root "${priority_dotnet}" DIRECTORY)
add_test(NAME compat_priority_async_value_reads COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/async_value_reads/verify.py"
    --native $<TARGET_FILE:compat_priority> --plain $<TARGET_FILE:priority_plain>
    --audit $<TARGET_FILE:bcl_audit_host>
    --runtime "${priority_dotnet_root}/shared/Microsoft.NETCore.App/10.0.14")
set_tests_properties(compat_priority_async_value_reads PROPERTIES TIMEOUT 600)

add_executable(priority_literal_identity missing_literal/verify_identity.cpp)
target_include_directories(priority_literal_identity PRIVATE "${PROJECT_SOURCE_DIR}/src")
novaclr_configure_target(priority_literal_identity)
target_link_libraries(priority_literal_identity PRIVATE novaclr)
add_test(NAME compat_priority_missing_literal COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/missing_literal/verify.py" "$<TARGET_FILE_DIR:compat_priority>"
    --identity $<TARGET_FILE:priority_literal_identity>)
set_tests_properties(compat_priority_missing_literal PROPERTIES TIMEOUT 420 ENVIRONMENT "Platform=AnyCPU;LIB=")

add_test(NAME compat_priority_isa_execution COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/hardware/execution/verify.py"
    --native $<TARGET_FILE:compat_priority> --plain $<TARGET_FILE:priority_plain>)
set_tests_properties(compat_priority_isa_execution PROPERTIES TIMEOUT 420)

foreach(group IN ITEMS language28 runtime30 expansion31)
    add_test(NAME compat_priority_${group} COMMAND Python3::Interpreter -B
        "${CMAKE_CURRENT_SOURCE_DIR}/${group}/check.py"
        --native $<TARGET_FILE:compat_priority> --plain $<TARGET_FILE:priority_plain>)
    set_tests_properties(compat_priority_${group} PROPERTIES TIMEOUT 600)
endforeach()

add_test(NAME compat_delegate_snapshot COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/delegate_snapshot/verify.py" --native $<TARGET_FILE:compat_priority>
    --plain $<TARGET_FILE:priority_plain>)

add_test(NAME compat_delegate_notifications COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/delegate_notifications/verify.py" --native $<TARGET_FILE:compat_priority>
    --plain $<TARGET_FILE:priority_plain>)
set_tests_properties(compat_delegate_notifications PROPERTIES TIMEOUT 420)

add_executable(registration_store_test finalizer_registration/registration_store_test.cpp)
target_include_directories(registration_store_test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(registration_store_test PRIVATE novaclr Threads::Threads)
novaclr_configure_target(registration_store_test)
add_test(NAME compat_priority_finalizer_registration COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/finalizer_registration/verify.py"
    --plain $<TARGET_FILE:priority_plain> --native $<TARGET_FILE:compat_priority>
    --storage $<TARGET_FILE:registration_store_test>)
set_tests_properties(compat_priority_finalizer_registration PROPERTIES TIMEOUT 900)

add_executable(priority_handle_probe strong_handle_lifetime/cookie_probe.cpp)
novaclr_configure_target(priority_handle_probe)
target_link_libraries(priority_handle_probe PRIVATE novaclr)
add_test(NAME compat_priority_strong_handle_lifetime COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/strong_handle_lifetime/verify.py"
    --native $<TARGET_FILE:compat_priority> --plain $<TARGET_FILE:priority_plain>
    --probe $<TARGET_FILE:priority_handle_probe>)
set_tests_properties(compat_priority_strong_handle_lifetime PROPERTIES TIMEOUT 420)

add_test(NAME compat_priority_closed_method_delegate COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/closed_method_delegate/verify.py" --native $<TARGET_FILE:priority_plain>)
set_tests_properties(compat_priority_closed_method_delegate PROPERTIES TIMEOUT 420)

add_test(NAME compat_priority_closed_method_invoke COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/closed_method_invoke/verify.py"
    --native $<TARGET_FILE:priority_plain>)
set_tests_properties(compat_priority_closed_method_invoke PROPERTIES TIMEOUT 420)

add_test(NAME compat_priority_returned_types COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/returned_types/verify_returned_types.py"
    --native $<TARGET_FILE:priority_plain>)
set_tests_properties(compat_priority_returned_types PROPERTIES TIMEOUT 420)

add_test(NAME compat_priority_optional_invocation COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/optional_invocation/verify.py"
    --native $<TARGET_FILE:priority_plain> --audit $<TARGET_FILE:bcl_audit_host>)
set_tests_properties(compat_priority_optional_invocation PROPERTIES TIMEOUT 420)

add_test(NAME compat_priority_reflected_filter COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/reflected_filter/verify.py"
    --native $<TARGET_FILE:priority_plain>)
set_tests_properties(compat_priority_reflected_filter PROPERTIES TIMEOUT 420)

add_test(NAME compat_priority_imported_exception_chain COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/imported_exception_chain/verify.py"
    --native $<TARGET_FILE:priority_plain>)
set_tests_properties(compat_priority_imported_exception_chain PROPERTIES TIMEOUT 420)

add_test(NAME compat_priority_private_closed_interfaces COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/private_closed_interfaces/verify_closed_interfaces.py"
    --native $<TARGET_FILE:priority_plain> --audit $<TARGET_FILE:bcl_audit_host>)
set_tests_properties(compat_priority_private_closed_interfaces PROPERTIES TIMEOUT 600)

add_test(NAME compat_priority_linked_exception_construction COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/linked_exception_construction/verify.py"
    --plain $<TARGET_FILE:priority_plain> --audit $<TARGET_FILE:bcl_audit_host>)
set_tests_properties(compat_priority_linked_exception_construction PROPERTIES TIMEOUT 600)

add_test(NAME compat_priority_imported_filter_order COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/imported_filter_order/verify.py"
    --native $<TARGET_FILE:priority_plain> --audit $<TARGET_FILE:bcl_audit_host>)
set_tests_properties(compat_priority_imported_filter_order PROPERTIES TIMEOUT 600)

add_test(NAME compat_priority_linked_exception_frames COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/linked_exception_frames/verify.py"
    --hosts $<TARGET_FILE_DIR:priority_plain>)
set_tests_properties(compat_priority_linked_exception_frames PROPERTIES TIMEOUT 600)

add_test(NAME compat_priority_narrow_enum_arrays COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify_narrow_enum_arrays.py"
    --runtime "${priority_dotnet_root}/shared/Microsoft.NETCore.App/10.0.14"
    --native $<TARGET_FILE:priority_plain>)
set_tests_properties(compat_priority_narrow_enum_arrays PROPERTIES TIMEOUT 480)

foreach(check IN ITEMS reflected_exception_chain imported_overflow local_reflected_filter
                       property_dispatch string_indexers static_properties property_initialization
                       generic_static_properties range_offsets indexer_overloads)
    add_test(NAME compat_priority_${check} COMMAND Python3::Interpreter -B
        "${CMAKE_CURRENT_SOURCE_DIR}/${check}/verify.py"
        --native $<TARGET_FILE:priority_plain> --audit $<TARGET_FILE:bcl_audit_host>)
    set_tests_properties(compat_priority_${check} PROPERTIES TIMEOUT 600)
endforeach()

add_test(NAME compat_priority_registered_method_identity COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/registered_method_identity/verify.py"
    --plain $<TARGET_FILE:priority_plain> --audit $<TARGET_FILE:bcl_audit_host>)
set_tests_properties(compat_priority_registered_method_identity PROPERTIES TIMEOUT 600)

add_test(NAME compat_priority_nullable_struct_calls COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/nullable_struct_calls/verify.py"
    --native $<TARGET_FILE:compat_priority> --plain $<TARGET_FILE:priority_plain>
    --audit $<TARGET_FILE:bcl_audit_host>
    --runtime "${priority_dotnet_root}/shared/Microsoft.NETCore.App/10.0.14")
set_tests_properties(compat_priority_nullable_struct_calls PROPERTIES TIMEOUT 600)

add_test(NAME compat_priority_async_wide COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/async_wide/verify.py"
    --native $<TARGET_FILE:compat_priority> --plain $<TARGET_FILE:priority_plain>
    --audit $<TARGET_FILE:bcl_audit_host>
    --runtime "${priority_dotnet_root}/shared/Microsoft.NETCore.App/10.0.14")
set_tests_properties(compat_priority_async_wide PROPERTIES TIMEOUT 600)

add_executable(compat_monitor_conditions_il EXCLUDE_FROM_ALL ../monitor_conditions_il/monitor_conditions_il_test.cpp)
novaclr_configure_target(compat_monitor_conditions_il)
target_include_directories(compat_monitor_conditions_il PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(compat_monitor_conditions_il PRIVATE novaclr)

add_test(NAME compat_priority_closed_overloads COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/closed_overloads/verify_overloads.py"
    --native $<TARGET_FILE:priority_plain> --audit $<TARGET_FILE:bcl_audit_host>)
set_tests_properties(compat_priority_closed_overloads PROPERTIES TIMEOUT 600)

add_test(NAME compat_priority_generic_delegate_rebind COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/generic_delegate_rebind/verify.py"
    --plain $<TARGET_FILE:priority_plain> --audit $<TARGET_FILE:bcl_audit_host>)
set_tests_properties(compat_priority_generic_delegate_rebind PROPERTIES TIMEOUT 600)

foreach(check IN ITEMS nullable_object_slots nullable_vectors nullable_array_frames nullable_enum_arrays
                       nullable_enum_boxes async_wide_recovery async_arguments async_generic_machine)
    add_test(NAME compat_priority_${check} COMMAND Python3::Interpreter -B
        "${CMAKE_CURRENT_SOURCE_DIR}/${check}/verify.py"
        --native $<TARGET_FILE:compat_priority> --plain $<TARGET_FILE:priority_plain>
        --audit $<TARGET_FILE:bcl_audit_host>
        --runtime "${priority_dotnet_root}/shared/Microsoft.NETCore.App/10.0.14")
    set_tests_properties(compat_priority_${check} PROPERTIES TIMEOUT 600)
endforeach()

add_executable(compat_priority_local_tuples ../tuple_frames/local.cpp)
novaclr_configure_target(compat_priority_local_tuples)
target_include_directories(compat_priority_local_tuples PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(compat_priority_local_tuples PRIVATE novaclr)

add_test(NAME compat_priority_closed_frames COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify_closed_frames.py"
    --hosts $<TARGET_FILE_DIR:priority_plain> --local $<TARGET_FILE:compat_priority_local_tuples>
    --runtime "${priority_dotnet_root}/shared/Microsoft.NETCore.App/10.0.14")
set_tests_properties(compat_priority_closed_frames PROPERTIES TIMEOUT 600)

foreach(check IN ITEMS embedded_delegate closed_receiver_delegate linked_mixed_precision)
    add_test(NAME compat_priority_${check} COMMAND Python3::Interpreter -B
        "${CMAKE_CURRENT_SOURCE_DIR}/${check}/verify.py"
        --plain $<TARGET_FILE:priority_plain> --audit $<TARGET_FILE:bcl_audit_host>)
    set_tests_properties(compat_priority_${check} PROPERTIES TIMEOUT 600)
endforeach()

add_test(NAME compat_priority_closed_instance_fields COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/closed_instance_fields/verify.py"
    --hosts $<TARGET_FILE_DIR:priority_plain>)
set_tests_properties(compat_priority_closed_instance_fields PROPERTIES TIMEOUT 420)

add_test(NAME compat_priority_method_origins COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/method_origins/verify_method_origins.py"
    --plain $<TARGET_FILE:priority_plain> --audit $<TARGET_FILE:bcl_audit_host>)
set_tests_properties(compat_priority_method_origins PROPERTIES TIMEOUT 600)

add_test(NAME compat_priority_method_closures COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify_method_closures.py"
    --hosts $<TARGET_FILE_DIR:priority_plain>
    --runtime "${priority_dotnet_root}/shared/Microsoft.NETCore.App/10.0.14")
set_tests_properties(compat_priority_method_closures PROPERTIES TIMEOUT 600)

add_test(NAME compat_priority_method_display COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/method_display/verify_collision.py"
    --native $<TARGET_FILE:priority_plain> --audit $<TARGET_FILE:bcl_audit_host>)
set_tests_properties(compat_priority_method_display PROPERTIES TIMEOUT 600)

add_test(NAME compat_priority_parameter_domains COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/parameter_domains/verify_parameter_domains.py"
    --plain $<TARGET_FILE:priority_plain> --audit $<TARGET_FILE:bcl_audit_host>)
set_tests_properties(compat_priority_parameter_domains PROPERTIES TIMEOUT 600)
