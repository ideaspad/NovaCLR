cmake_minimum_required(VERSION 3.20)
project(NovaCLR LANGUAGES C CXX)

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
    file(GLOB_RECURSE novaclr_headers CONFIGURE_DEPENDS
        "${PROJECT_SOURCE_DIR}/src/*.h" "${PROJECT_SOURCE_DIR}/src/*.inc"
        "${PROJECT_SOURCE_DIR}/tools/*.h" "${PROJECT_SOURCE_DIR}/tests/*.h"
        "${PROJECT_SOURCE_DIR}/tests/*.inc")
    list(APPEND novaclr_headers "${PROJECT_SOURCE_DIR}/docs/contracts/novaclr.h")
    if(NOVACLR_MSVC_SOURCE_DEPENDENCIES)
        # A newly added header can shadow an older include or change
        # __has_include. Only a change to the inventory invalidates all objects.
        set(inventory "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/novaclr-headers.txt")
        file(CONFIGURE OUTPUT "${inventory}" CONTENT "${novaclr_headers}\n" @ONLY)
        set(novaclr_headers "${inventory}" "${novaclr_dep_writer}")
    endif()
endif()

include(CTest)
option(NOVACLR_CORELIB_TESTS "Verify .NET 10.0.10 win-x64 layouts and managed test inputs" OFF)
set(NOVACLR_WASM_CORELIB "" CACHE FILEPATH "Optional pinned browser-wasm NativeAOT CoreLib for cross-target tests")
if(NOVACLR_WASM_CORELIB AND NOT (BUILD_TESTING AND NOVACLR_CORELIB_TESTS AND EXISTS "${NOVACLR_WASM_CORELIB}"))
    message(FATAL_ERROR "NOVACLR_WASM_CORELIB needs an existing DLL, BUILD_TESTING and NOVACLR_CORELIB_TESTS")
endif()
option(NOVACLR_COMPAT_TESTS "Build .NET 10 compatibility and C# 14 differential tests" OFF)
option(NOVACLR_NUMERICS_AVX2 "Build for x64 AVX2 with 256-bit System.Numerics.Vector<T>" OFF)
if(NOVACLR_NUMERICS_AVX2)
    if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "MSVC" OR NOT CMAKE_CXX_COMPILER_ARCHITECTURE_ID STREQUAL "x64")
        message(FATAL_ERROR "NOVACLR_NUMERICS_AVX2 requires the x64 MSVC toolchain")
    endif()
    # Width is a layout decision. The library and the private audit hosts
    # compiling the same VM sources must agree, even for a scalar caller.
    add_compile_definitions(NOVACLR_NUMERICS_AVX2)
    set_source_files_properties(src/vm/typed/linked_sequence.cpp PROPERTIES COMPILE_OPTIONS "/arch:AVX2")
endif()
option(NOVACLR_AOT_TESTS "Build the scalar AOT bridge experiments" OFF)
option(NOVACLR_SDK_EXTENSIONS "Build the local CoreLib and AOT SDK extensions" OFF)
if(NOVACLR_SDK_EXTENSIONS AND NOT (BUILD_TESTING AND NOVACLR_CORELIB_TESTS AND NOVACLR_AOT_TESTS))
    message(FATAL_ERROR "SDK extensions require BUILD_TESTING, NOVACLR_CORELIB_TESTS and NOVACLR_AOT_TESTS")
endif()
option(NOVACLR_AOT_REFS "Generate managed reference methods for the CoreLib tests" OFF)
if(NOVACLR_AOT_REFS AND NOT NOVACLR_CORELIB_TESTS)
    message(FATAL_ERROR "NOVACLR_AOT_REFS requires NOVACLR_CORELIB_TESTS")
endif()
option(NOVACLR_DHE_TESTS "Build the native startup routing experiments" OFF)

function(novaclr_configure_target target)
    set_target_properties(${target} PROPERTIES
        C_STANDARD 11 C_STANDARD_REQUIRED YES C_EXTENSIONS NO
        CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /WX /utf-8)
        get_target_property(sources ${target} SOURCES)
        # Both the typed executor and managed call binder can exceed
        # the COFF section limit in optimized MSVC builds (C1128).
        foreach(source IN LISTS sources)
            if(source MATCHES "(^|/)src/vm/(typed/execute|managed_calls)[.]cpp$")
                set_source_files_properties("${source}" PROPERTIES COMPILE_OPTIONS "/bigobj")
            endif()
        endforeach()
        if(novaclr_headers)
            set_property(SOURCE ${sources} APPEND PROPERTY OBJECT_DEPENDS "${novaclr_headers}")
        endif()
    elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(${target} PRIVATE -Wall -Wextra -Werror)
    endif()
endfunction()

add_library(novaclr STATIC
    src/base/sha256.cpp
    src/host/context.cpp
    src/host/diagnostic.cpp
    src/host/loader.cpp
    src/host/invoke.cpp
    src/metadata/pe.cpp
    src/metadata/tables.cpp
    src/metadata/signature.cpp
    src/metadata/image.cpp
    src/metadata/assembly_refs.cpp
    src/metadata/type_spec.cpp
    src/vm/loading/load_context.cpp
    src/metadata/field_data.cpp
    src/vm/typed/bind.cpp
    src/vm/typed/attribute_bind.cpp
    src/vm/typed/appdomain.cpp
    src/vm/typed/binary.cpp
    src/vm/typed/bit_converter.cpp
    src/vm/typed/composite.cpp
    src/vm/typed/split_span.cpp
    src/vm/typed/path_value.cpp
    src/vm/typed/string_join.cpp
    src/vm/typed/late_binding.cpp
    src/vm/typed/varargs.cpp
    src/vm/typed/strong_box.cpp
    src/vm/typed/literal_catalog.cpp
    src/vm/typed/dependency_resolver.cpp
    src/vm/typed/value_base.cpp
    src/vm/typed/color_value.cpp
    src/vm/typed/geometry.cpp
    src/vm/typed/date_value.cpp
    src/vm/typed/time_value.cpp
    src/vm/typed/guid_value.cpp
    src/bcl/net10/encoding/utf8.cpp
    src/bcl/net10/encoding/utf16.cpp
    src/bcl/net10/json/reader.cpp
    src/vm/typed/list_value.cpp
    src/vm/typed/async_bind.cpp
    src/vm/typed/async_machine.cpp
    src/vm/typed/task_span.cpp
    src/vm/typed/task_value.cpp
    src/vm/typed/convert_value.cpp
    src/vm/typed/xml_value.cpp
    src/vm/typed/runtime_helper.cpp
    src/vm/typed/uri_value.cpp
    src/bcl/net10/uri/uri.cpp
    src/vm/typed/memory_manager.cpp
    src/vm/typed/observer.cpp
    src/vm/typed/decimal_value.cpp
    src/vm/typed/math_scalar.cpp
    src/vm/typed/reference_span.cpp
    src/vm/typed/builder.cpp
    src/vm/typed/exception_extra.cpp
    src/vm/typed/field_ref.cpp
    src/vm/typed/finalization.cpp
    src/vm/typed/rune.cpp
    src/vm/typed/array_callback.cpp
    src/vm/typed/assembly_context.cpp
    src/vm/typed/char_span.cpp
    src/vm/typed/dynamic_bind.cpp
    src/vm/typed/enum_bind.cpp
    src/vm/typed/interpolated.cpp
    src/vm/typed/memory_view.cpp
    src/vm/typed/nullable.cpp
    src/vm/typed/segment.cpp
    src/vm/typed/value_tuple.cpp
    src/vm/typed/array_bind.cpp
    src/vm/typed/char_bind.cpp
    src/vm/typed/throw_bind.cpp
    src/vm/typed/delegate_bind.cpp
    src/vm/typed/native_integer.cpp
    src/vm/typed/span_bind.cpp
    src/vm/typed/string_bind.cpp
    src/vm/typed/tuple_bind.cpp
    src/vm/typed/decode.cpp
    src/vm/typed/delegates.cpp
    src/vm/typed/dispatch.cpp
    src/vm/typed/execute.cpp
    src/vm/typed/handlers.cpp
    src/vm/typed/module.cpp
    src/vm/typed/linked_format.cpp
    src/vm/typed/linked_interpolation.cpp
    src/vm/typed/linked_type_test.cpp
    src/vm/typed/linked_resource.cpp
    src/vm/typed/linked_signature.cpp
    src/vm/typed/instance_imports.cpp
    src/vm/typed/linked_scalar.cpp
    src/vm/typed/linked_sequence.cpp
    src/vm/typed/linked_method_spec.cpp
    src/vm/typed/linked_conversion.cpp
    src/vm/typed/linked_conversion_callsite.cpp
    src/vm/typed/static_interface_target.cpp
    src/vm/typed/linked_try_span.cpp
    src/vm/typed/linked_span.cpp
    src/vm/typed/linked_list_add.cpp
    src/vm/typed/linked_list_item.cpp
    src/vm/typed/linked_list_span.cpp
    src/vm/typed/plan.cpp
    src/vm/typed/generic_field.cpp
    src/vm/typed/signatures.cpp
    src/vm/typed/storage.cpp
    src/vm/typed/verify.cpp
    src/vm/reflection/attributes.cpp
    src/vm/typed/blocks.cpp
    src/vm/reflection/catalog.cpp
    src/vm/reflection/generic.cpp
    src/vm/reflection/invoke.cpp
    src/vm/typed/values.cpp
    src/vm/typed/numbers.cpp
    src/vm/numerics/wide.cpp
    src/vm/collections/runtime/containers.cpp
    src/vm/linq/query.cpp
    src/metadata/generic_constraints.cpp
    src/metadata/linked_generic.cpp
    src/metadata/method_identity.cpp
    src/vm/typed/strings.cpp
    src/vm/typed/value_layout.cpp
    src/metadata/user_string.cpp
    src/vm/text/string.cpp
    src/vm/registry.cpp
    src/vm/managed_calls.cpp
    src/ir/program.cpp
    src/interp/execute.cpp
    src/gc/heap.cpp
    src/threading/coordinator.cpp
    src/bcl/net10/corelib.cpp
    src/bcl/net10/class_layout.cpp
    src/vm/dispatch/dispatch.cpp
    src/vm/generics/execute.cpp
    src/vm/objects/execute.cpp
    src/vm/semantics/binding.cpp
    src/vm/semantics/execute.cpp
    src/vm/semantics/instances.cpp
    src/vm/semantics/span.cpp
    src/vm/semantics/exceptions.cpp)
novaclr_configure_target(novaclr)
target_include_directories(novaclr PRIVATE src)
find_package(Threads REQUIRED)
target_link_libraries(novaclr PRIVATE Threads::Threads)
target_include_directories(novaclr PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/docs/contracts>"
    "$<INSTALL_INTERFACE:include>")

# Keep the fixed SDK inventory separate from the relocatable CMake metadata.
install(TARGETS novaclr EXPORT NovaCLRTargets ARCHIVE DESTINATION lib COMPONENT NovaCLRBase)
install(FILES docs/contracts/novaclr.h DESTINATION include COMPONENT NovaCLRBase)
install(EXPORT NovaCLRTargets NAMESPACE NovaCLR:: DESTINATION lib/cmake/NovaCLR)
install(FILES cmake/NovaCLRConfig.cmake DESTINATION lib/cmake/NovaCLR)

if(BUILD_TESTING)
    find_package(Python3 3.11 REQUIRED COMPONENTS Interpreter)

    function(novaclr_add_test target source)
        add_executable(${target} ${source})
        novaclr_configure_target(${target})
        target_link_libraries(${target} PRIVATE novaclr)
        add_test(NAME ${target} COMMAND ${target} ${ARGN})
        set_tests_properties(${target} PROPERTIES TIMEOUT 90)
    endfunction()

    novaclr_add_test(context_consumer docs/examples/context_consumer.c)
    novaclr_add_test(diagnostic_test tests/host/diagnostic_test.c)
    novaclr_add_test(context_test tests/host/context_test.cpp)
    novaclr_add_test(concurrency_test tests/host/concurrency_test.cpp)
    target_include_directories(context_test PRIVATE src/host)
    target_include_directories(concurrency_test PRIVATE src/host)
    target_link_libraries(concurrency_test PRIVATE Threads::Threads)

    function(novaclr_internal_test target source)
        novaclr_add_test(${target} ${source} ${ARGN})
        target_include_directories(${target} PRIVATE src)
    endfunction()

    novaclr_internal_test(pe_test tests/metadata/pe_test.cpp)
    novaclr_internal_test(tables_test tests/metadata/tables_test.cpp)
    novaclr_internal_test(signature_test tests/metadata/signature_test.cpp)
    novaclr_internal_test(program_test tests/ir/program_test.cpp)
    novaclr_internal_test(execute_test tests/interp/execute_test.cpp)
    novaclr_internal_test(coordinator_test tests/threading/coordinator_test.cpp)
    novaclr_internal_test(heap_test tests/gc/heap_test.cpp)
    novaclr_internal_test(slot_test tests/gc/slot_test.cpp)
    novaclr_internal_test(thread_roots_test tests/gc/thread_roots_test.cpp)
    novaclr_internal_test(semantics_tests tests/semantics/semantics_tests.cpp)

    # Build the test inputs only in the binary tree. The library itself
    # neither starts dotnet nor reads files by path.
    set(fixtures "${CMAKE_CURRENT_BINARY_DIR}/fixtures")
    set(probe "${fixtures}/original/Probe.dll")
    add_test(NAME make_fixtures COMMAND Python3::Interpreter -B
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/metadata/fixtures.py" "${fixtures}")
    set_tests_properties(make_fixtures PROPERTIES FIXTURES_SETUP probe TIMEOUT 360)
    novaclr_add_test(loader_consumer tests/metadata/loader_consumer.c "${probe}")
    novaclr_add_test(invalid_image_test tests/metadata/invalid_image_test.cpp "${probe}")
    novaclr_internal_test(identity_test tests/metadata/identity_test.cpp "${fixtures}")
    novaclr_internal_test(ownership_test tests/metadata/ownership_test.cpp "${probe}")
    novaclr_internal_test(invoke_test tests/host/invoke_test.cpp "${probe}")
    novaclr_internal_test(scalar_rejection_test tests/scalar/scalar_rejection_test.cpp "${probe}")
    novaclr_add_test(scalar_consumer tests/scalar/scalar_consumer.c "${probe}")
    novaclr_add_test(batch_consumer tests/scalar/batch_consumer.c "${probe}")
    novaclr_internal_test(batch_test tests/scalar/batch_test.cpp "${probe}")
    target_link_libraries(batch_test PRIVATE Threads::Threads)
    foreach(variant before after)
        add_test(NAME scalar_${variant} COMMAND scalar_consumer "${fixtures}/${variant}/Probe.dll")
    endforeach()
    add_test(NAME scalar_renamed COMMAND scalar_consumer "${fixtures}/renamed/Probe.dll" Rebound)
    set_tests_properties(loader_consumer invalid_image_test identity_test ownership_test
        invoke_test scalar_rejection_test scalar_consumer scalar_before scalar_after scalar_renamed
        batch_consumer batch_test
        PROPERTIES FIXTURES_REQUIRED probe TIMEOUT 90)

    set(bindings "${CMAKE_CURRENT_BINARY_DIR}/bindings")
    add_test(NAME make_bindings COMMAND Python3::Interpreter -B
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/metadata/bindings.py" "${bindings}")
    set_tests_properties(make_bindings PROPERTIES FIXTURES_SETUP bindings TIMEOUT 360)
    novaclr_internal_test(binding_test tests/metadata/binding_test.cpp "${bindings}")
    set_tests_properties(binding_test PROPERTIES FIXTURES_REQUIRED bindings)

    if(NOVACLR_CORELIB_TESTS)
        find_program(DOTNET_EXECUTABLE dotnet REQUIRED)
        get_filename_component(dotnet_root "${DOTNET_EXECUTABLE}" DIRECTORY)
        set(corelib "${dotnet_root}/shared/Microsoft.NETCore.App/10.0.10/System.Private.CoreLib.dll")
        set(reference "${dotnet_root}/packs/Microsoft.NETCore.App.Ref/10.0.10/ref/net10.0/System.Runtime.dll")
        if(NOT EXISTS "${corelib}" OR NOT EXISTS "${reference}")
            message(FATAL_ERROR "Need the .NET 10.0.10 win-x64 runtime and reference pack")
        endif()
        novaclr_internal_test(corelib_test tests/bcl/corelib_test.cpp "${corelib}" "${reference}" "${probe}")
        novaclr_internal_test(object_test tests/objects/object_test.cpp "${probe}" "${corelib}")
        set_tests_properties(corelib_test object_test PROPERTIES FIXTURES_REQUIRED probe TIMEOUT 180)
        function(novaclr_managed_test suite target)
            add_executable(${target} tests/${suite}/${target}.cpp)
            novaclr_configure_target(${target})
            target_include_directories(${target} PRIVATE src)
            target_link_libraries(${target} PRIVATE novaclr)
            add_test(NAME managed_${suite} COMMAND Python3::Interpreter -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/${suite}/verify.py" ${ARGN})
            set_tests_properties(managed_${suite} PROPERTIES TIMEOUT 360
                ENVIRONMENT "Platform=AnyCPU;LIB=")
        endfunction()

        set(cross_args "")
        if(NOVACLR_WASM_CORELIB)
            set(array_input "")
            if(NOVACLR_AOT_REFS)
                set(array_input "${CMAKE_CURRENT_BINARY_DIR}/tests/aot/refs/fixture/bin/Release/net10.0/Arrays.dll")
            endif()
            novaclr_internal_test(corelib_negative tests/bcl/wasm_negative/corelib_negative.cpp
                "${corelib}" "${NOVACLR_WASM_CORELIB}" ${array_input})
            add_executable(cross_plan tests/semantics/cross_plan.cpp)
            novaclr_configure_target(cross_plan)
            target_include_directories(cross_plan PRIVATE src)
            target_link_libraries(cross_plan PRIVATE novaclr)
            set(cross_args --cross-plan $<TARGET_FILE:cross_plan> --wasm-corelib "${NOVACLR_WASM_CORELIB}")
        endif()
        novaclr_managed_test(semantics c04_test --native $<TARGET_FILE:semantics_tests>
            --c04 $<TARGET_FILE:c04_test> ${cross_args})
        novaclr_managed_test(dispatch dispatch_test --native $<TARGET_FILE:dispatch_test>)
        novaclr_managed_test(generics generics_test --native $<TARGET_FILE:generics_test>)
        add_subdirectory(tests/collections)
        if(NOVACLR_AOT_REFS)
            add_subdirectory(tests/aot/refs)
            if(TARGET corelib_negative)
                add_dependencies(corelib_negative aot_refs_test)
            endif()
        endif()
    endif()

    if(NOVACLR_AOT_TESTS OR NOVACLR_DHE_TESTS)
        add_subdirectory(tools/aot)
    endif()
    if(NOVACLR_COMPAT_TESTS)
        novaclr_internal_test(member_ref_test tests/metadata/member_ref/member_ref_test.cpp "${probe}")
        set_tests_properties(member_ref_test PROPERTIES FIXTURES_REQUIRED probe)
        novaclr_internal_test(compat_ir_test tests/compat/ir/compat_ir_test.cpp)
        novaclr_internal_test(stack_types_test tests/compat/stack_types/stack_types_test.cpp)
        novaclr_internal_test(compat_numeric_test tests/compat/numeric/integer_test.cpp)
        target_compile_definitions(compat_numeric_test PRIVATE NOVACLR_NUMERIC_CORELIB)
        add_subdirectory(tests/compat/integer)
        add_subdirectory(tests/compat/assemblies)
        add_subdirectory(tests/compat/loading)
        add_subdirectory(tests/compat/context_isolation)
        add_subdirectory(tests/compat/exitcode_binding)
        add_subdirectory(tests/compat/loading/methodspec)
        add_subdirectory(tests/compat/member_scopes)
        add_subdirectory(tests/compat/loaded_resources)
        add_subdirectory(tests/compat/resource_sets)
        add_subdirectory(tests/compat/context_retention)
        add_subdirectory(tests/compat/registered_identity)
        add_subdirectory(tests/compat/linked)
        add_subdirectory(tests/compat/type_spec)
        add_subdirectory(tests/compat/enum_slots)
        novaclr_internal_test(method_signature_test tests/compat/type_spec/method_signature_test.cpp)
        novaclr_internal_test(linked_signature_test tests/compat/type_spec/linked_signature_test.cpp)
        add_subdirectory(tests/compat/type_spec/linked_locals)
        add_subdirectory(tests/compat/method_identity)
        add_subdirectory(tests/compat/method_signatures)
        add_subdirectory(tests/compat/linked_constraints)
        add_subdirectory(tests/compat/linked_frames)
        add_subdirectory(tests/compat/linked_tuples)
        add_subdirectory(tests/compat/tuple_frames)
        add_subdirectory(tests/compat/linked_byref)
        add_subdirectory(tests/compat/frame_layout)
        add_subdirectory(tests/compat/typed_frames)
        add_subdirectory(tests/compat/frame_roots)
        add_subdirectory(tests/compat/intrinsics)
        add_subdirectory(tests/compat/user_strings)
        add_subdirectory(tests/compat/language_host)
        add_subdirectory(tests/compat/field_data)
        add_subdirectory(tests/compat/instances)
        add_subdirectory(tests/compat/inherited_fields)
        add_subdirectory(tests/compat/inherited_images)
        add_subdirectory(tests/compat/virtual_images)
        add_subdirectory(tests/compat/virtual_bindings)
        add_subdirectory(tests/compat/boxing)
        add_subdirectory(tests/compat/language_variants)
        add_subdirectory(tests/compat/module_init)
        add_subdirectory(tests/compat/generic_exec)
        add_subdirectory(tests/compat/generic_storage)
        add_subdirectory(tests/compat/generic_owner_exec)
        add_subdirectory(tests/compat/priority)
        add_subdirectory(tests/compat/frame_views)
        add_subdirectory(tests/compat/native_indirect)
        add_subdirectory(tests/compat/native_ref)
        add_subdirectory(tests/compat/native_direction)
        add_subdirectory(tests/compat/entry_identity)
        add_subdirectory(tests/compat/stream_contexts)
        add_subdirectory(tests/compat/generic_static_exec)
        add_subdirectory(tests/compat/struct_array_exec)
        add_subdirectory(tests/compat/fnptr_local)
        add_subdirectory(tests/compat/tail_exec)
        add_subdirectory(tests/compat/ref_struct_exec)
        add_subdirectory(tests/compat/linq_exec)
        add_subdirectory(tests/compat/wide_struct)
        add_subdirectory(tests/compat/block_exec)
        add_subdirectory(tests/compat/blocks)
        add_subdirectory(tests/compat/calli_exec)
        add_subdirectory(tests/compat/typedref_exec)
        add_subdirectory(tests/compat/boxed_dispatch)
        add_subdirectory(tests/compat/interop)
        add_subdirectory(tests/compat/sizeof_exec)
        add_subdirectory(tests/compat/volatile_exec)
        add_subdirectory(tests/compat/json)
        add_subdirectory(tests/compat/calendar_exec)
        add_subdirectory(tests/compat/encoding)
        add_subdirectory(tests/compat/hashing)
        add_subdirectory(tests/compat/linq)
        add_subdirectory(tests/compat/process)
        add_subdirectory(tests/compat/streams)
        add_subdirectory(tests/compat/uri)
        add_subdirectory(tests/compat/reflection)
        add_subdirectory(tests/compat/array_ops)
        add_subdirectory(tests/compat/collections_runtime)
        add_subdirectory(tests/compat/number_exec)
        add_subdirectory(tests/compat/static_refs)
        add_subdirectory(tests/compat/struct_exec)
        add_subdirectory(tests/compat/tasks)
        add_subdirectory(tests/compat/thread_identity)
        add_subdirectory(tests/compat/thread_lifetime)
        add_subdirectory(tests/compat/monitor_retention)
        add_subdirectory(tests/compat/monitor_exit)
        add_subdirectory(tests/compat/monitor_taken)
        add_subdirectory(tests/compat/monitor_il)
        add_subdirectory(tests/compat/task_context)
        add_subdirectory(tests/compat/task_flow)
        add_subdirectory(tests/compat/monitor)
        add_subdirectory(tests/compat/value_layout)
        add_subdirectory(tests/compat/packed_fields)
        add_subdirectory(tests/compat/constraints)
        add_subdirectory(tests/compat/dynamic_strings)
        add_subdirectory(tests/compat/floating)
        add_subdirectory(tests/compat/gc_lifetime)
        add_subdirectory(tests/compat/interfaces)
        add_subdirectory(tests/compat/variance_images)
        add_subdirectory(tests/compat/variance_dynamic_check)
        add_subdirectory(tests/compat/generic_virtual_images)
        add_subdirectory(tests/compat/generic_virtual_dispatch)
        add_subdirectory(tests/compat/closed_virtual_images)
        add_subdirectory(tests/compat/closed_virtual_chains)
        add_subdirectory(tests/compat/closed_generic_derived)
        add_subdirectory(tests/compat/exception_roots)
        add_subdirectory(tests/compat/language_history)
        add_subdirectory(tests/compat/span_slice)
        add_subdirectory(tests/compat/statics)
        add_subdirectory(tests/compat/virtual_delegates)
        add_subdirectory(tests/compat/typed_arithmetic)
        add_subdirectory(tests/compat/typed_dispatch)
        add_subdirectory(tests/compat/class_virtual)
        add_subdirectory(tests/compat/class_gvm)
        add_subdirectory(tests/compat/typed_handlers)
        add_subdirectory(tests/compat/typed_module)
        add_subdirectory(tests/compat/typed_negative)
        add_subdirectory(tests/compat/typed_strings)
        add_subdirectory(tests/compat/vectors)
        add_subdirectory(tests/compat/wide)
        function(novaclr_compat_differential suite source)
            add_executable(compat_${suite} tests/compat/${suite}/${source}.cpp)
            novaclr_configure_target(compat_${suite})
            target_include_directories(compat_${suite} PRIVATE src)
            target_link_libraries(compat_${suite} PRIVATE novaclr Threads::Threads)
            add_test(NAME compat_${suite} COMMAND Python3::Interpreter -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/compat/${suite}/verify.py"
                --native $<TARGET_FILE:compat_${suite}>)
            set_tests_properties(compat_${suite} PROPERTIES TIMEOUT 360)
        endfunction()
        novaclr_compat_differential(atomic atomic_test)
        novaclr_compat_differential(text string_test)
        novaclr_compat_differential(typed_delegates list_test)
        novaclr_internal_test(typed_storage_test tests/compat/typed_storage/storage_test.cpp)
    endif()
    if(NOVACLR_COMPAT_TESTS AND NOVACLR_AOT_TESTS)
        add_subdirectory(tests/compat/aot)
    endif()
    if(NOVACLR_DHE_TESTS)
        add_subdirectory(tests/dhe)
    endif()
    if(NOVACLR_SDK_EXTENSIONS)
        add_subdirectory(tools/sdk/extensions)
    endif()
endif()
