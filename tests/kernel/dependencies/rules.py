"""Reviewed input closure, independent of CMake and the observed Ninja graph.

Each entry describes the complete project headers visible during compilation of
one production unit. Availability in a different unit never confers permission.
"""

PUBLIC = "include/novaclr/api.h"
HOST_VALUES = "src/runtime/host_values.h"
FACADE = "src/runtime/lifecycle.h"
SLOT = "src/runtime/context_slot.h"
CATALOG = "src/runtime/catalog.h"
BASE = "src/base/kernel.h"
FLOATING = "src/base/floating.h"
FLOAT_OPS = "src/interp/float_ops.h"
FIELD_SPAN = "src/bcl/net10/field_span.h"
ATOMIC = "src/vm/atomic_access.h"
BLOCK = "src/vm/block_ops.h"
IR = "src/ir/checked.h"
PE = "src/metadata/cli_pe.h"
TABLES = "src/metadata/cli_tables.h"
SIGNATURE = "src/metadata/cli_signature.h"
LITERAL = "src/metadata/string_literal.h"
RESOURCE = "src/metadata/manifest_resource.h"
IMAGE = {BASE, PE, TABLES, "src/metadata/cli_image.h"}
FRAMEWORK = "src/loader/framework_input.h"

# Type identity, construction, assignment and layout remain pure.
BINDING = IMAGE | {"src/types/binding.h"}
INSTANTIATION = BINDING | {SIGNATURE, "src/types/instantiation.h"}
MODIFIERS = "src/types/signature_modifiers.h"
RELATIONS = "src/types/relation_index.h"
ASSIGN = "src/types/assignability.h"
DISPATCH = "src/types/dispatch_map.h"
STATIC_DISPATCH = "src/types/static_dispatch.h"
DELEGATE_TARGET = "src/types/delegate_target.h"
DELEGATE_TARGETS = "src/types/delegate_targets.h"
LAYOUT = "src/types/managed_layout.h"
LAYOUTS = INSTANTIATION | {LAYOUT, "src/types/layout_table.h"}

# Verification, preparation and the semantic service descriptions.
DECODE = "src/il/decode.h"
VERIFY = "src/il/verify.h"
TRANSFER = "src/il/transfer.h"
FACTS = "src/il/facts.h"
EH_VERIFY = "src/il/eh_verify.h"
SCALAR = "src/prepare/scalar.h"
SERVICE = "src/bcl/net10/service_catalog.h"
GENERIC_FACTORY = "src/bcl/net10/generic_factory.h"
CLONE = "src/bcl/net10/clone_view.h"
OBJECT_HASH = "src/bcl/net10/object_hash.h"
DISPATCH_PLAN = INSTANTIATION | {
    IR, DISPATCH, DELEGATE_TARGETS, GENERIC_FACTORY, SERVICE, ASSIGN, "src/prepare/dispatch_plan.h",
}
PLAN = DISPATCH_PLAN | {"src/prepare/call_plan.h"}
PLAN_GRAPH = "src/prepare/plan_graph.h"
FIELD_FACTS = "src/prepare/field_facts.h"
ALIGNMENT = "src/bcl/net10/alignment_projection.h"
ARRAY_VIEW = "src/bcl/net10/array_view.h"
METADATA_VIEW = "src/bcl/net10/metadata_view.h"
DELEGATE_VIEW = "src/bcl/net10/delegate_view.h"
DELEGATE_SERVICE = "src/bcl/net10/delegate_service.h"
STORAGE_VIEWS = "src/bcl/net10/storage_views.h"
TYPE_IDENTITY = "src/types/type_identity.h"
ARRAY_ASSIGNMENT = "src/bcl/net10/array_assignment.h"
BIT_CAST = "src/bcl/net10/bit_cast.h"
ARG_ITERATOR = "src/bcl/net10/arg_iterator.h"
ARGUMENT_FRAMES = "src/bcl/net10/argument_frames.h"
ASSEMBLY_QUERY = "src/bcl/net10/assembly_query.h"
ASSEMBLY_BORROW = "src/vm/assembly_borrow.h"
RESOURCE_ACCESS = "src/bcl/net10/resource_access.h"
LOCALE_SITE = "src/bcl/net10/windows_locale_site.h"
RESOURCE_READER = "src/bcl/net10/resource_reader.h"
LOCALE_SERVICE = "src/bcl/net10/windows_locale_service.h"
WINDOWS_THREAD_ID = "src/pal/windows_thread_id.h"
READONLY_BYTES = "src/bcl/net10/readonly_bytes.h"
READ_VIEW = "src/bcl/net10/read_view.h"
LOCALE = "src/pal/windows_locale.h"
ENUMERATION = "src/prepare/enumeration_proof.h"
ARRAY_QUERY = "src/bcl/net10/array_type_query.h"
QUERY_INTERNAL = "src/bcl/net10/type_query_internal.h"
STRING_CTOR = "src/bcl/net10/string_constructor.h"
SPAN_RETURN = "src/bcl/net10/span_return.h"
FAIL_FAST = "src/bcl/net10/fail_fast.h"
STACK_SPAN = "src/bcl/net10/stack_span.h"
CLASS_CTOR = "src/bcl/net10/class_constructor.h"
CONFIGURATION = "src/bcl/net10/configuration_facts.h"
PINNED_MOVE = "src/bcl/net10/pinned_move.h"
BOOT = "src/bcl/net10/core_bootstrap.h"
LIFETIME_SERVICES = "src/bcl/net10/lifetime_services.h"
PLATFORM_SYNC_SERVICES = "src/bcl/net10/platform_sync_services.h"
RESOURCE_SERVICES = "src/bcl/net10/resource_services.h"
TRACING_SERVICES = "src/bcl/net10/tracing_services.h"
QUERIES = "src/bcl/net10/type_queries.h"
IMPLEMENTATION = "src/bcl/net10/managed_services.h"
MATH_SERVICES = "src/bcl/net10/math_services.h"
MATH_EVAL = "src/bcl/net10/math_eval.h"
BITCONVERTER_WRITE = "src/bcl/net10/bitconverter_write.h"
MATRIX_VIEWS = "src/bcl/net10/matrix_views.h"
SIMD_VIEWS = "src/bcl/net10/simd_views.h"
SPAN_ADDRESS_OPS = "src/bcl/net10/span_address_ops.h"

# Physical execution and runtime composition.
ENCODING = "src/interp/slot_code.h"
MACHINE = "src/interp/slot_machine.h"
BACKEND = {ENCODING, IR, "src/runtime/scalar_backend.h"}
STACK = "src/vm/call_stack.h"
STATICS = "src/vm/static_state.h"
OBJECTS = "src/vm/object_ops.h"
MOVE = "src/vm/managed_move.h"
LITERALS = "src/vm/literal_pool.h"
GC = {BASE, LAYOUT, "src/gc/precise_heap.h"}
ACCESS = GC | {"src/vm/managed_access.h"}
VALUES = ACCESS | {STACK, "src/vm/managed_values.h"}
MONITOR = "src/vm/monitor_state.h"
RESOURCE_OWNERSHIP = "src/vm/resource_ownership.h"
TRACING_SESSION = GC | {BASE, FACADE, RESOURCE_OWNERSHIP, "src/runtime/tracing_session.h"}
RESOURCE_WINDOWS = "src/vm/resource_windows.h"
HEAP = GC | LAYOUTS | {
    LITERALS, MONITOR, DELEGATE_TARGET, DELEGATE_TARGETS, RESOURCE, RESOURCE_WINDOWS, "src/vm/managed_heap.h",
}
DELEGATE_OBJECT = "src/vm/delegate_object.h"
MANAGED_CALLI = "src/prepare/managed_calli.h"
LOCAL_ALLOC = "src/prepare/local_alloc.h"
PINNED_STRING = "src/prepare/pinned_string.h"
STACK_STRUCT_VIEW = "src/prepare/stack_struct_view.h"
RUNTIME_TYPE = "src/prepare/runtime_type.h"
ACTIVATION = "src/runtime/core_activation.h"
FLOW = "src/vm/exception_flow.h"
EH = GC | {FLOW, "src/vm/exception_driver.h"}
DRIVER = DISPATCH_PLAN | EH | {ENCODING, "src/runtime/call_driver.h"}

MANAGED_PLAN = "src/prepare/managed_plan.h"

# AOT's runtime data contract contains neither the code generator nor the VM.
MIXED = "src/aot/mixed.h"
MANIFEST = "src/aot/mixed_manifest.h"
MANAGED_IR = "src/aot/managed_ir.h"
PACKAGE = "src/aot/static_package.h"
MIXED_CALLS = "src/runtime/mixed_calls.h"
STATIC_BINDING = "src/runtime/static_binding.h"

GATE = "src/threading/execution_gate.h"
QUEUE = "src/threading/completion_queue.h"
REGISTRY = "src/threading/callback_registry.h"
TIMER = "src/pal/windows_timer.h"
BORROW = "src/il/borrow.h"
WRITE_SUMMARY = "src/il/write_summary.h"
WRITE_ANALYSIS = "src/prepare/write_analysis.h"
OBLIGATIONS = "src/prepare/obligations.h"
INTRINSIC_CALL = "src/bcl/net10/intrinsic_call.h"
ARRAY_IDENTITY = "src/bcl/net10/array_identity.h"
BYTE_CLEAR = "src/bcl/net10/byte_clear.h"
ZERO_WINDOW = "src/bcl/net10/zero_window.h"
ZERO_CONSUMER = "src/bcl/net10/zero_consumer.h"
ZERO_SERVICE = "src/bcl/net10/zero_window_service.h"
ATOMIC_VIEW = "src/bcl/net10/atomic_view.h"
ARRAY_IDENTITY_SERVICE = "src/bcl/net10/array_identity_service.h"


UNITS = {
    # Audit leaves before their clients to pinpoint the first bad layer.
    "src/metadata/cli_pe.cpp": {BASE, PE},
    "src/metadata/cli_tables.cpp": {BASE, TABLES},
    "src/metadata/cli_signature.cpp": {BASE, SIGNATURE, TABLES},
    "src/metadata/cli_image.cpp": IMAGE | {SIGNATURE},
    "src/metadata/manifest_resource.cpp": IMAGE | {RESOURCE},
    "src/loader/framework_input.cpp": IMAGE | {FRAMEWORK},
    "src/pal/windows_thread_id.cpp": {BASE, WINDOWS_THREAD_ID},
    "src/pal/windows_locale.cpp": {BASE, LOCALE},
    "src/types/binding.cpp": BINDING | {SIGNATURE, FRAMEWORK},
    "src/types/instantiation.cpp": INSTANTIATION | {RELATIONS, MODIFIERS},
    "src/types/assignability.cpp": INSTANTIATION | {ASSIGN, RELATIONS, DISPATCH},
    "src/types/dispatch_map.cpp": INSTANTIATION | {DISPATCH, ASSIGN, RELATIONS, MODIFIERS},
    "src/types/virtual_dispatch.cpp": INSTANTIATION | {DISPATCH, ASSIGN, RELATIONS},
    "src/types/static_dispatch.cpp": INSTANTIATION | {DISPATCH, ASSIGN, STATIC_DISPATCH},
    "src/types/delegate_target.cpp": LAYOUTS | {DELEGATE_TARGET, ASSIGN, RELATIONS},
    "src/types/managed_layout.cpp": {BASE, LAYOUT},
    "src/types/layout_table.cpp": LAYOUTS | {ASSIGN, RELATIONS},
    "src/il/facts.cpp": {BASE, FLOATING, DECODE, IR, FACTS},
    "src/il/borrow.cpp": {BASE, DECODE, IR, VERIFY, BORROW},
    "src/bcl/net10/atomic_view.cpp": INSTANTIATION | {
        ATOMIC_VIEW, INTRINSIC_CALL, SERVICE, QUERY_INTERNAL, IR, DECODE,
    },
    "src/il/write_summary.cpp": {BASE, DECODE, WRITE_SUMMARY, IR, EH_VERIFY},
    "src/prepare/write_analysis.cpp": LAYOUTS | {
        WRITE_SUMMARY, WRITE_ANALYSIS, ASSIGN, SERVICE, LIFETIME_SERVICES, PLATFORM_SYNC_SERVICES, MATRIX_VIEWS, IR, "src/prepare/write_fields.h",
    },
    "src/bcl/net10/restricted_site.cpp": LAYOUTS | {
        READONLY_BYTES, QUERY_INTERNAL,
        "src/bcl/net10/raw_data.h",
        DELEGATE_VIEW, ARRAY_ASSIGNMENT, MATRIX_VIEWS,
        SERVICE, IR, DECODE, ASSIGN, ARRAY_IDENTITY, ATOMIC_VIEW, INTRINSIC_CALL, ZERO_CONSUMER, BYTE_CLEAR, ZERO_WINDOW,
        BIT_CAST, READ_VIEW, STRING_CTOR, SPAN_RETURN, SIMD_VIEWS, BITCONVERTER_WRITE, SPAN_ADDRESS_OPS, "src/bcl/net10/inline_element.h",
    },
    "src/il/decode.cpp": {BASE, DECODE},
    "src/il/verify.cpp": {BASE, DECODE, VERIFY, IR, TRANSFER, EH_VERIFY, FACTS, BORROW, WRITE_SUMMARY},
    "src/il/transfer.cpp": {BASE, DECODE, VERIFY, IR, TRANSFER},
    "src/il/eh_verify.cpp": {BASE, DECODE, IR, EH_VERIFY},
    "src/prepare/scalar.cpp": IMAGE | {IR, VERIFY, SCALAR},
    "src/prepare/call_plan.cpp": PLAN | {VERIFY, PLAN_GRAPH, RELATIONS, OBLIGATIONS},
    "src/prepare/null_borrows.cpp": PLAN | {DECODE, FACTS, MANAGED_PLAN},
    "src/prepare/local_alloc.cpp": LAYOUTS | {IR, DECODE, ASSIGN, LOCAL_ALLOC},
    "src/prepare/pinned_string.cpp": INSTANTIATION | {
        IR, BOOT, SERVICE, STRING_CTOR, DECODE, MODIFIERS, ASSIGN, SPAN_RETURN, "src/types/pinned_local.h", PINNED_STRING,
    },
    "src/prepare/stack_struct_view.cpp": LAYOUTS | {
        IR, SERVICE, DECODE, MODIFIERS, ASSIGN, "src/types/pinned_local.h", STACK_STRUCT_VIEW,
    },
    "src/prepare/managed_calli.cpp": INSTANTIATION | {MANAGED_CALLI, DECODE, ASSIGN, MODIFIERS},
    "src/prepare/runtime_type.cpp": PLAN | LAYOUTS | {RUNTIME_TYPE, BOOT},
    "src/prepare/enumeration_proof.cpp": PLAN | {ENUMERATION, ASSIGN, VERIFY, DECODE, FIELD_FACTS, "src/prepare/cursor_proof.h"},
    "src/prepare/dispatch_plan.cpp": DISPATCH_PLAN | {
        ASSIGN, SERVICE, DECODE, LIFETIME_SERVICES, PLATFORM_SYNC_SERVICES, RESOURCE_SERVICES,
    },
    "src/prepare/field_facts.cpp": INSTANTIATION | {
        IR, BOOT, SERVICE, DECODE, VERIFY, FIELD_FACTS, CONFIGURATION, SPAN_RETURN, FACTS, DISPATCH, ARRAY_VIEW, ASSIGN, LITERAL,
        LIFETIME_SERVICES, PLATFORM_SYNC_SERVICES,
    },
    "src/prepare/managed_plan.cpp": PLAN | LAYOUTS | {
        READONLY_BYTES, QUERY_INTERNAL,
        "src/bcl/net10/raw_data.h",
        "src/prepare/managed_plan.h", BOOT, SERVICE, QUERIES, VERIFY, LITERAL, PLAN_GRAPH, ASSIGN,
        "src/types/stack_reference.h", "src/bcl/net10/string_borrow.h",
        BORROW, "src/prepare/borrow_constructor.h", "src/prepare/vector_returns.h",
        "src/prepare/virtual_writer.h", "src/types/interface_write_target.h", MODIFIERS,
        OBLIGATIONS, WRITE_ANALYSIS, WRITE_SUMMARY, ARRAY_IDENTITY, INTRINSIC_CALL,
        ATOMIC_VIEW, READ_VIEW, "src/types/readonly_field.h", "src/prepare/write_fields.h", ZERO_CONSUMER, BYTE_CLEAR, ZERO_WINDOW,
        FIELD_FACTS, FIELD_SPAN, ALIGNMENT, ARRAY_VIEW, PINNED_MOVE,
        STORAGE_VIEWS, METADATA_VIEW, DELEGATE_VIEW,
        ARRAY_ASSIGNMENT, ARRAY_QUERY, STRING_CTOR, CLASS_CTOR, CONFIGURATION, STATIC_DISPATCH,
        SPAN_RETURN, RELATIONS, "src/bcl/net10/inline_element.h",
        DECODE, FAIL_FAST, STACK_SPAN, LIFETIME_SERVICES, PLATFORM_SYNC_SERVICES, RESOURCE_SERVICES, TRACING_SERVICES,
        ARG_ITERATOR, ARGUMENT_FRAMES, BIT_CAST, CLONE, OBJECT_HASH,
        MANAGED_CALLI, DELEGATE_TARGET, LOCAL_ALLOC, PINNED_STRING, STACK_STRUCT_VIEW, RUNTIME_TYPE, ASSEMBLY_QUERY,
        LOCALE_SITE, ENUMERATION, RESOURCE_READER, MATRIX_VIEWS, SIMD_VIEWS, BITCONVERTER_WRITE, SPAN_ADDRESS_OPS,
    },
    "src/interp/float_ops.cpp": {BASE, IR, ENCODING, FLOATING, FLOAT_OPS},
    "src/interp/numeric.cpp": {BASE, IR, FLOATING, MACHINE},
    "src/interp/slot_code.cpp": {BASE, IR, ENCODING},
    "src/interp/slot_machine.cpp": {BASE, IR, ENCODING, MACHINE, FLOAT_OPS},
    "src/gc/precise_heap.cpp": GC,
    "src/vm/static_state.cpp": HEAP | ACCESS | {STATICS, "src/vm/thread_identity.h"},
    "src/vm/call_stack.cpp": {BASE, STACK},
    "src/vm/managed_access.cpp": ACCESS,
    "src/vm/managed_values.cpp": VALUES | LAYOUTS | {RESOURCE, RESOURCE_WINDOWS},
    "src/vm/managed_move.cpp": VALUES | {MOVE},
    "src/vm/managed_heap.cpp": HEAP | VALUES | {STATICS, LITERAL},
    "src/vm/delegate_object.cpp": HEAP | {DELEGATE_OBJECT},
    "src/vm/resource_ownership.cpp": {BASE, RESOURCE_OWNERSHIP},
    "src/vm/resource_windows.cpp": HEAP | VALUES,
    "src/vm/assembly_borrow.cpp": HEAP | VALUES | {ASSEMBLY_BORROW},
    "src/vm/literal_pool.cpp": HEAP | {LITERAL},
    "src/vm/atomic_access.cpp": VALUES | {ATOMIC},
    "src/vm/block_ops.cpp": VALUES | {BLOCK},
    "src/vm/object_ops.cpp": HEAP | VALUES | {IR, OBJECTS, ASSIGN, BLOCK},
    "src/vm/monitor_state.cpp": GC | {OBJECTS, MONITOR, "src/vm/thread_identity.h"},
    "src/vm/exception_flow.cpp": {BASE, FLOW},
    "src/vm/exception_driver.cpp": EH | HEAP | {IR, ASSIGN},
    "src/bcl/net10/field_span.cpp": INSTANTIATION | {
        DECODE, FIELD_SPAN, IR, RELATIONS, SERVICE, SPAN_RETURN, QUERY_INTERNAL, VERIFY,
    },
    "src/bcl/net10/lifetime_services.cpp": LAYOUTS | {LIFETIME_SERVICES, IR, DECODE},
    "src/bcl/net10/platform_sync_services.cpp": HEAP | VALUES | {
        LIFETIME_SERVICES, PLATFORM_SYNC_SERVICES, IR, DECODE,
    },
    "src/bcl/net10/resource_services.cpp": HEAP | VALUES | {LIFETIME_SERVICES, RESOURCE_SERVICES, IR},
    "src/bcl/net10/tracing_services.cpp": LAYOUTS | {LIFETIME_SERVICES, TRACING_SERVICES, IR, DECODE},
    "src/bcl/net10/core_bootstrap.cpp": INSTANTIATION | {BOOT},
    "src/bcl/net10/service_catalog.cpp": INSTANTIATION | {
        SERVICE, DECODE, WINDOWS_THREAD_ID, IR, INTRINSIC_CALL, MATH_SERVICES, SIMD_VIEWS, BITCONVERTER_WRITE,
    },
    "src/bcl/net10/bitconverter_write.cpp": HEAP | VALUES | {
        FLOATING, IR, SERVICE, DECODE, INTRINSIC_CALL, MATH_SERVICES, BITCONVERTER_WRITE,
    },
    "src/bcl/net10/simd_views.cpp": HEAP | VALUES | {
        IR, SERVICE, DECODE, INTRINSIC_CALL, OBJECTS, SIMD_VIEWS,
    },
    "src/bcl/net10/alignment_projection.cpp": INSTANTIATION | {IR, SERVICE, ALIGNMENT},
    "src/bcl/net10/array_view.cpp": INSTANTIATION | {IR, SERVICE, DECODE, ARRAY_VIEW},
    "src/bcl/net10/delegate_view.cpp": INSTANTIATION | {
        IR, SERVICE, DECODE, DELEGATE_VIEW, INTRINSIC_CALL, DELEGATE_TARGET,
    },
    "src/bcl/net10/metadata_view.cpp": INSTANTIATION | {
        IR, SERVICE, DECODE, INTRINSIC_CALL, METADATA_VIEW, TYPE_IDENTITY,
    },
    "src/bcl/net10/pinned_move.cpp": INSTANTIATION | {
        IR, SERVICE, DECODE, PINNED_MOVE, "src/bcl/net10/pinned_arguments.h", "src/types/pinned_local.h",
    },
    "src/bcl/net10/type_queries.cpp": LAYOUTS | {
        READONLY_BYTES, SPAN_RETURN,
        IR, SERVICE, QUERIES, ARRAY_VIEW, QUERY_INTERNAL, ARRAY_ASSIGNMENT, DECODE, INTRINSIC_CALL,
    },
    "src/bcl/net10/array_type_query.cpp": INSTANTIATION | {IR, SERVICE, ARRAY_QUERY, QUERY_INTERNAL},
    "src/bcl/net10/class_constructor.cpp": INSTANTIATION | {IR, SERVICE, CLASS_CTOR, QUERY_INTERNAL},
    "src/bcl/net10/configuration_facts.cpp": INSTANTIATION | {CONFIGURATION},
    "src/bcl/net10/string_constructor.cpp": INSTANTIATION | {IR, SERVICE, BOOT, VERIFY, STRING_CTOR, DECODE, INTRINSIC_CALL},
    "src/bcl/net10/span_return.cpp": LAYOUTS | {SPAN_RETURN, SERVICE, QUERY_INTERNAL, IR, ASSIGN},
    "src/bcl/net10/clone_view.cpp": INSTANTIATION | {IR, SERVICE, CLONE},
    "src/bcl/net10/arg_iterator.cpp": INSTANTIATION | {IR, SERVICE, ARG_ITERATOR, ARGUMENT_FRAMES},
    "src/bcl/net10/argument_frames.cpp": INSTANTIATION | {IR, ARGUMENT_FRAMES},
    "src/bcl/net10/assembly_query.cpp": INSTANTIATION | {IR, SERVICE, ASSEMBLY_QUERY},
    "src/bcl/net10/resource_access.cpp": HEAP | VALUES | {ASSEMBLY_BORROW, SERVICE, RESOURCE_ACCESS},
    "src/bcl/net10/windows_locale_site.cpp": INSTANTIATION | {LOCALE_SITE, IR, SERVICE, VERIFY},
    "src/bcl/net10/resource_reader.cpp": INSTANTIATION | {RESOURCE_READER},
    "src/bcl/net10/windows_locale_service.cpp": HEAP | VALUES | {LOCALE_SERVICE, LOCALE},
    "src/bcl/net10/fail_fast.cpp": INSTANTIATION | {IR, SERVICE, VERIFY, FAIL_FAST},
    "src/bcl/net10/stack_span.cpp": INSTANTIATION | {IR, STACK_SPAN, DECODE, "src/il/element_coverage.h"},
    "src/bcl/net10/array_assignment.cpp": HEAP | VALUES | {
        IR, SERVICE, ARRAY_ASSIGNMENT, DECODE, OBJECTS, ASSIGN, FLOATING,
    },
    "src/bcl/net10/managed_services.cpp": HEAP | VALUES | {
        "src/bcl/net10/enum_service.h", "src/bcl/net10/raw_data.h",
        TYPE_IDENTITY,
        ARRAY_IDENTITY, ARRAY_IDENTITY_SERVICE, INTRINSIC_CALL, DECODE, ATOMIC_VIEW, WINDOWS_THREAD_ID,
        ZERO_CONSUMER, BYTE_CLEAR, ZERO_WINDOW, ZERO_SERVICE,
        IR, SERVICE, QUERIES, IMPLEMENTATION, BIT_CAST, MATH_SERVICES, MATH_EVAL, MATRIX_VIEWS, SIMD_VIEWS, BITCONVERTER_WRITE, SPAN_ADDRESS_OPS, OBJECTS, MOVE, ARRAY_ASSIGNMENT, SPAN_RETURN, FIELD_SPAN, FLOATING, ATOMIC, ASSIGN,
    },
    "src/bcl/net10/matrix_views.cpp": LAYOUTS | {
        SERVICE, MATRIX_VIEWS, INTRINSIC_CALL, IR, DECODE, ASSIGN,
    },
    "src/bcl/net10/span_address_ops.cpp": LAYOUTS | {
        SERVICE, SPAN_ADDRESS_OPS, INTRINSIC_CALL, SPAN_RETURN, QUERY_INTERNAL, IR, DECODE, ASSIGN,
    },
    "src/aot/managed_ir.cpp": {BASE, IR, MANAGED_IR},
    "src/aot/mixed_manifest.cpp": PLAN | {
        MANAGED_IR, MIXED, MANIFEST, FRAMEWORK,
        READONLY_BYTES, INTRINSIC_CALL, SPAN_RETURN, QUERY_INTERNAL, DECODE,
    },
    "src/runtime/static_package.cpp": {MIXED, PACKAGE},
    "src/runtime/static_binding.cpp": DRIVER | PLAN | {
        STATIC_BINDING, MIXED, MANIFEST, PACKAGE, MIXED_CALLS, MANAGED_PLAN,
    },
    "src/runtime/mixed_calls.cpp": DRIVER | PLAN | {MIXED, MANIFEST, MIXED_CALLS, MANAGED_PLAN, MACHINE},
    "src/threading/execution_gate.cpp": {BASE, GATE},
    "src/threading/callback_registry.cpp": {BASE, REGISTRY},
    "src/threading/completion_queue.cpp": {BASE, QUEUE},
    "src/pal/windows_timer.cpp": {BASE, TIMER},
    "src/threading/timer_producer.cpp": {
        BASE, GATE, QUEUE, REGISTRY, TIMER, "src/threading/timer_producer.h",
    },
    "src/runtime/cooperative_driver.cpp": DRIVER | HEAP | VALUES | {
        QUEUE, GATE, MACHINE, STATICS, LIFETIME_SERVICES, "src/runtime/cooperative_driver.h",
    },
    "src/host/api.cpp": {PUBLIC, FACADE, BASE},
    "src/runtime/lifecycle.cpp": {FACADE, SLOT, BASE, CATALOG},
    "src/runtime/catalog.cpp": DRIVER | PLAN | BACKEND | HEAP | ACCESS | TRACING_SESSION | {
        CATALOG, FACADE, MACHINE, STATICS, FRAMEWORK, HOST_VALUES, "src/loader/catalog_image.h",
        MANAGED_PLAN, STATIC_BINDING, QUEUE, GATE, REGISTRY, TIMER, LIFETIME_SERVICES, RESOURCE_SERVICES, TRACING_SERVICES,
        "src/runtime/cooperative_driver.h", "src/threading/timer_producer.h",
    },
    "src/runtime/tracing_session.cpp": HEAP | VALUES | DRIVER | TRACING_SESSION | {
        LIFETIME_SERVICES, QUEUE, GATE, OBJECTS, TRACING_SERVICES,
    },
    "src/runtime/scalar_backend.cpp": BACKEND | {BASE, MACHINE, SCALAR},
    "src/runtime/core_activation.cpp": HEAP | ACCESS | {ACTIVATION, BOOT, STATICS},
    "src/runtime/exception_factory.cpp": EH | ACCESS | HEAP | {BOOT, ASSIGN},
    "src/runtime/call_driver.cpp": DRIVER | PLAN | HEAP | VALUES | TRACING_SESSION | {
        READONLY_BYTES, READ_VIEW, QUERY_INTERNAL,
        OBLIGATIONS, RELATIONS,
        DELEGATE_SERVICE, DELEGATE_VIEW,
        SERVICE, IMPLEMENTATION, MACHINE, OBJECTS, STATICS, ACTIVATION, BOOT, MODIFIERS, ATOMIC_VIEW,
        DECODE, INTRINSIC_CALL, ZERO_CONSUMER, BYTE_CLEAR, ZERO_WINDOW, ZERO_SERVICE,
        ARG_ITERATOR, BIT_CAST, ASSIGN, HOST_VALUES, MANAGED_PLAN, CLONE, OBJECT_HASH,
        STRING_CTOR, CLASS_CTOR, SPAN_RETURN, ARRAY_ASSIGNMENT, FIELD_SPAN, STACK_SPAN, DELEGATE_OBJECT, LOCAL_ALLOC, PINNED_STRING, STACK_STRUCT_VIEW, RUNTIME_TYPE, ASSEMBLY_QUERY,
        LOCALE_SERVICE, LOCALE_SITE, LIFETIME_SERVICES, PLATFORM_SYNC_SERVICES, RESOURCE_SERVICES, TRACING_SERVICES,
        MANAGED_CALLI, MATRIX_VIEWS, SIMD_VIEWS, BITCONVERTER_WRITE, SPAN_ADDRESS_OPS,
    },
}

# The isolated project gets only the named test sources. No directory of
# fixtures, tools or compiled outputs is copied from the checkout.
EMIT = "tools/aot/kernel/emit.h"
AOT_UNITS = {
    "tools/aot/kernel/emit.cpp": {BASE, IR, MANAGED_IR, EMIT},
    "tools/aot/kernel/package.cpp": PLAN | {
        EMIT, MIXED, MANIFEST, PACKAGE, FRAMEWORK, "src/loader/catalog_image.h", MANAGED_PLAN,
    },
}

TESTS = {
    "abi": "abi/contract.c",
    "ownership": "abi/ownership.cpp",
    "generation": "abi/generation.cpp",
    "signature": "metadata/signature_test.cpp",
    "tables": "metadata/tables_test.cpp",
    "decode": "ir/decode_test.cpp",
    "verify": "ir/verify_test.cpp",
    "block_decode": "il/block_decode_test.cpp",
    "tail_decode": "il/tail_decode_test.cpp",
    "tail_slot": "ir/tail_slot_test.cpp",
    "typed_verify": "ir/typed_verify_test.cpp",
    "tail_verify": "ir/tail_verify_test.cpp",
    "numeric_decode": "il/numeric_decode_test.cpp",
    "block_transfer": "ir/block_transfer_test.cpp",
    "atomic_bits": "vm/atomic_bits_test.cpp",
    "atomic_gc": "vm/atomic_gc_test.cpp",
    "block": "vm/block_test.cpp",
    "float_machine": "ir/float_machine_test.cpp",
    "float_transfer": "ir/float_transfer_test.cpp",
    "numeric_machine": "ir/numeric_machine_test.cpp",
    "numeric_transfer": "ir/numeric_transfer_test.cpp",
    "encoding": "ir/encoding_test.cpp",
    "execute": "ir/execute_test.cpp",
    "stack": "vm/stack_test.cpp",
    "static": "vm/static_test.cpp",
    "deferred": "gc/deferred_test.cpp",
    "heap": "gc/heap_test.cpp",
    "layout": "types/layout_test.cpp",
    "access": "vm/access_test.cpp",
    "exception": "vm/exception_test.cpp",
    "managed_values": "vm/managed_values_test.cpp",
    "managed_width": "vm/managed_width_test.cpp",
    "monitor": "vm/monitor_test.cpp",
    "resource_ownership": "vm/resource_ownership_test.cpp",
    "local_alloc": "vm/local_alloc_test.cpp",
    "windows_locale": "pal/windows_locale_test.cpp",
    "managed_verify": "ir/managed_verify_test.cpp",
    "fnptr_aot": "ir/fnptr_aot_test.cpp",
    "write_summary": "il/write_summary_test.cpp",
    "borrow": "ir/borrow_test.cpp",
    "transfer": "ir/transfer_test.cpp",
    "facts": "il/facts_test.cpp",
    "float_facts": "il/float_facts_test.cpp",
    "pressure": "gc/pressure_test.cpp",
    "managed_move": "vm/managed_move_test.cpp",
    "frame_borrow": "typed/frame_borrow_test.cpp",
    "batch": "batch/batch_test.cpp",
    "gate": "threading/gate_test.cpp",
    "gate_heap": "threading/gate_heap_test.cpp",
    "completion": "threading/completion_test.cpp",
    "callback": "threading/callback_test.cpp",
    "callback_gate": "threading/callback_gate_test.cpp",
    "incremental": "gc/incremental_test.cpp",
    "incremental_gate": "gc/incremental_gate_test.cpp",
    "incremental_access": "vm/incremental_access_test.cpp",
    "timer_producer": "threading/timer_producer_test.cpp",
}
CALLS_TESTS = {"cooperative_driver": "threading/cooperative_driver_test.cpp", "static_calls": "static/host.c"}
DLL_TESTS = {
    "timer_vm": "threading/timer_vm_test.cpp",
    "timer_context": "threading/timer_context_test.cpp",
    "pe": "metadata/pe_test.cpp",
    "image": "metadata/image_test.cpp",
    "prepare": "ir/prepare_test.cpp",
    "faults": "abi/faults.cpp",
    "instantiation": "types/instantiation_test.cpp",
    "plan": "ir/plan_test.cpp",
    "obligations": "ir/obligations_test.cpp",
    "driver": "vm/call_driver_test.cpp",
    "cache": "abi/cache.cpp",
    "eh_verify": "il/eh_verify_test.cpp",
    "seal_eviction_order": "static/seal_eviction_order_test.cpp",
}
FRAMEWORK_TESTS = {
    "cooperative_managed": "threading/cooperative_managed_test.cpp",
    "framework_input": "loader/framework_input_test.cpp",
    "core_bootstrap": "bcl/core_bootstrap_test.cpp",
    "core_activation": "bcl/core_activation_test.cpp",
    "windows_locale_site": "bcl/windows_locale_site_test.cpp",
    "catalog": "bcl/catalog_test.cpp",
    "managed_services": "bcl/managed_services_test.cpp",
    "dispatch_framework": "types/dispatch_framework_test.cpp",
    "framework_binding": "types/framework_binding_test.cpp",
    "framework_instance": "types/framework_instance_test.cpp",
    "layout_table": "types/layout_table_test.cpp",
    "host_roots": "vm/host_roots_test.cpp",
    "managed_heap": "vm/managed_heap_test.cpp",
    "resource_windows": "vm/resource_windows_test.cpp",
    "windows_thread_id": "bcl/windows_thread_id_test.cpp",
    "managed_plan": "ir/managed_plan_test.cpp",
    "managed_driver": "vm/managed_driver_test.cpp",
    "object_ops": "vm/object_ops_test.cpp",
    "framework_facts": "il/framework_facts_test.cpp",
    "alignment_projection": "bcl/alignment_projection_test.cpp",
    "array_view": "bcl/array_view_test.cpp",
    "metadata_view": "bcl/metadata_view_test.cpp",
    "assignment": "bcl/assignment_test.cpp",
    "fill_path": "bcl/fill_path_test.cpp",
    "pinned_move": "bcl/pinned_move_test.cpp",
    "pinned_string": "ir/pinned_string_test.cpp",
    "local_alloc_plan": "ir/local_alloc_plan_test.cpp",
    "local_alloc_rva": "bcl/local_alloc_rva_test.cpp",
    "stack_struct_view": "bcl/stack_struct_view_test.cpp",
    "dict_comparer": "bcl/dict_comparer_test.cpp",
    "runtime_type_namespace": "bcl/runtime_type_namespace_test.cpp",
    "runtime_type_queries": "bcl/runtime_type_queries_test.cpp",
    "wave14_runtime_type": "bcl/wave14_runtime_type_test.cpp",
    "span_search": "bcl/span_search_test.cpp",
    "index_of_any_except": "bcl/index_of_any_except_test.cpp",
    "readonly_span_search": "bcl/readonly_span_search_test.cpp",
    "math_bitconverter": "bcl/math_bitconverter_test.cpp",
    "wave14_bitconv_math": "bcl/wave14_bitconv_math_test.cpp",
    "simd_core": "bcl/simd_core_test.cpp",
    "interlocked_generic": "bcl/interlocked_generic_test.cpp",
    "identity_volatile": "bcl/identity_volatile_test.cpp",
    "unsafe_address_ops": "bcl/unsafe_address_ops_test.cpp",
    "wave14_atomic_address": "bcl/wave14_atomic_address_test.cpp",
    "matrix_views": "bcl/matrix_views_test.cpp",
    "bit_cast_identity": "bcl/bit_cast_identity_test.cpp",
    "array_get_value": "bcl/array_get_value_test.cpp",
    "array_assign_cast": "bcl/array_assign_cast_test.cpp",
    "lifetime_services": "bcl/lifetime_services_test.cpp",
    "tracing_services": "bcl/tracing_services_test.cpp",
    "r9_manifest_resources": "bcl/r9_manifest_resources_test.cpp",
    "wave15_r9_platform_sync": "bcl/wave15_r9_platform_sync_test.cpp",
    "finalizer_oracle": "runtime/finalizer_oracle_test.cpp",
    "finalizer_unified": "runtime/finalizer_unified_test.cpp",
    "cwt_lifetime": "runtime/cwt_lifetime_test.cpp",
    "finalizer_aot": "static/finalizer_aot_test.cpp",
    "profile_abi": "profile/profile_test.cpp",
    "tracing_e2e": "runtime/tracing_e2e_test.cpp",
    "tracing_win32_etw": "runtime/tracing_win32_etw_test.cpp",
    "shadow_failfast": "termination/shadow_failfast_test.cpp",
    "managed_poll_budget": "mixed/managed_poll_budget_test.cpp",
    "callback_controls": "host_values/callback_controls_test.cpp",
    "borrow_stack_growth": "ir/borrow_stack_growth_test.cpp",
    "finalizer_override": "vm/finalizer_override_test.cpp",
    "arg_iterator": "typed/arg_iterator_test.cpp",
    "wave14_borrow_prover": "bcl/wave14_borrow_prover_test.cpp",
}
FRAMEWORK_FILES = ("System.Private.CoreLib.dll", "System.Runtime.dll",
                   "System.Collections.dll", "System.Console.dll")


def production_files(aot_tool=False):
    units = UNITS | AOT_UNITS if aot_tool else UNITS
    paths = set(units)
    for headers in units.values():
        paths.update(headers)
    return sorted(paths)
