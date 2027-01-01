cmake_minimum_required(VERSION 3.20)
project(NovaCLR LANGUAGES C CXX)

# A stale build directory can otherwise report a successful R7 build for a
# requested extension which is no longer part of the graph.
foreach(feature IN ITEMS NOVACLR_CORELIB_TESTS NOVACLR_WASM_CORELIB NOVACLR_COMPAT_TESTS
        NOVACLR_NUMERICS_AVX2 NOVACLR_AOT_TESTS NOVACLR_SDK_EXTENSIONS NOVACLR_AOT_REFS
        NOVACLR_AOT_ROOTS NOVACLR_AOT_METRICS NOVACLR_DHE_TESTS)
    if(${feature})
        message(FATAL_ERROR "${feature} is not available in the single-kernel R7 build")
    endif()
endforeach()

option(NOVACLR_BUILD_AOT_TOOL "Build and install the host-side static package generator" OFF)
if(NOVACLR_BUILD_AOT_TOOL AND CMAKE_CROSSCOMPILING)
    message(FATAL_ERROR "Build ncr_aot separately with a native host toolchain")
endif()

option(NOVACLR_MSVC_SOURCE_DEPENDENCIES
    "Track MSVC/Ninja C and C++ includes with /sourceDependencies and Python 3.11+" OFF)
if(NOVACLR_MSVC_SOURCE_DEPENDENCIES)
    if(NOT CMAKE_GENERATOR STREQUAL "Ninja" OR NOT CMAKE_C_COMPILER_ID STREQUAL "MSVC"
            OR NOT CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
        message(FATAL_ERROR "NOVACLR_MSVC_SOURCE_DEPENDENCIES needs MSVC and the Ninja generator")
    endif()
    find_package(Python3 3.11 REQUIRED COMPONENTS Interpreter)
    set(novaclr_dep_writer "${CMAKE_CURRENT_SOURCE_DIR}/cmake/msvc_dependencies.py")
    foreach(lang IN ITEMS C CXX)
        if(CMAKE_${lang}_COMPILER_LAUNCHER)
            message(FATAL_ERROR "NOVACLR_MSVC_SOURCE_DEPENDENCIES needs direct MSVC compilation")
        endif()
        # Use a per-object report. Ninja's depfile reader never parses the
        # compiler's localized console output, including in parallel builds.
        set(CMAKE_${lang}_DEPFILE_FORMAT gcc)
        set(CMAKE_DEPFILE_FLAGS_${lang} "/sourceDependencies <DEP_FILE>.json")
        string(PREPEND CMAKE_${lang}_COMPILE_OBJECT
            "\"${Python3_EXECUTABLE}\" -I -B -S \"${novaclr_dep_writer}\" <DEP_FILE> <OBJECT> <SOURCE> ")
    endforeach()
endif()

# MSVC can write UTF-8 /showIncludes even when chcp reports 936. CMake's
# cached, recoded prefix then leaves Ninja with zero header dependencies.
# Inspect the compiler's actual bytes every time this tree is configured.
if(NOT NOVACLR_MSVC_SOURCE_DEPENDENCIES AND
        CMAKE_CXX_COMPILER_ID STREQUAL "MSVC" AND CMAKE_GENERATOR MATCHES "^Ninja")
    set(probe_dir "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/include-probe")
    file(MAKE_DIRECTORY "${probe_dir}")
    file(WRITE "${probe_dir}/probe.cpp" "#include \"prefix.h\"\n")
    file(WRITE "${probe_dir}/prefix.h" "\n")
    execute_process(COMMAND "${CMAKE_CXX_COMPILER}" /nologo /Zs /showIncludes /utf-8 probe.cpp
        WORKING_DIRECTORY "${probe_dir}" OUTPUT_VARIABLE probe_output ERROR_VARIABLE probe_error
        RESULT_VARIABLE probe_status ENCODING NONE)
    string(REGEX MATCH "([^\r\n]+: +)[^\r\n]*prefix\\.h" probe_match "${probe_output}${probe_error}")
    if(NOT probe_status EQUAL 0 OR NOT probe_match)
        message(FATAL_ERROR "Could not determine the MSVC header dependency prefix")
    endif()
    set(raw_prefix "${CMAKE_MATCH_1}")
    # Ninja's build files use UTF-8. If cl returned legacy console bytes,
    # let CMake convert those bytes before writing rules.ninja.
    file(WRITE "${probe_dir}/prefix.txt" "${raw_prefix}")
    file(STRINGS "${probe_dir}/prefix.txt" utf8_prefix ENCODING UTF-8)
    if(NOT utf8_prefix STREQUAL raw_prefix)
        execute_process(COMMAND "${CMAKE_CXX_COMPILER}" /nologo /Zs /showIncludes /utf-8 probe.cpp
            WORKING_DIRECTORY "${probe_dir}" OUTPUT_VARIABLE probe_output ERROR_VARIABLE probe_error
            RESULT_VARIABLE probe_status ENCODING AUTO)
        string(REGEX MATCH "([^\r\n]+: +)[^\r\n]*prefix\\.h" probe_match "${probe_output}${probe_error}")
        if(NOT probe_status EQUAL 0 OR NOT probe_match)
            message(FATAL_ERROR "Could not decode the MSVC header dependency prefix")
        endif()
        set(raw_prefix "${CMAKE_MATCH_1}")
    endif()
    set(CMAKE_CL_SHOWINCLUDES_PREFIX "${raw_prefix}")
endif()

if(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC" AND CMAKE_GENERATOR MATCHES "^Ninja")
    # The console encoding can also change *during* a parallel build. Keep
    # project headers as explicit inputs even if an individual cl invocation
    # prints a different prefix. This trades some incremental build speed for
    # correct inter-module layouts. No source files are discovered by glob.
    set(novaclr_headers
        "${PROJECT_SOURCE_DIR}/include/novaclr/api.h"
        "${PROJECT_SOURCE_DIR}/src/aot/managed_ir.h"
        "${PROJECT_SOURCE_DIR}/src/aot/mixed.h"
        "${PROJECT_SOURCE_DIR}/src/aot/mixed_manifest.h"
        "${PROJECT_SOURCE_DIR}/src/aot/static_package.h"
        "${PROJECT_SOURCE_DIR}/src/base/floating.h"
        "${PROJECT_SOURCE_DIR}/src/base/kernel.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/alignment_projection.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/array_assignment.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/array_type_query.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/zero_consumer.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/byte_clear.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/readonly_bytes.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/enum_service.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/raw_data.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/zero_window.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/zero_window_service.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/pinned_arguments.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/atomic_view.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/array_identity.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/array_identity_service.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/intrinsic_call.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/array_view.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/metadata_view.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/delegate_view.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/delegate_service.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/storage_views.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/bit_cast.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/bitconverter_write.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/arg_iterator.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/argument_frames.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/assembly_query.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/class_constructor.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/generic_factory.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/object_hash.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/clone_view.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/configuration_facts.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/core_bootstrap.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/fail_fast.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/inline_element.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/field_span.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/lifetime_services.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/tracing_services.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/managed_services.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/math_eval.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/math_services.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/matrix_views.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/pinned_move.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/platform_sync_services.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/resource_access.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/resource_reader.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/resource_services.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/service_catalog.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/simd_views.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/span_address_ops.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/span_return.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/read_view.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/stack_span.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/string_borrow.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/string_constructor.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/type_queries.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/type_query_internal.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/windows_locale_service.h"
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/windows_locale_site.h"
        "${PROJECT_SOURCE_DIR}/src/gc/precise_heap.h"
        "${PROJECT_SOURCE_DIR}/src/il/borrow.h"
        "${PROJECT_SOURCE_DIR}/src/il/write_summary.h"
        "${PROJECT_SOURCE_DIR}/src/il/element_coverage.h"
        "${PROJECT_SOURCE_DIR}/src/il/decode.h"
        "${PROJECT_SOURCE_DIR}/src/il/eh_verify.h"
        "${PROJECT_SOURCE_DIR}/src/il/facts.h"
        "${PROJECT_SOURCE_DIR}/src/il/transfer.h"
        "${PROJECT_SOURCE_DIR}/src/il/verify.h"
        "${PROJECT_SOURCE_DIR}/src/interp/float_ops.h"
        "${PROJECT_SOURCE_DIR}/src/interp/slot_code.h"
        "${PROJECT_SOURCE_DIR}/src/interp/slot_machine.h"
        "${PROJECT_SOURCE_DIR}/src/ir/checked.h"
        "${PROJECT_SOURCE_DIR}/src/loader/catalog_image.h"
        "${PROJECT_SOURCE_DIR}/src/loader/framework_input.h"
        "${PROJECT_SOURCE_DIR}/src/metadata/cli_image.h"
        "${PROJECT_SOURCE_DIR}/src/metadata/cli_pe.h"
        "${PROJECT_SOURCE_DIR}/src/metadata/cli_signature.h"
        "${PROJECT_SOURCE_DIR}/src/metadata/cli_tables.h"
        "${PROJECT_SOURCE_DIR}/src/metadata/manifest_resource.h"
        "${PROJECT_SOURCE_DIR}/src/metadata/string_literal.h"
        "${PROJECT_SOURCE_DIR}/src/pal/windows_thread_id.h"
        "${PROJECT_SOURCE_DIR}/src/pal/windows_locale.h"
        "${PROJECT_SOURCE_DIR}/src/pal/windows_timer.h"
        "${PROJECT_SOURCE_DIR}/src/prepare/call_plan.h"
        "${PROJECT_SOURCE_DIR}/src/prepare/cursor_proof.h"
        "${PROJECT_SOURCE_DIR}/src/prepare/dispatch_plan.h"
        "${PROJECT_SOURCE_DIR}/src/prepare/enumeration_proof.h"
        "${PROJECT_SOURCE_DIR}/src/prepare/field_facts.h"
        "${PROJECT_SOURCE_DIR}/src/prepare/vector_returns.h"
        "${PROJECT_SOURCE_DIR}/src/prepare/managed_calli.h"
        "${PROJECT_SOURCE_DIR}/src/prepare/managed_plan.h"
        "${PROJECT_SOURCE_DIR}/src/prepare/obligations.h"
        "${PROJECT_SOURCE_DIR}/src/prepare/write_fields.h"
        "${PROJECT_SOURCE_DIR}/src/prepare/write_analysis.h"
        "${PROJECT_SOURCE_DIR}/src/prepare/virtual_writer.h"
        "${PROJECT_SOURCE_DIR}/src/prepare/borrow_constructor.h"
        "${PROJECT_SOURCE_DIR}/src/prepare/local_alloc.h"
        "${PROJECT_SOURCE_DIR}/src/prepare/pinned_string.h"
        "${PROJECT_SOURCE_DIR}/src/prepare/stack_struct_view.h"
        "${PROJECT_SOURCE_DIR}/src/prepare/plan_graph.h"
        "${PROJECT_SOURCE_DIR}/src/prepare/runtime_type.h"
        "${PROJECT_SOURCE_DIR}/src/prepare/scalar.h"
        "${PROJECT_SOURCE_DIR}/src/runtime/call_driver.h"
        "${PROJECT_SOURCE_DIR}/src/runtime/catalog.h"
        "${PROJECT_SOURCE_DIR}/src/runtime/context_slot.h"
        "${PROJECT_SOURCE_DIR}/src/runtime/cooperative_driver.h"
        "${PROJECT_SOURCE_DIR}/src/runtime/core_activation.h"
        "${PROJECT_SOURCE_DIR}/src/runtime/host_values.h"
        "${PROJECT_SOURCE_DIR}/src/runtime/lifecycle.h"
        "${PROJECT_SOURCE_DIR}/src/runtime/mixed_calls.h"
        "${PROJECT_SOURCE_DIR}/src/runtime/scalar_backend.h"
        "${PROJECT_SOURCE_DIR}/src/runtime/static_binding.h"
        "${PROJECT_SOURCE_DIR}/src/runtime/tracing_session.h"
        "${PROJECT_SOURCE_DIR}/src/threading/callback_registry.h"
        "${PROJECT_SOURCE_DIR}/src/threading/completion_queue.h"
        "${PROJECT_SOURCE_DIR}/src/threading/execution_gate.h"
        "${PROJECT_SOURCE_DIR}/src/threading/timer_producer.h"
        "${PROJECT_SOURCE_DIR}/src/types/stack_reference.h"
        "${PROJECT_SOURCE_DIR}/src/types/assignability.h"
        "${PROJECT_SOURCE_DIR}/src/types/binding.h"
        "${PROJECT_SOURCE_DIR}/src/types/delegate_target.h"
        "${PROJECT_SOURCE_DIR}/src/types/delegate_targets.h"
        "${PROJECT_SOURCE_DIR}/src/types/dispatch_map.h"
        "${PROJECT_SOURCE_DIR}/src/types/interface_write_target.h"
        "${PROJECT_SOURCE_DIR}/src/types/signature_modifiers.h"
        "${PROJECT_SOURCE_DIR}/src/types/readonly_field.h"
        "${PROJECT_SOURCE_DIR}/src/types/type_identity.h"
        "${PROJECT_SOURCE_DIR}/src/types/pinned_local.h"
        "${PROJECT_SOURCE_DIR}/src/types/instantiation.h"
        "${PROJECT_SOURCE_DIR}/src/types/layout_table.h"
        "${PROJECT_SOURCE_DIR}/src/types/managed_layout.h"
        "${PROJECT_SOURCE_DIR}/src/types/relation_index.h"
        "${PROJECT_SOURCE_DIR}/src/types/static_dispatch.h"
        "${PROJECT_SOURCE_DIR}/src/vm/assembly_borrow.h"
        "${PROJECT_SOURCE_DIR}/src/vm/atomic_access.h"
        "${PROJECT_SOURCE_DIR}/src/vm/block_ops.h"
        "${PROJECT_SOURCE_DIR}/src/vm/call_stack.h"
        "${PROJECT_SOURCE_DIR}/src/vm/delegate_object.h"
        "${PROJECT_SOURCE_DIR}/src/vm/exception_driver.h"
        "${PROJECT_SOURCE_DIR}/src/vm/exception_flow.h"
        "${PROJECT_SOURCE_DIR}/src/vm/literal_pool.h"
        "${PROJECT_SOURCE_DIR}/src/vm/managed_access.h"
        "${PROJECT_SOURCE_DIR}/src/vm/managed_heap.h"
        "${PROJECT_SOURCE_DIR}/src/vm/managed_move.h"
        "${PROJECT_SOURCE_DIR}/src/vm/managed_values.h"
        "${PROJECT_SOURCE_DIR}/src/vm/monitor_state.h"
        "${PROJECT_SOURCE_DIR}/src/vm/object_ops.h"
        "${PROJECT_SOURCE_DIR}/src/vm/resource_ownership.h"
        "${PROJECT_SOURCE_DIR}/src/vm/resource_windows.h"
        "${PROJECT_SOURCE_DIR}/src/vm/static_state.h"
        "${PROJECT_SOURCE_DIR}/src/vm/thread_identity.h")
    if(NOVACLR_MSVC_SOURCE_DEPENDENCIES)
        # Update the explicit inventory when introducing a new project header.
        set(inventory "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/novaclr-headers.txt")
        file(CONFIGURE OUTPUT "${inventory}" CONTENT "${novaclr_headers}\n" @ONLY)
        set(novaclr_headers "${inventory}" "${novaclr_dep_writer}")
    endif()
endif()

include(CTest)
find_package(Threads REQUIRED)

function(novaclr_configure_target target)
    set_target_properties(${target} PROPERTIES
        C_STANDARD 11 C_STANDARD_REQUIRED YES C_EXTENSIONS NO
        CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /WX /utf-8)
        if(novaclr_headers)
            get_target_property(sources ${target} SOURCES)
            set_property(SOURCE ${sources} APPEND PROPERTY OBJECT_DEPENDS "${novaclr_headers}")
        endif()
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Werror)
    endif()
endfunction()

# Single R7 build graph. Add a source only when its phase has a real consumer.
# Generated packages replace only the default archive member. Never combine it
# with a caller in a unity translation unit.
set_source_files_properties(src/runtime/static_package.cpp PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
add_library(novaclr STATIC
    src/aot/managed_ir.cpp
    src/aot/mixed_manifest.cpp
    src/bcl/net10/alignment_projection.cpp
    src/bcl/net10/array_assignment.cpp
    src/bcl/net10/array_type_query.cpp
    src/bcl/net10/array_view.cpp
    src/bcl/net10/metadata_view.cpp
    src/bcl/net10/delegate_view.cpp
    src/bcl/net10/arg_iterator.cpp
    src/bcl/net10/argument_frames.cpp
    src/bcl/net10/assembly_query.cpp
    src/bcl/net10/class_constructor.cpp
    src/bcl/net10/clone_view.cpp
    src/bcl/net10/configuration_facts.cpp
    src/bcl/net10/core_bootstrap.cpp
    src/bcl/net10/fail_fast.cpp
    src/bcl/net10/field_span.cpp
    src/bcl/net10/lifetime_services.cpp
    src/bcl/net10/tracing_services.cpp
    src/bcl/net10/atomic_view.cpp
    src/bcl/net10/bitconverter_write.cpp
    src/bcl/net10/managed_services.cpp
    src/bcl/net10/matrix_views.cpp
    src/bcl/net10/pinned_move.cpp
    src/bcl/net10/platform_sync_services.cpp
    src/bcl/net10/resource_access.cpp
    src/bcl/net10/resource_reader.cpp
    src/bcl/net10/resource_services.cpp
    src/bcl/net10/restricted_site.cpp
    src/bcl/net10/service_catalog.cpp
    src/bcl/net10/simd_views.cpp
    src/bcl/net10/span_address_ops.cpp
    src/bcl/net10/span_return.cpp
    src/bcl/net10/stack_span.cpp
    src/bcl/net10/string_constructor.cpp
    src/bcl/net10/type_queries.cpp
    src/bcl/net10/windows_locale_service.cpp
    src/bcl/net10/windows_locale_site.cpp
    src/gc/precise_heap.cpp
    src/host/api.cpp
    src/il/borrow.cpp
    src/il/write_summary.cpp
    src/il/decode.cpp
    src/il/eh_verify.cpp
    src/il/facts.cpp
    src/il/transfer.cpp
    src/il/verify.cpp
    src/interp/float_ops.cpp
    src/interp/numeric.cpp
    src/interp/slot_code.cpp
    src/interp/slot_machine.cpp
    src/loader/framework_input.cpp
    src/metadata/cli_image.cpp
    src/metadata/cli_pe.cpp
    src/metadata/cli_signature.cpp
    src/metadata/cli_tables.cpp
    src/metadata/manifest_resource.cpp
    src/pal/windows_thread_id.cpp
    src/pal/windows_locale.cpp
    src/prepare/call_plan.cpp
    src/prepare/dispatch_plan.cpp
    src/prepare/enumeration_proof.cpp
    src/prepare/field_facts.cpp
    src/prepare/managed_calli.cpp
    src/prepare/write_analysis.cpp
    src/prepare/managed_plan.cpp
    src/prepare/null_borrows.cpp
    src/prepare/local_alloc.cpp
    src/prepare/pinned_string.cpp
    src/prepare/stack_struct_view.cpp
    src/prepare/runtime_type.cpp
    src/prepare/scalar.cpp
    src/runtime/call_driver.cpp
    src/runtime/catalog.cpp
    src/runtime/cooperative_driver.cpp
    src/runtime/core_activation.cpp
    src/runtime/exception_factory.cpp
    src/runtime/lifecycle.cpp
    src/runtime/mixed_calls.cpp
    src/runtime/scalar_backend.cpp
    src/runtime/static_binding.cpp
    src/runtime/static_package.cpp
    src/runtime/tracing_session.cpp
    src/threading/callback_registry.cpp
    src/threading/completion_queue.cpp
    src/threading/execution_gate.cpp
    src/types/assignability.cpp
    src/types/binding.cpp
    src/types/delegate_target.cpp
    src/types/dispatch_map.cpp
    src/types/instantiation.cpp
    src/types/layout_table.cpp
    src/types/managed_layout.cpp
    src/types/static_dispatch.cpp
    src/types/virtual_dispatch.cpp
    src/vm/assembly_borrow.cpp
    src/vm/atomic_access.cpp
    src/vm/block_ops.cpp
    src/vm/call_stack.cpp
    src/vm/delegate_object.cpp
    src/vm/exception_driver.cpp
    src/vm/exception_flow.cpp
    src/vm/literal_pool.cpp
    src/vm/managed_access.cpp
    src/vm/managed_heap.cpp
    src/vm/managed_move.cpp
    src/vm/managed_values.cpp
    src/vm/monitor_state.cpp
    src/vm/object_ops.cpp
    src/vm/resource_ownership.cpp
    src/vm/resource_windows.cpp
    src/vm/static_state.cpp)
if(WIN32)
    target_sources(novaclr PRIVATE src/pal/windows_timer.cpp src/threading/timer_producer.cpp)
endif()
if(MSVC)
    # Debug iterators allocate a proxy in noexcept container constructors.
    # Propagate the matching STL ABI to C++ users of the static archive.
    target_compile_definitions(novaclr PUBLIC
        "$<$<AND:$<CONFIG:Debug>,$<COMPILE_LANGUAGE:CXX>>:_ITERATOR_DEBUG_LEVEL=0>")
endif()
novaclr_configure_target(novaclr)
target_include_directories(novaclr
    PUBLIC
        "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
        "$<INSTALL_INTERFACE:include>"
    PRIVATE src)
target_link_libraries(novaclr PRIVATE Threads::Threads)
if(WIN32)
    # System SHA-256 provider for explicit framework authentication.
    target_link_libraries(novaclr PRIVATE bcrypt)
endif()
if(EMSCRIPTEN)
    # Validation uses cold C++ throws. A disabled exception runtime would turn
    # a rejected input into a process exit instead of returning a status.
    target_compile_options(novaclr PRIVATE -fwasm-exceptions)
    target_link_options(novaclr INTERFACE -fwasm-exceptions)
endif()

install(TARGETS novaclr EXPORT NovaCLRTargets ARCHIVE DESTINATION lib)
install(FILES include/novaclr/api.h DESTINATION include/novaclr)
install(EXPORT NovaCLRTargets NAMESPACE NovaCLR:: DESTINATION lib/cmake/NovaCLR)
install(FILES cmake/NovaCLRConfig.cmake DESTINATION lib/cmake/NovaCLR)

# The generator consumes the checked frontend. The runtime has no link,
# include, install-interface or generated-source dependency on the tool.
if(NOVACLR_BUILD_AOT_TOOL)
    add_executable(ncr_aot tools/aot/kernel/emit.cpp tools/aot/kernel/package.cpp)
    if(novaclr_headers AND NOT NOVACLR_MSVC_SOURCE_DEPENDENCIES)
        set_property(SOURCE tools/aot/kernel/emit.cpp tools/aot/kernel/package.cpp
            APPEND PROPERTY OBJECT_DEPENDS "${PROJECT_SOURCE_DIR}/tools/aot/kernel/emit.h")
    endif()
    novaclr_configure_target(ncr_aot)
    target_include_directories(ncr_aot PRIVATE src)
    target_link_libraries(ncr_aot PRIVATE novaclr)
    install(TARGETS ncr_aot RUNTIME DESTINATION bin)
    install(FILES src/aot/static_package.h src/aot/mixed.h DESTINATION share/novaclr/aot)
endif()

if(BUILD_TESTING)
    function(kernel_test name source)
        set(target kernel_${name})
        add_executable(${target} "tests/kernel/${source}")
        novaclr_configure_target(${target})
        target_include_directories(${target} PRIVATE src)
        target_link_libraries(${target} PRIVATE novaclr Threads::Threads)
        add_test(NAME kernel.${name} COMMAND ${target} ${ARGN})
        set_tests_properties(kernel.${name} PROPERTIES TIMEOUT 60)
    endfunction()

    kernel_test(abi abi/contract.c)
    kernel_test(ownership abi/ownership.cpp)
    kernel_test(generation abi/generation.cpp)
    kernel_test(signature metadata/signature_test.cpp)
    kernel_test(tables metadata/tables_test.cpp)
    kernel_test(decode ir/decode_test.cpp)
    kernel_test(verify ir/verify_test.cpp)
    kernel_test(block_decode il/block_decode_test.cpp)
    kernel_test(tail_decode il/tail_decode_test.cpp)
    kernel_test(tail_slot ir/tail_slot_test.cpp)
    kernel_test(typed_verify ir/typed_verify_test.cpp)
    kernel_test(tail_verify ir/tail_verify_test.cpp)
    kernel_test(numeric_decode il/numeric_decode_test.cpp)
    kernel_test(block_transfer ir/block_transfer_test.cpp)
    if(WIN32 AND CMAKE_SIZEOF_VOID_P EQUAL 8)
        kernel_test(atomic_bits vm/atomic_bits_test.cpp)
        kernel_test(atomic_gc vm/atomic_gc_test.cpp)
        kernel_test(batch batch/batch_test.cpp)
        target_sources(kernel_batch PRIVATE src/aot/verified_batch.cpp)
    endif()
    kernel_test(block vm/block_test.cpp)
    kernel_test(float_machine ir/float_machine_test.cpp)
    kernel_test(float_transfer ir/float_transfer_test.cpp)
    kernel_test(numeric_machine ir/numeric_machine_test.cpp)
    kernel_test(numeric_transfer ir/numeric_transfer_test.cpp)
    kernel_test(encoding ir/encoding_test.cpp)
    kernel_test(execute ir/execute_test.cpp)
    kernel_test(stack vm/stack_test.cpp)
    kernel_test(static vm/static_test.cpp)
    kernel_test(deferred gc/deferred_test.cpp)
    kernel_test(heap gc/heap_test.cpp)
    kernel_test(layout types/layout_test.cpp)
    kernel_test(access vm/access_test.cpp)
    kernel_test(exception vm/exception_test.cpp)
    kernel_test(managed_values vm/managed_values_test.cpp)
    kernel_test(monitor vm/monitor_test.cpp)
    kernel_test(resource_ownership vm/resource_ownership_test.cpp)
    kernel_test(local_alloc vm/local_alloc_test.cpp)
    if(WIN32)
        kernel_test(windows_locale pal/windows_locale_test.cpp)
    endif()
    kernel_test(managed_width vm/managed_width_test.cpp)
    kernel_test(write_summary il/write_summary_test.cpp)
    kernel_test(borrow ir/borrow_test.cpp)
    kernel_test(managed_verify ir/managed_verify_test.cpp)
    kernel_test(fnptr_aot ir/fnptr_aot_test.cpp)
    kernel_test(transfer ir/transfer_test.cpp)
    kernel_test(facts il/facts_test.cpp)
    kernel_test(float_facts il/float_facts_test.cpp)
    kernel_test(pressure gc/pressure_test.cpp)
    kernel_test(managed_move vm/managed_move_test.cpp)
    kernel_test(frame_borrow typed/frame_borrow_test.cpp)

    kernel_test(gate threading/gate_test.cpp)
    kernel_test(gate_heap threading/gate_heap_test.cpp)
    kernel_test(completion threading/completion_test.cpp)
    kernel_test(callback threading/callback_test.cpp)
    kernel_test(callback_gate threading/callback_gate_test.cpp)
    kernel_test(incremental gc/incremental_test.cpp)
    kernel_test(incremental_gate gc/incremental_gate_test.cpp)
    kernel_test(incremental_access vm/incremental_access_test.cpp)
    if(WIN32)
        kernel_test(timer_producer threading/timer_producer_test.cpp)
    endif()

    set(NOVACLR_CASES "" CACHE FILEPATH "Path to the independently built KernelCases.dll")
    set(NOVACLR_PROBE "" CACHE FILEPATH "Path to the independently built Probe.dll")
    if(NOVACLR_CASES OR NOVACLR_PROBE)
        if(NOT EXISTS "${NOVACLR_CASES}" OR NOT EXISTS "${NOVACLR_PROBE}"
                OR NOVACLR_CASES STREQUAL NOVACLR_PROBE)
            message(FATAL_ERROR "Supply both distinct KernelCases.dll and Probe.dll inputs")
        endif()
        kernel_test(pe metadata/pe_test.cpp "${NOVACLR_CASES}" "${NOVACLR_PROBE}")
        kernel_test(image metadata/image_test.cpp "${NOVACLR_CASES}" "${NOVACLR_PROBE}")
        kernel_test(prepare ir/prepare_test.cpp "${NOVACLR_CASES}")
        kernel_test(faults abi/faults.cpp "${NOVACLR_CASES}" "${NOVACLR_PROBE}")
        kernel_test(instantiation types/instantiation_test.cpp "${NOVACLR_CASES}" "${NOVACLR_PROBE}")
        kernel_test(obligations ir/obligations_test.cpp "${NOVACLR_CASES}")
        kernel_test(plan ir/plan_test.cpp "${NOVACLR_CASES}")
        kernel_test(driver vm/call_driver_test.cpp "${NOVACLR_CASES}")
        if(WIN32 AND CMAKE_SIZEOF_VOID_P EQUAL 8)
            kernel_test(timer_vm threading/timer_vm_test.cpp "${NOVACLR_CASES}")
            kernel_test(timer_context threading/timer_context_test.cpp "${NOVACLR_CASES}")
        endif()
        kernel_test(cache abi/cache.cpp "${NOVACLR_CASES}" "${NOVACLR_PROBE}")
        kernel_test(eh_verify il/eh_verify_test.cpp "${NOVACLR_CASES}")
        kernel_test(seal_eviction_order static/seal_eviction_order_test.cpp "${NOVACLR_CASES}" "${NOVACLR_PROBE}")
    endif()

    set(NOVACLR_CALLS "" CACHE FILEPATH "Path to the independently built Calls.dll")
    if(NOVACLR_CALLS)
        if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8 OR NOT NOVACLR_CASES OR NOT NOVACLR_PROBE
                OR NOT EXISTS "${NOVACLR_CALLS}" OR IS_DIRECTORY "${NOVACLR_CALLS}"
                OR NOVACLR_CALLS STREQUAL NOVACLR_CASES OR NOVACLR_CALLS STREQUAL NOVACLR_PROBE)
            message(FATAL_ERROR "Supply distinct Calls.dll, KernelCases.dll and Probe.dll inputs on Windows x64")
        endif()
        kernel_test(cooperative_driver threading/cooperative_driver_test.cpp
            "${NOVACLR_CASES}" "${NOVACLR_CALLS}")
        if(NOVACLR_BUILD_AOT_TOOL)
            set(provider "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/ncr_static_calls.cpp")
            add_custom_command(OUTPUT "${provider}"
                COMMAND "${CMAKE_COMMAND}" -E rm -f "${provider}"
                COMMAND ncr_aot "${provider}" 77 scalar root Sample.Calls Twice "i32(i32)" "${NOVACLR_CALLS}"
                DEPENDS ncr_aot "${NOVACLR_CALLS}"
                VERBATIM)
            kernel_test(static_calls static/host.c linked "${NOVACLR_CALLS}")
            target_sources(kernel_static_calls PRIVATE "${provider}")
        else()
            kernel_test(static_calls static/host.c absent "${NOVACLR_CALLS}")
        endif()
    endif()

    set(NOVACLR_FRAMEWORK_DIR "" CACHE PATH "Directory with win-x64 .NET 10.0.14 implementation DLLs")
    if(NOVACLR_FRAMEWORK_DIR)
        if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8 OR NOT NOVACLR_CASES OR NOT NOVACLR_PROBE)
            message(FATAL_ERROR "Framework tests require Windows x64 and both application DLLs")
        endif()
        set(core "${NOVACLR_FRAMEWORK_DIR}/System.Private.CoreLib.dll")
        set(runtime "${NOVACLR_FRAMEWORK_DIR}/System.Runtime.dll")
        set(collections "${NOVACLR_FRAMEWORK_DIR}/System.Collections.dll")
        set(console "${NOVACLR_FRAMEWORK_DIR}/System.Console.dll")
        foreach(item IN ITEMS "${core}" "${runtime}" "${collections}" "${console}")
            if(NOT EXISTS "${item}" OR IS_DIRECTORY "${item}")
                message(FATAL_ERROR "Missing framework implementation: ${item}")
            endif()
        endforeach()
        set(framework "${core}" "${runtime}" "${collections}")
        kernel_test(framework_input loader/framework_input_test.cpp ${framework} "${console}")
        kernel_test(core_bootstrap bcl/core_bootstrap_test.cpp ${framework} "${NOVACLR_CASES}")
        kernel_test(core_activation bcl/core_activation_test.cpp "${core}")
        kernel_test(windows_locale_site bcl/windows_locale_site_test.cpp "${core}")
        kernel_test(catalog bcl/catalog_test.cpp "${NOVACLR_CASES}" ${framework})
        kernel_test(managed_services bcl/managed_services_test.cpp "${NOVACLR_CASES}" ${framework})
        kernel_test(dispatch_framework types/dispatch_framework_test.cpp "${NOVACLR_CASES}" ${framework})
        kernel_test(windows_thread_id bcl/windows_thread_id_test.cpp "${NOVACLR_CASES}" "${NOVACLR_FRAMEWORK_DIR}")
        kernel_test(framework_binding types/framework_binding_test.cpp "${NOVACLR_CASES}" "${NOVACLR_FRAMEWORK_DIR}")
        kernel_test(framework_instance types/framework_instance_test.cpp "${NOVACLR_CASES}" "${NOVACLR_FRAMEWORK_DIR}")
        kernel_test(layout_table types/layout_table_test.cpp "${NOVACLR_CASES}" "${NOVACLR_FRAMEWORK_DIR}")
        kernel_test(host_roots vm/host_roots_test.cpp "${NOVACLR_FRAMEWORK_DIR}")
        kernel_test(managed_heap vm/managed_heap_test.cpp "${NOVACLR_CASES}" ${framework})
        kernel_test(resource_windows vm/resource_windows_test.cpp "${NOVACLR_FRAMEWORK_DIR}")
        kernel_test(managed_plan ir/managed_plan_test.cpp "${NOVACLR_CASES}" "${NOVACLR_FRAMEWORK_DIR}")
        kernel_test(cooperative_managed threading/cooperative_managed_test.cpp
            "${NOVACLR_CASES}" "${NOVACLR_FRAMEWORK_DIR}")
        kernel_test(managed_driver vm/managed_driver_test.cpp "${NOVACLR_CASES}" "${NOVACLR_FRAMEWORK_DIR}")
        kernel_test(object_ops vm/object_ops_test.cpp "${NOVACLR_CASES}" "${NOVACLR_FRAMEWORK_DIR}")
        kernel_test(framework_facts il/framework_facts_test.cpp "${NOVACLR_CASES}" "${core}")
        kernel_test(alignment_projection bcl/alignment_projection_test.cpp "${core}")
        kernel_test(array_view bcl/array_view_test.cpp "${core}" "${runtime}")
        kernel_test(metadata_view bcl/metadata_view_test.cpp "${core}" "${runtime}")
        kernel_test(assignment bcl/assignment_test.cpp "${NOVACLR_CASES}" "${NOVACLR_FRAMEWORK_DIR}")
        kernel_test(fill_path bcl/fill_path_test.cpp "${NOVACLR_CASES}" "${NOVACLR_FRAMEWORK_DIR}")
        kernel_test(pinned_move bcl/pinned_move_test.cpp "${core}")
        kernel_test(pinned_string ir/pinned_string_test.cpp "${core}")
        kernel_test(local_alloc_plan ir/local_alloc_plan_test.cpp "${core}")
        kernel_test(local_alloc_rva bcl/local_alloc_rva_test.cpp "${core}")
        kernel_test(stack_struct_view bcl/stack_struct_view_test.cpp "${core}")
        kernel_test(dict_comparer bcl/dict_comparer_test.cpp "${core}")
        kernel_test(runtime_type_namespace bcl/runtime_type_namespace_test.cpp "${core}")
        kernel_test(runtime_type_queries bcl/runtime_type_queries_test.cpp "${core}")
        kernel_test(wave14_runtime_type bcl/wave14_runtime_type_test.cpp "${core}")
        kernel_test(span_search bcl/span_search_test.cpp "${core}")
        kernel_test(index_of_any_except bcl/index_of_any_except_test.cpp "${core}")
        kernel_test(readonly_span_search bcl/readonly_span_search_test.cpp "${core}")
        kernel_test(math_bitconverter bcl/math_bitconverter_test.cpp "${core}")
        kernel_test(wave14_bitconv_math bcl/wave14_bitconv_math_test.cpp "${core}")
        kernel_test(simd_core bcl/simd_core_test.cpp "${core}")
        kernel_test(interlocked_generic bcl/interlocked_generic_test.cpp "${core}")
        kernel_test(identity_volatile bcl/identity_volatile_test.cpp "${core}")
        kernel_test(unsafe_address_ops bcl/unsafe_address_ops_test.cpp "${core}")
        kernel_test(wave14_atomic_address bcl/wave14_atomic_address_test.cpp "${core}")
        kernel_test(matrix_views bcl/matrix_views_test.cpp "${core}")
        kernel_test(bit_cast_identity bcl/bit_cast_identity_test.cpp "${core}")
        kernel_test(array_get_value bcl/array_get_value_test.cpp "${core}")
        kernel_test(array_assign_cast bcl/array_assign_cast_test.cpp "${core}")
        kernel_test(lifetime_services bcl/lifetime_services_test.cpp "${NOVACLR_CASES}" "${NOVACLR_FRAMEWORK_DIR}")
        kernel_test(tracing_services bcl/tracing_services_test.cpp "${NOVACLR_FRAMEWORK_DIR}")
        kernel_test(r9_manifest_resources bcl/r9_manifest_resources_test.cpp "${NOVACLR_FRAMEWORK_DIR}")
        kernel_test(wave15_r9_platform_sync bcl/wave15_r9_platform_sync_test.cpp "${NOVACLR_FRAMEWORK_DIR}")
        kernel_test(finalizer_oracle runtime/finalizer_oracle_test.cpp "${NOVACLR_FRAMEWORK_DIR}")
        kernel_test(finalizer_unified runtime/finalizer_unified_test.cpp "${NOVACLR_FRAMEWORK_DIR}")
        kernel_test(cwt_lifetime runtime/cwt_lifetime_test.cpp "${NOVACLR_FRAMEWORK_DIR}")
        kernel_test(finalizer_aot static/finalizer_aot_test.cpp "${NOVACLR_FRAMEWORK_DIR}")
        kernel_test(profile_abi profile/profile_test.cpp "${NOVACLR_CASES}" "${NOVACLR_FRAMEWORK_DIR}")
        kernel_test(tracing_e2e runtime/tracing_e2e_test.cpp "${NOVACLR_FRAMEWORK_DIR}")
        if(WIN32)
            kernel_test(tracing_win32_etw runtime/tracing_win32_etw_test.cpp "${NOVACLR_FRAMEWORK_DIR}")
            target_link_libraries(kernel_tracing_win32_etw PRIVATE advapi32)
        endif()
        kernel_test(shadow_failfast termination/shadow_failfast_test.cpp "${NOVACLR_FRAMEWORK_DIR}")
        kernel_test(managed_poll_budget mixed/managed_poll_budget_test.cpp "${NOVACLR_CASES}" "${NOVACLR_FRAMEWORK_DIR}")
        kernel_test(callback_controls host_values/callback_controls_test.cpp "${NOVACLR_FRAMEWORK_DIR}")
        kernel_test(borrow_stack_growth ir/borrow_stack_growth_test.cpp "${NOVACLR_FRAMEWORK_DIR}")
        kernel_test(finalizer_override vm/finalizer_override_test.cpp "${NOVACLR_FRAMEWORK_DIR}")
        kernel_test(arg_iterator typed/arg_iterator_test.cpp "${core}")
        kernel_test(wave14_borrow_prover bcl/wave14_borrow_prover_test.cpp "${core}")
    endif()
endif()
