#include "runtime_type.h"

#include "bcl/net10/service_catalog.h"
#include "types/assignability.h"
#include "types/layout_table.h"

#include <algorithm>
#include <array>
#include <initializer_list>
#include <string_view>

namespace novaclr::prepare {

namespace {

using bcl::net10::Service;
using Index = std::uint32_t;

bool exact_bytes(Bytes value, std::initializer_list<std::uint8_t> expected) {
    return value.size == expected.size() && std::equal(expected.begin(), expected.end(), value.data);
}

bool target_core_build(const metadata::CliTables& tables) {
    return exact_bytes(tables.guid(tables.column(1, 2)), {
        0x16, 0x76, 0xf8, 0x47, 0x44, 0xcc, 0xdb, 0x40,
        0x91, 0xdb, 0xa3, 0x91, 0x40, 0x06, 0x00, 0x03
    });
}

bool matches_qcall_import(const metadata::CliTables& tables, Index token, std::string_view entry) {
    const Index forwarded = ((token & 0x00ffffffu) << 1) | 1u;
    bool found = false;
    for (Index i = 1; i <= tables.rows(28); ++i) {
        const Index row = 0x1c000000u | i;
        if (tables.column(row, 1) != forwarded) continue;
        const Index mod = 0x1a000000u | tables.column(row, 3);
        if (found || tables.column(row, 0) != 0x0101u ||
            tables.string(tables.column(row, 2)) != entry ||
            tables.string(tables.column(mod, 0)) != "QCall") {
            return false;
        }
        found = true;
    }
    return found;
}

bool is_cache_service(Service op) noexcept {
    return op == Service::RuntimeTypeCachePresent || op == Service::RuntimeTypeCacheView ||
           op == Service::RuntimeTypeCacheResolve || op == Service::RuntimeTypeCacheCast;
}

bool is_handle_borrow_service(Service op) noexcept {
    return op == Service::TypeHandleBorrow || op == Service::RuntimeTypeHandleChecked;
}

bool is_type_name_service(Service op) noexcept {
    return op == Service::ConstructTypeName;
}

bool is_assembly_name_service(Service op) noexcept {
    return op == Service::AssemblyHandleBorrow || op == Service::AssemblyFullName;
}

bool is_alloc_array_service(Service op) noexcept {
    return op == Service::ArrayTypeHandleView || op == Service::ArraySlotBorrow ||
           op == Service::AllocateNewArray;
}

bool is_exception_message_service(Service op) noexcept {
    return op == Service::ExceptionNativeMessage;
}

bool is_type_query_service(Service op) noexcept {
    return op == Service::RuntimeTypeNativeHandle || op == Service::RuntimeTypeIsTypeDesc ||
           op == Service::RuntimeTypeAsTable || op == Service::RuntimeTypeParentEnumTag ||
           op == Service::RuntimeTypeEnumHandle || op == Service::RuntimeTypeEnumTable ||
           op == Service::RuntimeTypeIsInterface || op == Service::RuntimeTypeCorElementType ||
           op == Service::RuntimeTypePrimitiveCorElementType ||
           op == Service::RuntimeTypeIsSubclassOf ||
           op == Service::RuntimeTypeHasInstantiation ||
           op == Service::RuntimeTypeIsGenericTypeDefinition ||
           op == Service::RuntimeTypeAttributes || op == Service::RuntimeTypeIsValueType ||
           op == Service::RuntimeTypeIsGenericVariable || op == Service::RuntimeTypeCanCastTo ||
           op == Service::RuntimeTypeRefBorrow || op == Service::RuntimeTypeIsEquivalentTo ||
           op == Service::RuntimeTypeIsConstructedGenericType ||
           op == Service::RuntimeTypeIsByRefLike ||
           op == Service::RuntimeTypeParentTypeId || op == Service::RuntimeTypeFromParentId ||
           op == Service::RuntimeTypeIsUnmanagedFunctionPointer ||
           op == Service::RuntimeTypeHandleToType ||
           op == Service::RuntimeTypeContainsGenericVariables ||
           op == Service::RuntimeTypeElementTypeId || op == Service::RuntimeTypeFromElementId ||
           op == Service::RuntimeTypeArraySlotBorrow ||
           op == Service::RuntimeTypeGetInstantiation ||
           op == Service::RuntimeTypeIsVisible ||
           op == Service::RuntimeTypeDeclaringTypeId ||
           op == Service::RuntimeTypeFromDeclaringId ||
           op == Service::RuntimeTypeHandlePointerView ||
           op == Service::RuntimeTypeIsInstanceOf;
}

bool is_namespace_service(Service op) noexcept {
    return op == Service::RuntimeTypeFullNameRoundtripCompatible ||
           op == Service::RuntimeTypeRootView ||
           op == Service::RuntimeTypeIsFunctionPointer ||
           op == Service::RuntimeTypeNamespaceSkipNested ||
           op == Service::RuntimeTypeMetadataToken ||
           op == Service::RuntimeTypeNamespace ||
           op == Service::RuntimeTypeNamespaceString;
}

bool is_array_value_type_service(Service op) noexcept {
    return op == Service::ArrayElementTableView || op == Service::ArrayElementTypeId;
}

bool is_runtime_helpers_service(Service op) noexcept {
    return op == Service::ObjectTableView || op == Service::ObjectIsValueType ||
           op == Service::ObjectIsPrimitive || op == Service::TypeIdIsValueType ||
           op == Service::RuntimeHelpersContentEquals;
}

bool matches_method_table_field(const metadata::CliTables& rows, Index mt_tok, Index field_tok,
                                std::string_view name, std::initializer_list<std::uint8_t> sig,
                                Index expected_offset) {
    if ((rows.column(mt_tok, 0) & 0x18u) != 0x10u) return false;
    const Index field_start = rows.column(mt_tok, 4);
    const Index field_end = (mt_tok & 0x00ffffffu) == rows.rows(2)
        ? rows.rows(4) + 1u : rows.column(mt_tok + 1u, 4);
    const Index rid = field_tok & 0x00ffffffu;
    if ((field_tok >> 24) != 4u || rid < field_start || rid >= field_end ||
        rows.column(field_tok, 0) != 0x0006u ||
        rows.string(rows.column(field_tok, 1)) != name ||
        !exact_bytes(rows.blob(rows.column(field_tok, 2)), sig)) {
        return false;
    }
    bool found = false;
    for (Index i = 1; i <= rows.rows(16); ++i) {
        const Index row = 0x10000000u | i;
        if ((0x04000000u | rows.column(row, 1)) != field_tok) continue;
        if (found || rows.column(row, 0) != expected_offset) return false;
        found = true;
    }
    return found;
}

bool matches_type_handle_primitives(const types::BindingScope& scope, Index core,
                                    const metadata::CliImage& image, const metadata::CliTables& rows,
                                    Index rt_tok) {
    const auto th_tok = scope.find_type(core, "System.Runtime.CompilerServices", "TypeHandle").token;
    const Index th_start = rows.column(th_tok, 4);
    const Index th_end = (th_tok & 0x00ffffffu) == rows.rows(2)
        ? rows.rows(4) + 1u : rows.column(th_tok + 1u, 4);
    if (th_end != th_start + 1u || (0x04000000u | th_start) != 0x0400161eu ||
        rows.column(0x0400161eu, 0) != 0x0021u ||
        rows.string(rows.column(0x0400161eu, 1)) != "m_asTAddr" ||
        !exact_bytes(rows.blob(rows.column(0x0400161eu, 2)), {0x06, 0x0f, 0x01})) {
        return false;
    }
    const auto native_th = image.method(0x0600084du);
    if (native_th.owner != rt_tok || native_th.name != "GetNativeTypeHandle" ||
        native_th.flags != 0x0083u || native_th.impl_flags != 0 || !native_th.rva ||
        !exact_bytes(native_th.signature, {0x20, 0x00, 0x11, 0x9c, 0x4c}) ||
        !exact_bytes(image.body(native_th.token).il, {
            0x02, 0x7b, 0x22, 0x03, 0x00, 0x04, 0x73, 0x6b, 0x81, 0x00, 0x06, 0x2a
        })) {
        return false;
    }
    const auto is_td = image.method(0x0600816du);
    if (is_td.owner != th_tok || is_td.name != "get_IsTypeDesc" ||
        is_td.flags != 0x0886u || is_td.impl_flags != 0x0100u || !is_td.rva ||
        !exact_bytes(is_td.signature, {0x20, 0x00, 0x02}) ||
        !exact_bytes(image.body(is_td.token).il, {
            0x02, 0x7b, 0x1e, 0x16, 0x00, 0x04, 0x18, 0xd3, 0x5f, 0x16, 0xd3, 0xfe, 0x03, 0x2a
        })) {
        return false;
    }
    const auto as_mt = image.method(0x0600816eu);
    if (as_mt.owner != th_tok || as_mt.name != "AsMethodTable" ||
        as_mt.flags != 0x0086u || as_mt.impl_flags != 0x0100u || !as_mt.rva ||
        !exact_bytes(as_mt.signature, {0x20, 0x00, 0x0f, 0x11, 0x9c, 0x34}) ||
        !exact_bytes(image.body(as_mt.token).il, {0x02, 0x7b, 0x1e, 0x16, 0x00, 0x04, 0x2a})) {
        return false;
    }
    const auto gc_tok = scope.find_type(core, "System", "GC").token;
    const auto keep_alive = image.method(0x060005e0u);
    return keep_alive.owner == gc_tok && keep_alive.name == "KeepAlive" &&
           keep_alive.flags == 0x0096u && keep_alive.impl_flags == 0x0008u && keep_alive.rva &&
           exact_bytes(keep_alive.signature, {0x00, 0x01, 0x01, 0x1c}) &&
           exact_bytes(image.body(keep_alive.token).il, {0x2a});
}

bool valid_array_element_shape(const types::InstantiationTable& table, types::TypeId elem) {
    if (!elem) return false;
    const auto& type = table.type(elem);
    return !type.open_definition && type.element != 0x01u && type.element != 0x0fu &&
           type.element != 0x10u && type.element != 0x13u && type.element != 0x16u &&
           type.element != 0x1bu && type.element != 0x1eu;
}

bool matches_get_cache_body(const types::InstantiationTable& table, types::MethodId caller) {
    const auto& method = table.method(caller);
    const auto source = method.definition;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || source.image != *core || !scope.is_framework(*core) ||
        source.token != 0x06000850u || !method.arguments.empty() || !method.parameters.empty() ||
        (method.flags & 0x10u)) {
        return false;
    }
    const auto& image = scope.image(*core);
    const auto& rows = image.tables();
    if (!target_core_build(rows)) return false;
    const auto info = image.method(source.token);
    if (info.owner != scope.find_type(*core, "System", "RuntimeType").token ||
        info.name != "get_Cache" || info.flags != 0x0881u || info.impl_flags != 0x0100u ||
        !info.rva || !exact_bytes(info.signature, {0x20, 0x00, 0x12, 0x82, 0xe4})) {
        return false;
    }
    const auto body = image.body(source.token);
    if (body.has_eh || !body.local_signature ||
        !exact_bytes(rows.blob(rows.column(body.local_signature, 0)), {0x07, 0x01, 0x1c}) ||
        !exact_bytes(body.il, {
            0x02, 0x7b, 0x21, 0x03, 0x00, 0x04, 0x7e, 0x54, 0x05, 0x00, 0x04, 0x2e, 0x16,
            0x02, 0x7b, 0x21, 0x03, 0x00, 0x04, 0x28, 0xaa, 0x7a, 0x00, 0x06, 0x0a, 0x06,
            0x2c, 0x07, 0x06, 0x28, 0x98, 0x01, 0x00, 0x2b, 0x2a, 0x02, 0x28, 0x51, 0x08,
            0x00, 0x06, 0x2a
        })) {
        return false;
    }
    const auto internal_get = image.method(0x06007aaau);
    if (internal_get.owner != scope.find_type(*core, "System.Runtime.InteropServices", "GCHandle").token ||
        internal_get.name != "InternalGet" || internal_get.flags != 0x0093u ||
        internal_get.impl_flags != 0 || !internal_get.rva ||
        !exact_bytes(internal_get.signature, {0x00, 0x01, 0x1c, 0x18}) ||
        !exact_bytes(image.body(internal_get.token).il, {0x02, 0x50, 0x2a})) {
        return false;
    }
    const auto spec_coded = rows.column(0x2b000198u, 0);
    if ((spec_coded & 1u) || (0x06000000u | (spec_coded >> 1)) != 0x06008361u ||
        !exact_bytes(rows.blob(rows.column(0x2b000198u, 1)), {0x0a, 0x01, 0x12, 0x82, 0xe4})) {
        return false;
    }
    const auto unsafe_as = image.method(0x06008361u);
    if (unsafe_as.owner != scope.find_type(*core, "System.Runtime.CompilerServices", "Unsafe").token ||
        unsafe_as.name != "As" || unsafe_as.flags != 0x0096u || unsafe_as.impl_flags != 0x0100u ||
        !exact_bytes(unsafe_as.signature, {0x10, 0x01, 0x01, 0x1e, 0x00, 0x1c})) {
        return false;
    }
    const auto init_cache = image.method(0x06000851u);
    return init_cache.owner == info.owner && init_cache.name == "InitializeCache" &&
           init_cache.flags == 0x0081u && init_cache.impl_flags == 0x0008u && init_cache.rva &&
           exact_bytes(init_cache.signature, {0x20, 0x00, 0x12, 0x82, 0xe4});
}

bool matches_construct_name_body(const types::InstantiationTable& table, types::MethodId caller) {
    const auto& method = table.method(caller);
    const auto source = method.definition;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || source.image != *core || !scope.is_framework(*core) ||
        source.token != 0x06000749u || !method.arguments.empty() || method.parameters.size() != 1 ||
        (method.flags & 0x10u)) {
        return false;
    }
    const auto& image = scope.image(*core);
    const auto& rows = image.tables();
    if (!target_core_build(rows)) return false;
    const auto info = image.method(source.token);
    const auto handle_tok = scope.find_type(*core, "System", "RuntimeTypeHandle").token;
    if (info.owner != handle_tok || info.name != "ConstructName" || info.flags != 0x0083u ||
        info.impl_flags != 0 || !info.rva ||
        !exact_bytes(info.signature, {0x20, 0x01, 0x0e, 0x11, 0x83, 0x14})) {
        return false;
    }
    const auto body = image.body(source.token);
    if (body.has_eh || !body.local_signature ||
        !exact_bytes(rows.blob(rows.column(body.local_signature, 0)), {0x07, 0x02, 0x0e, 0x11, 0x82, 0x9c}) ||
        !exact_bytes(body.il, {
            0x14, 0x0a, 0x02, 0x28, 0xf5, 0x06, 0x00, 0x06, 0x0b, 0x12, 0x01, 0x73,
            0xbf, 0x83, 0x00, 0x06, 0x03, 0x12, 0x00, 0x73, 0xb4, 0x83, 0x00, 0x06,
            0x28, 0x48, 0x07, 0x00, 0x06, 0x06, 0x2a
        })) {
        return false;
    }
    const auto native = image.method(0x060006f5u);
    if (native.owner != handle_tok || native.name != "GetNativeHandle" || native.flags != 0x0083u ||
        native.impl_flags != 0 || !native.rva ||
        !exact_bytes(native.signature, {0x20, 0x00, 0x11, 0x82, 0x9c})) {
        return false;
    }
    const auto native_body = image.body(native.token);
    if (native_body.has_eh || native_body.local_signature ||
        !exact_bytes(native_body.il, {
            0x02, 0x28, 0xf6, 0x06, 0x00, 0x06, 0x73, 0x06, 0x07, 0x00, 0x06, 0x2a
        })) {
        return false;
    }
    const auto checked = image.method(0x060006f6u);
    if (checked.owner != handle_tok || checked.name != "GetRuntimeTypeChecked" ||
        checked.flags != 0x0083u || checked.impl_flags != 0 || !checked.rva ||
        !exact_bytes(checked.signature, {0x20, 0x00, 0x12, 0x82, 0xd4})) {
        return false;
    }
    const auto checked_body = image.body(checked.token);
    if (checked_body.has_eh || checked_body.local_signature ||
        !exact_bytes(checked_body.il, {
            0x02, 0x7b, 0xf7, 0x02, 0x00, 0x04, 0x25, 0x2d, 0x0d, 0x26, 0x14, 0x28,
            0xbf, 0x1f, 0x00, 0x06, 0x73, 0x97, 0x0c, 0x00, 0x06, 0x7a, 0x2a
        })) {
        return false;
    }
    const auto handle_ctor = image.method(0x06000706u);
    if (handle_ctor.owner != handle_tok || handle_ctor.name != ".ctor" ||
        handle_ctor.flags != 0x1883u || handle_ctor.impl_flags != 0 || !handle_ctor.rva ||
        !exact_bytes(handle_ctor.signature, {0x20, 0x01, 0x01, 0x12, 0x82, 0xd4})) {
        return false;
    }
    const auto ctor_body = image.body(handle_ctor.token);
    if (ctor_body.has_eh || ctor_body.local_signature ||
        !exact_bytes(ctor_body.il, {0x02, 0x03, 0x7d, 0xf7, 0x02, 0x00, 0x04, 0x2a})) {
        return false;
    }
    const auto qcall_type = scope.find_type(*core, "System.Runtime.CompilerServices", "QCallTypeHandle").token;
    const auto qcall_ctor = image.method(0x060083bfu);
    if (qcall_ctor.owner != qcall_type || qcall_ctor.name != ".ctor" || qcall_ctor.flags != 0x1883u ||
        qcall_ctor.impl_flags != 0 || !qcall_ctor.rva ||
        !exact_bytes(qcall_ctor.signature, {0x20, 0x01, 0x01, 0x10, 0x11, 0x82, 0x9c})) {
        return false;
    }
    const auto str_type = scope.find_type(*core, "System.Runtime.CompilerServices", "StringHandleOnStack").token;
    const auto str_ctor = image.method(0x060083b4u);
    if (str_ctor.owner != str_type || str_ctor.name != ".ctor" || str_ctor.flags != 0x1883u ||
        str_ctor.impl_flags != 0 || !str_ctor.rva ||
        !exact_bytes(str_ctor.signature, {0x20, 0x01, 0x01, 0x10, 0x0e})) {
        return false;
    }
    const auto qcall = image.method(0x06000748u);
    return qcall.owner == handle_tok && qcall.name == "ConstructName" &&
           qcall.flags == 0x2091u && qcall.impl_flags == 0x0080u && !qcall.rva &&
           exact_bytes(qcall.signature, {0x00, 0x03, 0x01, 0x11, 0x9f, 0x14, 0x11, 0x83, 0x14, 0x11, 0x9e, 0xf8}) &&
           matches_qcall_import(rows, qcall.token, "RuntimeTypeHandle_ConstructName");
}

bool matches_assembly_full_name_body(const types::InstantiationTable& table, types::MethodId caller) {
    const auto& method = table.method(caller);
    const auto source = method.definition;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || source.image != *core || !scope.is_framework(*core) ||
        source.token != 0x060085d8u || !method.arguments.empty() || !method.parameters.empty() ||
        (method.flags & 0x10u)) {
        return false;
    }
    const auto& image = scope.image(*core);
    const auto& rows = image.tables();
    if (!target_core_build(rows)) return false;
    const auto info = image.method(source.token);
    const auto asm_tok = scope.find_type(*core, "System.Reflection", "RuntimeAssembly").token;
    if (info.owner != asm_tok || info.name != "get_FullName" || info.flags != 0x08c6u ||
        info.impl_flags != 0 || !info.rva || !exact_bytes(info.signature, {0x20, 0x00, 0x0e})) {
        return false;
    }
    const auto body = image.body(source.token);
    if (body.has_eh || !body.local_signature ||
        !exact_bytes(rows.blob(rows.column(body.local_signature, 0)), {0x07, 0x02, 0x0e, 0x12, 0x9f, 0xa8}) ||
        !exact_bytes(body.il, {
            0x02, 0x7b, 0xbf, 0x17, 0x00, 0x04, 0x2d, 0x25, 0x14, 0x0a, 0x02, 0x0b, 0x12,
            0x01, 0x73, 0xbd, 0x83, 0x00, 0x06, 0x12, 0x00, 0x73, 0xb4, 0x83, 0x00, 0x06,
            0x28, 0xd7, 0x85, 0x00, 0x06, 0x02, 0x7c, 0xbf, 0x17, 0x00, 0x04, 0x06, 0x14,
            0x28, 0x6b, 0x01, 0x00, 0x2b, 0x26, 0x02, 0x7b, 0xbf, 0x17, 0x00, 0x04, 0x2a
        })) {
        return false;
    }
    const Index field_start = rows.column(asm_tok, 4);
    const Index field_end = (asm_tok & 0x00ffffffu) == rows.rows(2)
        ? rows.rows(4) + 1u : rows.column(asm_tok + 1u, 4);
    const Index fullname_rid = 0x000017bfu;
    if (fullname_rid < field_start || fullname_rid >= field_end ||
        rows.column(0x040017bfu, 0) != 0x0001u ||
        rows.string(rows.column(0x040017bfu, 1)) != "m_fullname" ||
        !exact_bytes(rows.blob(rows.column(0x040017bfu, 2)), {0x06, 0x0e})) {
        return false;
    }
    const auto qcall_asm = scope.find_type(*core, "System.Runtime.CompilerServices", "QCallAssembly").token;
    const auto qcall_ctor = image.method(0x060083bdu);
    if (qcall_ctor.owner != qcall_asm || qcall_ctor.name != ".ctor" || qcall_ctor.flags != 0x1883u ||
        qcall_ctor.impl_flags != 0 || !qcall_ctor.rva ||
        !exact_bytes(qcall_ctor.signature, {0x20, 0x01, 0x01, 0x10, 0x12, 0x9f, 0xa8})) {
        return false;
    }
    const auto str_type = scope.find_type(*core, "System.Runtime.CompilerServices", "StringHandleOnStack").token;
    const auto str_ctor = image.method(0x060083b4u);
    if (str_ctor.owner != str_type || str_ctor.name != ".ctor" || str_ctor.flags != 0x1883u ||
        str_ctor.impl_flags != 0 || !str_ctor.rva ||
        !exact_bytes(str_ctor.signature, {0x20, 0x01, 0x01, 0x10, 0x0e})) {
        return false;
    }
    const auto ce_coded = rows.column(0x2b00016bu, 0);
    if ((ce_coded & 1u) || (0x06000000u | (ce_coded >> 1)) != 0x06003e21u ||
        !exact_bytes(rows.blob(rows.column(0x2b00016bu, 1)), {0x0a, 0x01, 0x0e})) {
        return false;
    }
    const auto ce = image.method(0x06003e21u);
    if (ce.owner != scope.find_type(*core, "System.Threading", "Interlocked").token ||
        ce.name != "CompareExchange" || ce.flags != 0x0096u || ce.impl_flags != 0x0100u || !ce.rva ||
        !exact_bytes(ce.signature, {0x10, 0x01, 0x03, 0x1e, 0x00, 0x10, 0x1e, 0x00, 0x1e, 0x00, 0x1e, 0x00})) {
        return false;
    }
    const auto qcall = image.method(0x060085d7u);
    return qcall.owner == asm_tok && qcall.name == "GetFullName" &&
           qcall.flags == 0x2091u && qcall.impl_flags == 0x0080u && !qcall.rva &&
           exact_bytes(qcall.signature, {0x00, 0x02, 0x01, 0x11, 0x9f, 0x10, 0x11, 0x9e, 0xf8}) &&
           matches_qcall_import(rows, qcall.token, "AssemblyNative_GetFullName");
}

bool matches_allocate_new_array_body(const types::InstantiationTable& table, types::MethodId caller) {
    const auto& method = table.method(caller);
    const auto source = method.definition;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || source.image != *core || !scope.is_framework(*core) ||
        (source.token != 0x06000615u && source.token != 0x06000607u) ||
        method.arguments.size() != 1 || method.parameters.size() != 2 ||
        !(method.flags & 0x10u)) {
        return false;
    }
    const auto& image = scope.image(*core);
    const auto& rows = image.tables();
    if (!target_core_build(rows)) return false;
    const auto gc_tok = scope.find_type(*core, "System", "GC").token;
    const auto info = image.method(source.token);
    const bool uninit = source.token == 0x06000615u;
    if (info.owner != gc_tok || !info.rva ||
        (uninit ? (info.name != "<AllocateUninitializedArray>g__AllocateNewArrayWorker|77_0" ||
                   info.flags != 0x0093u || info.impl_flags != 0x0008u)
                : (info.name != "AllocateArray" ||
                   info.flags != 0x0096u || info.impl_flags != 0x0000u)) ||
        !exact_bytes(info.signature, {0x10, 0x01, 0x02, 0x1d, 0x1e, 0x00, 0x08, 0x02})) {
        return false;
    }
    const auto body = image.body(source.token);
    if (body.has_eh || body.max_stack != 4 || !body.local_signature ||
        !exact_bytes(rows.blob(rows.column(body.local_signature, 0)),
                     {0x07, 0x02, 0x11, 0x82, 0x64, 0x1d, 0x1e, 0x00})) {
        return false;
    }
    const bool il_ok = uninit
        ? exact_bytes(body.il, {
            0x1f, 0x10, 0x0a, 0x03, 0x2c, 0x05, 0x06, 0x1f, 0x40, 0x60, 0x0a,
            0x14, 0x0b, 0xd0, 0x35, 0x00, 0x00, 0x1b, 0x28, 0x81, 0x0a, 0x00, 0x06,
            0x6f, 0x0d, 0x0b, 0x00, 0x06, 0x28, 0xfd, 0x06, 0x00, 0x06, 0x02, 0x06,
            0x12, 0x01, 0x28, 0x72, 0x01, 0x00, 0x2b, 0x28, 0xcb, 0x05, 0x00, 0x06,
            0x07, 0x2a
        })
        : exact_bytes(body.il, {
            0x16, 0x0a, 0x03, 0x2c, 0x03, 0x1f, 0x40, 0x0a,
            0x14, 0x0b, 0xd0, 0x35, 0x00, 0x00, 0x1b, 0x28, 0x81, 0x0a, 0x00, 0x06,
            0x6f, 0x0d, 0x0b, 0x00, 0x06, 0x28, 0xfd, 0x06, 0x00, 0x06, 0x02, 0x06,
            0x12, 0x01, 0x28, 0x72, 0x01, 0x00, 0x2b, 0x28, 0xcb, 0x05, 0x00, 0x06,
            0x07, 0x2a
        });
    if (!il_ok) return false;
    if (!exact_bytes(rows.blob(rows.column(0x1b000035u, 0)), {0x1d, 0x1e, 0x00})) {
        return false;
    }
    if (scope.enclosing({*core, 0x02000099u}) != gc_tok ||
        rows.string(rows.column(0x02000099u, 1)) != "GC_ALLOC_FLAGS") {
        return false;
    }
    const auto type_tok = scope.find_type(*core, "System", "Type").token;
    const auto from_handle = image.method(0x06000a81u);
    if (from_handle.owner != type_tok || from_handle.name != "GetTypeFromHandle" ||
        from_handle.flags != 0x0096u || from_handle.impl_flags != 0 || !from_handle.rva ||
        !exact_bytes(from_handle.signature, {0x00, 0x01, 0x12, 0x83, 0x2c, 0x11, 0x82, 0x9c})) {
        return false;
    }
    const auto get_handle = image.method(0x06000b0du);
    if (get_handle.owner != type_tok || get_handle.name != "get_TypeHandle" ||
        get_handle.flags != 0x09c6u || get_handle.impl_flags != 0 || !get_handle.rva ||
        !exact_bytes(get_handle.signature, {0x20, 0x00, 0x11, 0x82, 0x9c})) {
        return false;
    }
    const auto handle_tok = scope.find_type(*core, "System", "RuntimeTypeHandle").token;
    const auto to_int_ptr = image.method(0x060006fdu);
    if (to_int_ptr.owner != handle_tok || to_int_ptr.name != "ToIntPtr" ||
        to_int_ptr.flags != 0x0096u || to_int_ptr.impl_flags != 0 || !to_int_ptr.rva ||
        !exact_bytes(to_int_ptr.signature, {0x00, 0x01, 0x18, 0x11, 0x82, 0x9c})) {
        return false;
    }
    const auto spec_coded = rows.column(0x2b000172u, 0);
    if ((spec_coded & 1u) || (0x06000000u | (spec_coded >> 1)) != 0x060083b6u ||
        !exact_bytes(rows.blob(rows.column(0x2b000172u, 1)), {0x0a, 0x01, 0x1d, 0x1e, 0x00})) {
        return false;
    }
    const auto obj_handle = scope.find_type(*core, "System.Runtime.CompilerServices", "ObjectHandleOnStack").token;
    const auto create_handle = image.method(0x060083b6u);
    if (create_handle.owner != obj_handle || create_handle.name != "Create" ||
        create_handle.flags != 0x0093u || create_handle.impl_flags != 0 || !create_handle.rva ||
        !exact_bytes(create_handle.signature, {0x10, 0x01, 0x01, 0x11, 0x9e, 0xfc, 0x10, 0x1e, 0x00})) {
        return false;
    }
    const auto qcall = image.method(0x060005cbu);
    return qcall.owner == gc_tok && qcall.name == "AllocateNewArray" &&
           qcall.flags == 0x2091u && qcall.impl_flags == 0x0080u && !qcall.rva &&
           exact_bytes(qcall.signature, {0x00, 0x04, 0x01, 0x18, 0x08, 0x11, 0x82, 0x64, 0x11, 0x9e, 0xfc}) &&
           matches_qcall_import(rows, qcall.token, "GCInterface_AllocateNewArray");
}

bool matches_exception_native_message_body(const types::InstantiationTable& table, types::MethodId caller) {
    const auto& method = table.method(caller);
    const auto source = method.definition;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || source.image != *core || !scope.is_framework(*core) ||
        source.token != 0x060005a4u || !method.arguments.empty() || method.parameters.size() != 1 ||
        !(method.flags & 0x10u)) {
        return false;
    }
    const auto& image = scope.image(*core);
    const auto& rows = image.tables();
    if (!target_core_build(rows)) return false;
    const auto exc_tok = scope.find_type(*core, "System", "Exception").token;
    const auto info = image.method(source.token);
    if (info.owner != exc_tok || info.name != "GetMessageFromNativeResources" ||
        info.flags != 0x0093u || info.impl_flags != 0 || !info.rva ||
        !exact_bytes(info.signature, {0x00, 0x01, 0x0e, 0x11, 0x82, 0x50})) {
        return false;
    }
    const auto body = image.body(source.token);
    if (body.has_eh || body.max_stack != 2 || !body.local_signature ||
        !exact_bytes(rows.blob(rows.column(body.local_signature, 0)), {0x07, 0x01, 0x0e}) ||
        !exact_bytes(body.il, {
            0x14, 0x0a, 0x02, 0x12, 0x00, 0x73, 0xb4, 0x83, 0x00, 0x06,
            0x28, 0xa5, 0x05, 0x00, 0x06, 0x06, 0x2a
        })) {
        return false;
    }
    if (scope.enclosing({*core, 0x02000094u}) != exc_tok ||
        rows.string(rows.column(0x02000094u, 1)) != "ExceptionMessageKind") {
        return false;
    }
    const auto str_type = scope.find_type(*core, "System.Runtime.CompilerServices", "StringHandleOnStack").token;
    const auto str_ctor = image.method(0x060083b4u);
    if (str_ctor.owner != str_type || str_ctor.name != ".ctor" || str_ctor.flags != 0x1883u ||
        str_ctor.impl_flags != 0 || !str_ctor.rva ||
        !exact_bytes(str_ctor.signature, {0x20, 0x01, 0x01, 0x10, 0x0e})) {
        return false;
    }
    const auto qcall = image.method(0x060005a5u);
    return qcall.owner == exc_tok && qcall.name == "GetMessageFromNativeResources" &&
           qcall.flags == 0x2091u && qcall.impl_flags == 0x0080u && !qcall.rva &&
           exact_bytes(qcall.signature, {0x00, 0x02, 0x01, 0x11, 0x82, 0x50, 0x11, 0x9e, 0xf8}) &&
           matches_qcall_import(rows, qcall.token, "ExceptionNative_GetMessageFromNativeResources");
}

bool matches_is_actual_enum_body(const types::InstantiationTable& table, types::MethodId caller) {
    const auto& method = table.method(caller);
    const auto source = method.definition;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || source.image != *core || !scope.is_framework(*core) ||
        source.token != 0x06000883u || !method.arguments.empty() || !method.parameters.empty() ||
        (method.flags & 0x10u)) {
        return false;
    }
    const auto& image = scope.image(*core);
    const auto& rows = image.tables();
    if (!target_core_build(rows)) return false;
    const auto rt_tok = scope.find_type(*core, "System", "RuntimeType").token;
    const auto info = image.method(source.token);
    if (info.owner != rt_tok || info.name != "get_IsActualEnum" ||
        info.flags != 0x0883u || info.impl_flags != 0 || !info.rva ||
        !exact_bytes(info.signature, {0x20, 0x00, 0x02})) {
        return false;
    }
    const auto body = image.body(source.token);
    if (body.has_eh || body.max_stack != 2 || !body.local_signature ||
        !exact_bytes(rows.blob(rows.column(body.local_signature, 0)),
                     {0x07, 0x02, 0x11, 0x9c, 0x4c, 0x11, 0x9c, 0x4c}) ||
        !exact_bytes(body.il, {
            0x02, 0x28, 0x4d, 0x08, 0x00, 0x06, 0x0a, 0x12, 0x00, 0x28, 0x6d, 0x81, 0x00, 0x06,
            0x2d, 0x1d, 0x12, 0x00, 0x28, 0x6e, 0x81, 0x00, 0x06, 0x7b, 0x0a, 0x16, 0x00, 0x04,
            0x28, 0x9b, 0x01, 0x00, 0x2b, 0x0b, 0x12, 0x01, 0x28, 0x6e, 0x81, 0x00, 0x06, 0xfe,
            0x01, 0x2b, 0x01, 0x16, 0x02, 0x28, 0xe0, 0x05, 0x00, 0x06, 0x2a
        })) {
        return false;
    }
    if (!matches_type_handle_primitives(scope, *core, image, rows, rt_tok)) return false;
    const auto mt_tok = scope.find_type(*core, "System.Runtime.CompilerServices", "MethodTable").token;
    if (!matches_method_table_field(rows, mt_tok, 0x0400160au, "ParentMethodTable",
                                    {0x06, 0x0f, 0x11, 0x9c, 0x34}, 16u)) {
        return false;
    }
    const auto spec_coded = rows.column(0x2b00019bu, 0);
    if ((spec_coded & 1u) || (0x06000000u | (spec_coded >> 1)) != 0x06008170u ||
        !exact_bytes(rows.blob(rows.column(0x2b00019bu, 1)), {0x0a, 0x01, 0x12, 0x82, 0x2c})) {
        return false;
    }
    const auto th_tok = scope.find_type(*core, "System.Runtime.CompilerServices", "TypeHandle").token;
    const auto th_of = image.method(0x06008170u);
    return th_of.owner == th_tok && th_of.name == "TypeHandleOf" &&
           th_of.flags == 0x0096u && th_of.impl_flags == 0x0100u && th_of.rva &&
           exact_bytes(th_of.signature, {0x10, 0x01, 0x00, 0x11, 0x9c, 0x4c});
}

bool matches_is_actual_interface_body(const types::InstantiationTable& table, types::MethodId caller) {
    const auto& method = table.method(caller);
    const auto source = method.definition;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || source.image != *core || !scope.is_framework(*core) ||
        source.token != 0x06000884u || !method.arguments.empty() || !method.parameters.empty() ||
        (method.flags & 0x10u)) {
        return false;
    }
    const auto& image = scope.image(*core);
    const auto& rows = image.tables();
    if (!target_core_build(rows)) return false;
    const auto rt_tok = scope.find_type(*core, "System", "RuntimeType").token;
    const auto info = image.method(source.token);
    if (info.owner != rt_tok || info.name != "get_IsActualInterface" ||
        info.flags != 0x0883u || info.impl_flags != 0 || !info.rva ||
        !exact_bytes(info.signature, {0x20, 0x00, 0x02})) {
        return false;
    }
    const auto body = image.body(source.token);
    if (body.has_eh || body.max_stack != 2 || !body.local_signature ||
        !exact_bytes(rows.blob(rows.column(body.local_signature, 0)), {0x07, 0x01, 0x11, 0x9c, 0x4c}) ||
        !exact_bytes(body.il, {
            0x02, 0x28, 0x4d, 0x08, 0x00, 0x06, 0x0a, 0x12, 0x00, 0x28, 0x6d, 0x81, 0x00, 0x06,
            0x2d, 0x0e, 0x12, 0x00, 0x28, 0x6e, 0x81, 0x00, 0x06, 0x28, 0x4b, 0x81, 0x00, 0x06,
            0x2b, 0x01, 0x16, 0x02, 0x28, 0xe0, 0x05, 0x00, 0x06, 0x2a
        })) {
        return false;
    }
    if (!matches_type_handle_primitives(scope, *core, image, rows, rt_tok)) return false;
    const auto mt_tok = scope.find_type(*core, "System.Runtime.CompilerServices", "MethodTable").token;
    const auto is_iface = image.method(0x0600814bu);
    return is_iface.owner == mt_tok && is_iface.name == "get_IsInterface" &&
           is_iface.flags == 0x0886u && is_iface.impl_flags == 0 && is_iface.rva &&
           exact_bytes(is_iface.signature, {0x20, 0x00, 0x02}) &&
           exact_bytes(image.body(is_iface.token).il, {
               0x02, 0x7b, 0x07, 0x16, 0x00, 0x04, 0x20, 0x00, 0x00, 0x0f,
               0x00, 0x5f, 0x20, 0x00, 0x00, 0x0c, 0x00, 0xfe, 0x01, 0x2a
           });
}

bool matches_array_value_of_element_body(const types::InstantiationTable& table, types::MethodId caller) {
    const auto& method = table.method(caller);
    const auto source = method.definition;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || source.image != *core || !scope.is_framework(*core) ||
        source.token != 0x0600026eu || !method.arguments.empty() || method.parameters.size() != 1 ||
        (method.flags & 0x10u)) {
        return false;
    }
    const auto& image = scope.image(*core);
    const auto& rows = image.tables();
    if (!target_core_build(rows)) return false;
    const auto arr_tok = scope.find_type(*core, "System", "Array").token;
    const auto info = image.method(source.token);
    if (info.owner != arr_tok || info.name != "IsValueOfElementType" ||
        info.flags != 0x0081u || info.impl_flags != 0 || !info.rva ||
        !exact_bytes(info.signature, {0x20, 0x01, 0x02, 0x1c})) {
        return false;
    }
    const auto body = image.body(source.token);
    if (body.has_eh || body.local_signature ||
        !exact_bytes(body.il, {
            0x02, 0x28, 0x1b, 0x81, 0x00, 0x06, 0x7b, 0x0c, 0x16, 0x00,
            0x04, 0x03, 0x28, 0x1b, 0x81, 0x00, 0x06, 0xfe, 0x01, 0x2a
        })) {
        return false;
    }
    const auto rh_tok = scope.find_type(*core, "System.Runtime.CompilerServices", "RuntimeHelpers").token;
    const auto get_mt = image.method(0x0600811bu);
    if (get_mt.owner != rh_tok || get_mt.name != "GetMethodTable" ||
        get_mt.flags != 0x0093u || get_mt.impl_flags != 0 || !get_mt.rva ||
        !exact_bytes(get_mt.signature, {0x00, 0x01, 0x0f, 0x11, 0x9c, 0x34, 0x1c}) ||
        !exact_bytes(image.body(get_mt.token).il, {0x02, 0x28, 0x1b, 0x81, 0x00, 0x06, 0x2a})) {
        return false;
    }
    const auto mt_tok = scope.find_type(*core, "System.Runtime.CompilerServices", "MethodTable").token;
    return matches_method_table_field(rows, mt_tok, 0x0400160cu, "ElementType", {0x06, 0x0f, 0x01}, 48u);
}

bool matches_get_primitive_cor_element_method(const types::BindingScope& scope, Index core,
                                              const metadata::CliImage& image) {
    const auto mt_tok = scope.find_type(core, "System.Runtime.CompilerServices", "MethodTable").token;
    const auto prim_cor = image.method(0x06008159u);
    return prim_cor.owner == mt_tok && prim_cor.name == "GetPrimitiveCorElementType" &&
           prim_cor.flags == 0x0086u && prim_cor.impl_flags == 0x1000u && !prim_cor.rva &&
           exact_bytes(prim_cor.signature, {0x20, 0x00, 0x11, 0xa0, 0x80});
}

bool matches_cor_element_type_body(const types::InstantiationTable& table, types::MethodId caller) {
    const auto& method = table.method(caller);
    const auto source = method.definition;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || source.image != *core || !scope.is_framework(*core) ||
        source.token != 0x06000895u || !method.arguments.empty() || !method.parameters.empty() ||
        (method.flags & 0x10u)) {
        return false;
    }
    const auto& image = scope.image(*core);
    const auto& rows = image.tables();
    if (!target_core_build(rows)) return false;
    const auto rt_tok = scope.find_type(*core, "System", "RuntimeType").token;
    const auto info = image.method(source.token);
    if (info.owner != rt_tok || info.name != "GetCorElementType" ||
        info.flags != 0x0083u || info.impl_flags != 0 || !info.rva ||
        !exact_bytes(info.signature, {0x20, 0x00, 0x11, 0xa0, 0x80})) {
        return false;
    }
    const auto body = image.body(source.token);
    if (body.has_eh || body.max_stack != 2 || !body.local_signature ||
        !exact_bytes(rows.blob(rows.column(body.local_signature, 0)), {0x07, 0x01, 0x11, 0x9c, 0x4c}) ||
        !exact_bytes(body.il, {
            0x02, 0x28, 0x4d, 0x08, 0x00, 0x06, 0x0a, 0x12, 0x00, 0x28, 0x72, 0x81,
            0x00, 0x06, 0xd2, 0x02, 0x28, 0xe0, 0x05, 0x00, 0x06, 0x2a
        })) {
        return false;
    }
    if (!matches_type_handle_primitives(scope, *core, image, rows, rt_tok)) return false;
    const auto th_tok = scope.find_type(*core, "System.Runtime.CompilerServices", "TypeHandle").token;
    const auto get_cor = image.method(0x06008172u);
    if (get_cor.owner != th_tok || get_cor.name != "GetCorElementType" ||
        get_cor.flags != 0x0086u || get_cor.impl_flags != 0 || !get_cor.rva ||
        !exact_bytes(get_cor.signature, {0x20, 0x00, 0x08}) ||
        !exact_bytes(image.body(get_cor.token).il, {
            0x02, 0x7b, 0x1e, 0x16, 0x00, 0x04, 0x28, 0x78, 0x81, 0x00, 0x06, 0x2a
        })) {
        return false;
    }
    const auto qcall = image.method(0x06008178u);
    return qcall.owner == th_tok && qcall.name == "GetCorElementType" &&
           qcall.flags == 0x2091u && qcall.impl_flags == 0x0080u && !qcall.rva &&
           exact_bytes(qcall.signature, {0x00, 0x01, 0x08, 0x0f, 0x01}) &&
           matches_qcall_import(rows, qcall.token, "TypeHandle_GetCorElementType");
}

bool matches_enum_cor_element_body(const types::InstantiationTable& table, types::MethodId caller) {
    const auto& method = table.method(caller);
    const auto source = method.definition;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || source.image != *core || !scope.is_framework(*core) ||
        source.token != 0x060004cfu || !method.arguments.empty() || method.parameters.size() != 1 ||
        !(method.flags & 0x10u)) {
        return false;
    }
    const auto& image = scope.image(*core);
    const auto& rows = image.tables();
    if (!target_core_build(rows)) return false;
    const auto enum_tok = scope.find_type(*core, "System", "Enum").token;
    const auto rt_tok = scope.find_type(*core, "System", "RuntimeType").token;
    const auto info = image.method(source.token);
    if (info.owner != enum_tok || info.name != "InternalGetCorElementType" ||
        info.flags != 0x0091u || info.impl_flags != 0x0100u || !info.rva ||
        !exact_bytes(info.signature, {0x00, 0x01, 0x11, 0xa0, 0x80, 0x12, 0x82, 0xd4})) {
        return false;
    }
    const auto body = image.body(source.token);
    if (body.has_eh || body.max_stack != 2 || !body.local_signature ||
        !exact_bytes(rows.blob(rows.column(body.local_signature, 0)), {0x07, 0x01, 0x11, 0x9c, 0x4c}) ||
        !exact_bytes(body.il, {
            0x02, 0x6f, 0x4d, 0x08, 0x00, 0x06, 0x0a, 0x12, 0x00, 0x28, 0x6e, 0x81, 0x00, 0x06,
            0x28, 0x59, 0x81, 0x00, 0x06, 0x02, 0x28, 0xe0, 0x05, 0x00, 0x06, 0x2a
        })) {
        return false;
    }
    return matches_type_handle_primitives(scope, *core, image, rows, rt_tok) &&
           matches_get_primitive_cor_element_method(scope, *core, image);
}

bool matches_enum_underlying_type_body(const types::InstantiationTable& table, types::MethodId caller) {
    const auto& method = table.method(caller);
    const auto source = method.definition;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || source.image != *core || !scope.is_framework(*core) ||
        source.token != 0x060004d1u || !method.arguments.empty() || method.parameters.size() != 1 ||
        !(method.flags & 0x10u)) {
        return false;
    }
    const auto& image = scope.image(*core);
    const auto& rows = image.tables();
    if (!target_core_build(rows)) return false;
    const auto enum_tok = scope.find_type(*core, "System", "Enum").token;
    const auto rt_tok = scope.find_type(*core, "System", "RuntimeType").token;
    const auto info = image.method(source.token);
    if (info.owner != enum_tok || info.name != "InternalGetUnderlyingType" ||
        info.flags != 0x0093u || info.impl_flags != 0x0100u || !info.rva ||
        !exact_bytes(info.signature, {0x00, 0x01, 0x12, 0x82, 0xd4, 0x12, 0x82, 0xd4})) {
        return false;
    }
    const auto body = image.body(source.token);
    if (body.has_eh || body.max_stack != 2 || !body.local_signature ||
        !exact_bytes(rows.blob(rows.column(body.local_signature, 0)), {0x07, 0x01, 0x11, 0x9c, 0x4c}) ||
        !exact_bytes(body.il, {
            0x7e, 0x5c, 0x02, 0x00, 0x04, 0x02, 0x6f, 0x4d, 0x08, 0x00, 0x06, 0x0a,
            0x12, 0x00, 0x28, 0x6e, 0x81, 0x00, 0x06, 0x28, 0x59, 0x81, 0x00, 0x06,
            0x9a, 0x02, 0x28, 0xe0, 0x05, 0x00, 0x06, 0x2a
        })) {
        return false;
    }
    const Index field_start = rows.column(enum_tok, 4);
    const Index field_end = (enum_tok & 0x00ffffffu) == rows.rows(2)
        ? rows.rows(4) + 1u : rows.column(enum_tok + 1u, 4);
    const Index field_rid = 0x0400025cu & 0x00ffffffu;
    if (field_rid < field_start || field_rid >= field_end ||
        rows.column(0x0400025cu, 0) != 0x0031u ||
        rows.string(rows.column(0x0400025cu, 1)) != "s_underlyingTypes" ||
        !exact_bytes(rows.blob(rows.column(0x0400025cu, 2)), {0x06, 0x1d, 0x12, 0x82, 0xd4})) {
        return false;
    }
    return matches_type_handle_primitives(scope, *core, image, rows, rt_tok) &&
           matches_get_primitive_cor_element_method(scope, *core, image);
}

bool matches_is_enum_body(const types::InstantiationTable& table, types::MethodId caller) {
    const auto& method = table.method(caller);
    const auto source = method.definition;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || source.image != *core || !scope.is_framework(*core) ||
        source.token != 0x06000882u || !method.arguments.empty() || !method.parameters.empty() ||
        (method.flags & 0x10u)) {
        return false;
    }
    const auto& image = scope.image(*core);
    const auto& rows = image.tables();
    if (!target_core_build(rows)) return false;
    const auto rt_tok = scope.find_type(*core, "System", "RuntimeType").token;
    const auto info = image.method(source.token);
    if (info.owner != rt_tok || info.name != "get_IsEnum" ||
        info.flags != 0x08c6u || info.impl_flags != 0 || !info.rva ||
        !exact_bytes(info.signature, {0x20, 0x00, 0x02})) {
        return false;
    }
    const auto body = image.body(source.token);
    if (body.has_eh || body.max_stack != 2 || !body.local_signature ||
        !exact_bytes(rows.blob(rows.column(body.local_signature, 0)),
                     {0x07, 0x02, 0x11, 0x9c, 0x4c, 0x11, 0x9c, 0x4c}) ||
        !exact_bytes(body.il, {
            0x02, 0x28, 0x4d, 0x08, 0x00, 0x06, 0x0a, 0x12, 0x00, 0x28, 0x6d, 0x81, 0x00, 0x06,
            0x2c, 0x11, 0x02, 0xd0, 0x8b, 0x00, 0x00, 0x02, 0x28, 0x81, 0x0a, 0x00, 0x06, 0x6f,
            0x46, 0x0b, 0x00, 0x06, 0x2a, 0x12, 0x00, 0x28, 0x6e, 0x81, 0x00, 0x06, 0x7b, 0x0a,
            0x16, 0x00, 0x04, 0x28, 0x9b, 0x01, 0x00, 0x2b, 0x0b, 0x12, 0x01, 0x28, 0x6e, 0x81,
            0x00, 0x06, 0xfe, 0x01, 0x02, 0x28, 0xe0, 0x05, 0x00, 0x06, 0x2a
        })) {
        return false;
    }
    if (!matches_type_handle_primitives(scope, *core, image, rows, rt_tok)) return false;
    const auto mt_tok = scope.find_type(*core, "System.Runtime.CompilerServices", "MethodTable").token;
    if (!matches_method_table_field(rows, mt_tok, 0x0400160au, "ParentMethodTable",
                                    {0x06, 0x0f, 0x11, 0x9c, 0x34}, 16u)) {
        return false;
    }
    const auto spec_coded = rows.column(0x2b00019bu, 0);
    if ((spec_coded & 1u) || (0x06000000u | (spec_coded >> 1)) != 0x06008170u ||
        !exact_bytes(rows.blob(rows.column(0x2b00019bu, 1)), {0x0a, 0x01, 0x12, 0x82, 0x2c})) {
        return false;
    }
    const auto th_tok = scope.find_type(*core, "System.Runtime.CompilerServices", "TypeHandle").token;
    const auto th_of = image.method(0x06008170u);
    if (th_of.owner != th_tok || th_of.name != "TypeHandleOf" ||
        th_of.flags != 0x0096u || th_of.impl_flags != 0x0100u || !th_of.rva ||
        !exact_bytes(th_of.signature, {0x10, 0x01, 0x00, 0x11, 0x9c, 0x4c})) {
        return false;
    }
    const auto type_tok = scope.find_type(*core, "System", "Type").token;
    const auto from_handle = image.method(0x06000a81u);
    const auto is_sub = image.method(0x06000b46u);
    return from_handle.owner == type_tok && from_handle.name == "GetTypeFromHandle" &&
           from_handle.flags == 0x0096u && from_handle.impl_flags == 0 && from_handle.rva &&
           exact_bytes(from_handle.signature, {0x00, 0x01, 0x12, 0x83, 0x2c, 0x11, 0x82, 0x9c}) &&
           is_sub.owner == type_tok && is_sub.name == "IsSubclassOf" &&
           is_sub.flags == 0x01c6u && is_sub.impl_flags == 0 && is_sub.rva &&
           exact_bytes(is_sub.signature, {0x20, 0x01, 0x02, 0x12, 0x83, 0x2c});
}

bool matches_type_is_enum_body(const types::InstantiationTable& table, types::MethodId caller) {
    const auto& method = table.method(caller);
    const auto source = method.definition;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || source.image != *core || !scope.is_framework(*core) ||
        source.token != 0x06000ac7u || !method.arguments.empty() || !method.parameters.empty() ||
        (method.flags & 0x10u)) {
        return false;
    }
    const auto& image = scope.image(*core);
    const auto& rows = image.tables();
    if (!target_core_build(rows)) return false;
    const auto type_tok = scope.find_type(*core, "System", "Type").token;
    const auto info = image.method(source.token);
    if (info.owner != type_tok || info.name != "get_IsEnum" ||
        info.flags != 0x09c6u || info.impl_flags != 0 || !info.rva ||
        !exact_bytes(info.signature, {0x20, 0x00, 0x02})) {
        return false;
    }
    const auto body = image.body(source.token);
    if (body.has_eh || body.max_stack != 8 || body.local_signature ||
        !exact_bytes(body.il, {
            0x02, 0xd0, 0x8b, 0x00, 0x00, 0x02, 0x28, 0x81, 0x0a, 0x00, 0x06,
            0x6f, 0x46, 0x0b, 0x00, 0x06, 0x2a
        })) {
        return false;
    }
    const auto from_handle = image.method(0x06000a81u);
    const auto is_sub = image.method(0x06000b46u);
    return from_handle.owner == type_tok && from_handle.name == "GetTypeFromHandle" &&
           from_handle.flags == 0x0096u && from_handle.impl_flags == 0 && from_handle.rva &&
           exact_bytes(from_handle.signature, {0x00, 0x01, 0x12, 0x83, 0x2c, 0x11, 0x82, 0x9c}) &&
           is_sub.owner == type_tok && is_sub.name == "IsSubclassOf" &&
           is_sub.flags == 0x01c6u && is_sub.impl_flags == 0 && is_sub.rva &&
           exact_bytes(is_sub.signature, {0x20, 0x01, 0x02, 0x12, 0x83, 0x2c});
}

bool matches_type_virtual_bool_getter(const types::InstantiationTable& table, types::MethodId caller,
                                      Index expected_token, std::string_view expected_name) {
    const auto& method = table.method(caller);
    const auto source = method.definition;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || source.image != *core || !scope.is_framework(*core) ||
        source.token != expected_token || !method.arguments.empty() || !method.parameters.empty() ||
        (method.flags & 0x10u)) {
        return false;
    }
    const auto& image = scope.image(*core);
    const auto& rows = image.tables();
    if (!target_core_build(rows)) return false;
    const auto type_tok = scope.find_type(*core, "System", "Type").token;
    const auto info = image.method(source.token);
    if (info.owner != type_tok || info.name != expected_name ||
        info.flags != 0x09c6u || info.impl_flags != 0 || !info.rva ||
        !exact_bytes(info.signature, {0x20, 0x00, 0x02})) {
        return false;
    }
    const auto body = image.body(source.token);
    return !body.has_eh && body.max_stack == 8 && !body.local_signature &&
           exact_bytes(body.il, {0x16, 0x2a});
}

bool matches_runtime_type_is_function_pointer_body(const types::InstantiationTable& table,
                                                   types::MethodId caller) {
    const auto& method = table.method(caller);
    const auto source = method.definition;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || source.image != *core || !scope.is_framework(*core) ||
        source.token != 0x0600089eu || !method.arguments.empty() || !method.parameters.empty() ||
        (method.flags & 0x10u)) {
        return false;
    }
    const auto& image = scope.image(*core);
    const auto& rows = image.tables();
    if (!target_core_build(rows)) return false;
    const auto rt_tok = scope.find_type(*core, "System", "RuntimeType").token;
    const auto rth_tok = scope.find_type(*core, "System", "RuntimeTypeHandle").token;
    const auto info = image.method(source.token);
    if (info.owner != rt_tok || info.name != "get_IsFunctionPointer" ||
        info.flags != 0x08c6u || info.impl_flags != 0 || !info.rva ||
        !exact_bytes(info.signature, {0x20, 0x00, 0x02})) {
        return false;
    }
    const auto body = image.body(source.token);
    if (body.has_eh || body.max_stack != 8 || body.local_signature ||
        !exact_bytes(body.il, {0x02, 0x28, 0x0e, 0x07, 0x00, 0x06, 0x2a})) {
        return false;
    }
    const auto helper = image.method(0x0600070eu);
    return helper.owner == rth_tok && helper.name == "IsFunctionPointer" &&
           helper.flags == 0x0093u && helper.impl_flags == 0 && helper.rva &&
           exact_bytes(helper.signature, {0x00, 0x01, 0x02, 0x12, 0x82, 0xd4}) &&
           exact_bytes(image.body(helper.token).il, {
               0x02, 0x6f, 0x95, 0x08, 0x00, 0x06, 0x1f, 0x1b, 0xfe, 0x01, 0x2a
           });
}

bool matches_runtime_type_single_call_body(const types::InstantiationTable& table, types::MethodId caller,
                                           Index expected_token, std::string_view expected_name,
                                           Index expected_flags, std::initializer_list<std::uint8_t> expected_sig,
                                           Index callee_token, std::string_view callee_name,
                                           std::initializer_list<std::uint8_t> callee_sig) {
    const auto& method = table.method(caller);
    const auto source = method.definition;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || source.image != *core || !scope.is_framework(*core) ||
        source.token != expected_token || !method.arguments.empty() || !method.parameters.empty() ||
        (method.flags & 0x10u)) {
        return false;
    }
    const auto& image = scope.image(*core);
    const auto& rows = image.tables();
    if (!target_core_build(rows)) return false;
    const auto rt_tok = scope.find_type(*core, "System", "RuntimeType").token;
    const auto rth_tok = scope.find_type(*core, "System", "RuntimeTypeHandle").token;
    const auto info = image.method(source.token);
    if (info.owner != rt_tok || info.name != expected_name ||
        info.flags != expected_flags || info.impl_flags != 0 || !info.rva ||
        !exact_bytes(info.signature, expected_sig)) {
        return false;
    }
    const auto body = image.body(source.token);
    if (body.has_eh || body.max_stack != 8 || body.local_signature ||
        !exact_bytes(body.il, {
            0x02, 0x28,
            static_cast<std::uint8_t>(callee_token & 0xffu),
            static_cast<std::uint8_t>((callee_token >> 8) & 0xffu),
            static_cast<std::uint8_t>((callee_token >> 16) & 0xffu),
            static_cast<std::uint8_t>((callee_token >> 24) & 0xffu),
            0x2a
        })) {
        return false;
    }
    const auto callee = image.method(callee_token);
    return callee.owner == rth_tok && callee.name == callee_name &&
           callee.flags == 0x0093u && callee.impl_flags == 0x1000u && !callee.rva &&
           exact_bytes(callee.signature, callee_sig);
}

bool matches_get_attributes_body(const types::InstantiationTable& table, types::MethodId caller) {
    return matches_runtime_type_single_call_body(
        table, caller, 0x060008c5u, "GetAttributeFlagsImpl", 0x00c4u,
        {0x20, 0x00, 0x11, 0xa1, 0xbc}, 0x06000727u, "GetAttributes",
        {0x00, 0x01, 0x11, 0xa1, 0xbc, 0x12, 0x82, 0xd4});
}

bool matches_is_generic_parameter_body(const types::InstantiationTable& table, types::MethodId caller) {
    return matches_runtime_type_single_call_body(
        table, caller, 0x060008b7u, "get_IsGenericParameter", 0x08c6u,
        {0x20, 0x00, 0x02}, 0x06000762u, "IsGenericVariable",
        {0x00, 0x01, 0x02, 0x12, 0x82, 0xd4});
}

bool matches_is_unmanaged_fnptr_body(const types::InstantiationTable& table, types::MethodId caller) {
    return matches_runtime_type_single_call_body(
        table, caller, 0x0600089fu, "get_IsUnmanagedFunctionPointer", 0x08c6u,
        {0x20, 0x00, 0x02}, 0x06000731u, "IsUnmanagedFunctionPointer",
        {0x00, 0x01, 0x02, 0x12, 0x82, 0xd4});
}

bool matches_is_value_type_body(const types::InstantiationTable& table, types::MethodId caller) {
    const auto& method = table.method(caller);
    const auto source = method.definition;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || source.image != *core || !scope.is_framework(*core) ||
        source.token != 0x06000880u || !method.arguments.empty() || !method.parameters.empty() ||
        (method.flags & 0x10u)) {
        return false;
    }
    const auto& image = scope.image(*core);
    const auto& rows = image.tables();
    if (!target_core_build(rows)) return false;
    const auto rt_tok = scope.find_type(*core, "System", "RuntimeType").token;
    const auto vt_tok = scope.find_type(*core, "System", "ValueType").token;
    const auto info = image.method(source.token);
    if (info.owner != rt_tok || vt_tok != 0x020000cfu || info.name != "IsValueTypeImpl" ||
        info.flags != 0x00c4u || info.impl_flags != 0 || !info.rva ||
        !exact_bytes(info.signature, {0x20, 0x00, 0x02})) {
        return false;
    }
    const auto body = image.body(source.token);
    if (body.has_eh || body.max_stack != 2 || !body.local_signature ||
        !exact_bytes(rows.blob(rows.column(body.local_signature, 0)), {0x07, 0x01, 0x11, 0x9c, 0x4c}) ||
        !exact_bytes(body.il, {
            0x02, 0x28, 0x4d, 0x08, 0x00, 0x06, 0x0a, 0x12, 0x00, 0x28, 0x6d, 0x81,
            0x00, 0x06, 0x2c, 0x11, 0x02, 0xd0, 0xcf, 0x00, 0x00, 0x02, 0x28, 0x81,
            0x0a, 0x00, 0x06, 0x6f, 0x46, 0x0b, 0x00, 0x06, 0x2a, 0x12, 0x00, 0x28,
            0x6e, 0x81, 0x00, 0x06, 0x28, 0x4c, 0x81, 0x00, 0x06, 0x02, 0x28, 0xe0,
            0x05, 0x00, 0x06, 0x2a
        })) {
        return false;
    }
    if (!matches_type_handle_primitives(scope, *core, image, rows, rt_tok)) return false;
    const auto mt_tok = scope.find_type(*core, "System.Runtime.CompilerServices", "MethodTable").token;
    const auto is_vt = image.method(0x0600814cu);
    if (is_vt.owner != mt_tok || is_vt.name != "get_IsValueType" ||
        is_vt.flags != 0x0886u || is_vt.impl_flags != 0 || !is_vt.rva ||
        !exact_bytes(is_vt.signature, {0x20, 0x00, 0x02}) ||
        !exact_bytes(image.body(is_vt.token).il, {
            0x02, 0x7b, 0x07, 0x16, 0x00, 0x04, 0x20, 0x00, 0x00, 0x0c,
            0x00, 0x5f, 0x20, 0x00, 0x00, 0x04, 0x00, 0xfe, 0x01, 0x2a
        })) {
        return false;
    }
    const auto type_tok = scope.find_type(*core, "System", "Type").token;
    const auto from_handle = image.method(0x06000a81u);
    const auto is_sub = image.method(0x06000b46u);
    return from_handle.owner == type_tok && from_handle.name == "GetTypeFromHandle" &&
           from_handle.flags == 0x0096u && from_handle.impl_flags == 0 && from_handle.rva &&
           exact_bytes(from_handle.signature, {0x00, 0x01, 0x12, 0x83, 0x2c, 0x11, 0x82, 0x9c}) &&
           is_sub.owner == type_tok && is_sub.name == "IsSubclassOf" &&
           is_sub.flags == 0x01c6u && is_sub.impl_flags == 0 && is_sub.rva &&
           exact_bytes(is_sub.signature, {0x20, 0x01, 0x02, 0x12, 0x83, 0x2c});
}

bool matches_is_constructed_generic_body(const types::InstantiationTable& table, types::MethodId caller) {
    const auto& method = table.method(caller);
    const auto source = method.definition;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || source.image != *core || !scope.is_framework(*core) ||
        source.token != 0x06000887u || !method.arguments.empty() || !method.parameters.empty() ||
        (method.flags & 0x10u)) {
        return false;
    }
    const auto& image = scope.image(*core);
    const auto& rows = image.tables();
    if (!target_core_build(rows)) return false;
    const auto rt_tok = scope.find_type(*core, "System", "RuntimeType").token;
    const auto info = image.method(source.token);
    if (info.owner != rt_tok || info.name != "get_IsConstructedGenericType" ||
        info.flags != 0x08c6u || info.impl_flags != 0 || !info.rva ||
        !exact_bytes(info.signature, {0x20, 0x00, 0x02})) {
        return false;
    }
    const auto body = image.body(source.token);
    if (body.has_eh || body.max_stack != 2 || !body.local_signature ||
        !exact_bytes(rows.blob(rows.column(body.local_signature, 0)), {0x07, 0x01, 0x11, 0x9c, 0x4c}) ||
        !exact_bytes(body.il, {
            0x02, 0x28, 0x4d, 0x08, 0x00, 0x06, 0x0a, 0x12, 0x00, 0x28, 0x6d, 0x81,
            0x00, 0x06, 0x2d, 0x0e, 0x12, 0x00, 0x28, 0x6e, 0x81, 0x00, 0x06, 0x28,
            0x54, 0x81, 0x00, 0x06, 0x2b, 0x01, 0x16, 0x02, 0x28, 0xe0, 0x05, 0x00,
            0x06, 0x2a
        })) {
        return false;
    }
    if (!matches_type_handle_primitives(scope, *core, image, rows, rt_tok)) return false;
    const auto mt_tok = scope.find_type(*core, "System.Runtime.CompilerServices", "MethodTable").token;
    const auto is_cgt = image.method(0x06008154u);
    return is_cgt.owner == mt_tok && is_cgt.name == "get_IsConstructedGenericType" &&
           is_cgt.flags == 0x0886u && is_cgt.impl_flags == 0 && is_cgt.rva &&
           exact_bytes(is_cgt.signature, {0x20, 0x00, 0x02}) &&
           exact_bytes(image.body(is_cgt.token).il, {
               0x02, 0x7b, 0x07, 0x16, 0x00, 0x04, 0x20, 0x30, 0x00, 0x00, 0x80, 0x5f,
               0x0a, 0x06, 0x1f, 0x10, 0x2e, 0x06, 0x06, 0x1f, 0x20, 0xfe, 0x01, 0x2a,
               0x17, 0x2a
           });
}

bool matches_is_byref_like_body(const types::InstantiationTable& table, types::MethodId caller) {
    const auto& method = table.method(caller);
    const auto source = method.definition;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || source.image != *core || !scope.is_framework(*core) ||
        source.token != 0x06000885u || !method.arguments.empty() || !method.parameters.empty() ||
        (method.flags & 0x10u)) {
        return false;
    }
    const auto& image = scope.image(*core);
    const auto& rows = image.tables();
    if (!target_core_build(rows)) return false;
    const auto rt_tok = scope.find_type(*core, "System", "RuntimeType").token;
    const auto info = image.method(source.token);
    if (info.owner != rt_tok || info.name != "get_IsByRefLike" ||
        info.flags != 0x08c6u || info.impl_flags != 0 || !info.rva ||
        !exact_bytes(info.signature, {0x20, 0x00, 0x02})) {
        return false;
    }
    const auto body = image.body(source.token);
    if (body.has_eh || body.max_stack != 2 || !body.local_signature ||
        !exact_bytes(rows.blob(rows.column(body.local_signature, 0)), {0x07, 0x01, 0x11, 0x9c, 0x4c}) ||
        !exact_bytes(body.il, {
            0x02, 0x28, 0x4d, 0x08, 0x00, 0x06, 0x0a, 0x12, 0x00, 0x28, 0x6d, 0x81,
            0x00, 0x06, 0x2d, 0x0e, 0x12, 0x00, 0x28, 0x6e, 0x81, 0x00, 0x06, 0x28,
            0x4e, 0x81, 0x00, 0x06, 0x2b, 0x01, 0x16, 0x02, 0x28, 0xe0, 0x05, 0x00,
            0x06, 0x2a
        })) {
        return false;
    }
    if (!matches_type_handle_primitives(scope, *core, image, rows, rt_tok)) return false;
    const auto mt_tok = scope.find_type(*core, "System.Runtime.CompilerServices", "MethodTable").token;
    const auto is_brl = image.method(0x0600814eu);
    return is_brl.owner == mt_tok && is_brl.name == "get_IsByRefLike" &&
           is_brl.flags == 0x0886u && is_brl.impl_flags == 0 && is_brl.rva &&
           exact_bytes(is_brl.signature, {0x20, 0x00, 0x02}) &&
           exact_bytes(image.body(is_brl.token).il, {
               0x02, 0x7b, 0x07, 0x16, 0x00, 0x04, 0x20, 0x00, 0x10, 0x00,
               0x80, 0x5f, 0x20, 0x00, 0x10, 0x00, 0x00, 0xfe, 0x01, 0x2a
           });
}

bool matches_can_cast_to_body(const types::InstantiationTable& table, types::MethodId caller) {
    const auto& method = table.method(caller);
    const auto source = method.definition;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || source.image != *core || !scope.is_framework(*core) ||
        source.token != 0x0600074cu || !method.arguments.empty() || method.parameters.size() != 2 ||
        !(method.flags & 0x10u)) {
        return false;
    }
    const auto& image = scope.image(*core);
    const auto& rows = image.tables();
    if (!target_core_build(rows)) return false;
    const auto rt_tok = scope.find_type(*core, "System", "RuntimeType").token;
    const auto rth_tok = scope.find_type(*core, "System", "RuntimeTypeHandle").token;
    const auto info = image.method(source.token);
    if (info.owner != rth_tok || info.name != "CanCastTo" ||
        info.flags != 0x0093u || info.impl_flags != 0 || !info.rva ||
        !exact_bytes(info.signature, {0x00, 0x02, 0x02, 0x12, 0x82, 0xd4, 0x12, 0x82, 0xd4})) {
        return false;
    }
    const auto body = image.body(source.token);
    if (body.has_eh || body.max_stack != 8 || body.local_signature ||
        !exact_bytes(body.il, {
            0x02, 0x6f, 0x4d, 0x08, 0x00, 0x06, 0x03, 0x6f, 0x4d, 0x08, 0x00, 0x06,
            0x28, 0x74, 0x81, 0x00, 0x06, 0x02, 0x28, 0xe0, 0x05, 0x00, 0x06, 0x03,
            0x28, 0xe0, 0x05, 0x00, 0x06, 0x2a
        })) {
        return false;
    }
    if (!matches_type_handle_primitives(scope, *core, image, rows, rt_tok)) return false;
    const auto th_tok = scope.find_type(*core, "System.Runtime.CompilerServices", "TypeHandle").token;
    const auto can_cast = image.method(0x06008174u);
    return can_cast.owner == th_tok && can_cast.name == "CanCastToForReflection" &&
           can_cast.flags == 0x0096u && can_cast.impl_flags == 0x0100u && can_cast.rva &&
           exact_bytes(can_cast.signature, {0x00, 0x02, 0x02, 0x11, 0x9c, 0x4c, 0x11, 0x9c, 0x4c}) &&
           exact_bytes(image.body(can_cast.token).il, {
               0x02, 0x03, 0x28, 0x75, 0x81, 0x00, 0x06, 0x0b, 0x07, 0x2c, 0x08, 0x07,
               0x17, 0x33, 0x08, 0x17, 0x0a, 0x2b, 0x0d, 0x16, 0x0a, 0x2b, 0x09, 0x02,
               0x03, 0x17, 0x28, 0x76, 0x81, 0x00, 0x06, 0x0a, 0x06, 0x2a
           });
}

bool matches_is_equivalent_to_body(const types::InstantiationTable& table, types::MethodId caller) {
    const auto& method = table.method(caller);
    const auto source = method.definition;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || source.image != *core || !scope.is_framework(*core) ||
        source.token != 0x0600076du || !method.arguments.empty() || method.parameters.size() != 2 ||
        !(method.flags & 0x10u)) {
        return false;
    }
    const auto& image = scope.image(*core);
    const auto& rows = image.tables();
    if (!target_core_build(rows)) return false;
    const auto rth_tok = scope.find_type(*core, "System", "RuntimeTypeHandle").token;
    const auto info = image.method(source.token);
    if (info.owner != rth_tok || info.name != "IsEquivalentTo" ||
        info.flags != 0x0093u || info.impl_flags != 0 || !info.rva ||
        !exact_bytes(info.signature, {0x00, 0x02, 0x02, 0x12, 0x82, 0xd4, 0x12, 0x82, 0xd4})) {
        return false;
    }
    const auto body = image.body(source.token);
    if (body.has_eh || body.max_stack != 8 || body.local_signature ||
        !exact_bytes(body.il, {
            0x0f, 0x00, 0x73, 0xbe, 0x83, 0x00, 0x06, 0x0f, 0x01, 0x73, 0xbe, 0x83,
            0x00, 0x06, 0x28, 0x6c, 0x07, 0x00, 0x06, 0x17, 0xfe, 0x01, 0x2a
        })) {
        return false;
    }
    const auto qcall_type = scope.find_type(*core, "System.Runtime.CompilerServices", "QCallTypeHandle").token;
    const auto qcall_ctor = image.method(0x060083beu);
    if (qcall_ctor.owner != qcall_type || qcall_ctor.name != ".ctor" ||
        qcall_ctor.flags != 0x1883u || qcall_ctor.impl_flags != 0 || !qcall_ctor.rva ||
        !exact_bytes(qcall_ctor.signature, {0x20, 0x01, 0x01, 0x10, 0x12, 0x82, 0xd4}) ||
        !exact_bytes(image.body(qcall_ctor.token).il, {
            0x02, 0x03, 0x28, 0x22, 0x12, 0x00, 0x2b, 0x7d, 0x08, 0x17, 0x00, 0x04,
            0x02, 0x03, 0x50, 0x25, 0x2d, 0x08, 0x26, 0x7e, 0x54, 0x05, 0x00, 0x04,
            0x2b, 0x05, 0x28, 0x4e, 0x08, 0x00, 0x06, 0x7d, 0x09, 0x17, 0x00, 0x04, 0x2a
        })) {
        return false;
    }
    const auto qcall = image.method(0x0600076cu);
    return qcall.owner == rth_tok && qcall.name == "IsEquivalentTo" &&
           qcall.flags == 0x2091u && qcall.impl_flags == 0x0080u && !qcall.rva &&
           exact_bytes(qcall.signature, {0x00, 0x02, 0x11, 0x1c, 0x11, 0x9f, 0x14, 0x11, 0x9f, 0x14}) &&
           matches_qcall_import(rows, qcall.token, "RuntimeTypeHandle_IsEquivalentTo");
}

bool matches_get_parent_type_body(const types::InstantiationTable& table, types::MethodId caller) {
    const auto& method = table.method(caller);
    const auto source = method.definition;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || source.image != *core || !scope.is_framework(*core) ||
        source.token != 0x06000837u || !method.arguments.empty() || !method.parameters.empty() ||
        (method.flags & 0x10u)) {
        return false;
    }
    const auto& image = scope.image(*core);
    const auto& rows = image.tables();
    if (!target_core_build(rows)) return false;
    const auto rt_tok = scope.find_type(*core, "System", "RuntimeType").token;
    const auto info = image.method(source.token);
    if (info.owner != rt_tok || info.name != "GetParentType" ||
        info.flags != 0x0083u || info.impl_flags != 0 || !info.rva ||
        !exact_bytes(info.signature, {0x20, 0x00, 0x12, 0x82, 0xd4})) {
        return false;
    }
    const auto body = image.body(source.token);
    if (body.has_eh || body.max_stack != 2 || !body.local_signature ||
        !exact_bytes(rows.blob(rows.column(body.local_signature, 0)),
                     {0x07, 0x02, 0x11, 0x9c, 0x4c, 0x0f, 0x11, 0x9c, 0x34}) ||
        !exact_bytes(body.il, {
            0x02, 0x28, 0x4d, 0x08, 0x00, 0x06, 0x0a, 0x12, 0x00, 0x28, 0x6d, 0x81,
            0x00, 0x06, 0x2c, 0x02, 0x14, 0x2a, 0x12, 0x00, 0x28, 0x6e, 0x81, 0x00,
            0x06, 0x7b, 0x0a, 0x16, 0x00, 0x04, 0x0b, 0x07, 0x16, 0xe0, 0x33, 0x02,
            0x14, 0x2a, 0x07, 0x28, 0xfc, 0x06, 0x00, 0x06, 0x02, 0x28, 0xe0, 0x05,
            0x00, 0x06, 0x2a
        })) {
        return false;
    }
    if (!matches_type_handle_primitives(scope, *core, image, rows, rt_tok)) return false;
    const auto mt_tok = scope.find_type(*core, "System.Runtime.CompilerServices", "MethodTable").token;
    if (!matches_method_table_field(rows, mt_tok, 0x0400160au, "ParentMethodTable",
                                    {0x06, 0x0f, 0x11, 0x9c, 0x34}, 16u)) {
        return false;
    }
    const auto rth_tok = scope.find_type(*core, "System", "RuntimeTypeHandle").token;
    const auto get_rt = image.method(0x060006fcu);
    return get_rt.owner == rth_tok && get_rt.name == "GetRuntimeType" &&
           get_rt.flags == 0x0093u && get_rt.impl_flags == 0x0100u && get_rt.rva &&
           exact_bytes(get_rt.signature, {0x00, 0x01, 0x12, 0x82, 0xd4, 0x0f, 0x11, 0x9c, 0x34}) &&
           exact_bytes(image.body(get_rt.token).il, {
               0x02, 0x7b, 0x0b, 0x16, 0x00, 0x04, 0x28, 0x66, 0x81, 0x00, 0x06, 0x25,
               0x2d, 0x07, 0x26, 0x02, 0x28, 0xf9, 0x06, 0x00, 0x06, 0x2a
           });
}

bool matches_get_base_type_body(const types::InstantiationTable& table, types::MethodId caller) {
    const auto& method = table.method(caller);
    const auto source = method.definition;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || source.image != *core || !scope.is_framework(*core) ||
        source.token != 0x060008e0u || !method.arguments.empty() || !method.parameters.empty() ||
        (method.flags & 0x10u)) {
        return false;
    }
    const auto& image = scope.image(*core);
    const auto& rows = image.tables();
    if (!target_core_build(rows)) return false;
    const auto rt_tok = scope.find_type(*core, "System", "RuntimeType").token;
    const auto rth_tok = scope.find_type(*core, "System", "RuntimeTypeHandle").token;
    const auto info = image.method(source.token);
    if (info.owner != rt_tok || info.name != "GetBaseType" ||
        info.flags != 0x0081u || info.impl_flags != 0 || !info.rva ||
        !exact_bytes(info.signature, {0x20, 0x00, 0x12, 0x82, 0xd4})) {
        return false;
    }
    const auto body = image.body(source.token);
    if (body.has_eh || body.max_stack != 2 || !body.local_signature ||
        !exact_bytes(rows.blob(rows.column(body.local_signature, 0)), {
            0x07, 0x05, 0x1d, 0x12, 0x83, 0x2c, 0x12, 0x82, 0xd4, 0x08, 0x12, 0x82, 0xd4, 0x11, 0xa0, 0xb4
        }) ||
        !exact_bytes(body.il, {
            0x02, 0x28, 0x84, 0x08, 0x00, 0x06, 0x2c, 0x02, 0x14, 0x2a, 0x02, 0x28,
            0x62, 0x07, 0x00, 0x06, 0x2c, 0x69, 0x02, 0x6f, 0xad, 0x0a, 0x00, 0x06,
            0x0a, 0x7e, 0x24, 0x03, 0x00, 0x04, 0x0b, 0x16, 0x0c, 0x2b, 0x33, 0x06,
            0x08, 0x9a, 0x74, 0xb5, 0x00, 0x00, 0x02, 0x0d, 0x09, 0x6f, 0x84, 0x08,
            0x00, 0x06, 0x2d, 0x1e, 0x09, 0x6f, 0x98, 0x0a, 0x00, 0x06, 0x2c, 0x14,
            0x09, 0x6f, 0xac, 0x0a, 0x00, 0x06, 0x13, 0x04, 0x11, 0x04, 0x1a, 0x5f,
            0x2d, 0x06, 0x11, 0x04, 0x1e, 0x5f, 0x2c, 0x02, 0x09, 0x0b, 0x08, 0x17,
            0x58, 0x0c, 0x08, 0x06, 0x8e, 0x69, 0x32, 0xc7, 0x07, 0x7e, 0x24, 0x03,
            0x00, 0x04, 0x28, 0x35, 0x0b, 0x00, 0x06, 0x2c, 0x10, 0x02, 0x6f, 0xac,
            0x0a, 0x00, 0x06, 0x1e, 0x5f, 0x2c, 0x06, 0x7e, 0x23, 0x03, 0x00, 0x04,
            0x0b, 0x07, 0x2a, 0x02, 0x28, 0x37, 0x08, 0x00, 0x06, 0x2a
        })) {
        return false;
    }
    const auto is_iface = image.method(0x06000884u);
    const auto is_gvar = image.method(0x06000762u);
    const auto get_par = image.method(0x06000837u);
    return is_iface.owner == rt_tok && is_iface.name == "get_IsActualInterface" &&
           is_iface.flags == 0x0883u && is_iface.impl_flags == 0 && is_iface.rva &&
           exact_bytes(is_iface.signature, {0x20, 0x00, 0x02}) &&
           is_gvar.owner == rth_tok && is_gvar.name == "IsGenericVariable" &&
           is_gvar.flags == 0x0093u && is_gvar.impl_flags == 0x1000u && !is_gvar.rva &&
           exact_bytes(is_gvar.signature, {0x00, 0x01, 0x02, 0x12, 0x82, 0xd4}) &&
           get_par.owner == rt_tok && get_par.name == "GetParentType" &&
           get_par.flags == 0x0083u && get_par.impl_flags == 0 && get_par.rva &&
           exact_bytes(get_par.signature, {0x20, 0x00, 0x12, 0x82, 0xd4});
}

bool matches_contains_generic_variables_body(const types::InstantiationTable& table, types::MethodId caller) {
    const auto& method = table.method(caller);
    const auto source = method.definition;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || source.image != *core || !scope.is_framework(*core) ||
        source.token != 0x06000766u || !method.arguments.empty() || !method.parameters.empty() ||
        (method.flags & 0x10u)) {
        return false;
    }
    const auto& image = scope.image(*core);
    const auto& rows = image.tables();
    if (!target_core_build(rows)) return false;
    const auto rth_tok = scope.find_type(*core, "System", "RuntimeTypeHandle").token;
    const auto info = image.method(source.token);
    if (info.owner != rth_tok || info.name != "ContainsGenericVariables" ||
        info.flags != 0x0083u || info.impl_flags != 0 || !info.rva ||
        !exact_bytes(info.signature, {0x20, 0x00, 0x02})) {
        return false;
    }
    const auto body = image.body(source.token);
    if (body.has_eh || body.max_stack != 8 || body.local_signature ||
        !exact_bytes(body.il, {
            0x02, 0x28, 0xf6, 0x06, 0x00, 0x06, 0x28, 0x65, 0x07, 0x00, 0x06, 0x2a
        })) {
        return false;
    }
    const auto checked = image.method(0x060006f6u);
    if (checked.owner != rth_tok || checked.name != "GetRuntimeTypeChecked" ||
        checked.flags != 0x0083u || checked.impl_flags != 0 || !checked.rva ||
        !exact_bytes(checked.signature, {0x20, 0x00, 0x12, 0x82, 0xd4}) ||
        !exact_bytes(image.body(checked.token).il, {
            0x02, 0x7b, 0xf7, 0x02, 0x00, 0x04, 0x25, 0x2d, 0x0d, 0x26, 0x14, 0x28,
            0xbf, 0x1f, 0x00, 0x06, 0x73, 0x97, 0x0c, 0x00, 0x06, 0x7a, 0x2a
        })) {
        return false;
    }
    const auto icall = image.method(0x06000765u);
    return icall.owner == rth_tok && icall.name == "ContainsGenericVariables" &&
           icall.flags == 0x0093u && icall.impl_flags == 0x1000u && !icall.rva &&
           exact_bytes(icall.signature, {0x00, 0x01, 0x02, 0x12, 0x82, 0xd4});
}

bool matches_get_element_type_body(const types::InstantiationTable& table, types::MethodId caller) {
    const auto& method = table.method(caller);
    const auto source = method.definition;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || source.image != *core || !scope.is_framework(*core) ||
        source.token != 0x06000729u || !method.arguments.empty() || method.parameters.size() != 1 ||
        !(method.flags & 0x10u)) {
        return false;
    }
    const auto& image = scope.image(*core);
    const auto& rows = image.tables();
    if (!target_core_build(rows)) return false;
    const auto rt_tok = scope.find_type(*core, "System", "RuntimeType").token;
    const auto rth_tok = scope.find_type(*core, "System", "RuntimeTypeHandle").token;
    const auto info = image.method(source.token);
    if (info.owner != rth_tok || info.name != "GetElementType" ||
        info.flags != 0x0093u || info.impl_flags != 0 || !info.rva ||
        !exact_bytes(info.signature, {0x00, 0x01, 0x12, 0x82, 0xd4, 0x12, 0x82, 0xd4})) {
        return false;
    }
    const auto body = image.body(source.token);
    if (body.has_eh || body.max_stack != 2 || !body.local_signature ||
        !exact_bytes(rows.blob(rows.column(body.local_signature, 0)), {0x07, 0x01, 0x18}) ||
        !exact_bytes(body.il, {
            0x02, 0x6f, 0x4e, 0x08, 0x00, 0x06, 0x28, 0x28, 0x07, 0x00, 0x06, 0x0a,
            0x06, 0x7e, 0x54, 0x05, 0x00, 0x04, 0x33, 0x02, 0x14, 0x2a, 0x06, 0x28,
            0xfa, 0x06, 0x00, 0x06, 0x02, 0x28, 0xe0, 0x05, 0x00, 0x06, 0x2a
        })) {
        return false;
    }
    const auto native_h = image.method(0x0600084eu);
    if (native_h.owner != rt_tok || native_h.name != "GetUnderlyingNativeHandle" ||
        native_h.flags != 0x0083u || native_h.impl_flags != 0 || !native_h.rva ||
        !exact_bytes(native_h.signature, {0x20, 0x00, 0x18}) ||
        !exact_bytes(image.body(native_h.token).il, {0x02, 0x7b, 0x22, 0x03, 0x00, 0x04, 0x2a})) {
        return false;
    }
    const auto elem_h = image.method(0x06000728u);
    if (elem_h.owner != rth_tok || elem_h.name != "GetElementTypeHandle" ||
        elem_h.flags != 0x0091u || elem_h.impl_flags != 0x1000u || elem_h.rva ||
        !exact_bytes(elem_h.signature, {0x00, 0x01, 0x18, 0x18})) {
        return false;
    }
    const auto from_h = image.method(0x060006fau);
    if (from_h.owner != rth_tok || from_h.name != "GetRuntimeTypeFromHandle" ||
        from_h.flags != 0x0093u || from_h.impl_flags != 0 || !from_h.rva ||
        !exact_bytes(from_h.signature, {0x00, 0x01, 0x12, 0x82, 0xd4, 0x18}) ||
        !exact_bytes(image.body(from_h.token).il, {
            0x12, 0x00, 0x02, 0x28, 0x6b, 0x81, 0x00, 0x06, 0x12, 0x00, 0x28, 0x6d,
            0x81, 0x00, 0x06, 0x2d, 0x13, 0x12, 0x00, 0x28, 0x6e, 0x81, 0x00, 0x06,
            0x7b, 0x0b, 0x16, 0x00, 0x04, 0x28, 0x66, 0x81, 0x00, 0x06, 0x2b, 0x0c,
            0x12, 0x00, 0x28, 0x6f, 0x81, 0x00, 0x06, 0x28, 0x5f, 0x81, 0x00, 0x06,
            0x25, 0x2d, 0x07, 0x26, 0x02, 0x28, 0xf9, 0x06, 0x00, 0x06, 0x2a
        })) {
        return false;
    }
    const auto gc_tok = scope.find_type(*core, "System", "GC").token;
    const auto keep_alive = image.method(0x060005e0u);
    return keep_alive.owner == gc_tok && keep_alive.name == "KeepAlive" &&
           keep_alive.flags == 0x0096u && keep_alive.impl_flags == 0x0008u && keep_alive.rva &&
           exact_bytes(keep_alive.signature, {0x00, 0x01, 0x01, 0x1c}) &&
           exact_bytes(image.body(keep_alive.token).il, {0x2a});
}

bool matches_get_instantiation_public_body(const types::InstantiationTable& table,
                                           types::MethodId caller) {
    const auto& method = table.method(caller);
    const auto source = method.definition;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || source.image != *core || !scope.is_framework(*core) ||
        source.token != 0x06000754u || !method.arguments.empty() || !method.parameters.empty() ||
        (method.flags & 0x10u)) {
        return false;
    }
    const auto& image = scope.image(*core);
    const auto& rows = image.tables();
    if (!target_core_build(rows)) return false;
    const auto handle_tok = scope.find_type(*core, "System", "RuntimeTypeHandle").token;
    const auto info = image.method(source.token);
    if (info.owner != handle_tok || info.name != "GetInstantiationPublic" ||
        info.flags != 0x0083u || info.impl_flags != 0 || !info.rva ||
        !exact_bytes(info.signature, {0x20, 0x00, 0x1d, 0x12, 0x83, 0x2c})) {
        return false;
    }
    const auto body = image.body(source.token);
    if (body.has_eh || body.max_stack != 3 || !body.local_signature ||
        !exact_bytes(rows.blob(rows.column(body.local_signature, 0)),
                     {0x07, 0x02, 0x1d, 0x12, 0x83, 0x2c, 0x11, 0x82, 0x9c}) ||
        !exact_bytes(body.il, {
            0x14, 0x0a, 0x02, 0x28, 0xf5, 0x06, 0x00, 0x06, 0x0b, 0x12, 0x01, 0x73,
            0xbf, 0x83, 0x00, 0x06, 0x12, 0x00, 0x28, 0x8f, 0x01, 0x00, 0x2b, 0x16,
            0x28, 0x52, 0x07, 0x00, 0x06, 0x06, 0x2a
        })) {
        return false;
    }
    const auto native = image.method(0x060006f5u);
    if (native.owner != handle_tok || native.name != "GetNativeHandle" ||
        native.flags != 0x0083u || native.impl_flags != 0 || !native.rva ||
        !exact_bytes(native.signature, {0x20, 0x00, 0x11, 0x82, 0x9c}) ||
        !exact_bytes(image.body(native.token).il, {
            0x02, 0x28, 0xf6, 0x06, 0x00, 0x06, 0x73, 0x06, 0x07, 0x00, 0x06, 0x2a
        })) {
        return false;
    }
    const auto checked = image.method(0x060006f6u);
    if (checked.owner != handle_tok || checked.name != "GetRuntimeTypeChecked" ||
        checked.flags != 0x0083u || checked.impl_flags != 0 || !checked.rva ||
        !exact_bytes(checked.signature, {0x20, 0x00, 0x12, 0x82, 0xd4}) ||
        !exact_bytes(image.body(checked.token).il, {
            0x02, 0x7b, 0xf7, 0x02, 0x00, 0x04, 0x25, 0x2d, 0x0d, 0x26, 0x14, 0x28,
            0xbf, 0x1f, 0x00, 0x06, 0x73, 0x97, 0x0c, 0x00, 0x06, 0x7a, 0x2a
        })) {
        return false;
    }
    const auto handle_ctor = image.method(0x06000706u);
    if (handle_ctor.owner != handle_tok || handle_ctor.name != ".ctor" ||
        handle_ctor.flags != 0x1883u || handle_ctor.impl_flags != 0 || !handle_ctor.rva ||
        !exact_bytes(handle_ctor.signature, {0x20, 0x01, 0x01, 0x12, 0x82, 0xd4}) ||
        !exact_bytes(image.body(handle_ctor.token).il, {
            0x02, 0x03, 0x7d, 0xf7, 0x02, 0x00, 0x04, 0x2a
        })) {
        return false;
    }
    const auto qcall_type = scope.find_type(*core, "System.Runtime.CompilerServices", "QCallTypeHandle").token;
    const auto qcall_ctor = image.method(0x060083bfu);
    if (qcall_ctor.owner != qcall_type || qcall_ctor.name != ".ctor" ||
        qcall_ctor.flags != 0x1883u || qcall_ctor.impl_flags != 0 || !qcall_ctor.rva ||
        !exact_bytes(qcall_ctor.signature, {0x20, 0x01, 0x01, 0x10, 0x11, 0x82, 0x9c}) ||
        !exact_bytes(image.body(qcall_ctor.token).il, {
            0x02, 0x03, 0x28, 0x23, 0x12, 0x00, 0x2b, 0x7d, 0x08, 0x17, 0x00, 0x04,
            0x02, 0x03, 0x28, 0x05, 0x07, 0x00, 0x06, 0x7d, 0x09, 0x17, 0x00, 0x04, 0x2a
        })) {
        return false;
    }
    const auto spec_coded = rows.column(0x2b00018fu, 0);
    if ((spec_coded & 1u) || (0x06000000u | (spec_coded >> 1)) != 0x060083b6u ||
        !exact_bytes(rows.blob(rows.column(0x2b00018fu, 1)), {0x0a, 0x01, 0x1d, 0x12, 0x83, 0x2c})) {
        return false;
    }
    const auto obj_handle = scope.find_type(*core, "System.Runtime.CompilerServices", "ObjectHandleOnStack").token;
    const auto create_handle = image.method(0x060083b6u);
    if (create_handle.owner != obj_handle || create_handle.name != "Create" ||
        create_handle.flags != 0x0093u || create_handle.impl_flags != 0 || !create_handle.rva ||
        !exact_bytes(create_handle.signature, {0x10, 0x01, 0x01, 0x11, 0x9e, 0xfc, 0x10, 0x1e, 0x00})) {
        return false;
    }
    const auto qcall = image.method(0x06000752u);
    return qcall.owner == handle_tok && qcall.name == "GetInstantiation" &&
           qcall.flags == 0x2093u && qcall.impl_flags == 0x0080u && !qcall.rva &&
           exact_bytes(qcall.signature, {0x00, 0x03, 0x01, 0x11, 0x9f, 0x14, 0x11, 0x9e, 0xfc, 0x11, 0x1c}) &&
           matches_qcall_import(rows, qcall.token, "RuntimeTypeHandle_GetInstantiation");
}

bool matches_is_visible_body(const types::InstantiationTable& table, types::MethodId caller) {
    const auto& method = table.method(caller);
    const auto source = method.definition;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || source.image != *core || !scope.is_framework(*core) ||
        source.token != 0x06000747u || !method.arguments.empty() || method.parameters.size() != 1 ||
        !(method.flags & 0x10u)) {
        return false;
    }
    const auto& image = scope.image(*core);
    const auto& rows = image.tables();
    if (!target_core_build(rows)) return false;
    const auto rth_tok = scope.find_type(*core, "System", "RuntimeTypeHandle").token;
    const auto info = image.method(source.token);
    if (info.owner != rth_tok || info.name != "IsVisible" ||
        info.flags != 0x0093u || info.impl_flags != 0 || !info.rva ||
        !exact_bytes(info.signature, {0x00, 0x01, 0x02, 0x12, 0x82, 0xd4})) {
        return false;
    }
    const auto body = image.body(source.token);
    if (body.has_eh || body.max_stack != 8 || body.local_signature ||
        !exact_bytes(body.il, {
            0x0f, 0x00, 0x73, 0xbe, 0x83, 0x00, 0x06, 0x28, 0x46, 0x07, 0x00, 0x06, 0x2a
        })) {
        return false;
    }
    const auto qcall_type = scope.find_type(*core, "System.Runtime.CompilerServices", "QCallTypeHandle").token;
    const auto qcall_ctor = image.method(0x060083beu);
    if (qcall_ctor.owner != qcall_type || qcall_ctor.name != ".ctor" ||
        qcall_ctor.flags != 0x1883u || qcall_ctor.impl_flags != 0 || !qcall_ctor.rva ||
        !exact_bytes(qcall_ctor.signature, {0x20, 0x01, 0x01, 0x10, 0x12, 0x82, 0xd4}) ||
        !exact_bytes(image.body(qcall_ctor.token).il, {
            0x02, 0x03, 0x28, 0x22, 0x12, 0x00, 0x2b, 0x7d, 0x08, 0x17, 0x00, 0x04,
            0x02, 0x03, 0x50, 0x25, 0x2d, 0x08, 0x26, 0x7e, 0x54, 0x05, 0x00, 0x04,
            0x2b, 0x05, 0x28, 0x4e, 0x08, 0x00, 0x06, 0x7d, 0x09, 0x17, 0x00, 0x04, 0x2a
        })) {
        return false;
    }
    const auto helper = image.method(0x06000746u);
    if (helper.owner != rth_tok || helper.name != "_IsVisible" ||
        helper.flags != 0x0091u || helper.impl_flags != 0 || !helper.rva ||
        !exact_bytes(helper.signature, {0x00, 0x01, 0x02, 0x11, 0x9f, 0x14})) {
        return false;
    }
    const auto helper_body = image.body(helper.token);
    if (helper_body.has_eh || helper_body.local_signature ||
        !exact_bytes(helper_body.il, {0x02, 0x28, 0x72, 0x07, 0x00, 0x06, 0x16, 0xfe, 0x03, 0x2a})) {
        return false;
    }
    const auto pinvoke = image.method(0x06000772u);
    return pinvoke.owner == rth_tok && pinvoke.name == "<_IsVisible>g____PInvoke|84_0" &&
           pinvoke.flags == 0x2093u && pinvoke.impl_flags == 0x0080u && !pinvoke.rva &&
           exact_bytes(pinvoke.signature, {0x00, 0x01, 0x08, 0x11, 0x9f, 0x14}) &&
           matches_qcall_import(rows, pinvoke.token, "RuntimeTypeHandle_IsVisible");
}

bool matches_get_declaring_type_body(const types::InstantiationTable& table, types::MethodId caller) {
    const auto& method = table.method(caller);
    const auto source = method.definition;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || source.image != *core || !scope.is_framework(*core) ||
        source.token != 0x0600074fu || !method.arguments.empty() || method.parameters.size() != 1 ||
        !(method.flags & 0x10u)) {
        return false;
    }
    const auto& image = scope.image(*core);
    const auto& rows = image.tables();
    if (!target_core_build(rows)) return false;
    const auto rt_tok = scope.find_type(*core, "System", "RuntimeType").token;
    const auto rth_tok = scope.find_type(*core, "System", "RuntimeTypeHandle").token;
    const auto info = image.method(source.token);
    if (info.owner != rth_tok || info.name != "GetDeclaringType" ||
        info.flags != 0x0093u || info.impl_flags != 0 || !info.rva ||
        !exact_bytes(info.signature, {0x00, 0x01, 0x12, 0x82, 0xd4, 0x12, 0x82, 0xd4})) {
        return false;
    }
    const auto body = image.body(source.token);
    if (body.has_eh || body.max_stack != 2 || !body.local_signature ||
        !exact_bytes(rows.blob(rows.column(body.local_signature, 0)),
                     {0x07, 0x04, 0x18, 0x11, 0x9c, 0x4c, 0x11, 0xa0, 0x80, 0x02}) ||
        !exact_bytes(body.il, {
            0x7e, 0x54, 0x05, 0x00, 0x04, 0x0a, 0x02, 0x6f, 0x4d, 0x08, 0x00, 0x06,
            0x0b, 0x12, 0x01, 0x28, 0x6d, 0x81, 0x00, 0x06, 0x2c, 0x2a, 0x12, 0x01,
            0x28, 0x72, 0x81, 0x00, 0x06, 0xd2, 0x0c, 0x08, 0x1f, 0x13, 0x2e, 0x05,
            0x08, 0x1f, 0x1e, 0x33, 0x04, 0x17, 0x0d, 0x2b, 0x02, 0x16, 0x0d, 0x09,
            0x2c, 0x1a, 0x02, 0x6f, 0x4e, 0x08, 0x00, 0x06, 0x28, 0x4d, 0x07, 0x00,
            0x06, 0x0a, 0x2b, 0x0c, 0x02, 0x6f, 0x4e, 0x08, 0x00, 0x06, 0x28, 0x4e,
            0x07, 0x00, 0x06, 0x0a, 0x06, 0x7e, 0x54, 0x05, 0x00, 0x04, 0x33, 0x02,
            0x14, 0x2a, 0x06, 0x28, 0xfa, 0x06, 0x00, 0x06, 0x02, 0x28, 0xe0, 0x05,
            0x00, 0x06, 0x2a
        })) {
        return false;
    }
    if (!matches_type_handle_primitives(scope, *core, image, rows, rt_tok)) return false;
    const auto th_tok = scope.find_type(*core, "System.Runtime.CompilerServices", "TypeHandle").token;
    const auto get_cor = image.method(0x06008172u);
    if (get_cor.owner != th_tok || get_cor.name != "GetCorElementType" ||
        get_cor.flags != 0x0086u || get_cor.impl_flags != 0 || !get_cor.rva ||
        !exact_bytes(get_cor.signature, {0x20, 0x00, 0x08}) ||
        !exact_bytes(image.body(get_cor.token).il, {
            0x02, 0x7b, 0x1e, 0x16, 0x00, 0x04, 0x28, 0x78, 0x81, 0x00, 0x06, 0x2a
        })) {
        return false;
    }
    const auto cor_qcall = image.method(0x06008178u);
    if (cor_qcall.owner != th_tok || cor_qcall.name != "GetCorElementType" ||
        cor_qcall.flags != 0x2091u || cor_qcall.impl_flags != 0x0080u || cor_qcall.rva ||
        !exact_bytes(cor_qcall.signature, {0x00, 0x01, 0x08, 0x0f, 0x01}) ||
        !matches_qcall_import(rows, cor_qcall.token, "TypeHandle_GetCorElementType")) {
        return false;
    }
    const auto native_h = image.method(0x0600084eu);
    if (native_h.owner != rt_tok || native_h.name != "GetUnderlyingNativeHandle" ||
        native_h.flags != 0x0083u || native_h.impl_flags != 0 || !native_h.rva ||
        !exact_bytes(native_h.signature, {0x20, 0x00, 0x18}) ||
        !exact_bytes(image.body(native_h.token).il, {0x02, 0x7b, 0x22, 0x03, 0x00, 0x04, 0x2a})) {
        return false;
    }
    const auto gvar_h = image.method(0x0600074du);
    if (gvar_h.owner != rth_tok || gvar_h.name != "GetDeclaringTypeHandleForGenericVariable" ||
        gvar_h.flags != 0x2091u || gvar_h.impl_flags != 0x0080u || gvar_h.rva ||
        !exact_bytes(gvar_h.signature, {0x00, 0x01, 0x18, 0x18}) ||
        !matches_qcall_import(rows, gvar_h.token, "RuntimeTypeHandle_GetDeclaringTypeHandleForGenericVariable")) {
        return false;
    }
    const auto decl_h = image.method(0x0600074eu);
    if (decl_h.owner != rth_tok || decl_h.name != "GetDeclaringTypeHandle" ||
        decl_h.flags != 0x2091u || decl_h.impl_flags != 0x0080u || decl_h.rva ||
        !exact_bytes(decl_h.signature, {0x00, 0x01, 0x18, 0x18}) ||
        !matches_qcall_import(rows, decl_h.token, "RuntimeTypeHandle_GetDeclaringTypeHandle")) {
        return false;
    }
    const auto from_h = image.method(0x060006fau);
    return from_h.owner == rth_tok && from_h.name == "GetRuntimeTypeFromHandle" &&
           from_h.flags == 0x0093u && from_h.impl_flags == 0 && from_h.rva &&
           exact_bytes(from_h.signature, {0x00, 0x01, 0x12, 0x82, 0xd4, 0x18}) &&
           exact_bytes(image.body(from_h.token).il, {
               0x12, 0x00, 0x02, 0x28, 0x6b, 0x81, 0x00, 0x06, 0x12, 0x00, 0x28, 0x6d,
               0x81, 0x00, 0x06, 0x2d, 0x13, 0x12, 0x00, 0x28, 0x6e, 0x81, 0x00, 0x06,
               0x7b, 0x0b, 0x16, 0x00, 0x04, 0x28, 0x66, 0x81, 0x00, 0x06, 0x2b, 0x0c,
               0x12, 0x00, 0x28, 0x6f, 0x81, 0x00, 0x06, 0x28, 0x5f, 0x81, 0x00, 0x06,
               0x25, 0x2d, 0x07, 0x26, 0x02, 0x28, 0xf9, 0x06, 0x00, 0x06, 0x2a
           });
}

bool matches_is_instance_of_type_body(const types::InstantiationTable& table, types::MethodId caller) {
    const auto& method = table.method(caller);
    const auto source = method.definition;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || source.image != *core || !scope.is_framework(*core) ||
        source.token != 0x06000877u || !method.arguments.empty() || method.parameters.size() != 1 ||
        (method.flags & 0x10u)) {
        return false;
    }
    const auto& image = scope.image(*core);
    const auto& rows = image.tables();
    if (!target_core_build(rows)) return false;
    const auto rt_tok = scope.find_type(*core, "System", "RuntimeType").token;
    const auto info = image.method(source.token);
    if (info.owner != rt_tok || info.name != "IsInstanceOfType" ||
        info.flags != 0x00c6u || info.impl_flags != 0 || !info.rva ||
        !exact_bytes(info.signature, {0x20, 0x01, 0x02, 0x1c})) {
        return false;
    }
    const auto body = image.body(source.token);
    if (body.has_eh || body.max_stack != 2 || !body.local_signature ||
        !exact_bytes(rows.blob(rows.column(body.local_signature, 0)), {0x07, 0x01, 0x18}) ||
        !exact_bytes(body.il, {
            0x02, 0x28, 0x4e, 0x08, 0x00, 0x06, 0x0a, 0x12, 0x00, 0x28, 0x46, 0x18,
            0x00, 0x06, 0x03, 0x28, 0x92, 0x80, 0x00, 0x06, 0x14, 0xfe, 0x01, 0x16,
            0xfe, 0x01, 0x02, 0x28, 0xe0, 0x05, 0x00, 0x06, 0x2a
        })) {
        return false;
    }
    const auto native_h = image.method(0x0600084eu);
    if (native_h.owner != rt_tok || native_h.name != "GetUnderlyingNativeHandle" ||
        native_h.flags != 0x0083u || native_h.impl_flags != 0 || !native_h.rva ||
        !exact_bytes(native_h.signature, {0x20, 0x00, 0x18}) ||
        !exact_bytes(image.body(native_h.token).il, {0x02, 0x7b, 0x22, 0x03, 0x00, 0x04, 0x2a})) {
        return false;
    }
    const auto intptr_tok = scope.find_type(*core, "System", "IntPtr").token;
    const auto to_ptr = image.method(0x06001846u);
    if (to_ptr.owner != intptr_tok || to_ptr.name != "ToPointer" ||
        to_ptr.flags != 0x0086u || to_ptr.impl_flags != 0 || !to_ptr.rva ||
        !exact_bytes(to_ptr.signature, {0x20, 0x00, 0x0f, 0x01}) ||
        !exact_bytes(image.body(to_ptr.token).il, {0x02, 0x4d, 0x2a})) {
        return false;
    }
    const auto cast_tok = scope.find_type(*core, "System.Runtime.CompilerServices", "CastHelpers").token;
    const auto is_inst = image.method(0x06008092u);
    if (is_inst.owner != cast_tok || is_inst.name != "IsInstanceOfAny" ||
        is_inst.flags != 0x0093u || is_inst.impl_flags != 0 || !is_inst.rva ||
        !exact_bytes(is_inst.signature, {0x00, 0x02, 0x1c, 0x0f, 0x01, 0x1c}) ||
        !exact_bytes(image.body(is_inst.token).il, {
            0x03, 0x2c, 0x22, 0x03, 0x28, 0x1b, 0x81, 0x00, 0x06, 0x0a, 0x06, 0x02,
            0x2e, 0x17, 0x7e, 0xdc, 0x15, 0x00, 0x04, 0x06, 0x02, 0x28, 0x04, 0x82,
            0x00, 0x06, 0x0b, 0x07, 0x17, 0x2e, 0x06, 0x07, 0x2d, 0x05, 0x14, 0x10,
            0x01, 0x03, 0x2a, 0x02, 0x03, 0x28, 0x8f, 0x80, 0x00, 0x06, 0x2a
        })) {
        return false;
    }
    const auto gc_tok = scope.find_type(*core, "System", "GC").token;
    const auto keep_alive = image.method(0x060005e0u);
    return keep_alive.owner == gc_tok && keep_alive.name == "KeepAlive" &&
           keep_alive.flags == 0x0096u && keep_alive.impl_flags == 0x0008u && keep_alive.rva &&
           exact_bytes(keep_alive.signature, {0x00, 0x01, 0x01, 0x1c}) &&
           exact_bytes(image.body(keep_alive.token).il, {0x2a});
}

bool matches_get_object_value_body(const types::InstantiationTable& table, types::MethodId caller) {
    const auto& method = table.method(caller);
    const auto source = method.definition;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || source.image != *core || !scope.is_framework(*core) ||
        source.token != 0x060080fbu || !method.arguments.empty() || method.parameters.size() != 1 ||
        !(method.flags & 0x10u)) {
        return false;
    }
    const auto& image = scope.image(*core);
    const auto& rows = image.tables();
    if (!target_core_build(rows)) return false;
    const auto rh_tok = scope.find_type(*core, "System.Runtime.CompilerServices", "RuntimeHelpers").token;
    const auto info = image.method(source.token);
    if (info.owner != rh_tok || info.name != "GetObjectValue" ||
        info.flags != 0x0096u || info.impl_flags != 0 || !info.rva ||
        !exact_bytes(info.signature, {0x00, 0x01, 0x1c, 0x1c})) {
        return false;
    }
    const auto body = image.body(source.token);
    if (body.has_eh || body.max_stack != 1 || !body.local_signature ||
        !exact_bytes(rows.blob(rows.column(body.local_signature, 0)),
                     {0x07, 0x01, 0x0f, 0x11, 0x9c, 0x34}) ||
        !exact_bytes(body.il, {
            0x02, 0x2d, 0x02, 0x14, 0x2a, 0x02, 0x28, 0x1b, 0x81, 0x00, 0x06, 0x0a,
            0x06, 0x28, 0x4c, 0x81, 0x00, 0x06, 0x2c, 0x08, 0x06, 0x28, 0x4f, 0x81,
            0x00, 0x06, 0x2c, 0x02, 0x02, 0x2a, 0x02, 0x6f, 0xec, 0x06, 0x00, 0x06, 0x2a
        })) {
        return false;
    }
    const auto get_mt = image.method(0x0600811bu);
    if (get_mt.owner != rh_tok || get_mt.name != "GetMethodTable" ||
        get_mt.flags != 0x0093u || get_mt.impl_flags != 0 || !get_mt.rva ||
        !exact_bytes(get_mt.signature, {0x00, 0x01, 0x0f, 0x11, 0x9c, 0x34, 0x1c}) ||
        !exact_bytes(image.body(get_mt.token).il, {0x02, 0x28, 0x1b, 0x81, 0x00, 0x06, 0x2a})) {
        return false;
    }
    const auto mt_tok = scope.find_type(*core, "System.Runtime.CompilerServices", "MethodTable").token;
    const auto is_vt = image.method(0x0600814cu);
    if (is_vt.owner != mt_tok || is_vt.name != "get_IsValueType" ||
        is_vt.flags != 0x0886u || is_vt.impl_flags != 0 || !is_vt.rva ||
        !exact_bytes(is_vt.signature, {0x20, 0x00, 0x02}) ||
        !exact_bytes(image.body(is_vt.token).il, {
            0x02, 0x7b, 0x07, 0x16, 0x00, 0x04, 0x20, 0x00, 0x00, 0x0c,
            0x00, 0x5f, 0x20, 0x00, 0x00, 0x04, 0x00, 0xfe, 0x01, 0x2a
        })) {
        return false;
    }
    const auto is_prim = image.method(0x0600814fu);
    if (is_prim.owner != mt_tok || is_prim.name != "get_IsPrimitive" ||
        is_prim.flags != 0x0886u || is_prim.impl_flags != 0 || !is_prim.rva ||
        !exact_bytes(is_prim.signature, {0x20, 0x00, 0x02}) ||
        !exact_bytes(image.body(is_prim.token).il, {
            0x02, 0x7b, 0x07, 0x16, 0x00, 0x04, 0x20, 0x00, 0x00, 0x0e,
            0x00, 0x5f, 0x20, 0x00, 0x00, 0x06, 0x00, 0xfe, 0x01, 0x2a
        })) {
        return false;
    }
    const auto obj_tok = scope.find_type(*core, "System", "Object").token;
    const auto clone = image.method(0x060006ecu);
    return clone.owner == obj_tok && clone.name == "MemberwiseClone" &&
           clone.flags == 0x0085u && clone.impl_flags == 0 && clone.rva &&
           exact_bytes(clone.signature, {0x20, 0x00, 0x1c});
}

bool matches_runtime_helpers_equals_body(const types::InstantiationTable& table, types::MethodId caller) {
    const auto& method = table.method(caller);
    const auto source = method.definition;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || source.image != *core || !scope.is_framework(*core) ||
        source.token != 0x06008109u || !method.arguments.empty() || method.parameters.size() != 2 ||
        !(method.flags & 0x10u)) {
        return false;
    }
    const auto& image = scope.image(*core);
    const auto& rows = image.tables();
    if (!target_core_build(rows)) return false;
    const auto rh_tok = scope.find_type(*core, "System.Runtime.CompilerServices", "RuntimeHelpers").token;
    const auto info = image.method(source.token);
    if (info.owner != rh_tok || info.name != "Equals" ||
        info.flags != 0x0096u || info.impl_flags != 0 || !info.rva ||
        !exact_bytes(info.signature, {0x00, 0x02, 0x02, 0x1c, 0x1c})) {
        return false;
    }
    const auto body = image.body(source.token);
    if (body.has_eh || body.max_stack != 2 || !body.local_signature ||
        !exact_bytes(rows.blob(rows.column(body.local_signature, 0)),
                     {0x07, 0x01, 0x0f, 0x11, 0x9c, 0x34}) ||
        !exact_bytes(body.il, {
            0x02, 0x03, 0x33, 0x02, 0x17, 0x2a, 0x02, 0x2c, 0x03, 0x03, 0x2d, 0x02,
            0x16, 0x2a, 0x02, 0x28, 0x1b, 0x81, 0x00, 0x06, 0x0a, 0x06, 0x28, 0x4c,
            0x81, 0x00, 0x06, 0x2d, 0x02, 0x16, 0x2a, 0x06, 0x03, 0x28, 0x1b, 0x81,
            0x00, 0x06, 0x2e, 0x02, 0x16, 0x2a, 0x02, 0x03, 0x28, 0x0a, 0x81, 0x00,
            0x06, 0x2a
        })) {
        return false;
    }
    const auto get_mt = image.method(0x0600811bu);
    if (get_mt.owner != rh_tok || get_mt.name != "GetMethodTable" ||
        get_mt.flags != 0x0093u || get_mt.impl_flags != 0 || !get_mt.rva ||
        !exact_bytes(get_mt.signature, {0x00, 0x01, 0x0f, 0x11, 0x9c, 0x34, 0x1c}) ||
        !exact_bytes(image.body(get_mt.token).il, {0x02, 0x28, 0x1b, 0x81, 0x00, 0x06, 0x2a})) {
        return false;
    }
    const auto mt_tok = scope.find_type(*core, "System.Runtime.CompilerServices", "MethodTable").token;
    const auto is_vt = image.method(0x0600814cu);
    if (is_vt.owner != mt_tok || is_vt.name != "get_IsValueType" ||
        is_vt.flags != 0x0886u || is_vt.impl_flags != 0 || !is_vt.rva ||
        !exact_bytes(is_vt.signature, {0x20, 0x00, 0x02}) ||
        !exact_bytes(image.body(is_vt.token).il, {
            0x02, 0x7b, 0x07, 0x16, 0x00, 0x04, 0x20, 0x00, 0x00, 0x0c,
            0x00, 0x5f, 0x20, 0x00, 0x00, 0x04, 0x00, 0xfe, 0x01, 0x2a
        })) {
        return false;
    }
    const auto ceq = image.method(0x0600810au);
    return ceq.owner == rh_tok && ceq.name == "ContentEquals" &&
           ceq.flags == 0x0091u && ceq.impl_flags == 0x1000u && !ceq.rva &&
           exact_bytes(ceq.signature, {0x00, 0x02, 0x02, 0x1c, 0x1c});
}

bool matches_runtime_type_underlying_system_type(const types::InstantiationTable& table,
                                                 types::MethodId caller) {
    const auto& method = table.method(caller);
    const auto source = method.definition;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || source.image != *core || !scope.is_framework(*core) ||
        !method.arguments.empty() || !method.parameters.empty() || (method.flags & 0x10u)) {
        return false;
    }
    const auto& image = scope.image(*core);
    if (!target_core_build(image.tables())) return false;
    const auto info = image.method(source.token);
    if (source.token == 0x060008c1u) {
        return info.owner == scope.find_type(*core, "System", "RuntimeType").token &&
               info.name == "get_UnderlyingSystemType" && info.flags == 0x08c6u &&
               info.impl_flags == 0 && info.rva &&
               exact_bytes(info.signature, {0x20, 0x00, 0x12, 0x83, 0x2c}) &&
               exact_bytes(image.body(info.token).il, {0x02, 0x2a});
    }
    if (source.token == 0x06000a8fu) {
        return info.owner == scope.find_type(*core, "System", "Type").token &&
               info.name == "get_UnderlyingSystemType" && info.flags == 0x0dc6u &&
               info.impl_flags == 0 && !info.rva &&
               exact_bytes(info.signature, {0x20, 0x00, 0x12, 0x83, 0x2c});
    }
    return false;
}

bool matches_type_get_root_element_type(const types::InstantiationTable& table, types::MethodId caller) {
    const auto& method = table.method(caller);
    const auto source = method.definition;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || source.image != *core || !scope.is_framework(*core) ||
        source.token != 0x06000b42u || !method.arguments.empty() || !method.parameters.empty() ||
        (method.flags & 0x10u)) {
        return false;
    }
    const auto& image = scope.image(*core);
    if (!target_core_build(image.tables())) return false;
    const auto info = image.method(source.token);
    return info.owner == scope.find_type(*core, "System", "Type").token &&
           info.name == "GetRootElementType" && info.flags == 0x0083u &&
           info.impl_flags == 0 && info.rva &&
           exact_bytes(info.signature, {0x20, 0x00, 0x12, 0x83, 0x2c}) &&
           exact_bytes(image.body(info.token).il, {
               0x02, 0x0a, 0x2b, 0x07, 0x06, 0x6f, 0xa4, 0x0a, 0x00, 0x06, 0x0a, 0x06,
               0x6f, 0xa2, 0x0a, 0x00, 0x06, 0x2d, 0xf1, 0x06, 0x2a
           });
}

bool matches_runtime_type_maybe_type_query(const types::InstantiationTable& table, types::MethodId caller) {
    const auto& method = table.method(caller);
    const auto source = method.definition;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || source.image != *core || !scope.is_framework(*core) ||
        !method.arguments.empty()) {
        return false;
    }
    const auto& image = scope.image(*core);
    if (!target_core_build(image.tables())) return false;
    if (source.token == 0x060008e0u) return matches_get_base_type_body(table, caller);
    if (source.token == 0x06000837u) return matches_get_parent_type_body(table, caller);
    if (source.token == 0x06000729u) return matches_get_element_type_body(table, caller);
    if (source.token == 0x0600074fu) return matches_get_declaring_type_body(table, caller);
    if (!method.parameters.empty() || (method.flags & 0x10u)) return false;
    const auto info = image.method(source.token);
    if (source.token == 0x060008b6u) {
        return info.owner == scope.find_type(*core, "System", "RuntimeType").token &&
               info.name == "get_BaseType" && info.flags == 0x08c6u && info.impl_flags == 0 &&
               info.rva && exact_bytes(info.signature, {0x20, 0x00, 0x12, 0x83, 0x2c}) &&
               exact_bytes(image.body(info.token).il, {0x02, 0x28, 0xe0, 0x08, 0x00, 0x06, 0x2a});
    }
    if (source.token == 0x06000b1cu) {
        return info.owner == scope.find_type(*core, "System", "Type").token &&
               info.name == "get_BaseType" && info.flags == 0x0dc6u && info.impl_flags == 0 &&
               !info.rva && exact_bytes(info.signature, {0x20, 0x00, 0x12, 0x83, 0x2c});
    }
    if (source.token == 0x060008cbu) {
        return info.owner == scope.find_type(*core, "System", "RuntimeType").token &&
               info.name == "GetElementType" && info.flags == 0x00c6u && info.impl_flags == 0 &&
               info.rva && exact_bytes(info.signature, {0x20, 0x00, 0x12, 0x83, 0x2c}) &&
               exact_bytes(image.body(info.token).il, {0x02, 0x28, 0x29, 0x07, 0x00, 0x06, 0x2a});
    }
    if (source.token == 0x06000aa4u) {
        return info.owner == scope.find_type(*core, "System", "Type").token &&
               info.name == "GetElementType" && info.flags == 0x05c6u && info.impl_flags == 0 &&
               !info.rva && exact_bytes(info.signature, {0x20, 0x00, 0x12, 0x83, 0x2c});
    }
    if (source.token == 0x060008a5u) {
        return info.owner == scope.find_type(*core, "System", "RuntimeType").token &&
               info.name == "get_DeclaringType" && info.flags == 0x08c6u && info.impl_flags == 0 &&
               info.rva && exact_bytes(info.signature, {0x20, 0x00, 0x12, 0x83, 0x2c}) &&
               exact_bytes(image.body(info.token).il, {
                   0x02, 0x28, 0x50, 0x08, 0x00, 0x06, 0x6f, 0x0c, 0x09, 0x00, 0x06, 0x2a
               });
    }
    if (source.token == 0x06000a8cu) {
        return info.owner == scope.find_type(*core, "System", "Type").token &&
               info.name == "get_DeclaringType" && info.flags == 0x08c6u && info.impl_flags == 0 &&
               info.rva && exact_bytes(info.signature, {0x20, 0x00, 0x12, 0x83, 0x2c}) &&
               exact_bytes(image.body(info.token).il, {0x14, 0x2a});
    }
    if (source.token == 0x06008500u) {
        return info.owner == scope.find_type(*core, "System.Reflection", "MemberInfo").token &&
               info.name == "get_DeclaringType" && info.flags == 0x0dc6u && info.impl_flags == 0 &&
               !info.rva && exact_bytes(info.signature, {0x20, 0x00, 0x12, 0x83, 0x2c});
    }
    return false;
}

Index find_runtime_type_cache_token(const types::BindingScope& scope, Index core, Index rt_tok) {
    const auto& rows = scope.image(core).tables();
    Index found = 0;
    for (Index row = 1; row <= rows.rows(41); ++row) {
        const Index nested_row = 0x29000000u | row;
        if ((0x02000000u | rows.column(nested_row, 1)) != rt_tok) continue;
        const Index nested = 0x02000000u | rows.column(nested_row, 0);
        if (rows.string(rows.column(nested, 1)) != "RuntimeTypeCache") continue;
        if (found || !rows.string(rows.column(nested, 2)).empty()) return 0;
        found = nested;
    }
    return found;
}

bcl::RuntimeTypeIdentity verified_identity(types::InstantiationTable& table, types::LayoutTable& layouts) {
    if (!layouts.belongs_to(table)) {
        throw Failure{Error::Unsupported, "Runtime type layout belongs to a different binding scope"};
    }
    const auto identity = bcl::CoreBootstrap::runtime_identity(table);
    const auto& handle = layouts.storage(identity.handle);
    const auto& runtime = layouts.object_data(identity.runtime);
    const auto& assembly = layouts.object_data(identity.assembly);
    // Only the authenticated win-x64 private layout is currently available.
    // Validate the GC graph separately from the size of the native fields.
    const auto word = handle.target().pointer_bytes;
    const auto contains = [](const auto& layout, Index at) {
        const auto& refs = layout.reference_offsets();
        return std::find(refs.begin(), refs.end(), at) != refs.end();
    };
    const auto field_at = [&](types::FieldId id, Index index, const auto& layout, bool reference) {
        const auto offset = layouts.field_offset(id);
        return offset == word * index && offset + word <= layout.size_bytes() &&
               contains(layout, offset) == reference;
    };
    if (word != 8 || handle.target().align64_bytes != 8 || handle.size_bytes() != word ||
        handle.alignment_bytes() != word || handle.reference_offsets().size() != 1 ||
        runtime.size_bytes() != word * 3 || runtime.alignment_bytes() != word ||
        runtime.reference_offsets().size() != 1 ||
        assembly.size_bytes() != word * 4 || assembly.alignment_bytes() != word ||
        assembly.reference_offsets().size() != 3 ||
        !field_at(identity.referent, 0, handle, true) ||
        !field_at(identity.keepalive, 0, runtime, true) ||
        !field_at(identity.cache, 1, runtime, false) ||
        !field_at(identity.native_type, 2, runtime, false) ||
        !field_at(identity.native_assembly, 3, assembly, false)) {
        throw Failure{Error::Unsupported, "Unsupported authenticated runtime type layout"};
    }
    return identity;
}

constexpr Index max_type_name_depth = 64;
constexpr std::size_t max_type_name_units = 65536;

void append_utf16(std::vector<std::uint16_t>& out, std::string_view utf8) {
    const auto push = [&](std::uint16_t unit) {
        if (out.size() >= max_type_name_units) {
            throw Failure{Error::LimitExceeded, "Formatted runtime type name exceeds limit"};
        }
        out.push_back(unit);
    };
    const auto* data = reinterpret_cast<const std::uint8_t*>(utf8.data());
    std::size_t i = 0;
    while (i < utf8.size()) {
        const std::uint8_t lead = data[i++];
        if (lead < 0x80u) {
            push(lead);
            continue;
        }
        std::uint32_t cp = 0;
        std::size_t extra = 0;
        std::uint32_t min_cp = 0;
        if ((lead & 0xe0u) == 0xc0u) {
            cp = lead & 0x1fu;
            extra = 1;
            min_cp = 0x80u;
        } else if ((lead & 0xf0u) == 0xe0u) {
            cp = lead & 0x0fu;
            extra = 2;
            min_cp = 0x800u;
        } else if ((lead & 0xf8u) == 0xf0u) {
            cp = lead & 0x07u;
            extra = 3;
            min_cp = 0x10000u;
        } else {
            throw Failure{Error::BadImage, "Invalid UTF-8 in type name"};
        }
        if (utf8.size() - i < extra) {
            throw Failure{Error::BadImage, "Truncated UTF-8 in type name"};
        }
        for (std::size_t j = 0; j < extra; ++j) {
            const std::uint8_t cont = data[i++];
            if ((cont & 0xc0u) != 0x80u) {
                throw Failure{Error::BadImage, "Invalid UTF-8 continuation in type name"};
            }
            cp = (cp << 6) | (cont & 0x3fu);
        }
        if (cp < min_cp || cp > 0x10ffffu || (cp >= 0xd800u && cp <= 0xdfffu)) {
            throw Failure{Error::BadImage, "Invalid Unicode code point in type name"};
        }
        if (cp < 0x10000u) {
            push(static_cast<std::uint16_t>(cp));
        } else {
            cp -= 0x10000u;
            push(static_cast<std::uint16_t>(0xd800u + (cp >> 10)));
            push(static_cast<std::uint16_t>(0xdc00u + (cp & 0x3ffu)));
        }
    }
}

std::string_view primitive_short_name(std::uint8_t element) {
    switch (element) {
    case 0x01: return "Void";
    case 0x02: return "Boolean";
    case 0x03: return "Char";
    case 0x04: return "SByte";
    case 0x05: return "Byte";
    case 0x06: return "Int16";
    case 0x07: return "UInt16";
    case 0x08: return "Int32";
    case 0x09: return "UInt32";
    case 0x0a: return "Int64";
    case 0x0b: return "UInt64";
    case 0x0c: return "Single";
    case 0x0d: return "Double";
    case 0x0e: return "String";
    case 0x16: return "TypedReference";
    case 0x18: return "IntPtr";
    case 0x19: return "UIntPtr";
    case 0x1c: return "Object";
    default: return {};
    }
}

Index defining_image(const types::InstantiationTable& table, types::TypeId id) {
    const auto root = runtime_type_root_element(table, id);
    const auto& type = table.type(root);
    if (type.definition.token) {
        return type.definition.image;
    }
    if (!primitive_short_name(type.element).empty()) {
        const auto core = table.scope().core_library();
        if (!core) {
            throw Failure{Error::Unsupported, "CoreLib required for assembly-qualified primitive name"};
        }
        return *core;
    }
    throw Failure{Error::Unsupported, "Unsupported unnamed runtime type"};
}

void format_type_recursive(const types::InstantiationTable& table, types::TypeId id,
                           Index flags, Index depth, std::vector<std::uint16_t>& out) {
    if (depth > max_type_name_depth || !id) {
        throw Failure{Error::LimitExceeded, "Runtime type name recursion limit exceeded"};
    }
    const auto& type = table.type(id);
    if (type.element == 0x1d || type.element == 0x0f || type.element == 0x10) {
        if (type.arguments.size() != 1) {
            throw Failure{Error::BadImage, "Malformed structural runtime type"};
        }
        format_type_recursive(table, type.arguments.front(), flags, depth + 1, out);
        append_utf16(out, type.element == 0x1d ? "[]" : type.element == 0x0f ? "*" : "&");
        return;
    }
    if (type.element == 0x14) {
        throw Failure{Error::Unsupported, "Multi-dimensional array rank metadata is unavailable"};
    }
    const bool include_namespace = (flags & 1u) != 0;
    const bool full_inst = (flags & 2u) != 0;
    if (!type.definition.token) {
        const auto name = primitive_short_name(type.element);
        if (name.empty()) {
            throw Failure{Error::Unsupported, "Unsupported unnamed runtime type"};
        }
        if (include_namespace) append_utf16(out, "System.");
        append_utf16(out, name);
        return;
    }
    const auto& scope = table.scope();
    const auto image = type.definition.image;
    const auto& tables = scope.image(image).tables();
    if (!include_namespace) {
        append_utf16(out, tables.string(tables.column(type.definition.token, 1)));
        return;
    }
    std::vector<Index> chain;
    for (Index tok = type.definition.token; tok; tok = scope.enclosing({image, tok})) {
        if (chain.size() >= max_type_name_depth) {
            throw Failure{Error::LimitExceeded, "Nested type chain limit exceeded"};
        }
        chain.push_back(tok);
    }
    const auto outer = chain.back();
    const auto ns = tables.string(tables.column(outer, 2));
    if (!ns.empty()) {
        append_utf16(out, ns);
        append_utf16(out, ".");
    }
    for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
        if (it != chain.rbegin()) append_utf16(out, "+");
        append_utf16(out, tables.string(tables.column(*it, 1)));
    }
    if (!type.arguments.empty()) {
        append_utf16(out, "[");
        for (std::size_t i = 0; i < type.arguments.size(); ++i) {
            if (i) append_utf16(out, ",");
            if (full_inst) {
                append_utf16(out, "[");
                format_type_recursive(table, type.arguments[i], 3u, depth + 1, out);
                append_utf16(out, ", ");
                const auto arg_image = defining_image(table, type.arguments[i]);
                const auto asm_name = format_runtime_assembly_full_name(table, arg_image);
                if (out.size() + asm_name.size() > max_type_name_units) {
                    throw Failure{Error::LimitExceeded, "Formatted runtime type name exceeds limit"};
                }
                out.insert(out.end(), asm_name.begin(), asm_name.end());
                append_utf16(out, "]");
            } else {
                format_type_recursive(table, type.arguments[i], 1u, depth + 1, out);
            }
        }
        append_utf16(out, "]");
        return;
    }
    if (type.open_definition && !full_inst) {
        const Index coded = ((type.definition.token & 0x00ffffffu) << 1);
        std::vector<std::pair<Index, std::string_view>> params;
        for (Index row = 1; row <= tables.rows(42); ++row) {
            const Index gp = 0x2a000000u | row;
            if (tables.column(gp, 2) == coded) {
                params.emplace_back(tables.column(gp, 0), tables.string(tables.column(gp, 3)));
            }
        }
        std::sort(params.begin(), params.end(),
                  [](const auto& a, const auto& b) { return a.first < b.first; });
        if (!params.empty()) {
            append_utf16(out, "[");
            for (std::size_t i = 0; i < params.size(); ++i) {
                if (i) append_utf16(out, ",");
                append_utf16(out, params[i].second);
            }
            append_utf16(out, "]");
        }
    }
}

Index operand(const std::uint8_t* p) {
    return Index{p[1]} | Index{p[2]} << 8 | Index{p[3]} << 16 | Index{p[4]} << 24;
}

}  // namespace

RuntimeTypeView RuntimeTypeView::prove(types::InstantiationTable& table, types::LayoutTable& layouts,
                                       types::MethodId caller) {
    RuntimeTypeView view;
    if (matches_get_cache_body(table, caller)) {
        const auto id = verified_identity(table, layouts);
        const auto cache_id = prepare_type_cache_identity(table, layouts);
        const auto cache_field = table.bind_field(caller, 0x04000321u);
        const auto zero_field = table.bind_field(caller, 0x04000554u);
        const auto internal_get = table.bind_method(caller, 0x06007aaau);
        const auto unsafe_as = table.bind_method(caller, 0x2b000198u);
        const auto& as_method = table.method(unsafe_as);
        const auto obj_type = table.primitive(0x1c);
        const auto nint_type = table.primitive(0x18);
        if (cache_field != id.cache || zero_field != cache_id.intptr_zero ||
            table.method(caller).result != cache_id.cache ||
            as_method.arguments.size() != 1 || as_method.arguments.front() != cache_id.cache ||
            as_method.result != cache_id.cache || as_method.parameters.size() != 1 ||
            as_method.parameters.front() != obj_type) {
            throw Failure{Error::Unsupported, "Inconsistent RuntimeType::get_Cache declarations"};
        }
        view.kind_ = Kind::Cache;
        view.runtime_type_ = {ir::Kind::Ref, id.runtime};
        const ir::ValueType nint{ir::Kind::NativeInt, nint_type};
        const ir::ValueType object{ir::Kind::Ref, obj_type};
        const ir::ValueType cache{ir::Kind::Ref, cache_id.cache};

        ir::ManagedBinding present;
        present.symbol = cache_field;
        present.owner = view.runtime_type_;
        present.value = nint;
        present.service = static_cast<Index>(Service::RuntimeTypeCachePresent);
        view.uses_.emplace(0x01u, Use{ir::ManagedOp::LoadField, 0x04000321u, present});

        ir::ManagedBinding carrier;
        carrier.symbol = cache_field;
        carrier.owner = view.runtime_type_;
        carrier.value = view.runtime_type_;
        carrier.service = static_cast<Index>(Service::RuntimeTypeCacheView);
        view.uses_.emplace(0x0eu, Use{ir::ManagedOp::LoadField, 0x04000321u, carrier});

        ir::ManagedBinding resolve;
        resolve.symbol = internal_get;
        resolve.value = object;
        resolve.parameters.push_back(view.runtime_type_);
        resolve.service = static_cast<Index>(Service::RuntimeTypeCacheResolve);
        view.uses_.emplace(0x13u, Use{ir::ManagedOp::Call, 0x06007aaau, resolve});

        ir::ManagedBinding cast;
        cast.symbol = unsafe_as;
        cast.value = cache;
        cast.parameters.push_back(object);
        cast.service = static_cast<Index>(Service::RuntimeTypeCacheCast);
        view.uses_.emplace(0x1du, Use{ir::ManagedOp::Call, 0x2b000198u, cast});
        return view;
    }
    if (matches_construct_name_body(table, caller)) {
        const auto id = verified_identity(table, layouts);
        const auto& method = table.method(caller);
        const auto qcall_ctor = table.bind_method(caller, 0x060083bfu);
        const auto str_ctor = table.bind_method(caller, 0x060083b4u);
        const auto qcall = table.bind_method(caller, 0x06000748u);
        const auto& qcall_method = table.method(qcall);
        const auto str_type = table.primitive(0x0e);
        const auto flags_type = method.parameters.front();
        if (method.owner != id.handle || method.result != str_type ||
            table.base_type(flags_type) != table.core_type("Enum") ||
            layouts.integer_element(flags_type) != 0x08u ||
            qcall_method.parameters.size() != 3 ||
            qcall_method.parameters[0] != table.method(qcall_ctor).owner ||
            qcall_method.parameters[1] != flags_type ||
            qcall_method.parameters[2] != table.method(str_ctor).owner) {
            throw Failure{Error::Unsupported, "Inconsistent RuntimeTypeHandle::ConstructName declarations"};
        }
        view.kind_ = Kind::ConstructName;
        view.handle_ref_ = {ir::Kind::ByRef, id.handle};
        view.string_ref_ = {ir::Kind::ByRef, str_type};
        const auto native_h = table.bind_method(caller, 0x060006f5u);
        view.qcall_handle_ = {ir::Kind::Value, table.method(qcall_ctor).owner};
        view.string_handle_ = {ir::Kind::Value, table.method(str_ctor).owner};
        const ir::ValueType flags{ir::Kind::I32, flags_type};

        ir::ManagedBinding native_checked;
        native_checked.symbol = native_h;
        native_checked.owner = {ir::Kind::Value, id.handle};
        native_checked.value = {ir::Kind::Value, id.handle};
        native_checked.service = static_cast<Index>(Service::RuntimeTypeHandleChecked);
        view.uses_.emplace(0x03u, Use{ir::ManagedOp::Call, 0x060006f5u, native_checked});

        ir::ManagedBinding handle_borrow;
        handle_borrow.symbol = qcall_ctor;
        handle_borrow.owner = view.qcall_handle_;
        handle_borrow.value = view.qcall_handle_;
        handle_borrow.parameters.push_back(view.handle_ref_);
        handle_borrow.constructor = true;
        handle_borrow.service = static_cast<Index>(Service::TypeHandleBorrow);
        view.uses_.emplace(0x0bu, Use{ir::ManagedOp::NewObject, 0x060083bfu, handle_borrow});

        ir::ManagedBinding string_borrow;
        string_borrow.symbol = str_ctor;
        string_borrow.owner = view.string_handle_;
        string_borrow.value = view.string_handle_;
        string_borrow.parameters.push_back(view.string_ref_);
        string_borrow.constructor = true;
        string_borrow.service = static_cast<Index>(Service::StringSlotBorrow);
        view.uses_.emplace(0x13u, Use{ir::ManagedOp::NewObject, 0x060083b4u, string_borrow});

        ir::ManagedBinding construct;
        construct.symbol = qcall;
        construct.parameters = {view.qcall_handle_, flags, view.string_handle_};
        construct.service = static_cast<Index>(Service::ConstructTypeName);
        view.uses_.emplace(0x18u, Use{ir::ManagedOp::Call, 0x06000748u, construct});
        return view;
    }
    if (matches_assembly_full_name_body(table, caller)) {
        const auto id = verified_identity(table, layouts);
        const auto& method = table.method(caller);
        const auto fullname_field = table.bind_field(caller, 0x040017bfu);
        const auto qcall_ctor = table.bind_method(caller, 0x060083bdu);
        const auto str_ctor = table.bind_method(caller, 0x060083b4u);
        const auto qcall = table.bind_method(caller, 0x060085d7u);
        const auto ce = table.bind_method(caller, 0x2b00016bu);
        const auto& qcall_method = table.method(qcall);
        const auto& ce_method = table.method(ce);
        const auto str_type = table.primitive(0x0e);
        const auto& asm_layout = layouts.object_data(id.assembly);
        const auto fullname_offset = layouts.field_offset(fullname_field);
        const auto& asm_refs = asm_layout.reference_offsets();
        if (method.owner != id.assembly || method.result != str_type ||
            table.field(fullname_field).owner != id.assembly ||
            table.field(fullname_field).value != str_type ||
            std::find(asm_refs.begin(), asm_refs.end(), fullname_offset) == asm_refs.end() ||
            qcall_method.parameters.size() != 2 ||
            qcall_method.parameters[0] != table.method(qcall_ctor).owner ||
            qcall_method.parameters[1] != table.method(str_ctor).owner ||
            ce_method.arguments.size() != 1 || ce_method.arguments.front() != str_type ||
            ce_method.result != str_type) {
            throw Failure{Error::Unsupported, "Inconsistent RuntimeAssembly::get_FullName declarations"};
        }
        view.kind_ = Kind::AssemblyFullName;
        view.handle_ref_ = {ir::Kind::ByRef, id.assembly};
        view.string_ref_ = {ir::Kind::ByRef, str_type};
        view.qcall_handle_ = {ir::Kind::Value, table.method(qcall_ctor).owner};
        view.string_handle_ = {ir::Kind::Value, table.method(str_ctor).owner};

        ir::ManagedBinding asm_borrow;
        asm_borrow.symbol = qcall_ctor;
        asm_borrow.owner = view.qcall_handle_;
        asm_borrow.value = view.qcall_handle_;
        asm_borrow.parameters.push_back(view.handle_ref_);
        asm_borrow.constructor = true;
        asm_borrow.service = static_cast<Index>(Service::AssemblyHandleBorrow);
        view.uses_.emplace(0x0eu, Use{ir::ManagedOp::NewObject, 0x060083bdu, asm_borrow});

        ir::ManagedBinding string_borrow;
        string_borrow.symbol = str_ctor;
        string_borrow.owner = view.string_handle_;
        string_borrow.value = view.string_handle_;
        string_borrow.parameters.push_back(view.string_ref_);
        string_borrow.constructor = true;
        string_borrow.service = static_cast<Index>(Service::StringSlotBorrow);
        view.uses_.emplace(0x15u, Use{ir::ManagedOp::NewObject, 0x060083b4u, string_borrow});

        ir::ManagedBinding full_name;
        full_name.symbol = qcall;
        full_name.parameters = {view.qcall_handle_, view.string_handle_};
        full_name.service = static_cast<Index>(Service::AssemblyFullName);
        view.uses_.emplace(0x1au, Use{ir::ManagedOp::Call, 0x060085d7u, full_name});
        return view;
    }
    if (matches_allocate_new_array_body(table, caller)) {
        const auto id = verified_identity(table, layouts);
        const auto& method = table.method(caller);
        const auto elem = method.arguments.front();
        const auto arr = method.result;
        const auto& arr_type = table.type(arr);
        const auto i32_type = table.primitive(0x08);
        const auto bool_type = table.primitive(0x02);
        const auto to_int_ptr = table.bind_method(caller, 0x060006fdu);
        const auto create_handle = table.bind_method(caller, 0x2b000172u);
        const auto qcall = table.bind_method(caller, 0x060005cbu);
        const auto& create_method = table.method(create_handle);
        const auto& qcall_method = table.method(qcall);
        if (!valid_array_element_shape(table, elem) || types::is_byref_like(table, elem) ||
            arr_type.element != 0x1du || arr_type.arguments.size() != 1 ||
            arr_type.arguments.front() != elem || arr_type.open_definition ||
            method.parameters[0] != i32_type || method.parameters[1] != bool_type ||
            create_method.arguments.size() != 1 || create_method.arguments.front() != arr ||
            create_method.parameters.size() != 1 || qcall_method.parameters.size() != 4 ||
            qcall_method.parameters[1] != i32_type ||
            qcall_method.parameters[3] != create_method.result) {
            throw Failure{Error::Unsupported, "Inconsistent GC::AllocateNewArray declarations"};
        }
        const auto flags_type = qcall_method.parameters[2];
        if (table.type(flags_type).definition != types::Definition{method.definition.image, 0x02000099u} ||
            table.base_type(flags_type) != table.core_type("Enum") ||
            layouts.integer_element(flags_type) != 0x08u) {
            throw Failure{Error::Unsupported, "Inconsistent GC_ALLOC_FLAGS declaration"};
        }
        // Validate the closed element layout before admitting array allocation.
        (void)layouts.storage(elem);
        view.kind_ = Kind::AllocateNewArray;
        const ir::ValueType handle_val{ir::Kind::Value, id.handle};
        const ir::ValueType i32_val{ir::Kind::I32, i32_type};
        const ir::ValueType flags_val{ir::Kind::I32, flags_type};
        const ir::ValueType arr_ref{ir::Kind::ByRef, arr};
        const Index tail_il = method.definition.token == 0x06000615u ? 0x0bu : 0x08u;

        ir::ManagedBinding handle_view;
        handle_view.symbol = to_int_ptr;
        handle_view.value = handle_val;
        handle_view.parameters = {handle_val};
        handle_view.service = static_cast<Index>(Service::ArrayTypeHandleView);
        view.uses_.emplace(tail_il + 0x11u, Use{ir::ManagedOp::Call, 0x060006fdu, handle_view});

        ir::ManagedBinding slot_borrow;
        slot_borrow.symbol = create_handle;
        slot_borrow.value = arr_ref;
        slot_borrow.parameters = {arr_ref};
        slot_borrow.service = static_cast<Index>(Service::ArraySlotBorrow);
        view.uses_.emplace(tail_il + 0x1au, Use{ir::ManagedOp::Call, 0x2b000172u, slot_borrow});

        ir::ManagedBinding allocate;
        allocate.symbol = qcall;
        allocate.parameters = {handle_val, i32_val, flags_val, arr_ref};
        allocate.service = static_cast<Index>(Service::AllocateNewArray);
        view.uses_.emplace(tail_il + 0x1fu, Use{ir::ManagedOp::Call, 0x060005cbu, allocate});
        return view;
    }
    if (matches_exception_native_message_body(table, caller)) {
        const auto& method = table.method(caller);
        const auto str_ctor = table.bind_method(caller, 0x060083b4u);
        const auto qcall = table.bind_method(caller, 0x060005a5u);
        const auto& qcall_method = table.method(qcall);
        const auto exc_type = table.core_type("Exception");
        const auto str_type = table.primitive(0x0e);
        const auto kind_type = method.parameters.front();
        if (method.owner != exc_type || method.result != str_type ||
            table.type(kind_type).definition != types::Definition{method.definition.image, 0x02000094u} ||
            table.base_type(kind_type) != table.core_type("Enum") ||
            layouts.integer_element(kind_type) != 0x08u ||
            qcall_method.parameters.size() != 2 ||
            qcall_method.parameters[0] != kind_type ||
            qcall_method.parameters[1] != table.method(str_ctor).owner) {
            throw Failure{Error::Unsupported, "Inconsistent Exception::GetMessageFromNativeResources declarations"};
        }
        view.kind_ = Kind::ExceptionNativeMessage;
        view.string_ref_ = {ir::Kind::ByRef, str_type};
        view.string_handle_ = {ir::Kind::Value, table.method(str_ctor).owner};
        const ir::ValueType kind_val{ir::Kind::I32, kind_type};

        ir::ManagedBinding string_borrow;
        string_borrow.symbol = str_ctor;
        string_borrow.owner = view.string_handle_;
        string_borrow.value = view.string_handle_;
        string_borrow.parameters.push_back(view.string_ref_);
        string_borrow.constructor = true;
        string_borrow.service = static_cast<Index>(Service::StringSlotBorrow);
        view.uses_.emplace(0x05u, Use{ir::ManagedOp::NewObject, 0x060083b4u, string_borrow});

        ir::ManagedBinding exc_msg;
        exc_msg.symbol = qcall;
        exc_msg.parameters = {kind_val, view.string_handle_};
        exc_msg.service = static_cast<Index>(Service::ExceptionNativeMessage);
        view.uses_.emplace(0x0au, Use{ir::ManagedOp::Call, 0x060005a5u, exc_msg});
        return view;
    }
    if (matches_is_actual_enum_body(table, caller)) {
        const auto id = verified_identity(table, layouts);
        const auto& method = table.method(caller);
        const auto native_th = table.bind_method(caller, 0x0600084du);
        const auto is_td = table.bind_method(caller, 0x0600816du);
        const auto as_mt = table.bind_method(caller, 0x0600816eu);
        const auto parent_field = table.bind_field(caller, 0x0400160au);
        const auto th_of_enum = table.bind_method(caller, 0x2b00019bu);
        const auto& th_of_method = table.method(th_of_enum);
        const auto bool_type = table.primitive(0x02);
        const auto i32_type = table.primitive(0x08);
        if (method.owner != id.runtime || method.result != bool_type ||
            table.method(native_th).owner != id.runtime ||
            table.method(is_td).result != bool_type ||
            th_of_method.arguments.size() != 1 ||
            th_of_method.arguments.front() != table.core_type("Enum")) {
            throw Failure{Error::Unsupported, "Inconsistent RuntimeType::get_IsActualEnum declarations"};
        }
        view.kind_ = Kind::IsActualEnum;
        view.runtime_type_ = {ir::Kind::Ref, id.runtime};
        const ir::ValueType rt_ref{ir::Kind::ByRef, id.runtime};
        const ir::ValueType bool_val{ir::Kind::I32, bool_type};
        const ir::ValueType i32_val{ir::Kind::I32, i32_type};
        const ir::ValueType i32_ref{ir::Kind::ByRef, i32_type};
        view.locals_.emplace(0u, view.runtime_type_);
        view.locals_.emplace(1u, i32_val);

        ir::ManagedBinding get_native;
        get_native.symbol = native_th;
        get_native.owner = view.runtime_type_;
        get_native.value = view.runtime_type_;
        get_native.service = static_cast<Index>(Service::RuntimeTypeNativeHandle);
        view.uses_.emplace(0x01u, Use{ir::ManagedOp::Call, 0x0600084du, get_native});

        ir::ManagedBinding type_desc;
        type_desc.symbol = is_td;
        type_desc.owner = rt_ref;
        type_desc.value = bool_val;
        type_desc.service = static_cast<Index>(Service::RuntimeTypeIsTypeDesc);
        view.uses_.emplace(0x09u, Use{ir::ManagedOp::Call, 0x0600816du, type_desc});

        ir::ManagedBinding as_table;
        as_table.symbol = as_mt;
        as_table.owner = rt_ref;
        as_table.value = view.runtime_type_;
        as_table.service = static_cast<Index>(Service::RuntimeTypeAsTable);
        view.uses_.emplace(0x12u, Use{ir::ManagedOp::Call, 0x0600816eu, as_table});

        ir::ManagedBinding parent_tag;
        parent_tag.symbol = parent_field;
        parent_tag.owner = view.runtime_type_;
        parent_tag.value = i32_val;
        parent_tag.service = static_cast<Index>(Service::RuntimeTypeParentEnumTag);
        view.uses_.emplace(0x17u, Use{ir::ManagedOp::LoadField, 0x0400160au, parent_tag});

        ir::ManagedBinding enum_handle;
        enum_handle.symbol = th_of_enum;
        enum_handle.value = i32_val;
        enum_handle.service = static_cast<Index>(Service::RuntimeTypeEnumHandle);
        view.uses_.emplace(0x1cu, Use{ir::ManagedOp::Call, 0x2b00019bu, enum_handle});

        ir::ManagedBinding enum_table;
        enum_table.symbol = as_mt;
        enum_table.owner = i32_ref;
        enum_table.value = i32_val;
        enum_table.service = static_cast<Index>(Service::RuntimeTypeEnumTable);
        view.uses_.emplace(0x24u, Use{ir::ManagedOp::Call, 0x0600816eu, enum_table});
        return view;
    }
    if (matches_is_actual_interface_body(table, caller)) {
        const auto id = verified_identity(table, layouts);
        const auto& method = table.method(caller);
        const auto native_th = table.bind_method(caller, 0x0600084du);
        const auto is_td = table.bind_method(caller, 0x0600816du);
        const auto as_mt = table.bind_method(caller, 0x0600816eu);
        const auto is_iface = table.bind_method(caller, 0x0600814bu);
        const auto bool_type = table.primitive(0x02);
        if (method.owner != id.runtime || method.result != bool_type ||
            table.method(native_th).owner != id.runtime ||
            table.method(is_td).result != bool_type ||
            table.method(is_iface).result != bool_type) {
            throw Failure{Error::Unsupported, "Inconsistent RuntimeType::get_IsActualInterface declarations"};
        }
        view.kind_ = Kind::IsActualInterface;
        view.runtime_type_ = {ir::Kind::Ref, id.runtime};
        const ir::ValueType rt_ref{ir::Kind::ByRef, id.runtime};
        const ir::ValueType bool_val{ir::Kind::I32, bool_type};
        view.locals_.emplace(0u, view.runtime_type_);

        ir::ManagedBinding get_native;
        get_native.symbol = native_th;
        get_native.owner = view.runtime_type_;
        get_native.value = view.runtime_type_;
        get_native.service = static_cast<Index>(Service::RuntimeTypeNativeHandle);
        view.uses_.emplace(0x01u, Use{ir::ManagedOp::Call, 0x0600084du, get_native});

        ir::ManagedBinding type_desc;
        type_desc.symbol = is_td;
        type_desc.owner = rt_ref;
        type_desc.value = bool_val;
        type_desc.service = static_cast<Index>(Service::RuntimeTypeIsTypeDesc);
        view.uses_.emplace(0x09u, Use{ir::ManagedOp::Call, 0x0600816du, type_desc});

        ir::ManagedBinding as_table;
        as_table.symbol = as_mt;
        as_table.owner = rt_ref;
        as_table.value = view.runtime_type_;
        as_table.service = static_cast<Index>(Service::RuntimeTypeAsTable);
        view.uses_.emplace(0x12u, Use{ir::ManagedOp::Call, 0x0600816eu, as_table});

        ir::ManagedBinding iface_query;
        iface_query.symbol = is_iface;
        iface_query.owner = view.runtime_type_;
        iface_query.value = bool_val;
        iface_query.service = static_cast<Index>(Service::RuntimeTypeIsInterface);
        view.uses_.emplace(0x17u, Use{ir::ManagedOp::Call, 0x0600814bu, iface_query});
        return view;
    }
    if (matches_array_value_of_element_body(table, caller)) {
        const auto& method = table.method(caller);
        const auto get_mt = table.bind_method(caller, 0x0600811bu);
        const auto elem_field = table.bind_field(caller, 0x0400160cu);
        const auto arr_type = table.core_type("Array");
        const auto obj_type = table.primitive(0x1c);
        const auto bool_type = table.primitive(0x02);
        const auto i32_type = table.primitive(0x08);
        if (method.owner != arr_type || method.result != bool_type ||
            method.parameters.front() != obj_type ||
            table.method(get_mt).parameters.size() != 1 ||
            table.method(get_mt).parameters.front() != obj_type) {
            throw Failure{Error::Unsupported, "Inconsistent Array::IsValueOfElementType declarations"};
        }
        view.kind_ = Kind::ArrayValueOfElementType;
        const ir::ValueType arr_val{ir::Kind::Ref, arr_type};
        const ir::ValueType obj_val{ir::Kind::Ref, obj_type};
        const ir::ValueType i32_val{ir::Kind::I32, i32_type};

        ir::ManagedBinding arr_table;
        arr_table.symbol = get_mt;
        arr_table.value = arr_val;
        arr_table.parameters = {arr_val};
        arr_table.service = static_cast<Index>(Service::ArrayElementTableView);
        view.uses_.emplace(0x01u, Use{ir::ManagedOp::Call, 0x0600811bu, arr_table});

        ir::ManagedBinding elem_id;
        elem_id.symbol = elem_field;
        elem_id.owner = arr_val;
        elem_id.value = i32_val;
        elem_id.service = static_cast<Index>(Service::ArrayElementTypeId);
        view.uses_.emplace(0x06u, Use{ir::ManagedOp::LoadField, 0x0400160cu, elem_id});

        ir::ManagedBinding obj_id;
        obj_id.symbol = get_mt;
        obj_id.value = i32_val;
        obj_id.parameters = {obj_val};
        obj_id.service = static_cast<Index>(Service::ObjectTypeId);
        view.uses_.emplace(0x0cu, Use{ir::ManagedOp::Call, 0x0600811bu, obj_id});
        return view;
    }
    if (matches_cor_element_type_body(table, caller)) {
        const auto id = verified_identity(table, layouts);
        const auto& method = table.method(caller);
        const auto native_th = table.bind_method(caller, 0x0600084du);
        const auto get_cor = table.bind_method(caller, 0x06008172u);
        const auto i32_type = table.primitive(0x08);
        const auto cor_def = table.scope().find_type(method.definition.image, "System.Reflection", "CorElementType");
        if (method.owner != id.runtime || table.type(method.result).definition != cor_def ||
            table.method(native_th).owner != id.runtime ||
            table.method(get_cor).result != i32_type) {
            throw Failure{Error::Unsupported, "Inconsistent RuntimeType::GetCorElementType declarations"};
        }
        view.kind_ = Kind::CorElementType;
        view.runtime_type_ = {ir::Kind::Ref, id.runtime};
        const ir::ValueType rt_ref{ir::Kind::ByRef, id.runtime};
        const ir::ValueType i32_val{ir::Kind::I32, i32_type};
        view.locals_.emplace(0u, view.runtime_type_);

        ir::ManagedBinding get_native;
        get_native.symbol = native_th;
        get_native.owner = view.runtime_type_;
        get_native.value = view.runtime_type_;
        get_native.service = static_cast<Index>(Service::RuntimeTypeNativeHandle);
        view.uses_.emplace(0x01u, Use{ir::ManagedOp::Call, 0x0600084du, get_native});

        ir::ManagedBinding cor_query;
        cor_query.symbol = get_cor;
        cor_query.owner = rt_ref;
        cor_query.value = i32_val;
        cor_query.service = static_cast<Index>(Service::RuntimeTypeCorElementType);
        view.uses_.emplace(0x09u, Use{ir::ManagedOp::Call, 0x06008172u, cor_query});
        return view;
    }
    if (matches_enum_cor_element_body(table, caller)) {
        const auto id = verified_identity(table, layouts);
        const auto& method = table.method(caller);
        const auto native_th = table.bind_method(caller, 0x0600084du);
        const auto as_mt = table.bind_method(caller, 0x0600816eu);
        const auto prim_cor = table.bind_method(caller, 0x06008159u);
        const auto enum_type = table.core_type("Enum");
        const auto cor_def = table.scope().find_type(method.definition.image, "System.Reflection", "CorElementType");
        if (method.owner != enum_type || method.parameters.front() != id.runtime ||
            table.type(method.result).definition != cor_def ||
            table.method(native_th).owner != id.runtime ||
            table.method(prim_cor).result != method.result) {
            throw Failure{Error::Unsupported, "Inconsistent Enum::InternalGetCorElementType declarations"};
        }
        view.kind_ = Kind::EnumCorElementType;
        view.runtime_type_ = {ir::Kind::Ref, id.runtime};
        const ir::ValueType rt_ref{ir::Kind::ByRef, id.runtime};
        const ir::ValueType cor_val{ir::Kind::I32, method.result};
        view.locals_.emplace(0u, view.runtime_type_);

        ir::ManagedBinding get_native;
        get_native.symbol = native_th;
        get_native.owner = view.runtime_type_;
        get_native.value = view.runtime_type_;
        get_native.service = static_cast<Index>(Service::RuntimeTypeNativeHandle);
        view.uses_.emplace(0x01u, Use{ir::ManagedOp::CallVirt, 0x0600084du, get_native});

        ir::ManagedBinding as_table;
        as_table.symbol = as_mt;
        as_table.owner = rt_ref;
        as_table.value = view.runtime_type_;
        as_table.service = static_cast<Index>(Service::RuntimeTypeAsTable);
        view.uses_.emplace(0x09u, Use{ir::ManagedOp::Call, 0x0600816eu, as_table});

        ir::ManagedBinding prim_query;
        prim_query.symbol = prim_cor;
        prim_query.owner = view.runtime_type_;
        prim_query.value = cor_val;
        prim_query.service = static_cast<Index>(Service::RuntimeTypePrimitiveCorElementType);
        view.uses_.emplace(0x0eu, Use{ir::ManagedOp::Call, 0x06008159u, prim_query});
        return view;
    }
    if (matches_enum_underlying_type_body(table, caller)) {
        const auto id = verified_identity(table, layouts);
        const auto& method = table.method(caller);
        const auto native_th = table.bind_method(caller, 0x0600084du);
        const auto as_mt = table.bind_method(caller, 0x0600816eu);
        const auto prim_cor = table.bind_method(caller, 0x06008159u);
        const auto enum_type = table.core_type("Enum");
        const auto cor_type = table.method(prim_cor).result;
        const auto cor_def = table.scope().find_type(method.definition.image, "System.Reflection", "CorElementType");
        if (method.owner != enum_type || method.parameters.front() != id.runtime ||
            method.result != id.runtime || table.type(cor_type).definition != cor_def ||
            table.method(native_th).owner != id.runtime) {
            throw Failure{Error::Unsupported, "Inconsistent Enum::InternalGetUnderlyingType declarations"};
        }
        view.kind_ = Kind::EnumUnderlyingType;
        view.runtime_type_ = {ir::Kind::Ref, id.runtime};
        const ir::ValueType rt_ref{ir::Kind::ByRef, id.runtime};
        const ir::ValueType cor_val{ir::Kind::I32, cor_type};
        view.locals_.emplace(0u, view.runtime_type_);

        ir::ManagedBinding get_native;
        get_native.symbol = native_th;
        get_native.owner = view.runtime_type_;
        get_native.value = view.runtime_type_;
        get_native.service = static_cast<Index>(Service::RuntimeTypeNativeHandle);
        view.uses_.emplace(0x06u, Use{ir::ManagedOp::CallVirt, 0x0600084du, get_native});

        ir::ManagedBinding as_table;
        as_table.symbol = as_mt;
        as_table.owner = rt_ref;
        as_table.value = view.runtime_type_;
        as_table.service = static_cast<Index>(Service::RuntimeTypeAsTable);
        view.uses_.emplace(0x0eu, Use{ir::ManagedOp::Call, 0x0600816eu, as_table});

        ir::ManagedBinding prim_query;
        prim_query.symbol = prim_cor;
        prim_query.owner = view.runtime_type_;
        prim_query.value = cor_val;
        prim_query.service = static_cast<Index>(Service::RuntimeTypePrimitiveCorElementType);
        view.uses_.emplace(0x13u, Use{ir::ManagedOp::Call, 0x06008159u, prim_query});
        return view;
    }
    if (matches_is_enum_body(table, caller)) {
        const auto id = verified_identity(table, layouts);
        const auto& method = table.method(caller);
        const auto native_th = table.bind_method(caller, 0x0600084du);
        const auto is_td = table.bind_method(caller, 0x0600816du);
        const auto is_sub = table.bind_method(caller, 0x06000b46u);
        const auto as_mt = table.bind_method(caller, 0x0600816eu);
        const auto parent_field = table.bind_field(caller, 0x0400160au);
        const auto th_of_enum = table.bind_method(caller, 0x2b00019bu);
        const auto bool_type = table.primitive(0x02);
        const auto i32_type = table.primitive(0x08);
        const auto type_t = table.core_type("Type");
        const auto enum_type = table.core_type("Enum");
        if (method.owner != id.runtime || method.result != bool_type ||
            table.method(native_th).owner != id.runtime ||
            table.method(is_td).result != bool_type ||
            table.method(is_sub).owner != type_t || table.method(is_sub).result != bool_type ||
            table.method(is_sub).parameters.size() != 1 || table.method(is_sub).parameters.front() != type_t ||
            table.method(th_of_enum).arguments.size() != 1 ||
            table.method(th_of_enum).arguments.front() != enum_type) {
            throw Failure{Error::Unsupported, "Inconsistent RuntimeType::get_IsEnum declarations"};
        }
        view.kind_ = Kind::IsEnum;
        view.runtime_type_ = {ir::Kind::Ref, id.runtime};
        const ir::ValueType rt_ref{ir::Kind::ByRef, id.runtime};
        const ir::ValueType type_val{ir::Kind::Ref, type_t};
        const ir::ValueType bool_val{ir::Kind::I32, bool_type};
        const ir::ValueType i32_val{ir::Kind::I32, i32_type};
        const ir::ValueType i32_ref{ir::Kind::ByRef, i32_type};
        view.locals_.emplace(0u, view.runtime_type_);
        view.locals_.emplace(1u, i32_val);

        ir::ManagedBinding get_native;
        get_native.symbol = native_th;
        get_native.owner = view.runtime_type_;
        get_native.value = view.runtime_type_;
        get_native.service = static_cast<Index>(Service::RuntimeTypeNativeHandle);
        view.uses_.emplace(0x01u, Use{ir::ManagedOp::Call, 0x0600084du, get_native});

        ir::ManagedBinding type_desc;
        type_desc.symbol = is_td;
        type_desc.owner = rt_ref;
        type_desc.value = bool_val;
        type_desc.service = static_cast<Index>(Service::RuntimeTypeIsTypeDesc);
        view.uses_.emplace(0x09u, Use{ir::ManagedOp::Call, 0x0600816du, type_desc});

        ir::ManagedBinding subclass_bind;
        subclass_bind.symbol = is_sub;
        subclass_bind.owner = type_val;
        subclass_bind.value = bool_val;
        subclass_bind.parameters = {type_val};
        subclass_bind.service = static_cast<Index>(Service::RuntimeTypeIsSubclassOf);
        view.uses_.emplace(0x1bu, Use{ir::ManagedOp::CallVirt, 0x06000b46u, subclass_bind});

        ir::ManagedBinding as_table;
        as_table.symbol = as_mt;
        as_table.owner = rt_ref;
        as_table.value = view.runtime_type_;
        as_table.service = static_cast<Index>(Service::RuntimeTypeAsTable);
        view.uses_.emplace(0x23u, Use{ir::ManagedOp::Call, 0x0600816eu, as_table});

        ir::ManagedBinding parent_tag;
        parent_tag.symbol = parent_field;
        parent_tag.owner = view.runtime_type_;
        parent_tag.value = i32_val;
        parent_tag.service = static_cast<Index>(Service::RuntimeTypeParentEnumTag);
        view.uses_.emplace(0x28u, Use{ir::ManagedOp::LoadField, 0x0400160au, parent_tag});

        ir::ManagedBinding enum_handle;
        enum_handle.symbol = th_of_enum;
        enum_handle.value = i32_val;
        enum_handle.service = static_cast<Index>(Service::RuntimeTypeEnumHandle);
        view.uses_.emplace(0x2du, Use{ir::ManagedOp::Call, 0x2b00019bu, enum_handle});

        ir::ManagedBinding enum_table;
        enum_table.symbol = as_mt;
        enum_table.owner = i32_ref;
        enum_table.value = i32_val;
        enum_table.service = static_cast<Index>(Service::RuntimeTypeEnumTable);
        view.uses_.emplace(0x35u, Use{ir::ManagedOp::Call, 0x0600816eu, enum_table});
        return view;
    }
    if (matches_runtime_type_is_generic_type_body(table, caller) ||
        matches_runtime_type_is_generic_type_definition_body(table, caller) ||
        matches_is_constructed_generic_body(table, caller) ||
        matches_is_byref_like_body(table, caller)) {
        const auto tok = table.method(caller).definition.token;
        const bool is_def = tok == 0x06000889u;
        const bool is_cgt = tok == 0x06000887u;
        const bool is_brl = tok == 0x06000885u;
        const auto id = verified_identity(table, layouts);
        const auto& method = table.method(caller);
        const auto native_th = table.bind_method(caller, 0x0600084du);
        const auto is_td = table.bind_method(caller, 0x0600816du);
        const auto as_mt = table.bind_method(caller, 0x0600816eu);
        const Index query_tok = is_def ? 0x06008153u
                              : is_cgt ? 0x06008154u
                              : is_brl ? 0x0600814eu
                                       : 0x06008152u;
        const auto query_m = table.bind_method(caller, query_tok);
        const auto bool_type = table.primitive(0x02);
        if (method.owner != id.runtime || method.result != bool_type ||
            table.method(native_th).owner != id.runtime ||
            table.method(is_td).result != bool_type ||
            table.method(query_m).result != bool_type) {
            throw Failure{Error::Unsupported, "Inconsistent RuntimeType query declarations"};
        }
        view.kind_ = is_def ? Kind::IsGenericTypeDefinition
                   : is_cgt ? Kind::IsConstructedGenericType
                   : is_brl ? Kind::IsByRefLike
                            : Kind::IsGenericType;
        view.runtime_type_ = {ir::Kind::Ref, id.runtime};
        const ir::ValueType rt_ref{ir::Kind::ByRef, id.runtime};
        const ir::ValueType bool_val{ir::Kind::I32, bool_type};
        view.locals_.emplace(0u, view.runtime_type_);

        ir::ManagedBinding get_native;
        get_native.symbol = native_th;
        get_native.owner = view.runtime_type_;
        get_native.value = view.runtime_type_;
        get_native.service = static_cast<Index>(Service::RuntimeTypeNativeHandle);
        view.uses_.emplace(0x01u, Use{ir::ManagedOp::Call, 0x0600084du, get_native});

        ir::ManagedBinding type_desc;
        type_desc.symbol = is_td;
        type_desc.owner = rt_ref;
        type_desc.value = bool_val;
        type_desc.service = static_cast<Index>(Service::RuntimeTypeIsTypeDesc);
        view.uses_.emplace(0x09u, Use{ir::ManagedOp::Call, 0x0600816du, type_desc});

        ir::ManagedBinding as_table;
        as_table.symbol = as_mt;
        as_table.owner = rt_ref;
        as_table.value = view.runtime_type_;
        as_table.service = static_cast<Index>(Service::RuntimeTypeAsTable);
        view.uses_.emplace(0x12u, Use{ir::ManagedOp::Call, 0x0600816eu, as_table});

        ir::ManagedBinding gen_query;
        gen_query.symbol = query_m;
        gen_query.owner = view.runtime_type_;
        gen_query.value = bool_val;
        gen_query.service = static_cast<Index>(
            is_def ? Service::RuntimeTypeIsGenericTypeDefinition
          : is_cgt ? Service::RuntimeTypeIsConstructedGenericType
          : is_brl ? Service::RuntimeTypeIsByRefLike
                   : Service::RuntimeTypeHasInstantiation);
        view.uses_.emplace(0x17u, Use{ir::ManagedOp::Call, query_tok, gen_query});
        return view;
    }
    if (matches_get_attributes_body(table, caller) ||
        matches_is_generic_parameter_body(table, caller) ||
        matches_is_unmanaged_fnptr_body(table, caller)) {
        const auto id = verified_identity(table, layouts);
        const auto& method = table.method(caller);
        const auto tok = method.definition.token;
        const bool is_attr = tok == 0x060008c5u;
        const bool is_gvar = tok == 0x060008b7u;
        const Index callee_tok = is_attr ? 0x06000727u : is_gvar ? 0x06000762u : 0x06000731u;
        const auto callee = table.bind_method(caller, callee_tok);
        const auto& callee_m = table.method(callee);
        const auto expected_ret = is_attr
            ? table.bind_type_in(table.module_type(method.definition.image),
                                 table.scope().find_type(method.definition.image, "System.Reflection", "TypeAttributes").token)
            : table.primitive(0x02);
        if (method.owner != id.runtime || method.result != expected_ret ||
            callee_m.owner != id.handle || callee_m.result != expected_ret ||
            callee_m.parameters.size() != 1 || callee_m.parameters.front() != id.runtime) {
            throw Failure{Error::Unsupported, "Inconsistent RuntimeType single-call declarations"};
        }
        view.kind_ = is_attr ? Kind::GetAttributes
                   : is_gvar ? Kind::IsGenericParameter
                             : Kind::IsUnmanagedFunctionPointer;
        view.runtime_type_ = {ir::Kind::Ref, id.runtime};
        ir::ManagedBinding query;
        query.symbol = callee;
        query.parameters = {view.runtime_type_};
        query.value = {ir::Kind::I32, expected_ret};
        query.service = static_cast<Index>(
            is_attr ? Service::RuntimeTypeAttributes
          : is_gvar ? Service::RuntimeTypeIsGenericVariable
                    : Service::RuntimeTypeIsUnmanagedFunctionPointer);
        view.uses_.emplace(0x01u, Use{ir::ManagedOp::Call, callee_tok, query});
        return view;
    }
    if (matches_is_value_type_body(table, caller)) {
        const auto id = verified_identity(table, layouts);
        const auto& method = table.method(caller);
        const auto native_th = table.bind_method(caller, 0x0600084du);
        const auto is_td = table.bind_method(caller, 0x0600816du);
        const auto is_sub = table.bind_method(caller, 0x06000b46u);
        const auto as_mt = table.bind_method(caller, 0x0600816eu);
        const auto is_vt = table.bind_method(caller, 0x0600814cu);
        const auto bool_type = table.primitive(0x02);
        const auto type_t = table.core_type("Type");
        if (method.owner != id.runtime || method.result != bool_type ||
            table.method(native_th).owner != id.runtime ||
            table.method(is_td).result != bool_type ||
            table.method(is_sub).owner != type_t || table.method(is_sub).result != bool_type ||
            table.method(is_sub).parameters.size() != 1 || table.method(is_sub).parameters.front() != type_t ||
            table.method(is_vt).result != bool_type) {
            throw Failure{Error::Unsupported, "Inconsistent RuntimeType::IsValueTypeImpl declarations"};
        }
        view.kind_ = Kind::IsValueType;
        view.runtime_type_ = {ir::Kind::Ref, id.runtime};
        const ir::ValueType rt_ref{ir::Kind::ByRef, id.runtime};
        const ir::ValueType type_val{ir::Kind::Ref, type_t};
        const ir::ValueType bool_val{ir::Kind::I32, bool_type};
        view.locals_.emplace(0u, view.runtime_type_);

        ir::ManagedBinding get_native;
        get_native.symbol = native_th;
        get_native.owner = view.runtime_type_;
        get_native.value = view.runtime_type_;
        get_native.service = static_cast<Index>(Service::RuntimeTypeNativeHandle);
        view.uses_.emplace(0x01u, Use{ir::ManagedOp::Call, 0x0600084du, get_native});

        ir::ManagedBinding type_desc;
        type_desc.symbol = is_td;
        type_desc.owner = rt_ref;
        type_desc.value = bool_val;
        type_desc.service = static_cast<Index>(Service::RuntimeTypeIsTypeDesc);
        view.uses_.emplace(0x09u, Use{ir::ManagedOp::Call, 0x0600816du, type_desc});

        ir::ManagedBinding subclass_bind;
        subclass_bind.symbol = is_sub;
        subclass_bind.owner = type_val;
        subclass_bind.value = bool_val;
        subclass_bind.parameters = {type_val};
        subclass_bind.service = static_cast<Index>(Service::RuntimeTypeIsSubclassOf);
        view.uses_.emplace(0x1bu, Use{ir::ManagedOp::CallVirt, 0x06000b46u, subclass_bind});

        ir::ManagedBinding as_table;
        as_table.symbol = as_mt;
        as_table.owner = rt_ref;
        as_table.value = view.runtime_type_;
        as_table.service = static_cast<Index>(Service::RuntimeTypeAsTable);
        view.uses_.emplace(0x23u, Use{ir::ManagedOp::Call, 0x0600816eu, as_table});

        ir::ManagedBinding vt_query;
        vt_query.symbol = is_vt;
        vt_query.owner = view.runtime_type_;
        vt_query.value = bool_val;
        vt_query.service = static_cast<Index>(Service::RuntimeTypeIsValueType);
        view.uses_.emplace(0x28u, Use{ir::ManagedOp::Call, 0x0600814cu, vt_query});
        return view;
    }
    if (matches_can_cast_to_body(table, caller)) {
        const auto id = verified_identity(table, layouts);
        const auto& method = table.method(caller);
        const auto native_th = table.bind_method(caller, 0x0600084du);
        const auto can_cast = table.bind_method(caller, 0x06008174u);
        const auto bool_type = table.primitive(0x02);
        if (method.owner != id.handle || method.result != bool_type ||
            method.parameters.size() != 2 || method.parameters[0] != id.runtime ||
            method.parameters[1] != id.runtime ||
            table.method(native_th).owner != id.runtime ||
            table.method(can_cast).result != bool_type ||
            table.method(can_cast).parameters.size() != 2) {
            throw Failure{Error::Unsupported, "Inconsistent RuntimeTypeHandle::CanCastTo declarations"};
        }
        view.kind_ = Kind::CanCastTo;
        view.runtime_type_ = {ir::Kind::Ref, id.runtime};
        const ir::ValueType bool_val{ir::Kind::I32, bool_type};

        ir::ManagedBinding get_native;
        get_native.symbol = native_th;
        get_native.owner = view.runtime_type_;
        get_native.value = view.runtime_type_;
        get_native.service = static_cast<Index>(Service::RuntimeTypeNativeHandle);
        view.uses_.emplace(0x01u, Use{ir::ManagedOp::CallVirt, 0x0600084du, get_native});
        view.uses_.emplace(0x07u, Use{ir::ManagedOp::CallVirt, 0x0600084du, get_native});

        ir::ManagedBinding cast_b;
        cast_b.symbol = can_cast;
        cast_b.parameters = {view.runtime_type_, view.runtime_type_};
        cast_b.value = bool_val;
        cast_b.service = static_cast<Index>(Service::RuntimeTypeCanCastTo);
        view.uses_.emplace(0x0cu, Use{ir::ManagedOp::Call, 0x06008174u, cast_b});
        return view;
    }
    if (matches_is_equivalent_to_body(table, caller)) {
        const auto id = verified_identity(table, layouts);
        const auto& method = table.method(caller);
        const auto qcall_ctor = table.bind_method(caller, 0x060083beu);
        const auto qcall = table.bind_method(caller, 0x0600076cu);
        const auto& qcall_method = table.method(qcall);
        const auto bool_type = table.primitive(0x02);
        const auto qcall_res = qcall_method.result;
        if (method.owner != id.handle || method.result != bool_type ||
            method.parameters.size() != 2 || method.parameters[0] != id.runtime ||
            method.parameters[1] != id.runtime ||
            qcall_method.parameters.size() != 2 ||
            qcall_method.parameters[0] != table.method(qcall_ctor).owner ||
            qcall_method.parameters[1] != table.method(qcall_ctor).owner ||
            table.base_type(qcall_res) != table.core_type("Enum") ||
            layouts.integer_element(qcall_res) != 0x08u) {
            throw Failure{Error::Unsupported, "Inconsistent RuntimeTypeHandle::IsEquivalentTo declarations"};
        }
        view.kind_ = Kind::IsEquivalentTo;
        view.runtime_type_ = {ir::Kind::Ref, id.runtime};
        view.handle_ref_ = {ir::Kind::ByRef, id.runtime};
        view.qcall_handle_ = {ir::Kind::Value, table.method(qcall_ctor).owner};

        ir::ManagedBinding rt_borrow;
        rt_borrow.symbol = qcall_ctor;
        rt_borrow.owner = view.qcall_handle_;
        rt_borrow.value = view.qcall_handle_;
        rt_borrow.parameters.push_back(view.handle_ref_);
        rt_borrow.constructor = true;
        rt_borrow.service = static_cast<Index>(Service::RuntimeTypeRefBorrow);
        view.uses_.emplace(0x02u, Use{ir::ManagedOp::NewObject, 0x060083beu, rt_borrow});
        view.uses_.emplace(0x09u, Use{ir::ManagedOp::NewObject, 0x060083beu, rt_borrow});

        ir::ManagedBinding equiv;
        equiv.symbol = qcall;
        equiv.parameters = {view.qcall_handle_, view.qcall_handle_};
        equiv.value = {ir::Kind::I32, qcall_res};
        equiv.service = static_cast<Index>(Service::RuntimeTypeIsEquivalentTo);
        view.uses_.emplace(0x0eu, Use{ir::ManagedOp::Call, 0x0600076cu, equiv});
        return view;
    }
    if (matches_get_parent_type_body(table, caller)) {
        const auto id = verified_identity(table, layouts);
        const auto& method = table.method(caller);
        const auto native_th = table.bind_method(caller, 0x0600084du);
        const auto is_td = table.bind_method(caller, 0x0600816du);
        const auto as_mt = table.bind_method(caller, 0x0600816eu);
        const auto parent_field = table.bind_field(caller, 0x0400160au);
        const auto get_rt = table.bind_method(caller, 0x060006fcu);
        const auto bool_type = table.primitive(0x02);
        const auto nint_type = table.primitive(0x18);
        if (method.owner != id.runtime || method.result != id.runtime ||
            table.method(native_th).owner != id.runtime ||
            table.method(is_td).result != bool_type ||
            table.method(get_rt).owner != id.handle || table.method(get_rt).result != id.runtime ||
            table.method(get_rt).parameters.size() != 1) {
            throw Failure{Error::Unsupported, "Inconsistent RuntimeType::GetParentType declarations"};
        }
        view.kind_ = Kind::GetParentType;
        view.runtime_type_ = {ir::Kind::Ref, id.runtime};
        const ir::ValueType rt_ref{ir::Kind::ByRef, id.runtime};
        const ir::ValueType bool_val{ir::Kind::I32, bool_type};
        const ir::ValueType nint_val{ir::Kind::NativeInt, nint_type};
        view.locals_.emplace(0u, view.runtime_type_);
        view.locals_.emplace(1u, nint_val);

        ir::ManagedBinding get_native;
        get_native.symbol = native_th;
        get_native.owner = view.runtime_type_;
        get_native.value = view.runtime_type_;
        get_native.service = static_cast<Index>(Service::RuntimeTypeNativeHandle);
        view.uses_.emplace(0x01u, Use{ir::ManagedOp::Call, 0x0600084du, get_native});

        ir::ManagedBinding type_desc;
        type_desc.symbol = is_td;
        type_desc.owner = rt_ref;
        type_desc.value = bool_val;
        type_desc.service = static_cast<Index>(Service::RuntimeTypeIsTypeDesc);
        view.uses_.emplace(0x09u, Use{ir::ManagedOp::Call, 0x0600816du, type_desc});

        ir::ManagedBinding as_table;
        as_table.symbol = as_mt;
        as_table.owner = rt_ref;
        as_table.value = view.runtime_type_;
        as_table.service = static_cast<Index>(Service::RuntimeTypeAsTable);
        view.uses_.emplace(0x14u, Use{ir::ManagedOp::Call, 0x0600816eu, as_table});

        ir::ManagedBinding parent_id;
        parent_id.symbol = parent_field;
        parent_id.owner = view.runtime_type_;
        parent_id.value = nint_val;
        parent_id.service = static_cast<Index>(Service::RuntimeTypeParentTypeId);
        view.uses_.emplace(0x19u, Use{ir::ManagedOp::LoadField, 0x0400160au, parent_id});

        ir::ManagedBinding from_parent;
        from_parent.symbol = get_rt;
        from_parent.parameters = {nint_val};
        from_parent.value = view.runtime_type_;
        from_parent.service = static_cast<Index>(Service::RuntimeTypeFromParentId);
        view.uses_.emplace(0x27u, Use{ir::ManagedOp::Call, 0x060006fcu, from_parent});
        return view;
    }
    if (matches_get_base_type_body(table, caller)) {
        const auto id = verified_identity(table, layouts);
        const auto& method = table.method(caller);
        const auto is_gvar = table.bind_method(caller, 0x06000762u);
        const auto bool_type = table.primitive(0x02);
        if (method.owner != id.runtime || method.result != id.runtime ||
            table.method(is_gvar).owner != id.handle || table.method(is_gvar).result != bool_type ||
            table.method(is_gvar).parameters.size() != 1 ||
            table.method(is_gvar).parameters.front() != id.runtime) {
            throw Failure{Error::Unsupported, "Inconsistent RuntimeType::GetBaseType declarations"};
        }
        view.kind_ = Kind::GetBaseType;
        view.runtime_type_ = {ir::Kind::Ref, id.runtime};
        ir::ManagedBinding gvar;
        gvar.symbol = is_gvar;
        gvar.parameters = {view.runtime_type_};
        gvar.value = {ir::Kind::I32, bool_type};
        gvar.service = static_cast<Index>(Service::RuntimeTypeIsGenericVariable);
        view.uses_.emplace(0x0bu, Use{ir::ManagedOp::Call, 0x06000762u, gvar});
        return view;
    }
    if (matches_contains_generic_variables_body(table, caller)) {
        const auto id = verified_identity(table, layouts);
        const auto& method = table.method(caller);
        const auto checked = table.bind_method(caller, 0x060006f6u);
        const auto icall = table.bind_method(caller, 0x06000765u);
        const auto bool_type = table.primitive(0x02);
        if (method.owner != id.handle || method.result != bool_type ||
            table.method(checked).owner != id.handle || table.method(checked).result != id.runtime ||
            table.method(icall).owner != id.handle || table.method(icall).result != bool_type ||
            table.method(icall).parameters.size() != 1 ||
            table.method(icall).parameters.front() != id.runtime) {
            throw Failure{Error::Unsupported, "Inconsistent RuntimeTypeHandle::ContainsGenericVariables declarations"};
        }
        view.kind_ = Kind::ContainsGenericVariables;
        view.runtime_type_ = {ir::Kind::Ref, id.runtime};
        view.handle_ref_ = {ir::Kind::ByRef, id.handle};

        ir::ManagedBinding to_rt;
        to_rt.symbol = checked;
        to_rt.owner = {ir::Kind::Value, id.handle};
        to_rt.value = view.runtime_type_;
        to_rt.service = static_cast<Index>(Service::RuntimeTypeHandleToType);
        view.uses_.emplace(0x01u, Use{ir::ManagedOp::Call, 0x060006f6u, to_rt});

        ir::ManagedBinding contains;
        contains.symbol = icall;
        contains.parameters = {view.runtime_type_};
        contains.value = {ir::Kind::I32, bool_type};
        contains.service = static_cast<Index>(Service::RuntimeTypeContainsGenericVariables);
        view.uses_.emplace(0x06u, Use{ir::ManagedOp::Call, 0x06000765u, contains});
        return view;
    }
    if (matches_get_element_type_body(table, caller)) {
        const auto id = verified_identity(table, layouts);
        const auto& method = table.method(caller);
        const auto native_h = table.bind_method(caller, 0x0600084eu);
        const auto elem_h = table.bind_method(caller, 0x06000728u);
        const auto from_h = table.bind_method(caller, 0x060006fau);
        const auto nint_type = table.primitive(0x18);
        if (method.owner != id.handle || method.result != id.runtime ||
            method.parameters.size() != 1 || method.parameters.front() != id.runtime ||
            table.method(native_h).owner != id.runtime || table.method(native_h).result != nint_type ||
            table.method(elem_h).owner != id.handle || table.method(elem_h).result != nint_type ||
            table.method(elem_h).parameters.size() != 1 || table.method(elem_h).parameters.front() != nint_type ||
            table.method(from_h).owner != id.handle || table.method(from_h).result != id.runtime ||
            table.method(from_h).parameters.size() != 1 || table.method(from_h).parameters.front() != nint_type) {
            throw Failure{Error::Unsupported, "Inconsistent RuntimeTypeHandle::GetElementType declarations"};
        }
        view.kind_ = Kind::GetElementType;
        view.runtime_type_ = {ir::Kind::Ref, id.runtime};
        const ir::ValueType nint_val{ir::Kind::NativeInt, nint_type};

        ir::ManagedBinding get_native;
        get_native.symbol = native_h;
        get_native.owner = view.runtime_type_;
        get_native.value = view.runtime_type_;
        get_native.service = static_cast<Index>(Service::RuntimeTypeNativeHandle);
        view.uses_.emplace(0x01u, Use{ir::ManagedOp::CallVirt, 0x0600084eu, get_native});

        ir::ManagedBinding elem_id;
        elem_id.symbol = elem_h;
        elem_id.parameters = {view.runtime_type_};
        elem_id.value = nint_val;
        elem_id.service = static_cast<Index>(Service::RuntimeTypeElementTypeId);
        view.uses_.emplace(0x06u, Use{ir::ManagedOp::Call, 0x06000728u, elem_id});

        ir::ManagedBinding from_elem;
        from_elem.symbol = from_h;
        from_elem.parameters = {nint_val};
        from_elem.value = view.runtime_type_;
        from_elem.service = static_cast<Index>(Service::RuntimeTypeFromElementId);
        view.uses_.emplace(0x17u, Use{ir::ManagedOp::Call, 0x060006fau, from_elem});
        return view;
    }
    if (matches_runtime_type_get_full_name_body(table, caller)) {
        const auto id = verified_identity(table, layouts);
        const auto cache_id = prepare_type_cache_identity(table, layouts);
        const auto& method = table.method(caller);
        const auto compat = table.bind_method(caller, 0x060008cau);
        const auto bool_type = table.primitive(0x02);
        const auto str_type = table.primitive(0x0e);
        if (method.owner != cache_id.cache || method.result != str_type ||
            table.method(compat).owner != id.runtime || table.method(compat).result != bool_type ||
            table.method(compat).parameters.size() != 1 ||
            table.method(compat).parameters.front() != id.runtime) {
            throw Failure{Error::Unsupported, "Inconsistent RuntimeTypeCache::GetFullName declarations"};
        }
        view.kind_ = Kind::GetFullName;
        view.runtime_type_ = {ir::Kind::Ref, id.runtime};
        ir::ManagedBinding compat_b;
        compat_b.symbol = compat;
        compat_b.parameters = {view.runtime_type_};
        compat_b.value = {ir::Kind::I32, bool_type};
        compat_b.service = static_cast<Index>(Service::RuntimeTypeFullNameRoundtripCompatible);
        view.uses_.emplace(0x10u, Use{ir::ManagedOp::Call, 0x060008cau, compat_b});
        return view;
    }
    if (matches_runtime_type_get_namespace_body(table, caller)) {
        const auto id = verified_identity(table, layouts);
        const auto cache_id = prepare_type_cache_identity(table, layouts);
        const auto& method = table.method(caller);
        const auto type_t = table.core_type("Type");
        const auto obj_t = table.primitive(0x1c);
        const auto str_t = table.primitive(0x0e);
        const auto bool_t = table.primitive(0x02);
        const auto i32_t = table.primitive(0x08);
        const auto member_t = table.bind_type_in(
            table.module_type(method.definition.image),
            table.scope().find_type(method.definition.image, "System.Reflection", "MemberInfo").token);
        const auto get_root = table.bind_method(caller, 0x06000b42u);
        const auto is_fn = table.bind_method(caller, 0x06000aa0u);
        const auto get_decl = table.bind_method(caller, 0x06008500u);
        const auto is_nested = table.bind_method(caller, 0x06000a8bu);
        const auto get_mod = table.bind_method(caller, 0x060008d3u);
        const auto get_imp = table.bind_method(caller, 0x06008768u);
        const auto get_tok = table.bind_method(caller, 0x0600850au);
        const auto get_ns = table.bind_method(caller, 0x060084d4u);
        const auto to_str = table.bind_method(caller, 0x060006efu);
        if (method.owner != cache_id.cache || method.result != str_t ||
            table.method(get_root).owner != type_t || table.method(get_root).result != type_t ||
            table.method(is_fn).result != bool_t || table.method(get_decl).owner != member_t ||
            table.method(is_nested).result != bool_t || table.method(get_mod).owner != id.runtime ||
            table.method(get_tok).owner != member_t || table.method(get_tok).result != i32_t ||
            table.method(to_str).owner != obj_t || table.method(to_str).result != str_t) {
            throw Failure{Error::Unsupported, "Inconsistent RuntimeTypeCache::GetNamespace declarations"};
        }
        view.kind_ = Kind::GetNamespace;
        view.runtime_type_ = {ir::Kind::Ref, id.runtime};
        view.string_ref_ = {ir::Kind::ByRef, str_t};
        const ir::ValueType type_val{ir::Kind::Ref, type_t};
        view.type_val_ = type_val;
        const ir::ValueType member_val{ir::Kind::Ref, member_t};
        const ir::ValueType obj_val{ir::Kind::Ref, obj_t};
        const ir::ValueType str_val{ir::Kind::Ref, str_t};
        const ir::ValueType bool_val{ir::Kind::I32, bool_t};
        const ir::ValueType i32_val{ir::Kind::I32, i32_t};
        const ir::ValueType rt_ref{ir::Kind::ByRef, id.runtime};
        view.locals_.emplace(1u, view.runtime_type_);
        view.locals_.emplace(2u, view.runtime_type_);
        view.locals_.emplace(3u, str_val);
        view.constrained_.emplace(0x51u, std::pair<Index, types::TypeId>{0x020000c6u, str_t});

        ir::ManagedBinding root_b;
        root_b.symbol = get_root;
        root_b.owner = type_val;
        root_b.value = type_val;
        root_b.service = static_cast<Index>(Service::RuntimeTypeRootView);
        view.uses_.emplace(0x0eu, Use{ir::ManagedOp::CallVirt, 0x06000b42u, root_b});

        ir::ManagedBinding fn_b;
        fn_b.symbol = is_fn;
        fn_b.owner = type_val;
        fn_b.value = bool_val;
        fn_b.service = static_cast<Index>(Service::RuntimeTypeIsFunctionPointer);
        view.uses_.emplace(0x15u, Use{ir::ManagedOp::CallVirt, 0x06000aa0u, fn_b});

        ir::ManagedBinding decl_b;
        decl_b.symbol = get_decl;
        decl_b.owner = member_val;
        decl_b.value = type_val;
        decl_b.service = static_cast<Index>(Service::RuntimeTypeRootView);
        view.uses_.emplace(0x1fu, Use{ir::ManagedOp::CallVirt, 0x06008500u, decl_b});

        ir::ManagedBinding nested_b;
        nested_b.symbol = is_nested;
        nested_b.owner = type_val;
        nested_b.value = bool_val;
        nested_b.service = static_cast<Index>(Service::RuntimeTypeNamespaceSkipNested);
        view.uses_.emplace(0x26u, Use{ir::ManagedOp::CallVirt, 0x06000a8bu, nested_b});

        ir::ManagedBinding mod_b;
        mod_b.symbol = get_mod;
        mod_b.owner = view.runtime_type_;
        mod_b.value = view.runtime_type_;
        mod_b.service = static_cast<Index>(Service::RuntimeTypeRootView);
        view.uses_.emplace(0x33u, Use{ir::ManagedOp::CallVirt, 0x060008d3u, mod_b});

        ir::ManagedBinding imp_b;
        imp_b.symbol = get_imp;
        imp_b.owner = view.runtime_type_;
        imp_b.value = view.runtime_type_;
        imp_b.service = static_cast<Index>(Service::RuntimeTypeRootView);
        view.uses_.emplace(0x3bu, Use{ir::ManagedOp::CallVirt, 0x06008768u, imp_b});

        ir::ManagedBinding tok_b;
        tok_b.symbol = get_tok;
        tok_b.owner = member_val;
        tok_b.value = i32_val;
        tok_b.service = static_cast<Index>(Service::RuntimeTypeMetadataToken);
        view.uses_.emplace(0x44u, Use{ir::ManagedOp::CallVirt, 0x0600850au, tok_b});

        ir::ManagedBinding ns_b;
        ns_b.symbol = get_ns;
        ns_b.owner = rt_ref;
        ns_b.parameters = {i32_val};
        ns_b.value = str_val;
        ns_b.service = static_cast<Index>(Service::RuntimeTypeNamespace);
        view.uses_.emplace(0x49u, Use{ir::ManagedOp::Call, 0x060084d4u, ns_b});

        ir::ManagedBinding to_str_b;
        to_str_b.symbol = to_str;
        to_str_b.owner = obj_val;
        to_str_b.value = str_val;
        to_str_b.service = static_cast<Index>(Service::RuntimeTypeNamespaceString);
        view.uses_.emplace(0x51u, Use{ir::ManagedOp::CallVirt, 0x060006efu, to_str_b});
        return view;
    }
    if (matches_get_instantiation_public_body(table, caller)) {
        const auto id = verified_identity(table, layouts);
        const auto& method = table.method(caller);
        const auto native_h = table.bind_method(caller, 0x060006f5u);
        const auto qcall_ctor = table.bind_method(caller, 0x060083bfu);
        const auto create_handle = table.bind_method(caller, 0x2b00018fu);
        const auto qcall = table.bind_method(caller, 0x06000752u);
        const auto& create_method = table.method(create_handle);
        const auto& qcall_method = table.method(qcall);
        const auto type_arr = table.szarray(table.core_type("Type"));
        const auto flag_type = qcall_method.parameters.size() == 3 ? qcall_method.parameters[2] : 0u;
        if (method.owner != id.handle || method.result != type_arr ||
            table.method(native_h).owner != id.handle || table.method(native_h).result != id.handle ||
            create_method.arguments.size() != 1 || create_method.arguments.front() != type_arr ||
            create_method.parameters.size() != 1 || qcall_method.parameters.size() != 3 ||
            qcall_method.parameters[0] != table.method(qcall_ctor).owner ||
            qcall_method.parameters[1] != create_method.result ||
            !flag_type || table.base_type(flag_type) != table.core_type("Enum") ||
            layouts.integer_element(flag_type) != 0x08u) {
            throw Failure{Error::Unsupported, "Inconsistent RuntimeTypeHandle::GetInstantiationPublic declarations"};
        }
        view.kind_ = Kind::GetInstantiationPublic;
        view.handle_ref_ = {ir::Kind::ByRef, id.handle};
        view.qcall_handle_ = {ir::Kind::Value, table.method(qcall_ctor).owner};
        const ir::ValueType type_arr_ref{ir::Kind::ByRef, type_arr};
        const ir::ValueType flag_val{ir::Kind::I32, flag_type};

        ir::ManagedBinding native_checked;
        native_checked.symbol = native_h;
        native_checked.owner = {ir::Kind::Value, id.handle};
        native_checked.value = {ir::Kind::Value, id.handle};
        native_checked.service = static_cast<Index>(Service::RuntimeTypeHandleChecked);
        view.uses_.emplace(0x03u, Use{ir::ManagedOp::Call, 0x060006f5u, native_checked});

        ir::ManagedBinding handle_borrow;
        handle_borrow.symbol = qcall_ctor;
        handle_borrow.owner = view.qcall_handle_;
        handle_borrow.value = view.qcall_handle_;
        handle_borrow.parameters.push_back(view.handle_ref_);
        handle_borrow.constructor = true;
        handle_borrow.service = static_cast<Index>(Service::TypeHandleBorrow);
        view.uses_.emplace(0x0bu, Use{ir::ManagedOp::NewObject, 0x060083bfu, handle_borrow});

        ir::ManagedBinding slot_borrow;
        slot_borrow.symbol = create_handle;
        slot_borrow.value = type_arr_ref;
        slot_borrow.parameters = {type_arr_ref};
        slot_borrow.service = static_cast<Index>(Service::RuntimeTypeArraySlotBorrow);
        view.uses_.emplace(0x12u, Use{ir::ManagedOp::Call, 0x2b00018fu, slot_borrow});

        ir::ManagedBinding get_inst;
        get_inst.symbol = qcall;
        get_inst.parameters = {view.qcall_handle_, type_arr_ref, flag_val};
        get_inst.service = static_cast<Index>(Service::RuntimeTypeGetInstantiation);
        view.uses_.emplace(0x18u, Use{ir::ManagedOp::Call, 0x06000752u, get_inst});
        return view;
    }
    if (matches_is_visible_body(table, caller)) {
        const auto id = verified_identity(table, layouts);
        const auto& method = table.method(caller);
        const auto qcall_ctor = table.bind_method(caller, 0x060083beu);
        const auto helper = table.bind_method(caller, 0x06000746u);
        const auto& helper_method = table.method(helper);
        const auto bool_type = table.primitive(0x02);
        if (method.owner != id.handle || method.result != bool_type ||
            method.parameters.size() != 1 || method.parameters.front() != id.runtime ||
            helper_method.owner != id.handle || helper_method.result != bool_type ||
            helper_method.parameters.size() != 1 ||
            helper_method.parameters.front() != table.method(qcall_ctor).owner) {
            throw Failure{Error::Unsupported, "Inconsistent RuntimeTypeHandle::IsVisible declarations"};
        }
        view.kind_ = Kind::IsVisible;
        view.runtime_type_ = {ir::Kind::Ref, id.runtime};
        view.handle_ref_ = {ir::Kind::ByRef, id.runtime};
        view.qcall_handle_ = {ir::Kind::Value, table.method(qcall_ctor).owner};

        ir::ManagedBinding rt_borrow;
        rt_borrow.symbol = qcall_ctor;
        rt_borrow.owner = view.qcall_handle_;
        rt_borrow.value = view.qcall_handle_;
        rt_borrow.parameters.push_back(view.handle_ref_);
        rt_borrow.constructor = true;
        rt_borrow.service = static_cast<Index>(Service::RuntimeTypeRefBorrow);
        view.uses_.emplace(0x02u, Use{ir::ManagedOp::NewObject, 0x060083beu, rt_borrow});

        ir::ManagedBinding is_vis;
        is_vis.symbol = helper;
        is_vis.parameters = {view.qcall_handle_};
        is_vis.value = {ir::Kind::I32, bool_type};
        is_vis.service = static_cast<Index>(Service::RuntimeTypeIsVisible);
        view.uses_.emplace(0x07u, Use{ir::ManagedOp::Call, 0x06000746u, is_vis});
        return view;
    }
    if (matches_get_declaring_type_body(table, caller)) {
        const auto id = verified_identity(table, layouts);
        const auto& method = table.method(caller);
        const auto native_th = table.bind_method(caller, 0x0600084du);
        const auto is_td = table.bind_method(caller, 0x0600816du);
        const auto get_cor = table.bind_method(caller, 0x06008172u);
        const auto native_h = table.bind_method(caller, 0x0600084eu);
        const auto gvar_h = table.bind_method(caller, 0x0600074du);
        const auto decl_h = table.bind_method(caller, 0x0600074eu);
        const auto from_h = table.bind_method(caller, 0x060006fau);
        const auto bool_type = table.primitive(0x02);
        const auto i32_type = table.primitive(0x08);
        const auto nint_type = table.primitive(0x18);
        if (method.owner != id.handle || method.result != id.runtime ||
            method.parameters.size() != 1 || method.parameters.front() != id.runtime ||
            table.method(native_th).owner != id.runtime ||
            table.method(is_td).result != bool_type ||
            table.method(get_cor).result != i32_type ||
            table.method(native_h).owner != id.runtime || table.method(native_h).result != nint_type ||
            table.method(gvar_h).owner != id.handle || table.method(gvar_h).result != nint_type ||
            table.method(gvar_h).parameters.size() != 1 || table.method(gvar_h).parameters.front() != nint_type ||
            table.method(decl_h).owner != id.handle || table.method(decl_h).result != nint_type ||
            table.method(decl_h).parameters.size() != 1 || table.method(decl_h).parameters.front() != nint_type ||
            table.method(from_h).owner != id.handle || table.method(from_h).result != id.runtime ||
            table.method(from_h).parameters.size() != 1 || table.method(from_h).parameters.front() != nint_type) {
            throw Failure{Error::Unsupported, "Inconsistent RuntimeTypeHandle::GetDeclaringType declarations"};
        }
        view.kind_ = Kind::GetDeclaringType;
        view.runtime_type_ = {ir::Kind::Ref, id.runtime};
        const ir::ValueType rt_ref{ir::Kind::ByRef, id.runtime};
        const ir::ValueType bool_val{ir::Kind::I32, bool_type};
        const ir::ValueType i32_val{ir::Kind::I32, i32_type};
        const ir::ValueType nint_val{ir::Kind::NativeInt, nint_type};
        view.locals_.emplace(1u, view.runtime_type_);

        ir::ManagedBinding get_native_th;
        get_native_th.symbol = native_th;
        get_native_th.owner = view.runtime_type_;
        get_native_th.value = view.runtime_type_;
        get_native_th.service = static_cast<Index>(Service::RuntimeTypeNativeHandle);
        view.uses_.emplace(0x07u, Use{ir::ManagedOp::CallVirt, 0x0600084du, get_native_th});

        ir::ManagedBinding type_desc;
        type_desc.symbol = is_td;
        type_desc.owner = rt_ref;
        type_desc.value = bool_val;
        type_desc.service = static_cast<Index>(Service::RuntimeTypeIsTypeDesc);
        view.uses_.emplace(0x0fu, Use{ir::ManagedOp::Call, 0x0600816du, type_desc});

        ir::ManagedBinding cor_elem;
        cor_elem.symbol = get_cor;
        cor_elem.owner = rt_ref;
        cor_elem.value = i32_val;
        cor_elem.service = static_cast<Index>(Service::RuntimeTypeCorElementType);
        view.uses_.emplace(0x18u, Use{ir::ManagedOp::Call, 0x06008172u, cor_elem});

        ir::ManagedBinding get_native_h;
        get_native_h.symbol = native_h;
        get_native_h.owner = view.runtime_type_;
        get_native_h.value = view.runtime_type_;
        get_native_h.service = static_cast<Index>(Service::RuntimeTypeNativeHandle);
        view.uses_.emplace(0x33u, Use{ir::ManagedOp::CallVirt, 0x0600084eu, get_native_h});
        view.uses_.emplace(0x41u, Use{ir::ManagedOp::CallVirt, 0x0600084eu, get_native_h});

        ir::ManagedBinding gvar_decl;
        gvar_decl.symbol = gvar_h;
        gvar_decl.parameters = {view.runtime_type_};
        gvar_decl.value = nint_val;
        gvar_decl.service = static_cast<Index>(Service::RuntimeTypeDeclaringTypeId);
        view.uses_.emplace(0x38u, Use{ir::ManagedOp::Call, 0x0600074du, gvar_decl});

        ir::ManagedBinding type_decl;
        type_decl.symbol = decl_h;
        type_decl.parameters = {view.runtime_type_};
        type_decl.value = nint_val;
        type_decl.service = static_cast<Index>(Service::RuntimeTypeDeclaringTypeId);
        view.uses_.emplace(0x46u, Use{ir::ManagedOp::Call, 0x0600074eu, type_decl});

        ir::ManagedBinding from_decl;
        from_decl.symbol = from_h;
        from_decl.parameters = {nint_val};
        from_decl.value = view.runtime_type_;
        from_decl.service = static_cast<Index>(Service::RuntimeTypeFromDeclaringId);
        view.uses_.emplace(0x57u, Use{ir::ManagedOp::Call, 0x060006fau, from_decl});
        return view;
    }
    if (matches_is_instance_of_type_body(table, caller)) {
        const auto id = verified_identity(table, layouts);
        const auto& method = table.method(caller);
        const auto native_h = table.bind_method(caller, 0x0600084eu);
        const auto to_ptr = table.bind_method(caller, 0x06001846u);
        const auto is_inst = table.bind_method(caller, 0x06008092u);
        const auto bool_type = table.primitive(0x02);
        const auto obj_type = table.primitive(0x1c);
        const auto nint_type = table.primitive(0x18);
        if (method.owner != id.runtime || method.result != bool_type ||
            method.parameters.size() != 1 || method.parameters.front() != obj_type ||
            table.method(native_h).owner != id.runtime || table.method(native_h).result != nint_type ||
            table.method(to_ptr).owner != nint_type ||
            table.method(is_inst).result != obj_type ||
            table.method(is_inst).parameters.size() != 2 ||
            table.method(is_inst).parameters[1] != obj_type) {
            throw Failure{Error::Unsupported, "Inconsistent RuntimeType::IsInstanceOfType declarations"};
        }
        view.kind_ = Kind::IsInstanceOfType;
        view.runtime_type_ = {ir::Kind::Ref, id.runtime};
        const ir::ValueType rt_ref{ir::Kind::ByRef, id.runtime};
        const ir::ValueType obj_val{ir::Kind::Ref, obj_type};
        view.locals_.emplace(0u, view.runtime_type_);

        ir::ManagedBinding get_native;
        get_native.symbol = native_h;
        get_native.owner = view.runtime_type_;
        get_native.value = view.runtime_type_;
        get_native.service = static_cast<Index>(Service::RuntimeTypeNativeHandle);
        view.uses_.emplace(0x01u, Use{ir::ManagedOp::Call, 0x0600084eu, get_native});

        ir::ManagedBinding ptr_view;
        ptr_view.symbol = to_ptr;
        ptr_view.owner = rt_ref;
        ptr_view.value = view.runtime_type_;
        ptr_view.service = static_cast<Index>(Service::RuntimeTypeHandlePointerView);
        view.uses_.emplace(0x09u, Use{ir::ManagedOp::Call, 0x06001846u, ptr_view});

        ir::ManagedBinding cast_any;
        cast_any.symbol = is_inst;
        cast_any.parameters = {view.runtime_type_, obj_val};
        cast_any.value = obj_val;
        cast_any.service = static_cast<Index>(Service::RuntimeTypeIsInstanceOf);
        view.uses_.emplace(0x0fu, Use{ir::ManagedOp::Call, 0x06008092u, cast_any});
        return view;
    }
    if (matches_get_object_value_body(table, caller)) {
        const auto& method = table.method(caller);
        const auto get_mt = table.bind_method(caller, 0x0600811bu);
        const auto is_vt = table.bind_method(caller, 0x0600814cu);
        const auto is_prim = table.bind_method(caller, 0x0600814fu);
        const auto obj_type = table.primitive(0x1c);
        const auto bool_type = table.primitive(0x02);
        if (method.result != obj_type || method.parameters.size() != 1 ||
            method.parameters.front() != obj_type ||
            table.method(get_mt).parameters.size() != 1 ||
            table.method(get_mt).parameters.front() != obj_type ||
            table.method(is_vt).result != bool_type ||
            table.method(is_prim).result != bool_type) {
            throw Failure{Error::Unsupported, "Inconsistent RuntimeHelpers::GetObjectValue declarations"};
        }
        view.kind_ = Kind::GetObjectValue;
        const ir::ValueType obj_val{ir::Kind::Ref, obj_type};
        const ir::ValueType bool_val{ir::Kind::I32, bool_type};
        view.locals_.emplace(0u, obj_val);

        ir::ManagedBinding mt_view;
        mt_view.symbol = get_mt;
        mt_view.parameters = {obj_val};
        mt_view.value = obj_val;
        mt_view.service = static_cast<Index>(Service::ObjectTableView);
        view.uses_.emplace(0x06u, Use{ir::ManagedOp::Call, 0x0600811bu, mt_view});

        ir::ManagedBinding vt_b;
        vt_b.symbol = is_vt;
        vt_b.owner = obj_val;
        vt_b.value = bool_val;
        vt_b.service = static_cast<Index>(Service::ObjectIsValueType);
        view.uses_.emplace(0x0du, Use{ir::ManagedOp::Call, 0x0600814cu, vt_b});

        ir::ManagedBinding prim_b;
        prim_b.symbol = is_prim;
        prim_b.owner = obj_val;
        prim_b.value = bool_val;
        prim_b.service = static_cast<Index>(Service::ObjectIsPrimitive);
        view.uses_.emplace(0x15u, Use{ir::ManagedOp::Call, 0x0600814fu, prim_b});
        return view;
    }
    if (matches_runtime_helpers_equals_body(table, caller)) {
        const auto& method = table.method(caller);
        const auto get_mt = table.bind_method(caller, 0x0600811bu);
        const auto is_vt = table.bind_method(caller, 0x0600814cu);
        const auto content_eq = table.bind_method(caller, 0x0600810au);
        const auto obj_type = table.primitive(0x1c);
        const auto bool_type = table.primitive(0x02);
        const auto i32_type = table.primitive(0x08);
        if (method.result != bool_type || method.parameters.size() != 2 ||
            method.parameters[0] != obj_type || method.parameters[1] != obj_type ||
            table.method(get_mt).parameters.size() != 1 ||
            table.method(get_mt).parameters.front() != obj_type ||
            table.method(is_vt).result != bool_type ||
            table.method(content_eq).result != bool_type ||
            table.method(content_eq).parameters.size() != 2 ||
            table.method(content_eq).parameters[0] != obj_type ||
            table.method(content_eq).parameters[1] != obj_type) {
            throw Failure{Error::Unsupported, "Inconsistent RuntimeHelpers::Equals declarations"};
        }
        view.kind_ = Kind::RuntimeHelpersEquals;
        const ir::ValueType obj_val{ir::Kind::Ref, obj_type};
        const ir::ValueType bool_val{ir::Kind::I32, bool_type};
        const ir::ValueType i32_val{ir::Kind::I32, i32_type};
        view.locals_.emplace(0u, i32_val);

        ir::ManagedBinding obj_tid;
        obj_tid.symbol = get_mt;
        obj_tid.parameters = {obj_val};
        obj_tid.value = i32_val;
        obj_tid.service = static_cast<Index>(Service::ObjectTypeId);
        view.uses_.emplace(0x0fu, Use{ir::ManagedOp::Call, 0x0600811bu, obj_tid});
        view.uses_.emplace(0x21u, Use{ir::ManagedOp::Call, 0x0600811bu, obj_tid});

        ir::ManagedBinding vt_b;
        vt_b.symbol = is_vt;
        vt_b.parameters = {i32_val};
        vt_b.value = bool_val;
        vt_b.service = static_cast<Index>(Service::TypeIdIsValueType);
        view.uses_.emplace(0x16u, Use{ir::ManagedOp::Call, 0x0600814cu, vt_b});

        ir::ManagedBinding eq_b;
        eq_b.symbol = content_eq;
        eq_b.parameters = {obj_val, obj_val};
        eq_b.value = bool_val;
        eq_b.service = static_cast<Index>(Service::RuntimeHelpersContentEquals);
        view.uses_.emplace(0x2cu, Use{ir::ManagedOp::Call, 0x0600810au, eq_b});
        return view;
    }
    return view;
}

std::optional<ir::ValueType> RuntimeTypeView::local(Index index) const {
    const auto it = locals_.find(index);
    if (it == locals_.end()) return std::nullopt;
    return it->second;
}

std::optional<ir::ManagedBinding> RuntimeTypeView::binding(ir::ManagedOp op, Index token, Index offset) const {
    const auto it = uses_.find(offset);
    if (it == uses_.end()) return std::nullopt;
    if (it->second.op != op || it->second.token != token) {
        throw Failure{Error::Unsupported, "Unexpected runtime type projection site", unknown_offset, offset};
    }
    return it->second.binding;
}

std::optional<types::TypeId> RuntimeTypeView::constrained(Index token, Index offset) const {
    const auto it = constrained_.find(offset);
    if (it == constrained_.end()) return std::nullopt;
    if (it->second.first != token) {
        throw Failure{Error::Unsupported, "Unexpected runtime type constrained site", unknown_offset, offset};
    }
    return it->second.second;
}

void RuntimeTypeView::lower(ir::CheckedMethod& method) const {
    if (kind_ == Kind::None) return;
    if (kind_ == Kind::AllocateNewArray) {
        for (const auto& site : method.sites) {
            const auto found = uses_.find(site.il_offset);
            if (found == uses_.end()) continue;
            const auto& use = found->second;
            if (site.op != use.op || !(site.result == use.binding.value) || !(site.binding == use.binding)) {
                throw Failure{Error::Unsupported, "Invalid GC::AllocateNewArray lowering",
                              unknown_offset, site.il_offset};
            }
        }
        return;
    }
    if (kind_ == Kind::Cache) {
        for (auto& site : method.sites) {
            const auto found = uses_.find(site.il_offset);
            if (found == uses_.end()) continue;
            const auto& use = found->second;
            if (site.op != use.op || !(site.result == use.binding.value) || !(site.binding == use.binding)) {
                throw Failure{Error::Unsupported, "Invalid RuntimeType::get_Cache lowering", unknown_offset, site.il_offset};
            }
            if (site.op == ir::ManagedOp::LoadField) {
                if (site.count != 1 || !(site.binding.owner == runtime_type_)) {
                    throw Failure{Error::Unsupported, "Invalid RuntimeType::get_Cache field lowering", unknown_offset, site.il_offset};
                }
                site.op = ir::ManagedOp::Call;
                site.binding.owner = {};
                site.binding.receiver_type = 0;
                site.binding.parameters = {runtime_type_};
            }
        }
        return;
    }
    if (kind_ == Kind::IsActualEnum || kind_ == Kind::IsActualInterface ||
        kind_ == Kind::ArrayValueOfElementType || kind_ == Kind::CorElementType ||
        kind_ == Kind::EnumCorElementType || kind_ == Kind::EnumUnderlyingType ||
        kind_ == Kind::IsEnum || kind_ == Kind::IsGenericType ||
        kind_ == Kind::IsGenericTypeDefinition || kind_ == Kind::GetFullName ||
        kind_ == Kind::GetNamespace || kind_ == Kind::GetAttributes ||
        kind_ == Kind::IsValueType || kind_ == Kind::IsGenericParameter ||
        kind_ == Kind::CanCastTo || kind_ == Kind::IsConstructedGenericType ||
        kind_ == Kind::IsByRefLike || kind_ == Kind::GetBaseType ||
        kind_ == Kind::GetParentType || kind_ == Kind::IsUnmanagedFunctionPointer ||
        kind_ == Kind::GetElementType || kind_ == Kind::GetDeclaringType ||
        kind_ == Kind::IsInstanceOfType || kind_ == Kind::GetObjectValue ||
        kind_ == Kind::RuntimeHelpersEquals) {
        for (auto& site : method.sites) {
            const auto found = uses_.find(site.il_offset);
            if (found == uses_.end()) continue;
            const auto& use = found->second;
            auto expected_bind = use.binding;
            const auto con = constrained_.find(site.il_offset);
            if (con != constrained_.end()) {
                expected_bind.constrained_type = con->second.second;
                expected_bind.receiver_type = con->second.second;
            } else if (use.op == ir::ManagedOp::CallVirt) {
                if (kind_ == Kind::GetNamespace) {
                    const bool rt_recv = site.il_offset == 0x0eu || site.il_offset == 0x33u ||
                                         site.il_offset == 0x3bu;
                    expected_bind.receiver_type = rt_recv ? runtime_type_.type : type_val_.type;
                } else {
                    expected_bind.receiver_type = runtime_type_.type;
                }
            }
            if (site.op != use.op || !(site.result == use.binding.value) || !(site.binding == expected_bind)) {
                throw Failure{Error::Unsupported, "Invalid runtime type query lowering",
                              unknown_offset, site.il_offset};
            }
            if (con != constrained_.end()) {
                if (site.count != 1u || !site.binding.parameters.empty()) {
                    throw Failure{Error::Unsupported, "Invalid constrained runtime type lowering",
                                  unknown_offset, site.il_offset};
                }
                site.op = ir::ManagedOp::Call;
                site.binding.parameters = {string_ref_};
                site.binding.owner = {};
                site.binding.receiver_type = 0;
                site.binding.constrained_type = 0;
            } else if (site.binding.owner.kind != ir::Kind::Void) {
                if (site.count != 1u + static_cast<Index>(site.binding.parameters.size())) {
                    throw Failure{Error::Unsupported, "Invalid runtime type query receiver lowering",
                                  unknown_offset, site.il_offset};
                }
                site.op = ir::ManagedOp::Call;
                std::vector<ir::ValueType> params;
                params.reserve(1u + site.binding.parameters.size());
                params.push_back(site.binding.owner);
                params.insert(params.end(), site.binding.parameters.begin(), site.binding.parameters.end());
                site.binding.parameters = std::move(params);
                site.binding.owner = {};
                site.binding.receiver_type = 0;
            }
        }
        return;
    }
    for (auto& site : method.sites) {
        for (auto& root : site.roots) {
            if (root.value == qcall_handle_) root.value = handle_ref_;
            else if (root.value == string_handle_) root.value = string_ref_;
        }
        const auto found = uses_.find(site.il_offset);
        if (found == uses_.end()) continue;
        const auto& use = found->second;
        if (site.op != use.op || !(site.result == use.binding.value) || !(site.binding == use.binding)) {
            throw Failure{Error::Unsupported, "Invalid ConstructName lowering", unknown_offset, site.il_offset};
        }
        const auto op = static_cast<Service>(site.binding.service);
        if (op == Service::TypeHandleBorrow || op == Service::AssemblyHandleBorrow ||
            op == Service::StringSlotBorrow || op == Service::RuntimeTypeRefBorrow) {
            const auto target = op == Service::StringSlotBorrow ? string_ref_ : handle_ref_;
            site.op = ir::ManagedOp::Call;
            site.result = target;
            site.binding.owner = {};
            site.binding.constructor = false;
            site.binding.value = target;
            site.binding.parameters = {target};
        } else if (op == Service::RuntimeTypeHandleChecked || op == Service::RuntimeTypeHandleToType) {
            site.binding.owner = {};
            site.binding.parameters = {handle_ref_};
        } else if (op == Service::RuntimeTypeIsEquivalentTo) {
            site.binding.parameters[0] = handle_ref_;
            site.binding.parameters[1] = handle_ref_;
        } else if (op == Service::RuntimeTypeGetInstantiation ||
                   op == Service::RuntimeTypeIsVisible) {
            site.binding.parameters[0] = handle_ref_;
        } else if (op == Service::ConstructTypeName) {
            site.binding.parameters[0] = handle_ref_;
            site.binding.parameters[2] = string_ref_;
        } else if (op == Service::AssemblyFullName) {
            site.binding.parameters[0] = handle_ref_;
            site.binding.parameters[1] = string_ref_;
        } else if (op == Service::ExceptionNativeMessage) {
            site.binding.parameters[1] = string_ref_;
        }
    }
}

ir::Fact RuntimeTypeView::fold(const types::InstantiationTable& table, types::MethodId caller,
                               const ir::ManagedBinding& binding, Index count,
                               const ir::Fact* args) {
    const auto op = static_cast<Service>(binding.service);
    if (count == 1 && binding.symbol && is_cache_service(op) && matches_get_cache_body(table, caller)) {
        const auto& method = table.method(caller);
        if (op == Service::RuntimeTypeCachePresent &&
            binding.owner == ir::ValueType{ir::Kind::Ref, method.owner} &&
            binding.parameters.empty() && binding.value.kind == ir::Kind::NativeInt) {
            return {ir::FactKind::NativeUInt32, 1};
        }
        if (op == Service::RuntimeTypeCacheResolve &&
            binding.owner.kind == ir::Kind::Void && binding.parameters.size() == 1 &&
            binding.parameters.front() == ir::ValueType{ir::Kind::Ref, method.owner} &&
            binding.value.kind == ir::Kind::Ref) {
            return {ir::FactKind::NonNull, 0, 0, method.result};
        }
        return {};
    }
    if (count == 1 && binding.symbol && op == Service::RuntimeTypeIsGenericVariable &&
        (matches_get_base_type_body(table, caller) || matches_is_generic_parameter_body(table, caller))) {
        const auto& method = table.method(caller);
        if (binding.owner.kind == ir::Kind::Void && binding.parameters.size() == 1 &&
            binding.parameters.front() == ir::ValueType{ir::Kind::Ref, method.owner} &&
            binding.value.kind == ir::Kind::I32) {
            return {ir::FactKind::I32, 0u};
        }
        return {};
    }
    if (!binding.service && binding.symbol && !binding.constrained_type &&
        binding.transfer == ir::CallTransfer::Normal && count == 1 && args) {
        const auto target = binding.symbol;
        const auto core = table.scope().core_library();
        const auto rt_id = core ? table.scope().find_type(*core, "System", "RuntimeType") : types::Definition{};
        const auto is_rt_fact = [&](const ir::Fact& f) {
            if (f.kind == ir::FactKind::Type || f.kind == ir::FactKind::MaybeType) return true;
            return (f.kind == ir::FactKind::NonNull || f.kind == ir::FactKind::MaybeReference) &&
                   f.object_type && core && table.type(f.object_type).element == 0u &&
                   table.type(f.object_type).definition == rt_id;
        };
        if (is_rt_fact(args[0])) {
            const bool inst_call = binding.owner.kind == ir::Kind::Ref && binding.parameters.empty();
            const bool stat_call = binding.owner.kind == ir::Kind::Void && binding.parameters.size() == 1;
            if (inst_call && (matches_is_generic_parameter_body(table, target) ||
                              matches_type_virtual_bool_getter(table, target, 0x06000a98u, "get_IsGenericParameter"))) {
                const bool gvar = args[0].kind == ir::FactKind::Type && args[0].bits != 0 &&
                                  runtime_type_is_generic_variable(table, args[0].bits);
                return {ir::FactKind::I32, gvar ? 1u : 0u};
            }
            if (inst_call && matches_runtime_type_underlying_system_type(table, target)) {
                if (args[0].kind == ir::FactKind::Type && args[0].bits != 0) {
                    return args[0];
                }
                const auto owner_t = binding.owner.type;
                const auto rt_type = (owner_t && core && table.type(owner_t).definition == rt_id)
                    ? owner_t
                    : (args[0].object_type ? args[0].object_type : 0u);
                if (rt_type) {
                    return {ir::FactKind::NonNull, 0, 0, rt_type};
                }
                return {ir::FactKind::Type, 0u};
            }
            if (inst_call && matches_type_get_root_element_type(table, target)) {
                if (args[0].kind == ir::FactKind::Type && args[0].bits != 0) {
                    try {
                        return {ir::FactKind::Type, runtime_type_root_element(table, args[0].bits)};
                    } catch (const Failure& failure) {
                        if (failure.code == Error::LimitExceeded || failure.code == Error::InternalError) {
                            throw;
                        }
                        return {ir::FactKind::Type, 0u};
                    }
                }
                if (args[0].object_type) {
                    return {ir::FactKind::NonNull, 0, 0, args[0].object_type};
                }
                return {ir::FactKind::Type, 0u};
            }
            if ((inst_call || stat_call) && matches_runtime_type_maybe_type_query(table, target)) {
                return {ir::FactKind::MaybeType};
            }
        }
    }
    if (!binding.service && binding.symbol && !binding.constrained_type &&
        binding.transfer == ir::CallTransfer::Normal && count == 1 && args &&
        args[0].kind == ir::FactKind::Type && args[0].bits != 0) {
        const auto target = binding.symbol;
        const auto rep = args[0].bits;
        if (binding.owner.kind == ir::Kind::Ref && binding.parameters.empty()) {
            if (matches_is_actual_enum_body(table, target)) {
                const bool is_enum = !runtime_type_is_type_desc(table, rep) &&
                                     runtime_type_parent_is_enum(table, rep);
                return {ir::FactKind::I32, is_enum ? 1u : 0u};
            }
            if (matches_is_actual_interface_body(table, target)) {
                const bool is_iface = !runtime_type_is_type_desc(table, rep) &&
                                      runtime_type_is_interface(table, rep);
                return {ir::FactKind::I32, is_iface ? 1u : 0u};
            }
            if (matches_is_enum_body(table, target) || matches_type_is_enum_body(table, target)) {
                if (!runtime_type_is_type_desc(table, rep)) {
                    return {ir::FactKind::I32, runtime_type_parent_is_enum(table, rep) ? 1u : 0u};
                }
                return {};
            }
            if (matches_is_value_type_body(table, target)) {
                if (!runtime_type_is_type_desc(table, rep)) {
                    return {ir::FactKind::I32, runtime_type_is_value_type(table, rep) ? 1u : 0u};
                }
                return {};
            }
            if (matches_get_attributes_body(table, target)) {
                try {
                    return {ir::FactKind::I32, runtime_type_attributes(table, rep)};
                } catch (const Failure& failure) {
                    if (failure.code == Error::LimitExceeded || failure.code == Error::InternalError) {
                        throw;
                    }
                    return {};
                }
            }
            if (matches_runtime_type_is_generic_type_body(table, target) ||
                matches_type_virtual_bool_getter(table, target, 0x06000a9bu, "get_IsGenericType")) {
                return {ir::FactKind::I32, runtime_type_has_instantiation(table, rep) ? 1u : 0u};
            }
            if (matches_runtime_type_is_generic_type_definition_body(table, target) ||
                matches_type_virtual_bool_getter(table, target, 0x06000a9cu, "get_IsGenericTypeDefinition")) {
                return {ir::FactKind::I32, runtime_type_is_generic_type_definition(table, rep) ? 1u : 0u};
            }
            if (matches_is_constructed_generic_body(table, target) ||
                matches_type_virtual_bool_getter(table, target, 0x06000a97u, "get_IsConstructedGenericType")) {
                const bool cgt = !runtime_type_is_type_desc(table, rep) &&
                                 runtime_type_is_constructed_generic_type(table, rep);
                return {ir::FactKind::I32, cgt ? 1u : 0u};
            }
            if (matches_is_byref_like_body(table, target)) {
                const bool brl = !runtime_type_is_type_desc(table, rep) &&
                                 runtime_type_is_byref_like(table, rep);
                return {ir::FactKind::I32, brl ? 1u : 0u};
            }
            if (matches_is_unmanaged_fnptr_body(table, target)) {
                return {ir::FactKind::I32, runtime_type_is_unmanaged_function_pointer(table, rep) ? 1u : 0u};
            }
            if (matches_runtime_type_is_function_pointer_body(table, target) ||
                matches_type_virtual_bool_getter(table, target, 0x06000aa0u, "get_IsFunctionPointer")) {
                return {ir::FactKind::I32, runtime_type_is_function_pointer(table, rep) ? 1u : 0u};
            }
            if (matches_cor_element_type_body(table, target)) {
                try {
                    return {ir::FactKind::I32, runtime_type_cor_element_type(table, rep)};
                } catch (const Failure& failure) {
                    if (failure.code == Error::LimitExceeded || failure.code == Error::InternalError) {
                        throw;
                    }
                    return {};
                }
            }
        } else if (binding.owner.kind == ir::Kind::Void && binding.parameters.size() == 1) {
            if (matches_runtime_type_is_full_name_roundtrip_body(table, target)) {
                return {ir::FactKind::I32,
                        runtime_type_is_full_name_roundtrip_compatible(table, rep) ? 1u : 0u};
            }
            if (matches_enum_cor_element_body(table, target)) {
                if (!runtime_type_is_type_desc(table, rep)) {
                    try {
                        return {ir::FactKind::I32, runtime_type_primitive_cor_element_type(table, rep)};
                    } catch (const Failure& failure) {
                        if (failure.code == Error::LimitExceeded || failure.code == Error::InternalError) {
                            throw;
                        }
                        return {};
                    }
                }
                return {};
            }
        }
    }
    return {};
}

types::TypeId prepare_type_handle(types::InstantiationTable& table, types::LayoutTable& layouts,
                                  ir::ValueType result) {
    const auto identity = verified_identity(table, layouts);
    if (!(result == ir::ValueType{ir::Kind::Value, identity.handle})) {
        throw Failure{Error::Unsupported, "Expected the authenticated RuntimeTypeHandle"};
    }
    return identity.handle;
}

void prepare_type_identity(types::InstantiationTable& table, types::LayoutTable& layouts) {
    (void)verified_identity(table, layouts);
}

bcl::RuntimeTypeCacheIdentity prepare_type_cache_identity(types::InstantiationTable& table,
                                                          types::LayoutTable& layouts) {
    (void)verified_identity(table, layouts);
    const auto identity = bcl::CoreBootstrap::runtime_type_cache_identity(table);
    const auto& cache = layouts.object_data(identity.cache);
    const auto word = cache.target().pointer_bytes;
    const auto contains = [&](Index at) {
        const auto& refs = cache.reference_offsets();
        return std::find(refs.begin(), refs.end(), at) != refs.end();
    };
    const std::array<Index, 5> ref_offsets{
        layouts.field_offset(identity.runtime_type),
        layouts.field_offset(identity.name),
        layouts.field_offset(identity.full_name),
        layouts.field_offset(identity.to_string),
        layouts.field_offset(identity.name_space)
    };
    const auto global_off = layouts.field_offset(identity.is_global);
    if (word != 8 || cache.target().align64_bytes != 8 || cache.alignment_bytes() != word ||
        global_off >= cache.size_bytes() || contains(global_off)) {
        throw Failure{Error::Unsupported, "Unsupported authenticated RuntimeTypeCache layout"};
    }
    for (std::size_t i = 0; i < ref_offsets.size(); ++i) {
        if (ref_offsets[i] + word > cache.size_bytes() || !contains(ref_offsets[i])) {
            throw Failure{Error::Unsupported, "Unsupported authenticated RuntimeTypeCache layout"};
        }
        for (std::size_t j = i + 1; j < ref_offsets.size(); ++j) {
            if (ref_offsets[i] == ref_offsets[j]) {
                throw Failure{Error::Unsupported, "Unsupported authenticated RuntimeTypeCache layout"};
            }
        }
    }
    return identity;
}

std::vector<std::uint16_t> format_runtime_type_name(const types::InstantiationTable& table,
                                                    types::TypeId represented,
                                                    std::uint32_t format_flags) {
    if (format_flags != 0u && format_flags != 1u && format_flags != 3u) {
        throw Failure{Error::Unsupported, "Unsupported type name format flags"};
    }
    std::vector<std::uint16_t> units;
    format_type_recursive(table, represented, format_flags, 0, units);
    return units;
}

std::optional<std::vector<std::uint16_t>> format_runtime_type_namespace(
    const types::InstantiationTable& table, types::TypeId represented) {
    const auto root = runtime_type_root_element(table, represented);
    const auto& type = table.type(root);
    if (type.element == 0x1bu || type.element == 0x13u || type.element == 0x1eu) {
        return std::nullopt;
    }
    if (!type.definition.token) {
        if (primitive_short_name(type.element).empty()) {
            throw Failure{Error::Unsupported, "Unsupported unnamed runtime type"};
        }
        std::vector<std::uint16_t> sys;
        append_utf16(sys, "System");
        return sys;
    }
    const auto& scope = table.scope();
    const auto image = type.definition.image;
    const auto& tables = scope.image(image).tables();
    Index outer = type.definition.token;
    for (Index depth = 0; ; ++depth) {
        if (depth >= max_type_name_depth) {
            throw Failure{Error::LimitExceeded, "Nested type chain limit exceeded"};
        }
        const Index enc = scope.enclosing({image, outer});
        if (!enc) break;
        outer = enc;
    }
    const auto ns = tables.string(tables.column(outer, 2));
    if (ns.empty()) {
        return std::nullopt;
    }
    std::vector<std::uint16_t> out;
    append_utf16(out, ns);
    return out;
}

namespace {

std::uint32_t read_u32_le(const std::uint8_t* p) noexcept {
    return std::uint32_t{p[0]} | (std::uint32_t{p[1]} << 8) |
           (std::uint32_t{p[2]} << 16) | (std::uint32_t{p[3]} << 24);
}

std::uint32_t rotl32(std::uint32_t value, unsigned bits) noexcept {
    return (value << bits) | (value >> (32u - bits));
}

std::array<std::uint8_t, 20> sha1_digest(Bytes data) noexcept {
    std::uint32_t h[5] = {
        0x67452301u, 0xefcdab89u, 0x98badcfeu, 0x10325476u, 0xc3d2e1f0u
    };
    const auto compress = [&](const std::uint8_t block[64]) {
        std::uint32_t w[80];
        for (int i = 0; i < 16; ++i) {
            w[i] = (std::uint32_t{block[i * 4]} << 24) |
                   (std::uint32_t{block[i * 4 + 1]} << 16) |
                   (std::uint32_t{block[i * 4 + 2]} << 8) |
                   std::uint32_t{block[i * 4 + 3]};
        }
        for (int i = 16; i < 80; ++i) {
            w[i] = rotl32(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        }
        std::uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; ++i) {
            std::uint32_t f = 0, k = 0;
            if (i < 20) {
                f = (b & c) | ((~b) & d);
                k = 0x5a827999u;
            } else if (i < 40) {
                f = b ^ c ^ d;
                k = 0x6ed9eba1u;
            } else if (i < 60) {
                f = (b & c) | (b & d) | (c & d);
                k = 0x8f1bbcdcu;
            } else {
                f = b ^ c ^ d;
                k = 0xca62c1d6u;
            }
            const std::uint32_t temp = rotl32(a, 5) + f + e + k + w[i];
            e = d;
            d = c;
            c = rotl32(b, 30);
            b = a;
            a = temp;
        }
        h[0] += a;
        h[1] += b;
        h[2] += c;
        h[3] += d;
        h[4] += e;
    };

    std::size_t pos = 0;
    while (data.size - pos >= 64u) {
        compress(data.data + pos);
        pos += 64u;
    }
    std::uint8_t tail[64]{};
    const std::size_t rem = data.size - pos;
    for (std::size_t i = 0; i < rem; ++i) {
        tail[i] = data.data[pos + i];
    }
    tail[rem] = 0x80u;
    if (rem >= 56u) {
        compress(tail);
        std::fill(std::begin(tail), std::end(tail), std::uint8_t{0});
    }
    const std::uint64_t bit_len = std::uint64_t{data.size} * 8u;
    for (int i = 0; i < 8; ++i) {
        tail[56 + i] = static_cast<std::uint8_t>((bit_len >> ((7 - i) * 8)) & 0xffu);
    }
    compress(tail);

    std::array<std::uint8_t, 20> digest{};
    for (int i = 0; i < 5; ++i) {
        digest[i * 4] = static_cast<std::uint8_t>((h[i] >> 24) & 0xffu);
        digest[i * 4 + 1] = static_cast<std::uint8_t>((h[i] >> 16) & 0xffu);
        digest[i * 4 + 2] = static_cast<std::uint8_t>((h[i] >> 8) & 0xffu);
        digest[i * 4 + 3] = static_cast<std::uint8_t>(h[i] & 0xffu);
    }
    return digest;
}

bool valid_strong_name_public_key(Bytes key) noexcept {
    if (exact_bytes(key, {0, 0, 0, 0, 0, 0, 0, 0, 4, 0, 0, 0, 0, 0, 0, 0})) {
        return true;
    }
    if (key.size < 32u) return false;
    const std::uint32_t sig_alg = read_u32_le(key.data);
    const std::uint32_t hash_alg = read_u32_le(key.data + 4);
    const std::uint32_t cb_key = read_u32_le(key.data + 8);
    if ((sig_alg != 0u && sig_alg != 0x00002400u) ||
        (hash_alg != 0u && (hash_alg & 0xe000u) != 0x8000u) ||
        cb_key != key.size - 12u) {
        return false;
    }
    const std::uint8_t b_type = key.data[12];
    const std::uint8_t b_ver = key.data[13];
    const std::uint32_t reserved = std::uint32_t{key.data[14]} | (std::uint32_t{key.data[15]} << 8);
    const std::uint32_t key_alg = read_u32_le(key.data + 16);
    const std::uint32_t magic = read_u32_le(key.data + 20);
    const std::uint32_t bitlen = read_u32_le(key.data + 24);
    return b_type == 0x06u && b_ver == 0x02u && reserved == 0u &&
           (key_alg == 0x00002400u || key_alg == 0x0000a400u) &&
           magic == 0x31415352u && bitlen >= 384u && bitlen <= 16384u &&
           (bitlen % 8u) == 0u && 20u + (bitlen / 8u) == cb_key;
}

void push_name_unit(std::vector<std::uint16_t>& out, std::uint16_t unit) {
    if (out.size() >= max_type_name_units) {
        throw Failure{Error::LimitExceeded, "Formatted assembly name exceeds limit"};
    }
    out.push_back(unit);
}

void append_uint_decimal(std::vector<std::uint16_t>& out, std::uint32_t value) {
    char digits[16];
    std::size_t n = 0;
    do {
        digits[n++] = static_cast<char>('0' + (value % 10u));
        value /= 10u;
    } while (value != 0u);
    while (n--) {
        push_name_unit(out, static_cast<std::uint16_t>(digits[n]));
    }
}

void append_escaped_assembly_component(std::vector<std::uint16_t>& out, std::string_view utf8) {
    std::vector<std::uint16_t> raw;
    append_utf16(raw, utf8);
    for (std::uint16_t u : raw) {
        if (u == 0u) {
            throw Failure{Error::BadImage, "Embedded NUL in assembly identity"};
        }
    }
    const auto is_ws = [](std::uint16_t u) noexcept {
        return u == ' ' || u == '\t' || u == '\r' || u == '\n';
    };
    std::uint16_t quote = 0u;
    if (!raw.empty() && (is_ws(raw.front()) || is_ws(raw.back()))) {
        quote = '"';
    } else {
        for (std::uint16_t u : raw) {
            if (u == '"') {
                quote = '\'';
                break;
            }
            if (u == '\'') {
                quote = '"';
                break;
            }
        }
    }
    if (quote) push_name_unit(out, quote);
    for (std::uint16_t u : raw) {
        switch (u) {
        case ',':
        case '=':
        case '\\':
            push_name_unit(out, '\\');
            push_name_unit(out, u);
            break;
        case '\t':
            push_name_unit(out, '\\');
            push_name_unit(out, 't');
            break;
        case '\r':
            push_name_unit(out, '\\');
            push_name_unit(out, 'r');
            break;
        case '\n':
            push_name_unit(out, '\\');
            push_name_unit(out, 'n');
            break;
        case '"':
            if (quote == '"') push_name_unit(out, '\\');
            push_name_unit(out, '"');
            break;
        case '\'':
            if (quote == '\'') push_name_unit(out, '\\');
            push_name_unit(out, '\'');
            break;
        default:
            push_name_unit(out, u);
            break;
        }
    }
    if (quote) push_name_unit(out, quote);
}

}  // namespace

std::vector<std::uint16_t> format_runtime_assembly_full_name(const types::InstantiationTable& table,
                                                             std::uint32_t image) {
    const auto& tables = table.scope().image(image).tables();
    constexpr Index assembly_row = 0x20000001u;
    const Index major = tables.column(assembly_row, 1);
    const Index minor = tables.column(assembly_row, 2);
    const Index build = tables.column(assembly_row, 3);
    const Index revision = tables.column(assembly_row, 4);
    const Index flags = tables.column(assembly_row, 5);
    const Bytes key = tables.blob(tables.column(assembly_row, 6));
    const std::string_view name = tables.string(tables.column(assembly_row, 7));
    const std::string_view culture = tables.string(tables.column(assembly_row, 8));
    if (name.empty()) {
        throw Failure{Error::BadImage, "Empty assembly name"};
    }
    if ((flags & 0x0e00u) != 0u) {
        throw Failure{Error::Unsupported, "Unsupported assembly content type"};
    }
    if (bool(flags & 1u) != bool(key.size)) {
        throw Failure{Error::BadImage, "Inconsistent assembly public key"};
    }
    std::vector<std::uint16_t> out;
    append_escaped_assembly_component(out, name);
    if (major != 0xffffu) {
        append_utf16(out, ", Version=");
        append_uint_decimal(out, major);
        push_name_unit(out, '.');
        append_uint_decimal(out, minor);
        push_name_unit(out, '.');
        append_uint_decimal(out, build);
        push_name_unit(out, '.');
        append_uint_decimal(out, revision);
    }
    append_utf16(out, ", Culture=");
    if (culture.empty()) {
        append_utf16(out, "neutral");
    } else {
        append_escaped_assembly_component(out, culture);
    }
    append_utf16(out, ", PublicKeyToken=");
    if (!key.size) {
        append_utf16(out, "null");
    } else {
        if (!valid_strong_name_public_key(key)) {
            throw Failure{Error::BadImage, "Invalid assembly public key"};
        }
        const auto digest = sha1_digest(key);
        constexpr char hex[] = "0123456789abcdef";
        for (int i = 0; i < 8; ++i) {
            const std::uint8_t byte = digest[19 - i];
            push_name_unit(out, static_cast<std::uint16_t>(hex[byte >> 4]));
            push_name_unit(out, static_cast<std::uint16_t>(hex[byte & 0x0fu]));
        }
    }
    if ((flags & 0x0100u) != 0u) {
        append_utf16(out, ", Retargetable=Yes");
    }
    return out;
}

std::vector<std::uint16_t> format_exception_native_message(std::uint32_t kind) {
    std::string_view text;
    switch (kind) {
    case 1u:
        text = "Thread was being aborted.";
        break;
    case 2u:
        text = "Thread was interrupted from a waiting state.";
        break;
    case 3u:
        text = "Insufficient memory to continue the execution of the program.";
        break;
    default:
        return {};
    }
    std::vector<std::uint16_t> out;
    append_utf16(out, text);
    return out;
}

types::TypeId runtime_type_root_element(const types::InstantiationTable& table,
                                        types::TypeId represented) {
    if (!represented) {
        throw Failure{Error::InternalError, "Missing represented runtime type"};
    }
    types::TypeId cur = represented;
    for (Index depth = 0; ; ++depth) {
        if (depth >= max_type_name_depth) {
            throw Failure{Error::LimitExceeded, "Runtime type element recursion limit exceeded"};
        }
        const auto& type = table.type(cur);
        if (type.element != 0x1du && type.element != 0x14u &&
            type.element != 0x0fu && type.element != 0x10u) {
            return cur;
        }
        if (type.arguments.size() != 1 || !type.arguments.front()) {
            throw Failure{Error::BadImage, "Malformed structural runtime type"};
        }
        cur = type.arguments.front();
    }
}

bool runtime_type_is_function_pointer(const types::InstantiationTable& table,
                                      types::TypeId represented) {
    if (!represented) {
        throw Failure{Error::InternalError, "Missing represented runtime type"};
    }
    return table.type(represented).element == 0x1bu;
}

bool runtime_type_has_instantiation(const types::InstantiationTable& table,
                                    types::TypeId represented) {
    if (!represented) {
        throw Failure{Error::InternalError, "Missing represented runtime type"};
    }
    if (runtime_type_is_type_desc(table, represented)) {
        return false;
    }
    const auto& type = table.type(represented);
    if (type.element == 0x1du || type.element == 0x14u) {
        return false;
    }
    return type.open_definition || !type.arguments.empty();
}

bool runtime_type_is_generic_type_definition(const types::InstantiationTable& table,
                                             types::TypeId represented) {
    if (!represented) {
        throw Failure{Error::InternalError, "Missing represented runtime type"};
    }
    if (runtime_type_is_type_desc(table, represented)) {
        return false;
    }
    const auto& type = table.type(represented);
    if (type.element == 0x1du || type.element == 0x14u) {
        return false;
    }
    return type.open_definition;
}

namespace {

bool contains_generic_params_recursive(const types::InstantiationTable& table,
                                       types::TypeId represented, Index depth) {
    if (depth > max_type_name_depth || !represented) {
        throw Failure{Error::LimitExceeded, "Runtime type generic parameter recursion limit exceeded"};
    }
    const auto& type = table.type(represented);
    if (type.element == 0x13u || type.element == 0x1eu || type.open_definition) {
        return true;
    }
    if (type.element == 0x1du || type.element == 0x14u ||
        type.element == 0x0fu || type.element == 0x10u) {
        if (type.arguments.size() != 1) {
            throw Failure{Error::BadImage, "Malformed structural runtime type"};
        }
        return contains_generic_params_recursive(table, type.arguments.front(), depth + 1);
    }
    for (const auto arg : type.arguments) {
        if (contains_generic_params_recursive(table, arg, depth + 1)) {
            return true;
        }
    }
    return false;
}

}  // namespace

bool runtime_type_contains_generic_parameters(const types::InstantiationTable& table,
                                              types::TypeId represented) {
    if (!represented) {
        throw Failure{Error::InternalError, "Missing represented runtime type"};
    }
    return contains_generic_params_recursive(table, represented, 0);
}

bool runtime_type_is_full_name_roundtrip_compatible(const types::InstantiationTable& table,
                                                    types::TypeId represented) {
    const auto root = runtime_type_root_element(table, represented);
    if (!runtime_type_is_generic_type_definition(table, root) &&
        runtime_type_contains_generic_parameters(table, root)) {
        return false;
    }
    return !runtime_type_is_function_pointer(table, root);
}

std::uint32_t runtime_type_outer_metadata_token(const types::InstantiationTable& table,
                                                types::TypeId represented) {
    const auto root = runtime_type_root_element(table, represented);
    const auto& type = table.type(root);
    if (!type.definition.token) {
        return 0;
    }
    const auto& scope = table.scope();
    const auto image = type.definition.image;
    Index outer = type.definition.token;
    for (Index depth = 0; ; ++depth) {
        if (depth >= max_type_name_depth) {
            throw Failure{Error::LimitExceeded, "Nested type chain limit exceeded"};
        }
        const Index enc = scope.enclosing({image, outer});
        if (!enc) return outer;
        outer = enc;
    }
}

bool matches_runtime_type_is_generic_type_body(const types::InstantiationTable& table,
                                               types::MethodId caller) {
    const auto& method = table.method(caller);
    const auto source = method.definition;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || source.image != *core || !scope.is_framework(*core) ||
        source.token != 0x06000888u || !method.arguments.empty() || !method.parameters.empty() ||
        (method.flags & 0x10u)) {
        return false;
    }
    const auto& image = scope.image(*core);
    const auto& rows = image.tables();
    if (!target_core_build(rows)) return false;
    const auto rt_tok = scope.find_type(*core, "System", "RuntimeType").token;
    const auto info = image.method(source.token);
    if (info.owner != rt_tok || info.name != "get_IsGenericType" ||
        info.flags != 0x08c6u || info.impl_flags != 0 || !info.rva ||
        !exact_bytes(info.signature, {0x20, 0x00, 0x02})) {
        return false;
    }
    const auto body = image.body(source.token);
    if (body.has_eh || body.max_stack != 2 || !body.local_signature ||
        !exact_bytes(rows.blob(rows.column(body.local_signature, 0)), {0x07, 0x01, 0x11, 0x9c, 0x4c}) ||
        !exact_bytes(body.il, {
            0x02, 0x28, 0x4d, 0x08, 0x00, 0x06, 0x0a, 0x12, 0x00, 0x28, 0x6d, 0x81, 0x00, 0x06,
            0x2d, 0x0e, 0x12, 0x00, 0x28, 0x6e, 0x81, 0x00, 0x06, 0x28, 0x52, 0x81, 0x00, 0x06,
            0x2b, 0x01, 0x16, 0x02, 0x28, 0xe0, 0x05, 0x00, 0x06, 0x2a
        })) {
        return false;
    }
    if (!matches_type_handle_primitives(scope, *core, image, rows, rt_tok)) return false;
    const auto mt_tok = scope.find_type(*core, "System.Runtime.CompilerServices", "MethodTable").token;
    const auto has_inst = image.method(0x06008152u);
    return has_inst.owner == mt_tok && has_inst.name == "get_HasInstantiation" &&
           has_inst.flags == 0x0886u && has_inst.impl_flags == 0 && has_inst.rva &&
           exact_bytes(has_inst.signature, {0x20, 0x00, 0x02}) &&
           exact_bytes(image.body(has_inst.token).il, {
               0x02, 0x7b, 0x07, 0x16, 0x00, 0x04, 0x20, 0x00, 0x00, 0x00, 0x80, 0x5f, 0x2d, 0x0d,
               0x02, 0x7b, 0x07, 0x16, 0x00, 0x04, 0x1f, 0x30, 0x5f, 0x16, 0xfe, 0x03, 0x2a, 0x16, 0x2a
           });
}

bool matches_runtime_type_is_generic_type_definition_body(const types::InstantiationTable& table,
                                                          types::MethodId caller) {
    const auto& method = table.method(caller);
    const auto source = method.definition;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || source.image != *core || !scope.is_framework(*core) ||
        source.token != 0x06000889u || !method.arguments.empty() || !method.parameters.empty() ||
        (method.flags & 0x10u)) {
        return false;
    }
    const auto& image = scope.image(*core);
    const auto& rows = image.tables();
    if (!target_core_build(rows)) return false;
    const auto rt_tok = scope.find_type(*core, "System", "RuntimeType").token;
    const auto info = image.method(source.token);
    if (info.owner != rt_tok || info.name != "get_IsGenericTypeDefinition" ||
        info.flags != 0x08c6u || info.impl_flags != 0 || !info.rva ||
        !exact_bytes(info.signature, {0x20, 0x00, 0x02})) {
        return false;
    }
    const auto body = image.body(source.token);
    if (body.has_eh || body.max_stack != 2 || !body.local_signature ||
        !exact_bytes(rows.blob(rows.column(body.local_signature, 0)), {0x07, 0x01, 0x11, 0x9c, 0x4c}) ||
        !exact_bytes(body.il, {
            0x02, 0x28, 0x4d, 0x08, 0x00, 0x06, 0x0a, 0x12, 0x00, 0x28, 0x6d, 0x81, 0x00, 0x06,
            0x2d, 0x0e, 0x12, 0x00, 0x28, 0x6e, 0x81, 0x00, 0x06, 0x28, 0x53, 0x81, 0x00, 0x06,
            0x2b, 0x01, 0x16, 0x02, 0x28, 0xe0, 0x05, 0x00, 0x06, 0x2a
        })) {
        return false;
    }
    if (!matches_type_handle_primitives(scope, *core, image, rows, rt_tok)) return false;
    const auto mt_tok = scope.find_type(*core, "System.Runtime.CompilerServices", "MethodTable").token;
    const auto is_def = image.method(0x06008153u);
    return is_def.owner == mt_tok && is_def.name == "get_IsGenericTypeDefinition" &&
           is_def.flags == 0x0886u && is_def.impl_flags == 0 && is_def.rva &&
           exact_bytes(is_def.signature, {0x20, 0x00, 0x02}) &&
           exact_bytes(image.body(is_def.token).il, {
               0x02, 0x7b, 0x07, 0x16, 0x00, 0x04, 0x20, 0x30, 0x00, 0x00, 0x80, 0x5f, 0x1f, 0x30,
               0xfe, 0x01, 0x2a
           });
}

bool matches_runtime_type_get_full_name_body(const types::InstantiationTable& table,
                                             types::MethodId caller) {
    const auto& method = table.method(caller);
    const auto source = method.definition;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || source.image != *core || !scope.is_framework(*core) ||
        source.token != 0x06000906u || !method.arguments.empty() || !method.parameters.empty() ||
        (method.flags & 0x10u)) {
        return false;
    }
    const auto& image = scope.image(*core);
    const auto& rows = image.tables();
    if (!target_core_build(rows)) return false;
    const auto rt_tok = scope.find_type(*core, "System", "RuntimeType").token;
    const auto cache_tok = find_runtime_type_cache_token(scope, *core, rt_tok);
    if (!cache_tok) return false;
    const auto info = image.method(source.token);
    if (info.owner != cache_tok || info.name != "GetFullName" ||
        info.flags != 0x0083u || info.impl_flags != 0 || !info.rva ||
        !exact_bytes(info.signature, {0x20, 0x00, 0x0e})) {
        return false;
    }
    const auto body = image.body(source.token);
    if (body.has_eh || body.max_stack != 8 || body.local_signature ||
        !exact_bytes(body.il, {
            0x02, 0x7b, 0x3a, 0x03, 0x00, 0x04, 0x25, 0x2d, 0x1d, 0x26, 0x02, 0x7b, 0x36,
            0x03, 0x00, 0x04, 0x28, 0xca, 0x08, 0x00, 0x06, 0x2d, 0x02, 0x14, 0x2a, 0x02,
            0x02, 0x7c, 0x3a, 0x03, 0x00, 0x04, 0x19, 0x28, 0x00, 0x09, 0x00, 0x06, 0x2a
        })) {
        return false;
    }
    const auto compat = image.method(0x060008cau);
    if (compat.owner != rt_tok || compat.name != "IsFullNameRoundtripCompatible" ||
        compat.flags != 0x0091u || compat.impl_flags != 0 || !compat.rva ||
        !exact_bytes(compat.signature, {0x00, 0x01, 0x02, 0x12, 0x82, 0xd4})) {
        return false;
    }
    const auto compat_body = image.body(0x060008cau);
    if (compat_body.has_eh || compat_body.max_stack != 1 || !compat_body.local_signature ||
        !exact_bytes(rows.blob(rows.column(compat_body.local_signature, 0)), {0x07, 0x01, 0x12, 0x83, 0x2c}) ||
        !exact_bytes(compat_body.il, {
            0x02, 0x6f, 0x42, 0x0b, 0x00, 0x06, 0x0a, 0x06, 0x6f, 0x9c, 0x0a, 0x00, 0x06,
            0x2d, 0x0a, 0x06, 0x6f, 0x41, 0x0b, 0x00, 0x06, 0x2c, 0x02, 0x16, 0x2a, 0x06,
            0x6f, 0xa0, 0x0a, 0x00, 0x06, 0x2c, 0x02, 0x16, 0x2a, 0x17, 0x2a
        })) {
        return false;
    }
    const auto construct = image.method(0x06000900u);
    return construct.owner == cache_tok && construct.name == "ConstructName" &&
           construct.flags == 0x0081u && construct.impl_flags == 0x0008u && construct.rva &&
           exact_bytes(construct.signature, {0x20, 0x02, 0x0e, 0x10, 0x0e, 0x11, 0x83, 0x14});
}

bool matches_runtime_type_is_full_name_roundtrip_body(const types::InstantiationTable& table,
                                                      types::MethodId caller) {
    const auto& method = table.method(caller);
    const auto source = method.definition;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || source.image != *core || !scope.is_framework(*core) ||
        source.token != 0x060008cau || !method.arguments.empty() || method.parameters.size() != 1 ||
        !(method.flags & 0x10u)) {
        return false;
    }
    const auto& image = scope.image(*core);
    const auto& rows = image.tables();
    if (!target_core_build(rows)) return false;
    const auto rt_tok = scope.find_type(*core, "System", "RuntimeType").token;
    const auto type_tok = scope.find_type(*core, "System", "Type").token;
    const auto info = image.method(source.token);
    if (info.owner != rt_tok || info.name != "IsFullNameRoundtripCompatible" ||
        info.flags != 0x0091u || info.impl_flags != 0 || !info.rva ||
        !exact_bytes(info.signature, {0x00, 0x01, 0x02, 0x12, 0x82, 0xd4})) {
        return false;
    }
    const auto body = image.body(source.token);
    if (body.has_eh || body.max_stack != 1 || !body.local_signature ||
        !exact_bytes(rows.blob(rows.column(body.local_signature, 0)), {0x07, 0x01, 0x12, 0x83, 0x2c}) ||
        !exact_bytes(body.il, {
            0x02, 0x6f, 0x42, 0x0b, 0x00, 0x06, 0x0a, 0x06, 0x6f, 0x9c, 0x0a, 0x00, 0x06,
            0x2d, 0x0a, 0x06, 0x6f, 0x41, 0x0b, 0x00, 0x06, 0x2c, 0x02, 0x16, 0x2a, 0x06,
            0x6f, 0xa0, 0x0a, 0x00, 0x06, 0x2c, 0x02, 0x16, 0x2a, 0x17, 0x2a
        })) {
        return false;
    }
    const auto get_root = image.method(0x06000b42u);
    const auto is_gtd = image.method(0x06000a9cu);
    const auto has_gp = image.method(0x06000b41u);
    const auto is_fn = image.method(0x06000aa0u);
    return get_root.owner == type_tok && get_root.name == "GetRootElementType" &&
           get_root.flags == 0x0083u && get_root.impl_flags == 0 && get_root.rva &&
           exact_bytes(get_root.signature, {0x20, 0x00, 0x12, 0x83, 0x2c}) &&
           is_gtd.owner == type_tok && is_gtd.name == "get_IsGenericTypeDefinition" &&
           is_gtd.flags == 0x09c6u && is_gtd.impl_flags == 0 && is_gtd.rva &&
           exact_bytes(is_gtd.signature, {0x20, 0x00, 0x02}) &&
           has_gp.owner == type_tok && has_gp.name == "get_ContainsGenericParameters" &&
           has_gp.flags == 0x09c6u && has_gp.impl_flags == 0 && has_gp.rva &&
           exact_bytes(has_gp.signature, {0x20, 0x00, 0x02}) &&
           is_fn.owner == type_tok && is_fn.name == "get_IsFunctionPointer" &&
           is_fn.flags == 0x09c6u && is_fn.impl_flags == 0 && is_fn.rva &&
           exact_bytes(is_fn.signature, {0x20, 0x00, 0x02});
}

bool matches_runtime_type_get_namespace_body(const types::InstantiationTable& table,
                                             types::MethodId caller) {
    const auto& method = table.method(caller);
    const auto source = method.definition;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || source.image != *core || !scope.is_framework(*core) ||
        source.token != 0x06000909u || !method.arguments.empty() || !method.parameters.empty() ||
        (method.flags & 0x10u)) {
        return false;
    }
    const auto& image = scope.image(*core);
    const auto& rows = image.tables();
    if (!target_core_build(rows)) return false;
    const auto rt_tok = scope.find_type(*core, "System", "RuntimeType").token;
    const auto cache_tok = find_runtime_type_cache_token(scope, *core, rt_tok);
    if (!cache_tok) return false;
    const auto info = image.method(source.token);
    if (info.owner != cache_tok || info.name != "GetNamespace" ||
        info.flags != 0x0083u || info.impl_flags != 0 || !info.rva ||
        !exact_bytes(info.signature, {0x20, 0x00, 0x0e})) {
        return false;
    }
    const auto body = image.body(source.token);
    if (body.has_eh || body.max_stack != 3 || !body.local_signature ||
        !exact_bytes(rows.blob(rows.column(body.local_signature, 0)), {
            0x07, 0x04, 0x12, 0x83, 0x2c, 0x12, 0x9f, 0xfc, 0x11, 0x9f, 0x70, 0x11, 0x83, 0x18
        }) ||
        !exact_bytes(body.il, {
            0x02, 0x7b, 0x3d, 0x03, 0x00, 0x04, 0x2d, 0x5f, 0x02, 0x7b, 0x36, 0x03, 0x00, 0x04,
            0x6f, 0x42, 0x0b, 0x00, 0x06, 0x0a, 0x06, 0x6f, 0xa0, 0x0a, 0x00, 0x06, 0x2c, 0x09,
            0x14, 0x2a, 0x06, 0x6f, 0x00, 0x85, 0x00, 0x06, 0x0a, 0x06, 0x6f, 0x8b, 0x0a, 0x00,
            0x06, 0x2d, 0xf1, 0x06, 0x74, 0xb5, 0x00, 0x00, 0x02, 0x6f, 0xd3, 0x08, 0x00, 0x06,
            0x0b, 0x02, 0x07, 0x6f, 0x68, 0x87, 0x00, 0x06, 0x0c, 0x12, 0x02, 0x06, 0x6f, 0x0a,
            0x85, 0x00, 0x06, 0x28, 0xd4, 0x84, 0x00, 0x06, 0x0d, 0x12, 0x03, 0xfe, 0x16, 0xc6,
            0x00, 0x00, 0x02, 0x6f, 0xef, 0x06, 0x00, 0x06, 0x7d, 0x3d, 0x03, 0x00, 0x04, 0x07,
            0x28, 0xe0, 0x05, 0x00, 0x06, 0x02, 0x7b, 0x3d, 0x03, 0x00, 0x04, 0x2a
        })) {
        return false;
    }
    const auto type_tok = scope.find_type(*core, "System", "Type").token;
    const auto obj_tok = scope.find_type(*core, "System", "Object").token;
    const auto gc_tok = scope.find_type(*core, "System", "GC").token;
    const auto member_tok = scope.find_type(*core, "System.Reflection", "MemberInfo").token;
    const auto mod_tok = scope.find_type(*core, "System.Reflection", "RuntimeModule").token;
    const auto import_tok = scope.find_type(*core, "System.Reflection", "MetadataImport").token;
    const auto utf8_tok = scope.find_type(*core, "System", "MdUtf8String").token;
    if (rt_tok != 0x020000b5u || utf8_tok != 0x020000c6u) return false;
    const auto get_root = image.method(0x06000b42u);
    const auto is_fn = image.method(0x06000aa0u);
    const auto get_decl = image.method(0x06008500u);
    const auto is_nested = image.method(0x06000a8bu);
    const auto get_mod = image.method(0x060008d3u);
    const auto get_imp = image.method(0x06008768u);
    const auto get_tok = image.method(0x0600850au);
    const auto get_ns = image.method(0x060084d4u);
    const auto to_str = image.method(0x060006efu);
    const auto keep_alive = image.method(0x060005e0u);
    return get_root.owner == type_tok && get_root.name == "GetRootElementType" &&
           get_root.flags == 0x0083u && get_root.impl_flags == 0 && get_root.rva &&
           exact_bytes(get_root.signature, {0x20, 0x00, 0x12, 0x83, 0x2c}) &&
           is_fn.owner == type_tok && is_fn.name == "get_IsFunctionPointer" &&
           is_fn.flags == 0x09c6u && is_fn.impl_flags == 0 && is_fn.rva &&
           exact_bytes(is_fn.signature, {0x20, 0x00, 0x02}) &&
           get_decl.owner == member_tok && get_decl.name == "get_DeclaringType" &&
           get_decl.flags == 0x0dc6u && get_decl.impl_flags == 0 && !get_decl.rva &&
           exact_bytes(get_decl.signature, {0x20, 0x00, 0x12, 0x83, 0x2c}) &&
           is_nested.owner == type_tok && is_nested.name == "get_IsNested" &&
           is_nested.flags == 0x0886u && is_nested.impl_flags == 0 && is_nested.rva &&
           exact_bytes(is_nested.signature, {0x20, 0x00, 0x02}) &&
           get_mod.owner == rt_tok && get_mod.name == "GetRuntimeModule" &&
           get_mod.flags == 0x0083u && get_mod.impl_flags == 0 && get_mod.rva &&
           exact_bytes(get_mod.signature, {0x20, 0x00, 0x12, 0x9f, 0xfc}) &&
           get_imp.owner == mod_tok && get_imp.name == "get_MetadataImport" &&
           get_imp.flags == 0x0883u && get_imp.impl_flags == 0 && get_imp.rva &&
           exact_bytes(get_imp.signature, {0x20, 0x00, 0x11, 0x9f, 0x70}) &&
           get_tok.owner == member_tok && get_tok.name == "get_MetadataToken" &&
           get_tok.flags == 0x09c6u && get_tok.impl_flags == 0 && get_tok.rva &&
           exact_bytes(get_tok.signature, {0x20, 0x00, 0x08}) &&
           get_ns.owner == import_tok && get_ns.name == "GetNamespace" &&
           get_ns.flags == 0x0086u && get_ns.impl_flags == 0 && get_ns.rva &&
           exact_bytes(get_ns.signature, {0x20, 0x01, 0x11, 0x83, 0x18, 0x08}) &&
           to_str.owner == obj_tok && to_str.name == "ToString" &&
           to_str.flags == 0x01c6u && to_str.impl_flags == 0 && to_str.rva &&
           exact_bytes(to_str.signature, {0x20, 0x00, 0x0e}) &&
           keep_alive.owner == gc_tok && keep_alive.name == "KeepAlive" &&
           keep_alive.flags == 0x0096u && keep_alive.impl_flags == 0x0008u && keep_alive.rva &&
           exact_bytes(keep_alive.signature, {0x00, 0x01, 0x01, 0x1c}) &&
           exact_bytes(image.body(keep_alive.token).il, {0x2a});
}

bool runtime_type_is_type_desc(const types::InstantiationTable& table, types::TypeId represented) {
    if (!represented) {
        throw Failure{Error::InternalError, "Missing represented runtime type"};
    }
    const auto elem = table.type(represented).element;
    return elem == 0x0fu || elem == 0x10u || elem == 0x13u || elem == 0x1bu || elem == 0x1eu;
}

bool runtime_type_parent_is_enum(const types::InstantiationTable& table, types::TypeId represented) {
    if (runtime_type_is_type_desc(table, represented)) {
        throw Failure{Error::InternalError, "TypeDesc has no MethodTable"};
    }
    const auto& type = table.type(represented);
    if (type.element == 0x1du || !type.definition.token) {
        return false;
    }
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core) return false;
    const auto enum_def = scope.find_type(*core, "System", "Enum");
    if (type.definition == enum_def) return false;
    const auto& tables = scope.image(type.definition.image).tables();
    const auto coded = tables.column(type.definition.token, 3);
    if (!coded || (coded & 3u) >= 2u) return false;
    const Index tag = (coded & 3u) ? 0x01000000u : 0x02000000u;
    return scope.type(type.definition.image, tag | (coded >> 2)) == enum_def;
}

bool runtime_type_is_interface(const types::InstantiationTable& table, types::TypeId represented) {
    if (runtime_type_is_type_desc(table, represented)) {
        throw Failure{Error::InternalError, "TypeDesc has no MethodTable"};
    }
    const auto& type = table.type(represented);
    if (type.element != 0u || !type.definition.token) {
        return false;
    }
    const auto flags = table.scope().image(type.definition.image).tables().column(type.definition.token, 0);
    return (flags & 0x20u) != 0u;
}

std::uint8_t runtime_type_cor_element_type(const types::InstantiationTable& table,
                                           types::TypeId represented) {
    if (!represented) {
        throw Failure{Error::InternalError, "Missing represented runtime type"};
    }
    const auto& type = table.type(represented);
    switch (type.element) {
    case 0x01u: case 0x02u: case 0x03u: case 0x04u: case 0x05u:
    case 0x06u: case 0x07u: case 0x08u: case 0x09u: case 0x0au:
    case 0x0bu: case 0x0cu: case 0x0du: case 0x0fu: case 0x10u:
    case 0x13u: case 0x14u: case 0x16u: case 0x18u: case 0x19u:
    case 0x1bu: case 0x1du: case 0x1eu:
        return type.element;
    case 0x0eu:
    case 0x1cu:
        return 0x12u;
    case 0x00u:
        if (!type.definition.token) {
            throw Failure{Error::Unsupported, "Unnamed represented runtime type"};
        }
        return table.is_value_type(represented) ? 0x11u : 0x12u;
    default:
        throw Failure{Error::Unsupported, "Unsupported RuntimeType CorElementType"};
    }
}

std::uint8_t runtime_type_primitive_cor_element_type(const types::InstantiationTable& table,
                                                     types::TypeId represented) {
    if (runtime_type_is_type_desc(table, represented)) {
        throw Failure{Error::InternalError, "TypeDesc has no MethodTable"};
    }
    if (runtime_type_parent_is_enum(table, represented)) {
        const auto elem = types::enum_underlying_element(table, represented);
        if (!elem) {
            throw Failure{Error::Unsupported, "Unsupported enum underlying element type"};
        }
        return elem;
    }
    const auto& type = table.type(represented);
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (core && type.element == 0u && type.definition.token &&
        type.definition == scope.find_type(*core, "System", "RuntimeArgumentHandle")) {
        return 0x18u;
    }
    return runtime_type_cor_element_type(table, represented);
}

types::TypeId resolve_open_base_type_id(types::InstantiationTable& table,
                                        types::Definition def) {
    if (!def.token) return 0u;
    const auto& scope = table.scope();
    const auto& tables = scope.image(def.image).tables();
    const auto coded = tables.column(def.token, 3);
    if (!coded) return 0u;
    const Index kind = coded & 3u;
    if (kind == 3u) {
        throw Failure{Error::BadImage, "Invalid base type coded index"};
    }
    if (kind == 2u) {
        const Index ts_token = 0x1b000000u | (coded >> 2);
        try {
            const auto base_id = table.bind_type_in(table.module_type(def.image), ts_token);
            if (table.type(base_id).open_definition) {
                throw Failure{Error::Unsupported, "Open generic base type is unsupported"};
            }
            return base_id;
        } catch (const Failure& failure) {
            if (failure.code == Error::BadImage && failure.reason &&
                std::string_view{failure.reason} == "Unbound generic parameter") {
                throw Failure{Error::Unsupported, "Open generic base type is unsupported"};
            }
            throw;
        }
    }
    const Index tag = kind ? 0x01000000u : 0x02000000u;
    const auto base_def = scope.type(def.image, tag | (coded >> 2));
    const auto base_id = table.bind_type_in(table.module_type(base_def.image), base_def.token);
    if (table.type(base_id).open_definition) {
        throw Failure{Error::Unsupported, "Open generic base type is unsupported"};
    }
    return base_id;
}

bool runtime_type_is_subclass_of(types::InstantiationTable& table,
                                 types::TypeId sub, types::TypeId base) {
    if (!sub || !base) {
        throw Failure{Error::InternalError, "Missing represented runtime type"};
    }
    if (sub == base) return false;
    const auto sub_elem = table.type(sub).element;
    if (sub_elem == 0x13u || sub_elem == 0x1eu) {
        throw Failure{Error::Unsupported, "Generic parameter subclass check is unsupported"};
    }
    if (runtime_type_is_type_desc(table, base)) return false;
    if (runtime_type_is_interface(table, base)) return false;
    if (!runtime_type_is_type_desc(table, sub) && runtime_type_is_interface(table, sub)) return false;
    if (table.type(base).element == 0x1cu) return true;
    if (sub_elem == 0x0fu || sub_elem == 0x10u || sub_elem == 0x1bu) return false;
    if (table.type(sub).open_definition) {
        if (table.type(base).open_definition) return false;
        const auto closed_base = resolve_open_base_type_id(table, table.type(sub).definition);
        if (!closed_base) return false;
        return closed_base == base || runtime_type_is_subclass_of(table, closed_base, base);
    }
    types::TypeId cur = sub;
    for (unsigned depth = 0; depth < 64u && cur; ++depth) {
        cur = (table.type(cur).element == 0x14u) ? table.core_type("Array") : table.base_type(cur);
        if (cur == base) return true;
    }
    return false;
}

std::uint32_t runtime_type_attributes(const types::InstantiationTable& table,
                                      types::TypeId represented) {
    if (!represented) {
        throw Failure{Error::InternalError, "Missing represented runtime type"};
    }
    const auto& type = table.type(represented);
    if (type.element == 0x1du || type.element == 0x14u) {
        return 0x00002101u;
    }
    if (type.element == 0x0fu || type.element == 0x10u || type.element == 0x1bu ||
        type.element == 0x13u || type.element == 0x1eu) {
        return 0x00000001u;
    }
    if (!type.definition.token) {
        throw Failure{Error::Unsupported, "Unnamed represented runtime type"};
    }
    return table.scope().image(type.definition.image).tables().column(type.definition.token, 0);
}

bool runtime_type_is_value_type(const types::InstantiationTable& table,
                                types::TypeId represented) {
    if (runtime_type_is_type_desc(table, represented)) {
        throw Failure{Error::InternalError, "TypeDesc has no MethodTable"};
    }
    return table.is_value_type(represented);
}

bool runtime_type_is_generic_variable(const types::InstantiationTable& table,
                                      types::TypeId represented) {
    if (!represented) {
        throw Failure{Error::InternalError, "Missing represented runtime type"};
    }
    const auto elem = table.type(represented).element;
    return elem == 0x13u || elem == 0x1eu;
}

bool runtime_type_is_constructed_generic_type(const types::InstantiationTable& table,
                                              types::TypeId represented) {
    if (runtime_type_is_type_desc(table, represented)) {
        throw Failure{Error::InternalError, "TypeDesc has no MethodTable"};
    }
    return runtime_type_has_instantiation(table, represented) &&
           !runtime_type_is_generic_type_definition(table, represented);
}

bool runtime_type_is_byref_like(const types::InstantiationTable& table,
                                types::TypeId represented) {
    if (runtime_type_is_type_desc(table, represented)) {
        throw Failure{Error::InternalError, "TypeDesc has no MethodTable"};
    }
    return types::is_byref_like(table, represented);
}

bool runtime_type_is_unmanaged_function_pointer(const types::InstantiationTable& table,
                                                types::TypeId represented) {
    if (!represented) {
        throw Failure{Error::InternalError, "Missing represented runtime type"};
    }
    (void)table.type(represented);
    return false;
}

types::TypeId runtime_type_parent_type_id(types::InstantiationTable& table,
                                          types::TypeId represented) {
    if (runtime_type_is_type_desc(table, represented)) {
        throw Failure{Error::InternalError, "TypeDesc has no MethodTable"};
    }
    const auto& type = table.type(represented);
    if (type.element == 0x1cu || runtime_type_is_interface(table, represented)) {
        return 0u;
    }
    if (type.element == 0x1du || type.element == 0x14u) {
        return table.core_type("Array");
    }
    if (type.open_definition) {
        return resolve_open_base_type_id(table, type.definition);
    }
    return table.base_type(represented);
}

types::TypeId runtime_type_element_type_id(const types::InstantiationTable& table,
                                           types::TypeId represented) {
    if (!represented) {
        throw Failure{Error::InternalError, "Missing represented runtime type"};
    }
    const auto& type = table.type(represented);
    if (type.element == 0x1du || type.element == 0x14u ||
        type.element == 0x0fu || type.element == 0x10u) {
        if (type.arguments.size() != 1 || !type.arguments.front()) {
            throw Failure{Error::BadImage, "Malformed structural runtime type"};
        }
        return type.arguments.front();
    }
    return 0u;
}

bool runtime_type_can_cast_to(types::InstantiationTable& table,
                              types::TypeId from, types::TypeId to) {
    if (!from || !to) {
        throw Failure{Error::InternalError, "Missing represented runtime type"};
    }
    if (from == to) return true;
    const auto& from_info = table.type(from);
    const auto& to_info = table.type(to);
    if (from_info.element == 0x13u || from_info.element == 0x1eu ||
        to_info.element == 0x13u || to_info.element == 0x1eu) {
        throw Failure{Error::Unsupported, "Generic parameter cast check is unsupported"};
    }
    if (from_info.element == 0x0fu || from_info.element == 0x10u || from_info.element == 0x1bu ||
        to_info.element == 0x0fu || to_info.element == 0x10u || to_info.element == 0x1bu) {
        return false;
    }
    if (from_info.element == 0x01u) {
        return to_info.element == 0x1cu ||
               (table.scope().core_library() && to == table.core_type("ValueType"));
    }
    if (to_info.element == 0x01u) return false;
    if (to_info.open_definition) return false;
    if (from_info.open_definition) {
        if (to_info.element == 0x1cu) return true;
        if (runtime_type_is_interface(table, to)) {
            throw Failure{Error::Unsupported, "Open generic interface assignability is unsupported"};
        }
        return runtime_type_is_subclass_of(table, from, to);
    }
    if (from_info.element == 0x14u) {
        if (to_info.element == 0x14u) {
            throw Failure{Error::Unsupported, "Multi-dimensional array cast check is unsupported"};
        }
        return types::can_cast(table, table.core_type("Array"), to);
    }
    if (to_info.element == 0x14u) return false;
    if (types::is_byref_like(table, from)) {
        return types::constrained_receiver(table, from, to);
    }
    return types::can_cast(table, from, to);
}

namespace {

bool runtime_type_is_visible_recursive(const types::InstantiationTable& table,
                                       types::TypeId represented, Index depth) {
    if (!represented) {
        throw Failure{Error::InternalError, "Missing represented runtime type"};
    }
    if (depth > max_type_name_depth) {
        throw Failure{Error::LimitExceeded, "Type visibility nesting limit exceeded"};
    }
    const auto& info = table.type(represented);
    if (info.element == 0x13u || info.element == 0x1eu) {
        return true;
    }
    if (info.element == 0x1du || info.element == 0x14u ||
        info.element == 0x0fu || info.element == 0x10u) {
        if (info.arguments.size() != 1 || !info.arguments.front()) {
            throw Failure{Error::BadImage, "Malformed structural runtime type"};
        }
        return runtime_type_is_visible_recursive(table, info.arguments.front(), depth + 1u);
    }
    if (info.element == 0x1bu) {
        for (const auto arg : info.arguments) {
            if (!runtime_type_is_visible_recursive(table, arg, depth + 1u)) {
                return false;
            }
        }
        return true;
    }
    if (!info.definition.token) {
        throw Failure{Error::BadImage, "Missing runtime type definition"};
    }
    const auto& scope = table.scope();
    const auto& rows = scope.image(info.definition.image).tables();
    Index cur = info.definition.token;
    Index nest_depth = 0;
    while (true) {
        if (nest_depth > max_type_name_depth) {
            throw Failure{Error::LimitExceeded, "Nested type visibility depth exceeded"};
        }
        const Index enc = scope.enclosing({info.definition.image, cur});
        const Index vis = rows.column(cur, 0) & 0x07u;
        if (enc) {
            if (vis != 0x02u) return false;
            cur = enc;
            ++nest_depth;
        } else {
            if (vis != 0x01u) return false;
            break;
        }
    }
    if (!info.open_definition) {
        for (const auto arg : info.arguments) {
            if (!runtime_type_is_visible_recursive(table, arg, depth + 1u)) {
                return false;
            }
        }
    }
    return true;
}

}  // namespace

bool runtime_type_is_visible(const types::InstantiationTable& table,
                             types::TypeId represented) {
    return runtime_type_is_visible_recursive(table, represented, 0u);
}

types::TypeId runtime_type_declaring_type_id(types::InstantiationTable& table,
                                             types::TypeId represented) {
    if (!represented) {
        throw Failure{Error::InternalError, "Missing represented runtime type"};
    }
    const auto info = table.type(represented);
    if (info.element == 0x13u || info.element == 0x1eu) {
        throw Failure{Error::Unsupported, "Generic parameter declaring type is unsupported"};
    }
    if (info.element == 0x1du || info.element == 0x14u ||
        info.element == 0x0fu || info.element == 0x10u || info.element == 0x1bu) {
        return 0u;
    }
    if (!info.definition.token) {
        return 0u;
    }
    const Index enc = table.scope().enclosing(info.definition);
    if (!enc) {
        return 0u;
    }
    return table.bind_type_definition({info.definition.image, enc});
}

bool runtime_object_is_true_primitive(const types::InstantiationTable& table,
                                      types::TypeId type) {
    if (!type) {
        throw Failure{Error::InternalError, "Missing object type"};
    }
    const auto& info = table.type(type);
    switch (info.element) {
    case 0x02u: case 0x03u: case 0x04u: case 0x05u:
    case 0x06u: case 0x07u: case 0x08u: case 0x09u:
    case 0x0au: case 0x0bu: case 0x0cu: case 0x0du:
    case 0x18u: case 0x19u:
        return true;
    default:
        break;
    }
    return runtime_type_parent_is_enum(table, type);
}

std::uint8_t array_element_cor_type(types::InstantiationTable& table, types::LayoutTable& layouts,
                                    types::TypeId element) {
    if (!element) {
        throw Failure{Error::InternalError, "Missing array element type"};
    }
    const auto& type = table.type(element);
    if (type.open_definition) {
        throw Failure{Error::Unsupported, "Open array element type"};
    }
    switch (type.element) {
    case 0x02u: case 0x03u: case 0x04u: case 0x05u:
    case 0x06u: case 0x07u: case 0x08u: case 0x09u:
    case 0x0au: case 0x0bu: case 0x0cu: case 0x0du:
    case 0x18u: case 0x19u:
    case 0x1du:
    case 0x0fu:
        return type.element;
    case 0x0eu:
    case 0x1cu:
        return 0x12u;
    case 0x00u:
        if (!type.definition.token) {
            throw Failure{Error::Unsupported, "Unnamed array element type"};
        }
        if (table.is_value_type(element)) {
            if (table.base_type(element) == table.core_type("Enum")) {
                const auto code = layouts.integer_element(element);
                if (code < 0x02u || (code > 0x0bu && code != 0x18u && code != 0x19u)) {
                    throw Failure{Error::Unsupported, "Unsupported enum underlying element type"};
                }
                return code;
            }
            return 0x11u;
        }
        return 0x12u;
    default:
        throw Failure{Error::Unsupported, "Unsupported array element CorElementType"};
    }
}

bool is_runtime_type_service(Service op) noexcept {
    return is_cache_service(op) || is_handle_borrow_service(op) ||
           is_type_name_service(op) || is_assembly_name_service(op) ||
           is_alloc_array_service(op) || is_exception_message_service(op) ||
           is_type_query_service(op) || is_namespace_service(op) ||
           is_array_value_type_service(op) || is_runtime_helpers_service(op) ||
           op == Service::ObjectTypeId || op == Service::StringSlotBorrow;
}

void prepare_type_token(types::InstantiationTable& table, types::LayoutTable& layouts,
                        CallPlan& plan, types::MethodId caller, const ir::ManagedSite& site) {
    const auto reject = [&](const char* reason) {
        throw Failure{Error::Unsupported, reason, unknown_offset, site.il_offset};
    };
    const auto represented = site.binding.symbol;
    const auto def = table.method(caller).definition;
    const auto il = table.scope().image(def.image).body(def.token).il;
    const auto offset = site.il_offset;
    if (offset >= il.size || il.size - offset < 5 || il.data[offset] != 0xd0) {
        reject("Type token not backed by original IL");
    }
    const auto* p = il.data + offset;
    const auto token = operand(p);
    if (site.op != ir::ManagedOp::TypeToken || table.bind_type_token(caller, token) != represented || site.binding.service || site.count ||
        !(site.binding.value == site.result)) {
        reject("Type token binding does not match original IL");
    }
    const auto& type = table.type(represented);
    if (!type.definition.token && type.element != 0x1d) {
        reject("Type token requires a nominal type or vector");
    }
    const auto handle = prepare_type_handle(table, layouts, site.result);
    plan.type_tokens[{caller, site.il_offset}] = {represented, handle};
}

// Object.GetType, RuntimeType.get_Cache, RuntimeTypeHandle.ConstructName,
// and RuntimeAssembly.get_FullName keep rooted objects or managed addresses in
// place of VM descriptors and native handle pointers. Validate each complete
// projected use chain before encoding; validating individual services cannot
// detect an extra read, missing/duplicate root, or deleted service tag.
void validate_type_consumers(const CallPlan& plan, const PlannedMethod& method) {
    const auto& body = method.checked;
    bool has_get_type = false, has_cache = false, has_type_name = false, has_asm_name = false;
    bool has_alloc = false, has_exc_msg = false, has_type_query = false, has_ns_query = false;
    bool has_arr_val = false, has_rt_helpers = false;
    bool has_string_slot = false, has_handle_borrow = false, has_obj_type_id = false;
    for (const auto& site : body.sites) {
        const auto operation = static_cast<Service>(site.binding.service);
        if (operation == Service::TypeReceiver || operation == Service::ResolveRuntimeType) {
            has_get_type = true;
        } else if (is_cache_service(operation)) {
            has_cache = true;
        } else if (is_handle_borrow_service(operation)) {
            has_handle_borrow = true;
        } else if (is_type_name_service(operation)) {
            has_type_name = true;
        } else if (is_assembly_name_service(operation)) {
            has_asm_name = true;
        } else if (is_alloc_array_service(operation)) {
            has_alloc = true;
        } else if (is_exception_message_service(operation)) {
            has_exc_msg = true;
        } else if (is_type_query_service(operation)) {
            has_type_query = true;
        } else if (is_namespace_service(operation)) {
            has_ns_query = true;
        } else if (is_array_value_type_service(operation)) {
            has_arr_val = true;
        } else if (is_runtime_helpers_service(operation)) {
            has_rt_helpers = true;
        } else if (operation == Service::ObjectTypeId) {
            has_obj_type_id = true;
        } else if (operation == Service::StringSlotBorrow) {
            has_string_slot = true;
        }
    }
    const auto reject = [&](Index offset) {
        throw Failure{Error::Unsupported, "Invalid runtime type consumer chain", unknown_offset, offset,
                      method.definition.token, 0, method.definition.image};
    };
    const bool projected = has_get_type || has_cache || has_type_name || has_asm_name ||
                           has_alloc || has_exc_msg || has_type_query || has_ns_query ||
                           has_arr_val || has_rt_helpers || has_string_slot ||
                           has_handle_borrow || has_obj_type_id;
    if (!plan.instances || method.definition.image != plan.instances->scope().core_library()) {
        if (projected) reject(0);
        return;
    }
    const unsigned families = unsigned(has_get_type) + unsigned(has_cache) +
                              unsigned(has_type_name) + unsigned(has_asm_name) +
                              unsigned(has_alloc) + unsigned(has_exc_msg) +
                              unsigned(has_type_query) + unsigned(has_ns_query) +
                              unsigned(has_arr_val) + unsigned(has_rt_helpers);
    if (families > 1u) {
        reject(0);
    }
    if (has_string_slot && (has_get_type || has_cache || has_alloc || has_type_query ||
        has_ns_query || has_arr_val || has_rt_helpers ||
        (method.definition.token != 0x06000749u && method.definition.token != 0x060085d8u &&
         method.definition.token != 0x060005a4u))) {
        reject(0);
    }
    if (has_handle_borrow && (has_get_type || has_cache || has_asm_name || has_alloc ||
        has_exc_msg || has_ns_query || has_arr_val || has_rt_helpers ||
        (method.definition.token != 0x06000749u && method.definition.token != 0x06000754u))) {
        reject(0);
    }
    if (has_obj_type_id && (has_get_type || has_cache || has_type_name || has_asm_name ||
        has_alloc || has_exc_msg || has_type_query || has_ns_query ||
        (method.definition.token != 0x0600026eu && method.definition.token != 0x06008109u))) {
        reject(0);
    }
    const auto& table = *plan.instances;
    const auto& scope = table.scope();
    const auto& source = table.method(method.id);

    // Detect deleted service tags in any of the authenticated methods.
    const bool check_cache = has_cache || method.definition.token == 0x06000850u;
    const bool check_name = has_type_name || method.definition.token == 0x06000749u;
    const bool check_asm = has_asm_name || method.definition.token == 0x060085d8u;
    const bool check_alloc = has_alloc || method.definition.token == 0x06000615u ||
                             method.definition.token == 0x06000607u;
    const bool check_exc_msg = has_exc_msg || method.definition.token == 0x060005a4u;
    const bool is_known_type_query =
        method.definition.token == 0x06000883u || method.definition.token == 0x06000884u ||
        method.definition.token == 0x06000888u || method.definition.token == 0x06000889u ||
        method.definition.token == 0x06000887u || method.definition.token == 0x06000885u ||
        method.definition.token == 0x06000895u || method.definition.token == 0x060004cfu ||
        method.definition.token == 0x060004d1u || method.definition.token == 0x06000882u ||
        method.definition.token == 0x060008c5u || method.definition.token == 0x060008b7u ||
        method.definition.token == 0x0600089fu || method.definition.token == 0x06000880u ||
        method.definition.token == 0x0600074cu || method.definition.token == 0x0600076du ||
        method.definition.token == 0x06000837u || method.definition.token == 0x060008e0u ||
        method.definition.token == 0x06000766u || method.definition.token == 0x06000729u ||
        method.definition.token == 0x06000754u || method.definition.token == 0x06000747u ||
        method.definition.token == 0x0600074fu || method.definition.token == 0x06000877u;
    if (has_type_query && !is_known_type_query) {
        reject(0);
    }
    const bool is_known_ns_query =
        method.definition.token == 0x06000906u || method.definition.token == 0x06000909u;
    if (has_ns_query && !is_known_ns_query) {
        reject(0);
    }
    const bool is_known_rt_helpers =
        method.definition.token == 0x060080fbu || method.definition.token == 0x06008109u;
    if (has_rt_helpers && !is_known_rt_helpers) {
        reject(0);
    }
    const bool check_actual_enum = method.definition.token == 0x06000883u;
    const bool check_actual_iface = method.definition.token == 0x06000884u ||
                                    method.definition.token == 0x06000888u ||
                                    method.definition.token == 0x06000889u ||
                                    method.definition.token == 0x06000887u ||
                                    method.definition.token == 0x06000885u;
    const bool check_single_call = method.definition.token == 0x060008c5u ||
                                   method.definition.token == 0x060008b7u ||
                                   method.definition.token == 0x0600089fu;
    const bool check_is_value_type = method.definition.token == 0x06000880u;
    const bool check_can_cast = method.definition.token == 0x0600074cu;
    const bool check_is_equiv = method.definition.token == 0x0600076du;
    const bool check_get_parent = method.definition.token == 0x06000837u;
    const bool check_get_base = method.definition.token == 0x060008e0u;
    const bool check_contains_gp = method.definition.token == 0x06000766u;
    const bool check_get_elem = method.definition.token == 0x06000729u;
    const bool check_get_inst_pub = method.definition.token == 0x06000754u;
    const bool check_is_visible = method.definition.token == 0x06000747u;
    const bool check_get_declaring = method.definition.token == 0x0600074fu;
    const bool check_is_instance_of = method.definition.token == 0x06000877u;
    const bool check_get_obj_val = method.definition.token == 0x060080fbu;
    const bool check_rh_equals = method.definition.token == 0x06008109u;
    const bool check_get_fn = method.definition.token == 0x06000906u;
    const bool check_get_ns = method.definition.token == 0x06000909u;
    const bool check_cor_elem = method.definition.token == 0x06000895u;
    const bool check_enum_cor = method.definition.token == 0x060004cfu;
    const bool check_enum_under = method.definition.token == 0x060004d1u;
    const bool check_is_enum = method.definition.token == 0x06000882u;
    const bool check_arr_val = has_arr_val || method.definition.token == 0x0600026eu;
    if (check_cache) {
        if (source.definition != method.definition || source.owner != method.owner ||
            !matches_get_cache_body(table, method.id) ||
            body.argument_count != 1 || body.local_count != 1 || body.locals.size() != 1 ||
            body.slot_count != 4 || !body.returns_value || !body.regions.empty() ||
            body.blocks.size() != 3 || body.instructions.size() != 13 ||
            body.sites.size() != 11 || body.proofs.size() != 2) {
            reject(0);
        }
        const auto zero_field = body.sites[2].binding.symbol;
        const auto cache_field = body.sites[1].binding.symbol;
        const auto internal_get = body.sites[5].binding.symbol;
        const auto unsafe_as = body.sites[9].binding.symbol;
        const auto obj_type = body.locals.front().type;
        if (!zero_field || !cache_field || !internal_get || !unsafe_as || !obj_type) {
            reject(0);
        }
        const ir::ValueType rt{ir::Kind::Ref, source.owner};
        const ir::ValueType obj{ir::Kind::Ref, obj_type};
        const ir::ValueType cache{ir::Kind::Ref, source.result};
        const ir::ValueType nint{ir::Kind::NativeInt, table.field(zero_field).value};
        if (!(body.locals.front() == obj) ||
            table.field(zero_field).definition != types::Definition{source.definition.image, 0x04000554u} ||
            table.field(cache_field).definition != types::Definition{source.definition.image, 0x04000321u} ||
            table.type(nint.type).element != 0x18u || table.type(obj.type).element != 0x1cu ||
            table.method(internal_get).definition != types::Definition{source.definition.image, 0x06007aaau} ||
            table.method(internal_get).result != obj_type ||
            table.method(unsafe_as).definition != types::Definition{source.definition.image, 0x06008361u} ||
            table.method(unsafe_as).arguments.size() != 1 ||
            table.method(unsafe_as).arguments.front() != source.result) {
            reject(0);
        }
        if (body.blocks[0].first != 0 || body.blocks[0].count != 4 || body.blocks[0].stack_height != 0 ||
            body.blocks[1].first != 4 || body.blocks[1].count != 6 || body.blocks[1].stack_height != 0 ||
            body.blocks[2].first != 10 || body.blocks[2].count != 3 || body.blocks[2].stack_height != 0) {
            reject(0);
        }
        if (body.proofs[0].il_offset != 0x0bu || body.proofs[0].op != ir::Op::Beq ||
            body.proofs[0].taken || body.proofs[0].target_il != 0x23u ||
            body.proofs[0].fallthrough_il != 0x0du ||
            body.proofs[1].il_offset != 0x1au || body.proofs[1].op != ir::Op::Brfalse ||
            body.proofs[1].taken || body.proofs[1].target_il != 0x23u ||
            body.proofs[1].fallthrough_il != 0x1cu) {
            reject(0);
        }
        if (body.instructions[3].op != ir::Op::Nop || body.instructions[3].il_offset != 0x0bu ||
            body.instructions[9].op != ir::Op::Nop || body.instructions[9].il_offset != 0x1au) {
            reject(0);
        }
        const std::vector<ir::Root> base{{0, rt}, {1, obj}};
        const auto check_site = [&](Index ins_i, Index site_i, Index il, ir::ManagedOp op,
                                    Index src, Index dst, Index cnt, ir::ValueType res,
                                    const ir::ManagedBinding& expected,
                                    const std::vector<ir::Root>& extra_roots) {
            const auto& ins = body.instructions[ins_i];
            const auto& site = body.sites[site_i];
            std::vector<ir::Root> expected_roots = base;
            expected_roots.insert(expected_roots.end(), extra_roots.begin(), extra_roots.end());
            if (ins.op != ir::Op::Managed || ins.il_offset != il || ins.x != src || ins.y != site_i ||
                ins.z != cnt || site.op != op || site.il_offset != il || site.source != src ||
                site.destination != dst || site.count != cnt || !(site.result == res) ||
                !(site.binding == expected) || site.roots != expected_roots ||
                !site.switch_targets.empty()) {
                reject(il);
            }
        };
        const ir::ManagedBinding empty{};
        ir::ManagedBinding present;
        present.symbol = cache_field;
        present.value = nint;
        present.parameters = {rt};
        present.service = static_cast<Index>(Service::RuntimeTypeCachePresent);

        ir::ManagedBinding load_zero;
        load_zero.symbol = zero_field;
        load_zero.owner = nint;
        load_zero.value = nint;

        ir::ManagedBinding carrier;
        carrier.symbol = cache_field;
        carrier.value = rt;
        carrier.parameters = {rt};
        carrier.service = static_cast<Index>(Service::RuntimeTypeCacheView);

        ir::ManagedBinding resolve;
        resolve.symbol = internal_get;
        resolve.value = obj;
        resolve.parameters = {rt};
        resolve.service = static_cast<Index>(Service::RuntimeTypeCacheResolve);

        ir::ManagedBinding cast;
        cast.symbol = unsafe_as;
        cast.value = cache;
        cast.parameters = {obj};
        cast.service = static_cast<Index>(Service::RuntimeTypeCacheCast);

        check_site(0, 0, 0x00u, ir::ManagedOp::Copy, 0, 2, 1, rt, empty, {});
        check_site(1, 1, 0x01u, ir::ManagedOp::Call, 2, 2, 1, nint, present, {{2, rt}});
        check_site(2, 2, 0x06u, ir::ManagedOp::LoadStatic, 0, 3, 0, nint, load_zero, {});
        check_site(4, 3, 0x0du, ir::ManagedOp::Copy, 0, 2, 1, rt, empty, {});
        check_site(5, 4, 0x0eu, ir::ManagedOp::Call, 2, 2, 1, rt, carrier, {{2, rt}});
        check_site(6, 5, 0x13u, ir::ManagedOp::Call, 2, 2, 1, obj, resolve, {{2, rt}});
        check_site(7, 6, 0x18u, ir::ManagedOp::Copy, 2, 1, 1, obj, empty, {{2, obj}});
        check_site(8, 7, 0x19u, ir::ManagedOp::Copy, 1, 2, 1, obj, empty, {});
        check_site(10, 8, 0x1cu, ir::ManagedOp::Copy, 1, 2, 1, obj, empty, {});
        check_site(11, 9, 0x1du, ir::ManagedOp::Call, 2, 2, 1, cache, cast, {{2, obj}});
        check_site(12, 10, 0x22u, ir::ManagedOp::Return, 2, 0, 1, {}, empty, {{2, cache}});
        return;
    }
    if (check_name) {
        if (source.definition != method.definition || source.owner != method.owner ||
            !matches_construct_name_body(table, method.id)) {
            reject(0);
        }
        const ir::ValueType handle_val{ir::Kind::Value, source.owner};
        const ir::ValueType handle_ref{ir::Kind::ByRef, source.owner};
        const ir::ValueType str_val{ir::Kind::Ref, source.result};
        const ir::ValueType str_ref{ir::Kind::ByRef, source.result};
        const ir::ValueType flags{ir::Kind::I32, source.parameters.front()};
        if (body.argument_count != 2 || body.local_count != 2 || body.locals.size() != 2 ||
            !(body.locals[0] == str_val) || !(body.locals[1] == handle_val) ||
            body.slot_count != 8 || !body.returns_value || !body.regions.empty() ||
            !body.proofs.empty() || body.blocks.size() != 1 ||
            body.blocks.front().first != 0 || body.blocks.front().stack_height != 0 ||
            body.blocks.front().count != 13 || body.instructions.size() != 13 ||
            body.sites.size() != 12) {
            reject(0);
        }
        const auto& ldarg1 = body.instructions[7];
        if (ldarg1.op != ir::Op::Move || ldarg1.x != 5 || ldarg1.y != 1 || ldarg1.z != 0 ||
            ldarg1.il_offset != 0x10u) {
            reject(0x10u);
        }
        const auto get_native = body.sites[3].binding.symbol;
        const auto qcall_ctor = body.sites[6].binding.symbol;
        const auto str_ctor = body.sites[8].binding.symbol;
        const auto qcall = body.sites[9].binding.symbol;
        if (!get_native || !qcall_ctor || !str_ctor || !qcall ||
            table.method(get_native).definition != types::Definition{source.definition.image, 0x060006f5u} ||
            table.method(qcall_ctor).definition != types::Definition{source.definition.image, 0x060083bfu} ||
            table.method(str_ctor).definition != types::Definition{source.definition.image, 0x060083b4u} ||
            table.method(qcall).definition != types::Definition{source.definition.image, 0x06000748u}) {
            reject(0);
        }
        const std::vector<ir::Root> base{{0, handle_ref}, {2, str_val}, {3, handle_val}};
        const auto check_site = [&](Index ins_i, Index site_i, Index il, ir::ManagedOp op,
                                    Index src, Index dst, Index cnt, ir::ValueType res,
                                    const ir::ManagedBinding& expected,
                                    const std::vector<ir::Root>& extra_roots) {
            const auto& ins = body.instructions[ins_i];
            const auto& site = body.sites[site_i];
            std::vector<ir::Root> expected_roots = base;
            expected_roots.insert(expected_roots.end(), extra_roots.begin(), extra_roots.end());
            if (ins.op != ir::Op::Managed || ins.il_offset != il || ins.x != src || ins.y != site_i ||
                ins.z != cnt || site.op != op || site.il_offset != il || site.source != src ||
                site.destination != dst || site.count != cnt || !(site.result == res) ||
                !(site.binding == expected) || site.roots != expected_roots ||
                !site.switch_targets.empty()) {
                reject(il);
            }
        };
        const ir::ManagedBinding empty{};
        ir::ManagedBinding native_bind;
        native_bind.symbol = get_native;
        native_bind.parameters = {handle_ref};
        native_bind.value = handle_val;
        native_bind.service = static_cast<Index>(Service::RuntimeTypeHandleChecked);

        ir::ManagedBinding handle_borrow;
        handle_borrow.symbol = qcall_ctor;
        handle_borrow.value = handle_ref;
        handle_borrow.parameters = {handle_ref};
        handle_borrow.service = static_cast<Index>(Service::TypeHandleBorrow);

        ir::ManagedBinding string_borrow;
        string_borrow.symbol = str_ctor;
        string_borrow.value = str_ref;
        string_borrow.parameters = {str_ref};
        string_borrow.service = static_cast<Index>(Service::StringSlotBorrow);

        ir::ManagedBinding construct;
        construct.symbol = qcall;
        construct.parameters = {handle_ref, flags, str_ref};
        construct.service = static_cast<Index>(Service::ConstructTypeName);

        const ir::ValueType null_ref{ir::Kind::Ref, 0};
        check_site(0, 0, 0x00u, ir::ManagedOp::Null, 0, 4, 0, null_ref, empty, {});
        check_site(1, 1, 0x01u, ir::ManagedOp::Copy, 4, 2, 1, str_val, empty, {{4, null_ref}});
        check_site(2, 2, 0x02u, ir::ManagedOp::Copy, 0, 4, 1, handle_ref, empty, {});
        check_site(3, 3, 0x03u, ir::ManagedOp::Call, 4, 4, 1, handle_val, native_bind, {{4, handle_ref}});
        check_site(4, 4, 0x08u, ir::ManagedOp::Copy, 4, 3, 1, handle_val, empty, {{4, handle_val}});
        check_site(5, 5, 0x09u, ir::ManagedOp::Address, 3, 4, 1, handle_ref, empty, {});
        check_site(6, 6, 0x0bu, ir::ManagedOp::Call, 4, 4, 1, handle_ref, handle_borrow, {{4, handle_ref}});
        check_site(8, 7, 0x11u, ir::ManagedOp::Address, 2, 6, 1, str_ref, empty, {{4, handle_ref}});
        check_site(9, 8, 0x13u, ir::ManagedOp::Call, 6, 6, 1, str_ref, string_borrow, {{4, handle_ref}, {6, str_ref}});
        check_site(10, 9, 0x18u, ir::ManagedOp::Call, 4, 0, 3, {}, construct, {{4, handle_ref}, {6, str_ref}});
        check_site(11, 10, 0x1du, ir::ManagedOp::Copy, 2, 4, 1, str_val, empty, {});
        check_site(12, 11, 0x1eu, ir::ManagedOp::Return, 4, 0, 1, {}, empty, {{4, str_val}});
        return;
    }
    if (check_asm) {
        if (source.definition != method.definition || source.owner != method.owner ||
            !matches_assembly_full_name_body(table, method.id)) {
            reject(0);
        }
        const ir::ValueType asm_val{ir::Kind::Ref, source.owner};
        const ir::ValueType asm_ref{ir::Kind::ByRef, source.owner};
        const ir::ValueType str_val{ir::Kind::Ref, source.result};
        const ir::ValueType str_ref{ir::Kind::ByRef, source.result};
        if (body.argument_count != 1 || body.local_count != 2 || body.locals.size() != 2 ||
            !(body.locals[0] == str_val) || !(body.locals[1] == asm_val) ||
            body.slot_count != 6 || !body.returns_value || !body.regions.empty() ||
            !body.proofs.empty() || body.blocks.size() != 3 ||
            body.blocks[0].first != 0 || body.blocks[0].count != 3 || body.blocks[0].stack_height != 0 ||
            body.blocks[1].first != 3 || body.blocks[1].count != 15 || body.blocks[1].stack_height != 0 ||
            body.blocks[2].first != 18 || body.blocks[2].count != 3 || body.blocks[2].stack_height != 0 ||
            body.instructions.size() != 21 || body.sites.size() != 19) {
            reject(0);
        }
        if (body.instructions[2].op != ir::Op::Brtrue || body.instructions[2].il_offset != 0x06u ||
            body.instructions[2].x != 3 || body.instructions[2].y != 0 || body.instructions[2].z != 18) {
            reject(0x06u);
        }
        if (body.instructions[17].op != ir::Op::Nop || body.instructions[17].il_offset != 0x2cu ||
            body.instructions[17].x != 0 || body.instructions[17].y != 0 || body.instructions[17].z != 0) {
            reject(0x2cu);
        }
        const auto fullname_field = body.sites[1].binding.symbol;
        const auto qcall_ctor = body.sites[7].binding.symbol;
        const auto str_ctor = body.sites[9].binding.symbol;
        const auto qcall = body.sites[10].binding.symbol;
        const auto ce = body.sites[15].binding.symbol;
        if (!fullname_field || !qcall_ctor || !str_ctor || !qcall || !ce ||
            table.field(fullname_field).definition != types::Definition{source.definition.image, 0x040017bfu} ||
            table.method(qcall_ctor).definition != types::Definition{source.definition.image, 0x060083bdu} ||
            table.method(str_ctor).definition != types::Definition{source.definition.image, 0x060083b4u} ||
            table.method(qcall).definition != types::Definition{source.definition.image, 0x060085d7u} ||
            table.method(ce).definition != types::Definition{source.definition.image, 0x06003e21u} ||
            table.method(ce).arguments.size() != 1 || table.method(ce).arguments.front() != source.result) {
            reject(0);
        }
        const std::vector<ir::Root> base{{0, asm_val}, {1, str_val}, {2, asm_val}};
        const auto check_site = [&](Index ins_i, Index site_i, Index il, ir::ManagedOp op,
                                    Index src, Index dst, Index cnt, ir::ValueType res,
                                    const ir::ManagedBinding& expected,
                                    const std::vector<ir::Root>& extra_roots) {
            const auto& ins = body.instructions[ins_i];
            const auto& site = body.sites[site_i];
            std::vector<ir::Root> expected_roots = base;
            expected_roots.insert(expected_roots.end(), extra_roots.begin(), extra_roots.end());
            if (ins.op != ir::Op::Managed || ins.il_offset != il || ins.x != src || ins.y != site_i ||
                ins.z != cnt || site.op != op || site.il_offset != il || site.source != src ||
                site.destination != dst || site.count != cnt || !(site.result == res) ||
                !(site.binding == expected) || site.roots != expected_roots ||
                !site.switch_targets.empty()) {
                reject(il);
            }
        };
        const ir::ManagedBinding empty{};
        ir::ManagedBinding load_fullname;
        load_fullname.symbol = fullname_field;
        load_fullname.owner = asm_val;
        load_fullname.value = str_val;

        ir::ManagedBinding addr_fullname;
        addr_fullname.symbol = fullname_field;
        addr_fullname.owner = asm_val;
        addr_fullname.value = str_val;

        ir::ManagedBinding asm_borrow;
        asm_borrow.symbol = qcall_ctor;
        asm_borrow.value = asm_ref;
        asm_borrow.parameters = {asm_ref};
        asm_borrow.service = static_cast<Index>(Service::AssemblyHandleBorrow);

        ir::ManagedBinding string_borrow;
        string_borrow.symbol = str_ctor;
        string_borrow.value = str_ref;
        string_borrow.parameters = {str_ref};
        string_borrow.service = static_cast<Index>(Service::StringSlotBorrow);

        ir::ManagedBinding full_name;
        full_name.symbol = qcall;
        full_name.parameters = {asm_ref, str_ref};
        full_name.service = static_cast<Index>(Service::AssemblyFullName);

        ir::ManagedBinding compare_exchange;
        compare_exchange.symbol = ce;
        compare_exchange.value = str_val;
        compare_exchange.parameters = {str_ref, str_val, str_val};

        const ir::ValueType null_ref{ir::Kind::Ref, 0};
        check_site(0, 0, 0x00u, ir::ManagedOp::Copy, 0, 3, 1, asm_val, empty, {});
        check_site(1, 1, 0x01u, ir::ManagedOp::LoadField, 3, 3, 1, str_val, load_fullname, {{3, asm_val}});
        check_site(3, 2, 0x08u, ir::ManagedOp::Null, 0, 3, 0, null_ref, empty, {});
        check_site(4, 3, 0x09u, ir::ManagedOp::Copy, 3, 1, 1, str_val, empty, {{3, null_ref}});
        check_site(5, 4, 0x0au, ir::ManagedOp::Copy, 0, 3, 1, asm_val, empty, {});
        check_site(6, 5, 0x0bu, ir::ManagedOp::Copy, 3, 2, 1, asm_val, empty, {{3, asm_val}});
        check_site(7, 6, 0x0cu, ir::ManagedOp::Address, 2, 3, 1, asm_ref, empty, {});
        check_site(8, 7, 0x0eu, ir::ManagedOp::Call, 3, 3, 1, asm_ref, asm_borrow, {{3, asm_ref}});
        check_site(9, 8, 0x13u, ir::ManagedOp::Address, 1, 4, 1, str_ref, empty, {{3, asm_ref}});
        check_site(10, 9, 0x15u, ir::ManagedOp::Call, 4, 4, 1, str_ref, string_borrow, {{3, asm_ref}, {4, str_ref}});
        check_site(11, 10, 0x1au, ir::ManagedOp::Call, 3, 0, 2, {}, full_name, {{3, asm_ref}, {4, str_ref}});
        check_site(12, 11, 0x1fu, ir::ManagedOp::Copy, 0, 3, 1, asm_val, empty, {});
        check_site(13, 12, 0x20u, ir::ManagedOp::FieldAddress, 3, 3, 1, str_ref, addr_fullname, {{3, asm_val}});
        check_site(14, 13, 0x25u, ir::ManagedOp::Copy, 1, 4, 1, str_val, empty, {{3, str_ref}});
        check_site(15, 14, 0x26u, ir::ManagedOp::Null, 0, 5, 0, null_ref, empty, {{3, str_ref}, {4, str_val}});
        check_site(16, 15, 0x27u, ir::ManagedOp::Call, 3, 3, 3, str_val, compare_exchange,
                   {{3, str_ref}, {4, str_val}, {5, null_ref}});
        check_site(18, 16, 0x2du, ir::ManagedOp::Copy, 0, 3, 1, asm_val, empty, {});
        check_site(19, 17, 0x2eu, ir::ManagedOp::LoadField, 3, 3, 1, str_val, load_fullname, {{3, asm_val}});
        check_site(20, 18, 0x33u, ir::ManagedOp::Return, 3, 0, 1, {}, empty, {{3, str_val}});
        return;
    }
    if (check_alloc) {
        if (source.definition != method.definition || source.owner != method.owner ||
            !matches_allocate_new_array_body(table, method.id)) {
            reject(0);
        }
        const bool uninit = source.definition.token == 0x06000615u;
        const Index tail_il = uninit ? 0x0bu : 0x08u;
        const Index br_il = uninit ? 0x04u : 0x03u;
        const Index fall_il = uninit ? 0x06u : 0x05u;
        const Index flags_init = uninit ? 16u : 0u;
        const Index mid_count = uninit ? 4u : 2u;
        const auto image = source.definition.image;
        const auto elem = source.arguments.front();
        const auto arr = source.result;
        const auto& arr_type = table.type(arr);
        if (!valid_array_element_shape(table, elem) || types::is_byref_like(table, elem) ||
            arr_type.element != 0x1du ||
            arr_type.arguments.size() != 1 || arr_type.arguments.front() != elem ||
            arr_type.open_definition || body.argument_count != 2 || body.local_count != 2 ||
            body.locals.size() != 2 || body.slot_count != 8 || !body.returns_value ||
            !body.regions.empty() || body.sites.size() != 11 || body.proofs.size() > 1) {
            reject(0);
        }
        const auto flags_type = body.locals[0].type;
        if (body.locals[0].kind != ir::Kind::I32 || !flags_type ||
            table.type(flags_type).definition != types::Definition{image, 0x02000099u} ||
            !(body.locals[1] == ir::ValueType{ir::Kind::Ref, arr})) {
            reject(0);
        }
        const bool folded_false = body.proofs.size() == 1 && body.proofs[0].taken;
        const bool folded_true = body.proofs.size() == 1 && !body.proofs[0].taken;
        const Index ins_base = folded_false ? 4u : 4u + mid_count;
        if ((folded_false ? body.blocks.size() != 2 : body.blocks.size() != 3) ||
            body.instructions.size() != ins_base + 13u) {
            reject(0);
        }
        if (body.blocks[0].first != 0 || body.blocks[0].count != 4 || body.blocks[0].stack_height != 0 ||
            (!folded_false && (body.blocks[1].first != 4 || body.blocks[1].count != mid_count ||
                               body.blocks[1].stack_height != 0)) ||
            body.blocks.back().first != ins_base || body.blocks.back().count != 13 ||
            body.blocks.back().stack_height != 0) {
            reject(0);
        }
        const auto check_scalar = [&](Index idx, ir::Op op, Index x, Index y, Index z, Index il) {
            const auto& ins = body.instructions[idx];
            if (ins.op != op || ins.x != x || ins.y != y || ins.z != z || ins.il_offset != il) {
                reject(il);
            }
        };
        check_scalar(0, ir::Op::ConstI32, 4, flags_init, 0, 0x00u);
        check_scalar(1, ir::Op::Move, 2, 4, 0, uninit ? 0x02u : 0x01u);
        check_scalar(2, ir::Op::ConvU1, 4, 1, 0, uninit ? 0x03u : 0x02u);
        if (body.proofs.empty()) {
            check_scalar(3, ir::Op::Brfalse, 4, 0, ins_base, br_il);
        } else {
            const auto& proof = body.proofs[0];
            if (proof.il_offset != br_il || proof.op != ir::Op::Brfalse ||
                proof.target_il != tail_il || proof.fallthrough_il != fall_il ||
                proof.left.kind != ir::FactKind::I32 || !(proof.right == ir::Fact{}) ||
                (proof.left.bits == 0u) != folded_false) {
                reject(br_il);
            }
            if (folded_false) {
                check_scalar(3, ir::Op::Br, 0, 0, ins_base, br_il);
            } else if (folded_true) {
                check_scalar(3, ir::Op::Nop, 0, 0, 0, br_il);
            }
        }
        if (!folded_false) {
            if (uninit) {
                check_scalar(4, ir::Op::Move, 4, 2, 0, 0x06u);
                check_scalar(5, ir::Op::ConstI32, 5, 64, 0, 0x07u);
                check_scalar(6, ir::Op::Or, 4, 4, 5, 0x09u);
                check_scalar(7, ir::Op::Move, 2, 4, 0, 0x0au);
            } else {
                check_scalar(4, ir::Op::ConstI32, 4, 64, 0, 0x05u);
                check_scalar(5, ir::Op::Move, 2, 4, 0, 0x07u);
            }
        }
        const auto from_handle = body.sites[3].binding.symbol;
        const auto get_handle = body.sites[4].binding.symbol;
        const auto to_int_ptr = body.sites[5].binding.symbol;
        const auto create_handle = body.sites[7].binding.symbol;
        const auto qcall = body.sites[8].binding.symbol;
        const auto handle_type = body.sites[2].result.type;
        const auto type_type = body.sites[3].result.type;
        if (!from_handle || !get_handle || !to_int_ptr || !create_handle || !qcall ||
            !handle_type || !type_type ||
            table.type(handle_type).definition != scope.find_type(image, "System", "RuntimeTypeHandle") ||
            table.type(type_type).definition != scope.find_type(image, "System", "Type") ||
            table.method(from_handle).definition != types::Definition{image, 0x06000a81u} ||
            table.method(get_handle).definition != types::Definition{image, 0x06000b0du} ||
            table.method(to_int_ptr).definition != types::Definition{image, 0x060006fdu} ||
            table.method(create_handle).definition != types::Definition{image, 0x060083b6u} ||
            table.method(create_handle).arguments.size() != 1 ||
            table.method(create_handle).arguments.front() != arr ||
            table.method(qcall).definition != types::Definition{image, 0x060005cbu}) {
            reject(tail_il);
        }
        const ir::ValueType arr_val{ir::Kind::Ref, arr};
        const ir::ValueType arr_ref{ir::Kind::ByRef, arr};
        const ir::ValueType handle_val{ir::Kind::Value, handle_type};
        const ir::ValueType type_ref{ir::Kind::Ref, type_type};
        const ir::ValueType i32_val{ir::Kind::I32, source.parameters[0]};
        const ir::ValueType flags_val{ir::Kind::I32, flags_type};
        const ir::ValueType null_ref{ir::Kind::Ref, 0};
        const std::vector<ir::Root> base{{3, arr_val}};
        const auto check_site = [&](Index ins_i, Index site_i, Index il, ir::ManagedOp op,
                                    Index src, Index dst, Index cnt, ir::ValueType res,
                                    const ir::ManagedBinding& expected,
                                    const std::vector<ir::Root>& extra_roots) {
            const auto& ins = body.instructions[ins_i];
            const auto& site = body.sites[site_i];
            std::vector<ir::Root> expected_roots = base;
            expected_roots.insert(expected_roots.end(), extra_roots.begin(), extra_roots.end());
            if (ins.op != ir::Op::Managed || ins.il_offset != il || ins.x != src || ins.y != site_i ||
                ins.z != cnt || site.op != op || site.il_offset != il || site.source != src ||
                site.destination != dst || site.count != cnt || !(site.result == res) ||
                !(site.binding == expected) || site.roots != expected_roots ||
                !site.switch_targets.empty()) {
                reject(il);
            }
        };
        const ir::ManagedBinding empty{};
        ir::ManagedBinding tok_bind;
        tok_bind.symbol = arr;
        tok_bind.value = handle_val;

        ir::ManagedBinding from_bind;
        from_bind.symbol = from_handle;
        from_bind.value = type_ref;
        from_bind.parameters = {handle_val};

        ir::ManagedBinding get_bind;
        get_bind.symbol = get_handle;
        get_bind.owner = type_ref;
        get_bind.value = handle_val;
        get_bind.receiver_type = type_type;

        ir::ManagedBinding view_bind;
        view_bind.symbol = to_int_ptr;
        view_bind.value = handle_val;
        view_bind.parameters = {handle_val};
        view_bind.service = static_cast<Index>(Service::ArrayTypeHandleView);

        ir::ManagedBinding slot_bind;
        slot_bind.symbol = create_handle;
        slot_bind.value = arr_ref;
        slot_bind.parameters = {arr_ref};
        slot_bind.service = static_cast<Index>(Service::ArraySlotBorrow);

        ir::ManagedBinding alloc_bind;
        alloc_bind.symbol = qcall;
        alloc_bind.parameters = {handle_val, i32_val, flags_val, arr_ref};
        alloc_bind.service = static_cast<Index>(Service::AllocateNewArray);

        check_site(ins_base + 0, 0, tail_il + 0x00u, ir::ManagedOp::Null, 0, 4, 0, null_ref, empty, {});
        check_site(ins_base + 1, 1, tail_il + 0x01u, ir::ManagedOp::Copy, 4, 3, 1, arr_val, empty, {{4, null_ref}});
        check_site(ins_base + 2, 2, tail_il + 0x02u, ir::ManagedOp::TypeToken, 0, 4, 0, handle_val, tok_bind, {});
        check_site(ins_base + 3, 3, tail_il + 0x07u, ir::ManagedOp::Call, 4, 4, 1, type_ref, from_bind, {{4, handle_val}});
        check_site(ins_base + 4, 4, tail_il + 0x0cu, ir::ManagedOp::CallVirt, 4, 4, 1, handle_val, get_bind, {{4, type_ref}});
        check_site(ins_base + 5, 5, tail_il + 0x11u, ir::ManagedOp::Call, 4, 4, 1, handle_val, view_bind, {{4, handle_val}});
        check_scalar(ins_base + 6, ir::Op::Move, 5, 0, 0, tail_il + 0x16u);
        check_scalar(ins_base + 7, ir::Op::Move, 6, 2, 0, tail_il + 0x17u);
        check_site(ins_base + 8, 6, tail_il + 0x18u, ir::ManagedOp::Address, 3, 7, 1, arr_ref, empty, {{4, handle_val}});
        check_site(ins_base + 9, 7, tail_il + 0x1au, ir::ManagedOp::Call, 7, 7, 1, arr_ref, slot_bind,
                   {{4, handle_val}, {7, arr_ref}});
        check_site(ins_base + 10, 8, tail_il + 0x1fu, ir::ManagedOp::Call, 4, 0, 4, {}, alloc_bind,
                   {{4, handle_val}, {7, arr_ref}});
        check_site(ins_base + 11, 9, tail_il + 0x24u, ir::ManagedOp::Copy, 3, 4, 1, arr_val, empty, {});
        check_site(ins_base + 12, 10, tail_il + 0x25u, ir::ManagedOp::Return, 4, 0, 1, {}, empty, {{4, arr_val}});
        return;
    }
    if (check_exc_msg) {
        if (source.definition != method.definition || source.owner != method.owner ||
            !matches_exception_native_message_body(table, method.id)) {
            reject(0);
        }
        const ir::ValueType str_val{ir::Kind::Ref, source.result};
        const ir::ValueType str_ref{ir::Kind::ByRef, source.result};
        const ir::ValueType kind_val{ir::Kind::I32, source.parameters.front()};
        if (body.argument_count != 1 || body.local_count != 1 || body.locals.size() != 1 ||
            !(body.locals[0] == str_val) || body.slot_count != 5 || !body.returns_value ||
            !body.regions.empty() || !body.proofs.empty() || body.blocks.size() != 1 ||
            body.blocks.front().first != 0 || body.blocks.front().stack_height != 0 ||
            body.blocks.front().count != 8 || body.instructions.size() != 8 ||
            body.sites.size() != 7) {
            reject(0);
        }
        const auto& ldarg0 = body.instructions[2];
        if (ldarg0.op != ir::Op::Move || ldarg0.x != 2 || ldarg0.y != 0 || ldarg0.z != 0 ||
            ldarg0.il_offset != 0x02u) {
            reject(0x02u);
        }
        const auto str_ctor = body.sites[3].binding.symbol;
        const auto qcall = body.sites[4].binding.symbol;
        if (!str_ctor || !qcall ||
            table.method(str_ctor).definition != types::Definition{source.definition.image, 0x060083b4u} ||
            table.method(qcall).definition != types::Definition{source.definition.image, 0x060005a5u}) {
            reject(0);
        }
        const std::vector<ir::Root> base{{1, str_val}};
        const auto check_site = [&](Index ins_i, Index site_i, Index il, ir::ManagedOp op,
                                    Index src, Index dst, Index cnt, ir::ValueType res,
                                    const ir::ManagedBinding& expected,
                                    const std::vector<ir::Root>& extra_roots) {
            const auto& ins = body.instructions[ins_i];
            const auto& site = body.sites[site_i];
            std::vector<ir::Root> expected_roots = base;
            expected_roots.insert(expected_roots.end(), extra_roots.begin(), extra_roots.end());
            if (ins.op != ir::Op::Managed || ins.il_offset != il || ins.x != src || ins.y != site_i ||
                ins.z != cnt || site.op != op || site.il_offset != il || site.source != src ||
                site.destination != dst || site.count != cnt || !(site.result == res) ||
                !(site.binding == expected) || site.roots != expected_roots ||
                !site.switch_targets.empty()) {
                reject(il);
            }
        };
        const ir::ManagedBinding empty{};
        ir::ManagedBinding string_borrow;
        string_borrow.symbol = str_ctor;
        string_borrow.value = str_ref;
        string_borrow.parameters = {str_ref};
        string_borrow.service = static_cast<Index>(Service::StringSlotBorrow);

        ir::ManagedBinding exc_msg;
        exc_msg.symbol = qcall;
        exc_msg.parameters = {kind_val, str_ref};
        exc_msg.service = static_cast<Index>(Service::ExceptionNativeMessage);

        const ir::ValueType null_ref{ir::Kind::Ref, 0};
        check_site(0, 0, 0x00u, ir::ManagedOp::Null, 0, 2, 0, null_ref, empty, {});
        check_site(1, 1, 0x01u, ir::ManagedOp::Copy, 2, 1, 1, str_val, empty, {{2, null_ref}});
        check_site(3, 2, 0x03u, ir::ManagedOp::Address, 1, 3, 1, str_ref, empty, {});
        check_site(4, 3, 0x05u, ir::ManagedOp::Call, 3, 3, 1, str_ref, string_borrow, {{3, str_ref}});
        check_site(5, 4, 0x0au, ir::ManagedOp::Call, 2, 0, 2, {}, exc_msg, {{3, str_ref}});
        check_site(6, 5, 0x0fu, ir::ManagedOp::Copy, 1, 2, 1, str_val, empty, {});
        check_site(7, 6, 0x10u, ir::ManagedOp::Return, 2, 0, 1, {}, empty, {{2, str_val}});
        return;
    }
    if (check_actual_enum) {
        if (source.definition != method.definition || source.owner != method.owner ||
            !matches_is_actual_enum_body(table, method.id)) {
            reject(0);
        }
        const auto image = source.definition.image;
        const ir::ValueType rt{ir::Kind::Ref, source.owner};
        const ir::ValueType rt_ref{ir::Kind::ByRef, source.owner};
        const ir::ValueType bool_val{ir::Kind::I32, source.result};
        if (body.argument_count != 1 || body.local_count != 2 || body.locals.size() != 2 ||
            !(body.locals[0] == rt) || body.locals[1].kind != ir::Kind::I32 ||
            !body.locals[1].type || table.type(body.locals[1].type).element != 0x08u ||
            body.slot_count != 5 || !body.returns_value || !body.regions.empty() ||
            !body.proofs.empty() || body.blocks.size() != 4 || body.instructions.size() != 19 ||
            body.sites.size() != 14) {
            reject(0);
        }
        const ir::ValueType i32_val = body.locals[1];
        const ir::ValueType i32_ref{ir::Kind::ByRef, i32_val.type};
        if (body.blocks[0].first != 0 || body.blocks[0].count != 6 || body.blocks[0].stack_height != 0 ||
            body.blocks[1].first != 6 || body.blocks[1].count != 9 || body.blocks[1].stack_height != 0 ||
            body.blocks[2].first != 15 || body.blocks[2].count != 1 || body.blocks[2].stack_height != 0 ||
            body.blocks[3].first != 16 || body.blocks[3].count != 3 || body.blocks[3].stack_height != 1) {
            reject(0);
        }
        const auto check_scalar = [&](Index idx, ir::Op op, Index x, Index y, Index z, Index il) {
            const auto& ins = body.instructions[idx];
            if (ins.op != op || ins.x != x || ins.y != y || ins.z != z || ins.il_offset != il) {
                reject(il);
            }
        };
        check_scalar(5, ir::Op::Brtrue, 3, 0, 15, 0x0eu);
        check_scalar(10, ir::Op::Move, 2, 4, 0, 0x21u);
        check_scalar(13, ir::Op::Ceq, 3, 3, 4, 0x29u);
        check_scalar(14, ir::Op::Br, 0, 0, 16, 0x2bu);
        check_scalar(15, ir::Op::ConstI32, 3, 0, 0, 0x2du);

        const auto native_th = body.sites[1].binding.symbol;
        const auto is_td = body.sites[4].binding.symbol;
        const auto as_mt = body.sites[6].binding.symbol;
        const auto parent_field = body.sites[7].binding.symbol;
        const auto th_of_enum = body.sites[8].binding.symbol;
        const auto keep_alive = body.sites[12].binding.symbol;
        if (!native_th || !is_td || !as_mt || !parent_field || !th_of_enum || !keep_alive ||
            table.method(native_th).definition != types::Definition{image, 0x0600084du} ||
            table.method(is_td).definition != types::Definition{image, 0x0600816du} ||
            table.method(as_mt).definition != types::Definition{image, 0x0600816eu} ||
            table.field(parent_field).definition != types::Definition{image, 0x0400160au} ||
            table.method(th_of_enum).definition != types::Definition{image, 0x06008170u} ||
            table.method(th_of_enum).arguments.size() != 1 ||
            table.type(table.method(th_of_enum).arguments.front()).definition !=
                scope.find_type(image, "System", "Enum") ||
            table.method(keep_alive).definition != types::Definition{image, 0x060005e0u} ||
            table.method(keep_alive).parameters.size() != 1) {
            reject(0);
        }
        const ir::ValueType obj_val{ir::Kind::Ref, table.method(keep_alive).parameters.front()};
        const std::vector<ir::Root> base{{0, rt}, {1, rt}};
        const auto check_site = [&](Index ins_i, Index site_i, Index il, ir::ManagedOp op,
                                    Index src, Index dst, Index cnt, ir::ValueType res,
                                    const ir::ManagedBinding& expected,
                                    const std::vector<ir::Root>& extra_roots) {
            const auto& ins = body.instructions[ins_i];
            const auto& site = body.sites[site_i];
            std::vector<ir::Root> expected_roots = base;
            expected_roots.insert(expected_roots.end(), extra_roots.begin(), extra_roots.end());
            if (ins.op != ir::Op::Managed || ins.il_offset != il || ins.x != src || ins.y != site_i ||
                ins.z != cnt || site.op != op || site.il_offset != il || site.source != src ||
                site.destination != dst || site.count != cnt || !(site.result == res) ||
                !(site.binding == expected) || site.roots != expected_roots ||
                !site.switch_targets.empty()) {
                reject(il);
            }
        };
        const ir::ManagedBinding empty{};
        ir::ManagedBinding get_native;
        get_native.symbol = native_th;
        get_native.value = rt;
        get_native.parameters = {rt};
        get_native.service = static_cast<Index>(Service::RuntimeTypeNativeHandle);

        ir::ManagedBinding type_desc;
        type_desc.symbol = is_td;
        type_desc.value = bool_val;
        type_desc.parameters = {rt_ref};
        type_desc.service = static_cast<Index>(Service::RuntimeTypeIsTypeDesc);

        ir::ManagedBinding as_table;
        as_table.symbol = as_mt;
        as_table.value = rt;
        as_table.parameters = {rt_ref};
        as_table.service = static_cast<Index>(Service::RuntimeTypeAsTable);

        ir::ManagedBinding parent_tag;
        parent_tag.symbol = parent_field;
        parent_tag.value = i32_val;
        parent_tag.parameters = {rt};
        parent_tag.service = static_cast<Index>(Service::RuntimeTypeParentEnumTag);

        ir::ManagedBinding enum_handle;
        enum_handle.symbol = th_of_enum;
        enum_handle.value = i32_val;
        enum_handle.service = static_cast<Index>(Service::RuntimeTypeEnumHandle);

        ir::ManagedBinding enum_table;
        enum_table.symbol = as_mt;
        enum_table.value = i32_val;
        enum_table.parameters = {i32_ref};
        enum_table.service = static_cast<Index>(Service::RuntimeTypeEnumTable);

        ir::ManagedBinding keep_bind;
        keep_bind.symbol = keep_alive;
        keep_bind.parameters = {obj_val};

        ir::ManagedBinding ret_bind;
        ret_bind.value = bool_val;

        check_site(0, 0, 0x00u, ir::ManagedOp::Copy, 0, 3, 1, rt, empty, {});
        check_site(1, 1, 0x01u, ir::ManagedOp::Call, 3, 3, 1, rt, get_native, {{3, rt}});
        check_site(2, 2, 0x06u, ir::ManagedOp::Copy, 3, 1, 1, rt, empty, {{3, rt}});
        check_site(3, 3, 0x07u, ir::ManagedOp::Address, 1, 3, 1, rt_ref, empty, {});
        check_site(4, 4, 0x09u, ir::ManagedOp::Call, 3, 3, 1, bool_val, type_desc, {{3, rt_ref}});
        check_site(6, 5, 0x10u, ir::ManagedOp::Address, 1, 3, 1, rt_ref, empty, {});
        check_site(7, 6, 0x12u, ir::ManagedOp::Call, 3, 3, 1, rt, as_table, {{3, rt_ref}});
        check_site(8, 7, 0x17u, ir::ManagedOp::Call, 3, 3, 1, i32_val, parent_tag, {{3, rt}});
        check_site(9, 8, 0x1cu, ir::ManagedOp::Call, 4, 4, 0, i32_val, enum_handle, {});
        check_site(11, 9, 0x22u, ir::ManagedOp::Address, 2, 4, 1, i32_ref, empty, {});
        check_site(12, 10, 0x24u, ir::ManagedOp::Call, 4, 4, 1, i32_val, enum_table, {{4, i32_ref}});
        check_site(16, 11, 0x2eu, ir::ManagedOp::Copy, 0, 4, 1, rt, empty, {});
        check_site(17, 12, 0x2fu, ir::ManagedOp::Call, 4, 0, 1, {}, keep_bind, {{4, rt}});
        check_site(18, 13, 0x34u, ir::ManagedOp::Return, 3, 0, 1, {}, ret_bind, {});
        return;
    }
    if (check_actual_iface) {
        const bool is_gen = method.definition.token == 0x06000888u;
        const bool is_gtd = method.definition.token == 0x06000889u;
        const bool is_cgt = method.definition.token == 0x06000887u;
        const bool is_brl = method.definition.token == 0x06000885u;
        const bool matched = is_gen ? matches_runtime_type_is_generic_type_body(table, method.id)
                           : is_gtd ? matches_runtime_type_is_generic_type_definition_body(table, method.id)
                           : is_cgt ? matches_is_constructed_generic_body(table, method.id)
                           : is_brl ? matches_is_byref_like_body(table, method.id)
                                    : matches_is_actual_interface_body(table, method.id);
        if (source.definition != method.definition || source.owner != method.owner || !matched) {
            reject(0);
        }
        const auto image = source.definition.image;
        const ir::ValueType rt{ir::Kind::Ref, source.owner};
        const ir::ValueType rt_ref{ir::Kind::ByRef, source.owner};
        const ir::ValueType bool_val{ir::Kind::I32, source.result};
        if (body.argument_count != 1 || body.local_count != 1 || body.locals.size() != 1 ||
            !(body.locals[0] == rt) || body.slot_count != 4 || !body.returns_value ||
            !body.regions.empty() || !body.proofs.empty() || body.blocks.size() != 4 ||
            body.instructions.size() != 14 || body.sites.size() != 11) {
            reject(0);
        }
        if (body.blocks[0].first != 0 || body.blocks[0].count != 6 || body.blocks[0].stack_height != 0 ||
            body.blocks[1].first != 6 || body.blocks[1].count != 4 || body.blocks[1].stack_height != 0 ||
            body.blocks[2].first != 10 || body.blocks[2].count != 1 || body.blocks[2].stack_height != 0 ||
            body.blocks[3].first != 11 || body.blocks[3].count != 3 || body.blocks[3].stack_height != 1) {
            reject(0);
        }
        const auto check_scalar = [&](Index idx, ir::Op op, Index x, Index y, Index z, Index il) {
            const auto& ins = body.instructions[idx];
            if (ins.op != op || ins.x != x || ins.y != y || ins.z != z || ins.il_offset != il) {
                reject(il);
            }
        };
        check_scalar(5, ir::Op::Brtrue, 2, 0, 10, 0x0eu);
        check_scalar(9, ir::Op::Br, 0, 0, 11, 0x1cu);
        check_scalar(10, ir::Op::ConstI32, 2, 0, 0, 0x1eu);

        const auto native_th = body.sites[1].binding.symbol;
        const auto is_td = body.sites[4].binding.symbol;
        const auto as_mt = body.sites[6].binding.symbol;
        const auto is_iface = body.sites[7].binding.symbol;
        const auto keep_alive = body.sites[9].binding.symbol;
        if (!native_th || !is_td || !as_mt || !is_iface || !keep_alive ||
            table.method(native_th).definition != types::Definition{image, 0x0600084du} ||
            table.method(is_td).definition != types::Definition{image, 0x0600816du} ||
            table.method(as_mt).definition != types::Definition{image, 0x0600816eu} ||
            table.method(is_iface).definition != types::Definition{image,
                is_gen ? 0x06008152u
              : is_gtd ? 0x06008153u
              : is_cgt ? 0x06008154u
              : is_brl ? 0x0600814eu
                       : 0x0600814bu} ||
            table.method(keep_alive).definition != types::Definition{image, 0x060005e0u} ||
            table.method(keep_alive).parameters.size() != 1) {
            reject(0);
        }
        const ir::ValueType obj_val{ir::Kind::Ref, table.method(keep_alive).parameters.front()};
        const std::vector<ir::Root> base{{0, rt}, {1, rt}};
        const auto check_site = [&](Index ins_i, Index site_i, Index il, ir::ManagedOp op,
                                    Index src, Index dst, Index cnt, ir::ValueType res,
                                    const ir::ManagedBinding& expected,
                                    const std::vector<ir::Root>& extra_roots) {
            const auto& ins = body.instructions[ins_i];
            const auto& site = body.sites[site_i];
            std::vector<ir::Root> expected_roots = base;
            expected_roots.insert(expected_roots.end(), extra_roots.begin(), extra_roots.end());
            if (ins.op != ir::Op::Managed || ins.il_offset != il || ins.x != src || ins.y != site_i ||
                ins.z != cnt || site.op != op || site.il_offset != il || site.source != src ||
                site.destination != dst || site.count != cnt || !(site.result == res) ||
                !(site.binding == expected) || site.roots != expected_roots ||
                !site.switch_targets.empty()) {
                reject(il);
            }
        };
        const ir::ManagedBinding empty{};
        ir::ManagedBinding get_native;
        get_native.symbol = native_th;
        get_native.value = rt;
        get_native.parameters = {rt};
        get_native.service = static_cast<Index>(Service::RuntimeTypeNativeHandle);

        ir::ManagedBinding type_desc;
        type_desc.symbol = is_td;
        type_desc.value = bool_val;
        type_desc.parameters = {rt_ref};
        type_desc.service = static_cast<Index>(Service::RuntimeTypeIsTypeDesc);

        ir::ManagedBinding as_table;
        as_table.symbol = as_mt;
        as_table.value = rt;
        as_table.parameters = {rt_ref};
        as_table.service = static_cast<Index>(Service::RuntimeTypeAsTable);

        ir::ManagedBinding iface_query;
        iface_query.symbol = is_iface;
        iface_query.value = bool_val;
        iface_query.parameters = {rt};
        iface_query.service = static_cast<Index>(
            is_gen ? Service::RuntimeTypeHasInstantiation
          : is_gtd ? Service::RuntimeTypeIsGenericTypeDefinition
          : is_cgt ? Service::RuntimeTypeIsConstructedGenericType
          : is_brl ? Service::RuntimeTypeIsByRefLike
                   : Service::RuntimeTypeIsInterface);

        ir::ManagedBinding keep_bind;
        keep_bind.symbol = keep_alive;
        keep_bind.parameters = {obj_val};

        ir::ManagedBinding ret_bind;
        ret_bind.value = bool_val;

        check_site(0, 0, 0x00u, ir::ManagedOp::Copy, 0, 2, 1, rt, empty, {});
        check_site(1, 1, 0x01u, ir::ManagedOp::Call, 2, 2, 1, rt, get_native, {{2, rt}});
        check_site(2, 2, 0x06u, ir::ManagedOp::Copy, 2, 1, 1, rt, empty, {{2, rt}});
        check_site(3, 3, 0x07u, ir::ManagedOp::Address, 1, 2, 1, rt_ref, empty, {});
        check_site(4, 4, 0x09u, ir::ManagedOp::Call, 2, 2, 1, bool_val, type_desc, {{2, rt_ref}});
        check_site(6, 5, 0x10u, ir::ManagedOp::Address, 1, 2, 1, rt_ref, empty, {});
        check_site(7, 6, 0x12u, ir::ManagedOp::Call, 2, 2, 1, rt, as_table, {{2, rt_ref}});
        check_site(8, 7, 0x17u, ir::ManagedOp::Call, 2, 2, 1, bool_val, iface_query, {{2, rt}});
        check_site(11, 8, 0x1fu, ir::ManagedOp::Copy, 0, 3, 1, rt, empty, {});
        check_site(12, 9, 0x20u, ir::ManagedOp::Call, 3, 0, 1, {}, keep_bind, {{3, rt}});
        check_site(13, 10, 0x25u, ir::ManagedOp::Return, 2, 0, 1, {}, ret_bind, {});
        return;
    }
    if (check_single_call) {
        const bool is_attr = method.definition.token == 0x060008c5u;
        const bool is_gvar = method.definition.token == 0x060008b7u;
        const bool matched = is_attr ? matches_get_attributes_body(table, method.id)
                           : is_gvar ? matches_is_generic_parameter_body(table, method.id)
                                     : matches_is_unmanaged_fnptr_body(table, method.id);
        if (source.definition != method.definition || source.owner != method.owner || !matched) {
            reject(0);
        }
        const auto image = source.definition.image;
        const ir::ValueType rt{ir::Kind::Ref, source.owner};
        const ir::ValueType ret_val{ir::Kind::I32, source.result};
        const Index expected_sites = is_attr ? 2u : 3u;
        if (body.argument_count != 1 || body.local_count != 0 || !body.locals.empty() ||
            body.slot_count != 2 || !body.returns_value || !body.regions.empty() ||
            !body.proofs.empty() || body.blocks.size() != 1 ||
            body.blocks[0].first != 0 || body.blocks[0].count != 3 || body.blocks[0].stack_height != 0 ||
            body.instructions.size() != 3 || body.sites.size() != expected_sites) {
            reject(0);
        }
        const Index callee_tok = is_attr ? 0x06000727u : is_gvar ? 0x06000762u : 0x06000731u;
        const auto callee = body.sites[1].binding.symbol;
        if (!callee || table.method(callee).definition != types::Definition{image, callee_tok} ||
            table.method(callee).result != source.result ||
            table.method(callee).parameters.size() != 1 ||
            table.method(callee).parameters.front() != source.owner) {
            reject(0);
        }
        const std::vector<ir::Root> base{{0, rt}};
        const auto check_site = [&](Index ins_i, Index site_i, Index il, ir::ManagedOp op,
                                    Index src, Index dst, Index cnt, ir::ValueType res,
                                    const ir::ManagedBinding& expected,
                                    const std::vector<ir::Root>& extra_roots) {
            const auto& ins = body.instructions[ins_i];
            const auto& site = body.sites[site_i];
            std::vector<ir::Root> expected_roots = base;
            expected_roots.insert(expected_roots.end(), extra_roots.begin(), extra_roots.end());
            if (ins.op != ir::Op::Managed || ins.il_offset != il || ins.x != src || ins.y != site_i ||
                ins.z != cnt || site.op != op || site.il_offset != il || site.source != src ||
                site.destination != dst || site.count != cnt || !(site.result == res) ||
                !(site.binding == expected) || site.roots != expected_roots ||
                !site.switch_targets.empty()) {
                reject(il);
            }
        };
        const ir::ManagedBinding empty{};
        ir::ManagedBinding query;
        query.symbol = callee;
        query.value = ret_val;
        query.parameters = {rt};
        query.service = static_cast<Index>(
            is_attr ? Service::RuntimeTypeAttributes
          : is_gvar ? Service::RuntimeTypeIsGenericVariable
                    : Service::RuntimeTypeIsUnmanagedFunctionPointer);
        check_site(0, 0, 0x00u, ir::ManagedOp::Copy, 0, 1, 1, rt, empty, {});
        check_site(1, 1, 0x01u, ir::ManagedOp::Call, 1, 1, 1, ret_val, query, {{1, rt}});
        if (is_attr) {
            const auto& ret = body.instructions[2];
            if (ret.op != ir::Op::Ret || ret.x != 1 || ret.y != 0 || ret.z != 0 || ret.il_offset != 0x06u) {
                reject(0x06u);
            }
        } else {
            ir::ManagedBinding ret_bind;
            ret_bind.value = ret_val;
            check_site(2, 2, 0x06u, ir::ManagedOp::Return, 1, 0, 1, {}, ret_bind, {});
        }
        return;
    }
    if (check_is_value_type) {
        if (source.definition != method.definition || source.owner != method.owner ||
            !matches_is_value_type_body(table, method.id)) {
            reject(0);
        }
        const auto image = source.definition.image;
        const ir::ValueType rt{ir::Kind::Ref, source.owner};
        const ir::ValueType rt_ref{ir::Kind::ByRef, source.owner};
        const ir::ValueType bool_val{ir::Kind::I32, source.result};
        if (body.argument_count != 1 || body.local_count != 1 || body.locals.size() != 1 ||
            !(body.locals[0] == rt) || body.slot_count != 4 || !body.returns_value ||
            !body.regions.empty() || !body.proofs.empty() || body.blocks.size() != 3 ||
            body.instructions.size() != 17 || body.sites.size() != 16) {
            reject(0);
        }
        if (body.blocks[0].first != 0 || body.blocks[0].count != 6 || body.blocks[0].stack_height != 0 ||
            body.blocks[1].first != 6 || body.blocks[1].count != 5 || body.blocks[1].stack_height != 0 ||
            body.blocks[2].first != 11 || body.blocks[2].count != 6 || body.blocks[2].stack_height != 0) {
            reject(0);
        }
        const auto& br = body.instructions[5];
        if (br.op != ir::Op::Brfalse || br.x != 2 || br.y != 0 || br.z != 11 || br.il_offset != 0x0eu) {
            reject(0x0eu);
        }
        const auto native_th = body.sites[1].binding.symbol;
        const auto is_td = body.sites[4].binding.symbol;
        const auto from_handle = body.sites[7].binding.symbol;
        const auto is_sub = body.sites[8].binding.symbol;
        const auto as_mt = body.sites[11].binding.symbol;
        const auto is_vt = body.sites[12].binding.symbol;
        const auto keep_alive = body.sites[14].binding.symbol;
        const auto vt_def = scope.find_type(image, "System", "ValueType");
        if (!native_th || !is_td || !from_handle || !is_sub || !as_mt || !is_vt || !keep_alive ||
            table.method(native_th).definition != types::Definition{image, 0x0600084du} ||
            table.method(is_td).definition != types::Definition{image, 0x0600816du} ||
            table.method(from_handle).definition != types::Definition{image, 0x06000a81u} ||
            table.method(is_sub).definition != types::Definition{image, 0x06000b46u} ||
            table.method(as_mt).definition != types::Definition{image, 0x0600816eu} ||
            table.method(is_vt).definition != types::Definition{image, 0x0600814cu} ||
            table.method(keep_alive).definition != types::Definition{image, 0x060005e0u} ||
            table.method(keep_alive).parameters.size() != 1) {
            reject(0);
        }
        const ir::ValueType type_val{ir::Kind::Ref, table.method(is_sub).owner};
        const ir::ValueType obj_val{ir::Kind::Ref, table.method(keep_alive).parameters.front()};
        const ir::ValueType handle_val = body.sites[6].result;
        const auto vt_tok_type = body.sites[6].binding.symbol;
        if (handle_val.kind != ir::Kind::Value || !handle_val.type || !vt_tok_type ||
            table.type(vt_tok_type).definition != vt_def ||
            table.method(from_handle).parameters.size() != 1 ||
            table.method(from_handle).parameters.front() != handle_val.type ||
            table.method(from_handle).result != type_val.type) {
            reject(0x11u);
        }
        validate_type_token(plan, method.id, body.sites[6]);
        const std::vector<ir::Root> base{{0, rt}, {1, rt}};
        const auto check_site = [&](Index ins_i, Index site_i, Index il, ir::ManagedOp op,
                                    Index src, Index dst, Index cnt, ir::ValueType res,
                                    const ir::ManagedBinding& expected,
                                    const std::vector<ir::Root>& extra_roots) {
            const auto& ins = body.instructions[ins_i];
            const auto& site = body.sites[site_i];
            std::vector<ir::Root> expected_roots = base;
            expected_roots.insert(expected_roots.end(), extra_roots.begin(), extra_roots.end());
            if (ins.op != ir::Op::Managed || ins.il_offset != il || ins.x != src || ins.y != site_i ||
                ins.z != cnt || site.op != op || site.il_offset != il || site.source != src ||
                site.destination != dst || site.count != cnt || !(site.result == res) ||
                !(site.binding == expected) || site.roots != expected_roots ||
                !site.switch_targets.empty()) {
                reject(il);
            }
        };
        const ir::ManagedBinding empty{};
        ir::ManagedBinding get_native;
        get_native.symbol = native_th;
        get_native.value = rt;
        get_native.parameters = {rt};
        get_native.service = static_cast<Index>(Service::RuntimeTypeNativeHandle);

        ir::ManagedBinding type_desc;
        type_desc.symbol = is_td;
        type_desc.value = bool_val;
        type_desc.parameters = {rt_ref};
        type_desc.service = static_cast<Index>(Service::RuntimeTypeIsTypeDesc);

        ir::ManagedBinding tok_bind;
        tok_bind.symbol = vt_tok_type;
        tok_bind.value = handle_val;

        ir::ManagedBinding from_bind;
        from_bind.symbol = from_handle;
        from_bind.value = type_val;
        from_bind.parameters = {handle_val};

        ir::ManagedBinding subclass_bind;
        subclass_bind.symbol = is_sub;
        subclass_bind.value = bool_val;
        subclass_bind.parameters = {type_val, type_val};
        subclass_bind.service = static_cast<Index>(Service::RuntimeTypeIsSubclassOf);

        ir::ManagedBinding as_table;
        as_table.symbol = as_mt;
        as_table.value = rt;
        as_table.parameters = {rt_ref};
        as_table.service = static_cast<Index>(Service::RuntimeTypeAsTable);

        ir::ManagedBinding vt_query;
        vt_query.symbol = is_vt;
        vt_query.value = bool_val;
        vt_query.parameters = {rt};
        vt_query.service = static_cast<Index>(Service::RuntimeTypeIsValueType);

        ir::ManagedBinding keep_bind;
        keep_bind.symbol = keep_alive;
        keep_bind.parameters = {obj_val};

        ir::ManagedBinding ret_bind;
        ret_bind.value = bool_val;

        check_site(0, 0, 0x00u, ir::ManagedOp::Copy, 0, 2, 1, rt, empty, {});
        check_site(1, 1, 0x01u, ir::ManagedOp::Call, 2, 2, 1, rt, get_native, {{2, rt}});
        check_site(2, 2, 0x06u, ir::ManagedOp::Copy, 2, 1, 1, rt, empty, {{2, rt}});
        check_site(3, 3, 0x07u, ir::ManagedOp::Address, 1, 2, 1, rt_ref, empty, {});
        check_site(4, 4, 0x09u, ir::ManagedOp::Call, 2, 2, 1, bool_val, type_desc, {{2, rt_ref}});
        check_site(6, 5, 0x10u, ir::ManagedOp::Copy, 0, 2, 1, rt, empty, {});
        check_site(7, 6, 0x11u, ir::ManagedOp::TypeToken, 0, 3, 0, handle_val, tok_bind, {{2, rt}});
        check_site(8, 7, 0x16u, ir::ManagedOp::Call, 3, 3, 1, type_val, from_bind, {{2, rt}, {3, handle_val}});
        check_site(9, 8, 0x1bu, ir::ManagedOp::Call, 2, 2, 2, bool_val, subclass_bind, {{2, rt}, {3, type_val}});
        check_site(10, 9, 0x20u, ir::ManagedOp::Return, 2, 0, 1, {}, ret_bind, {});
        check_site(11, 10, 0x21u, ir::ManagedOp::Address, 1, 2, 1, rt_ref, empty, {});
        check_site(12, 11, 0x23u, ir::ManagedOp::Call, 2, 2, 1, rt, as_table, {{2, rt_ref}});
        check_site(13, 12, 0x28u, ir::ManagedOp::Call, 2, 2, 1, bool_val, vt_query, {{2, rt}});
        check_site(14, 13, 0x2du, ir::ManagedOp::Copy, 0, 3, 1, rt, empty, {});
        check_site(15, 14, 0x2eu, ir::ManagedOp::Call, 3, 0, 1, {}, keep_bind, {{3, rt}});
        check_site(16, 15, 0x33u, ir::ManagedOp::Return, 2, 0, 1, {}, ret_bind, {});
        return;
    }
    if (check_can_cast) {
        if (source.definition != method.definition || source.owner != method.owner ||
            !matches_can_cast_to_body(table, method.id)) {
            reject(0);
        }
        const auto image = source.definition.image;
        const ir::ValueType rt{ir::Kind::Ref, source.parameters[0]};
        const ir::ValueType bool_val{ir::Kind::I32, source.result};
        if (body.argument_count != 2 || body.local_count != 0 || !body.locals.empty() ||
            body.slot_count != 4 || !body.returns_value || !body.regions.empty() ||
            !body.proofs.empty() || body.blocks.size() != 1 ||
            body.blocks[0].first != 0 || body.blocks[0].count != 10 || body.blocks[0].stack_height != 0 ||
            body.instructions.size() != 10 || body.sites.size() != 10) {
            reject(0);
        }
        const auto native_th = body.sites[1].binding.symbol;
        const auto can_cast = body.sites[4].binding.symbol;
        const auto keep_alive = body.sites[6].binding.symbol;
        if (!native_th || !can_cast || !keep_alive ||
            table.method(native_th).definition != types::Definition{image, 0x0600084du} ||
            table.method(can_cast).definition != types::Definition{image, 0x06008174u} ||
            table.method(keep_alive).definition != types::Definition{image, 0x060005e0u} ||
            table.method(keep_alive).parameters.size() != 1) {
            reject(0);
        }
        const ir::ValueType obj_val{ir::Kind::Ref, table.method(keep_alive).parameters.front()};
        const std::vector<ir::Root> base{{0, rt}, {1, rt}};
        const auto check_site = [&](Index ins_i, Index site_i, Index il, ir::ManagedOp op,
                                    Index src, Index dst, Index cnt, ir::ValueType res,
                                    const ir::ManagedBinding& expected,
                                    const std::vector<ir::Root>& extra_roots) {
            const auto& ins = body.instructions[ins_i];
            const auto& site = body.sites[site_i];
            std::vector<ir::Root> expected_roots = base;
            expected_roots.insert(expected_roots.end(), extra_roots.begin(), extra_roots.end());
            if (ins.op != ir::Op::Managed || ins.il_offset != il || ins.x != src || ins.y != site_i ||
                ins.z != cnt || site.op != op || site.il_offset != il || site.source != src ||
                site.destination != dst || site.count != cnt || !(site.result == res) ||
                !(site.binding == expected) || site.roots != expected_roots ||
                !site.switch_targets.empty()) {
                reject(il);
            }
        };
        const ir::ManagedBinding empty{};
        ir::ManagedBinding get_native;
        get_native.symbol = native_th;
        get_native.value = rt;
        get_native.parameters = {rt};
        get_native.service = static_cast<Index>(Service::RuntimeTypeNativeHandle);

        ir::ManagedBinding cast_b;
        cast_b.symbol = can_cast;
        cast_b.value = bool_val;
        cast_b.parameters = {rt, rt};
        cast_b.service = static_cast<Index>(Service::RuntimeTypeCanCastTo);

        ir::ManagedBinding keep_bind;
        keep_bind.symbol = keep_alive;
        keep_bind.parameters = {obj_val};

        ir::ManagedBinding ret_bind;
        ret_bind.value = bool_val;

        check_site(0, 0, 0x00u, ir::ManagedOp::Copy, 0, 2, 1, rt, empty, {});
        check_site(1, 1, 0x01u, ir::ManagedOp::Call, 2, 2, 1, rt, get_native, {{2, rt}});
        check_site(2, 2, 0x06u, ir::ManagedOp::Copy, 1, 3, 1, rt, empty, {{2, rt}});
        check_site(3, 3, 0x07u, ir::ManagedOp::Call, 3, 3, 1, rt, get_native, {{2, rt}, {3, rt}});
        check_site(4, 4, 0x0cu, ir::ManagedOp::Call, 2, 2, 2, bool_val, cast_b, {{2, rt}, {3, rt}});
        check_site(5, 5, 0x11u, ir::ManagedOp::Copy, 0, 3, 1, rt, empty, {});
        check_site(6, 6, 0x12u, ir::ManagedOp::Call, 3, 0, 1, {}, keep_bind, {{3, rt}});
        check_site(7, 7, 0x17u, ir::ManagedOp::Copy, 1, 3, 1, rt, empty, {});
        check_site(8, 8, 0x18u, ir::ManagedOp::Call, 3, 0, 1, {}, keep_bind, {{3, rt}});
        check_site(9, 9, 0x1du, ir::ManagedOp::Return, 2, 0, 1, {}, ret_bind, {});
        return;
    }
    if (check_is_equiv) {
        if (source.definition != method.definition || source.owner != method.owner ||
            !matches_is_equivalent_to_body(table, method.id)) {
            reject(0);
        }
        const auto image = source.definition.image;
        const ir::ValueType rt{ir::Kind::Ref, source.parameters[0]};
        const ir::ValueType rt_ref{ir::Kind::ByRef, source.parameters[0]};
        const ir::ValueType bool_val{ir::Kind::I32, source.result};
        if (body.argument_count != 2 || body.local_count != 0 || !body.locals.empty() ||
            body.slot_count != 5 || !body.returns_value || !body.regions.empty() ||
            !body.proofs.empty() || body.blocks.size() != 1 ||
            body.blocks[0].first != 0 || body.blocks[0].count != 8 || body.blocks[0].stack_height != 0 ||
            body.instructions.size() != 8 || body.sites.size() != 6) {
            reject(0);
        }
        const auto qcall_ctor = body.sites[1].binding.symbol;
        const auto qcall = body.sites[4].binding.symbol;
        if (!qcall_ctor || !qcall ||
            table.method(qcall_ctor).definition != types::Definition{image, 0x060083beu} ||
            table.method(qcall).definition != types::Definition{image, 0x0600076cu}) {
            reject(0);
        }
        const ir::ValueType qcall_res{ir::Kind::I32, table.method(qcall).result};
        const auto check_scalar = [&](Index idx, ir::Op op, Index x, Index y, Index z, Index il) {
            const auto& ins = body.instructions[idx];
            if (ins.op != op || ins.x != x || ins.y != y || ins.z != z || ins.il_offset != il) {
                reject(il);
            }
        };
        check_scalar(5, ir::Op::ConstI32, 3, 1, 0, 0x13u);
        check_scalar(6, ir::Op::Ceq, 2, 2, 3, 0x14u);
        const std::vector<ir::Root> base{{0, rt}, {1, rt}};
        const auto check_site = [&](Index ins_i, Index site_i, Index il, ir::ManagedOp op,
                                    Index src, Index dst, Index cnt, ir::ValueType res,
                                    const ir::ManagedBinding& expected,
                                    const std::vector<ir::Root>& extra_roots) {
            const auto& ins = body.instructions[ins_i];
            const auto& site = body.sites[site_i];
            std::vector<ir::Root> expected_roots = base;
            expected_roots.insert(expected_roots.end(), extra_roots.begin(), extra_roots.end());
            if (ins.op != ir::Op::Managed || ins.il_offset != il || ins.x != src || ins.y != site_i ||
                ins.z != cnt || site.op != op || site.il_offset != il || site.source != src ||
                site.destination != dst || site.count != cnt || !(site.result == res) ||
                !(site.binding == expected) || site.roots != expected_roots ||
                !site.switch_targets.empty()) {
                reject(il);
            }
        };
        const ir::ManagedBinding empty{};
        ir::ManagedBinding rt_borrow;
        rt_borrow.symbol = qcall_ctor;
        rt_borrow.value = rt_ref;
        rt_borrow.parameters = {rt_ref};
        rt_borrow.service = static_cast<Index>(Service::RuntimeTypeRefBorrow);

        ir::ManagedBinding equiv_b;
        equiv_b.symbol = qcall;
        equiv_b.value = qcall_res;
        equiv_b.parameters = {rt_ref, rt_ref};
        equiv_b.service = static_cast<Index>(Service::RuntimeTypeIsEquivalentTo);

        ir::ManagedBinding ret_bind;
        ret_bind.value = bool_val;

        check_site(0, 0, 0x00u, ir::ManagedOp::Address, 0, 2, 1, rt_ref, empty, {});
        check_site(1, 1, 0x02u, ir::ManagedOp::Call, 2, 2, 1, rt_ref, rt_borrow, {{2, rt_ref}});
        check_site(2, 2, 0x07u, ir::ManagedOp::Address, 1, 3, 1, rt_ref, empty, {{2, rt_ref}});
        check_site(3, 3, 0x09u, ir::ManagedOp::Call, 3, 3, 1, rt_ref, rt_borrow, {{2, rt_ref}, {3, rt_ref}});
        check_site(4, 4, 0x0eu, ir::ManagedOp::Call, 2, 2, 2, qcall_res, equiv_b, {{2, rt_ref}, {3, rt_ref}});
        check_site(7, 5, 0x16u, ir::ManagedOp::Return, 2, 0, 1, {}, ret_bind, {});
        return;
    }
    if (check_get_parent) {
        if (source.definition != method.definition || source.owner != method.owner ||
            !matches_get_parent_type_body(table, method.id)) {
            reject(0);
        }
        const auto image = source.definition.image;
        const ir::ValueType rt{ir::Kind::Ref, source.owner};
        const ir::ValueType rt_ref{ir::Kind::ByRef, source.owner};
        const ir::ValueType null_ref{ir::Kind::Ref, 0};
        if (body.argument_count != 1 || body.local_count != 2 || body.locals.size() != 2 ||
            !(body.locals[0] == rt) || body.locals[1].kind != ir::Kind::NativeInt ||
            !body.locals[1].type || table.type(body.locals[1].type).element != 0x18u ||
            body.slot_count != 5 || !body.returns_value || !body.regions.empty() ||
            !body.proofs.empty() || body.blocks.size() != 5 ||
            body.instructions.size() != 23 || body.sites.size() != 19) {
            reject(0);
        }
        const ir::ValueType nint_val = body.locals[1];
        if (body.blocks[0].first != 0 || body.blocks[0].count != 6 || body.blocks[0].stack_height != 0 ||
            body.blocks[1].first != 6 || body.blocks[1].count != 2 || body.blocks[1].stack_height != 0 ||
            body.blocks[2].first != 8 || body.blocks[2].count != 8 || body.blocks[2].stack_height != 0 ||
            body.blocks[3].first != 16 || body.blocks[3].count != 2 || body.blocks[3].stack_height != 0 ||
            body.blocks[4].first != 18 || body.blocks[4].count != 5 || body.blocks[4].stack_height != 0) {
            reject(0);
        }
        const auto check_scalar = [&](Index idx, ir::Op op, Index x, Index y, Index z, Index il) {
            const auto& ins = body.instructions[idx];
            if (ins.op != op || ins.x != x || ins.y != y || ins.z != z || ins.il_offset != il) {
                reject(il);
            }
        };
        check_scalar(5, ir::Op::Brfalse, 3, 0, 8, 0x0eu);
        check_scalar(13, ir::Op::ConstI32, 4, 0, 0, 0x20u);
        check_scalar(14, ir::Op::ConvU, 4, 4, 0, 0x21u);
        check_scalar(15, ir::Op::BneUn, 3, 4, 18, 0x22u);

        const auto native_th = body.sites[1].binding.symbol;
        const auto is_td = body.sites[4].binding.symbol;
        const auto as_mt = body.sites[8].binding.symbol;
        const auto parent_field = body.sites[9].binding.symbol;
        const auto get_rt = body.sites[15].binding.symbol;
        const auto keep_alive = body.sites[17].binding.symbol;
        const auto bool_type = body.sites[4].result.type;
        if (!native_th || !is_td || !as_mt || !parent_field || !get_rt || !keep_alive ||
            !bool_type || table.type(bool_type).element != 0x02u ||
            table.method(native_th).definition != types::Definition{image, 0x0600084du} ||
            table.method(is_td).definition != types::Definition{image, 0x0600816du} ||
            table.method(as_mt).definition != types::Definition{image, 0x0600816eu} ||
            table.field(parent_field).definition != types::Definition{image, 0x0400160au} ||
            table.method(get_rt).definition != types::Definition{image, 0x060006fcu} ||
            table.method(keep_alive).definition != types::Definition{image, 0x060005e0u} ||
            table.method(keep_alive).parameters.size() != 1) {
            reject(0);
        }
        const ir::ValueType bool_val{ir::Kind::I32, bool_type};
        const ir::ValueType obj_val{ir::Kind::Ref, table.method(keep_alive).parameters.front()};
        const std::vector<ir::Root> base{{0, rt}, {1, rt}};
        const auto check_site = [&](Index ins_i, Index site_i, Index il, ir::ManagedOp op,
                                    Index src, Index dst, Index cnt, ir::ValueType res,
                                    const ir::ManagedBinding& expected,
                                    const std::vector<ir::Root>& extra_roots) {
            const auto& ins = body.instructions[ins_i];
            const auto& site = body.sites[site_i];
            std::vector<ir::Root> expected_roots = base;
            expected_roots.insert(expected_roots.end(), extra_roots.begin(), extra_roots.end());
            if (ins.op != ir::Op::Managed || ins.il_offset != il || ins.x != src || ins.y != site_i ||
                ins.z != cnt || site.op != op || site.il_offset != il || site.source != src ||
                site.destination != dst || site.count != cnt || !(site.result == res) ||
                !(site.binding == expected) || site.roots != expected_roots ||
                !site.switch_targets.empty()) {
                reject(il);
            }
        };
        const ir::ManagedBinding empty{};
        ir::ManagedBinding get_native;
        get_native.symbol = native_th;
        get_native.value = rt;
        get_native.parameters = {rt};
        get_native.service = static_cast<Index>(Service::RuntimeTypeNativeHandle);

        ir::ManagedBinding type_desc;
        type_desc.symbol = is_td;
        type_desc.value = bool_val;
        type_desc.parameters = {rt_ref};
        type_desc.service = static_cast<Index>(Service::RuntimeTypeIsTypeDesc);

        ir::ManagedBinding as_table;
        as_table.symbol = as_mt;
        as_table.value = rt;
        as_table.parameters = {rt_ref};
        as_table.service = static_cast<Index>(Service::RuntimeTypeAsTable);

        ir::ManagedBinding parent_id;
        parent_id.symbol = parent_field;
        parent_id.value = nint_val;
        parent_id.parameters = {rt};
        parent_id.service = static_cast<Index>(Service::RuntimeTypeParentTypeId);

        ir::ManagedBinding from_parent;
        from_parent.symbol = get_rt;
        from_parent.value = rt;
        from_parent.parameters = {nint_val};
        from_parent.service = static_cast<Index>(Service::RuntimeTypeFromParentId);

        ir::ManagedBinding keep_bind;
        keep_bind.symbol = keep_alive;
        keep_bind.parameters = {obj_val};

        check_site(0, 0, 0x00u, ir::ManagedOp::Copy, 0, 3, 1, rt, empty, {});
        check_site(1, 1, 0x01u, ir::ManagedOp::Call, 3, 3, 1, rt, get_native, {{3, rt}});
        check_site(2, 2, 0x06u, ir::ManagedOp::Copy, 3, 1, 1, rt, empty, {{3, rt}});
        check_site(3, 3, 0x07u, ir::ManagedOp::Address, 1, 3, 1, rt_ref, empty, {});
        check_site(4, 4, 0x09u, ir::ManagedOp::Call, 3, 3, 1, bool_val, type_desc, {{3, rt_ref}});
        check_site(6, 5, 0x10u, ir::ManagedOp::Null, 0, 3, 0, null_ref, empty, {});
        check_site(7, 6, 0x11u, ir::ManagedOp::Return, 3, 0, 1, {}, empty, {{3, null_ref}});
        check_site(8, 7, 0x12u, ir::ManagedOp::Address, 1, 3, 1, rt_ref, empty, {});
        check_site(9, 8, 0x14u, ir::ManagedOp::Call, 3, 3, 1, rt, as_table, {{3, rt_ref}});
        check_site(10, 9, 0x19u, ir::ManagedOp::Call, 3, 3, 1, nint_val, parent_id, {{3, rt}});
        check_site(11, 10, 0x1eu, ir::ManagedOp::Copy, 3, 2, 1, nint_val, empty, {});
        check_site(12, 11, 0x1fu, ir::ManagedOp::Copy, 2, 3, 1, nint_val, empty, {});
        check_site(16, 12, 0x24u, ir::ManagedOp::Null, 0, 3, 0, null_ref, empty, {});
        check_site(17, 13, 0x25u, ir::ManagedOp::Return, 3, 0, 1, {}, empty, {{3, null_ref}});
        check_site(18, 14, 0x26u, ir::ManagedOp::Copy, 2, 3, 1, nint_val, empty, {});
        check_site(19, 15, 0x27u, ir::ManagedOp::Call, 3, 3, 1, rt, from_parent, {});
        check_site(20, 16, 0x2cu, ir::ManagedOp::Copy, 0, 4, 1, rt, empty, {{3, rt}});
        check_site(21, 17, 0x2du, ir::ManagedOp::Call, 4, 0, 1, {}, keep_bind, {{3, rt}, {4, rt}});
        check_site(22, 18, 0x32u, ir::ManagedOp::Return, 3, 0, 1, {}, empty, {{3, rt}});
        return;
    }
    if (check_get_base) {
        if (source.definition != method.definition || source.owner != method.owner ||
            !matches_get_base_type_body(table, method.id)) {
            reject(0);
        }
        const auto image = source.definition.image;
        const ir::ValueType rt{ir::Kind::Ref, source.owner};
        const ir::ValueType null_ref{ir::Kind::Ref, 0};
        if (body.argument_count != 1 || body.local_count != 5 || body.locals.size() != 5 ||
            body.locals[0].kind != ir::Kind::Ref || !body.locals[0].type ||
            table.type(body.locals[0].type).element != 0x1du ||
            table.type(body.locals[0].type).arguments.size() != 1 ||
            table.type(table.type(body.locals[0].type).arguments.front()).definition !=
                scope.find_type(image, "System", "Type") ||
            !(body.locals[1] == rt) || body.locals[2].kind != ir::Kind::I32 ||
            !body.locals[2].type || table.type(body.locals[2].type).element != 0x08u ||
            !(body.locals[3] == rt) || body.locals[4].kind != ir::Kind::I32 ||
            !body.locals[4].type ||
            table.type(body.locals[4].type).definition !=
                scope.find_type(image, "System.Reflection", "GenericParameterAttributes") ||
            body.slot_count != 7 || !body.returns_value || !body.regions.empty()) {
            reject(0);
        }
        const ir::ValueType type_arr = body.locals[0];
        const std::vector<ir::Root> base{{0, rt}, {1, type_arr}, {2, rt}, {4, rt}};
        const auto check_site = [&](Index ins_i, Index site_i, Index il, ir::ManagedOp op,
                                    Index src, Index dst, Index cnt, ir::ValueType res,
                                    const ir::ManagedBinding& expected,
                                    const std::vector<ir::Root>& extra_roots) {
            const auto& ins = body.instructions[ins_i];
            const auto& site = body.sites[site_i];
            std::vector<ir::Root> expected_roots = base;
            expected_roots.insert(expected_roots.end(), extra_roots.begin(), extra_roots.end());
            if (ins.op != ir::Op::Managed || ins.il_offset != il || ins.x != src || ins.y != site_i ||
                ins.z != cnt || site.op != op || site.il_offset != il || site.source != src ||
                site.destination != dst || site.count != cnt || !(site.result == res) ||
                !(site.binding == expected) || site.roots != expected_roots ||
                !site.switch_targets.empty()) {
                reject(il);
            }
        };
        const auto check_scalar = [&](Index idx, ir::Op op, Index x, Index y, Index z, Index il) {
            const auto& ins = body.instructions[idx];
            if (ins.op != op || ins.x != x || ins.y != y || ins.z != z || ins.il_offset != il) {
                reject(il);
            }
        };
        const bool iface_folded = body.proofs.size() == 1 && body.proofs[0].il_offset == 0x06u &&
                                  !body.proofs[0].taken;
        const bool noniface_folded = body.proofs.size() == 2 && body.proofs[0].il_offset == 0x06u &&
                                     body.proofs[0].taken;
        const bool dynamic_iface = body.proofs.size() == 1 && body.proofs[0].il_offset == 0x10u &&
                                   body.proofs[0].taken;
        if (!iface_folded && !noniface_folded && !dynamic_iface) {
            reject(0);
        }
        if (body.sites.size() < 2) reject(0);
        const auto is_iface = body.sites[1].binding.symbol;
        if (!is_iface || table.method(is_iface).definition != types::Definition{image, 0x06000884u}) {
            reject(0x01u);
        }
        const ir::ValueType bool_val{ir::Kind::I32, table.method(is_iface).result};
        const ir::ManagedBinding empty{};
        ir::ManagedBinding iface_b;
        iface_b.symbol = is_iface;
        iface_b.owner = rt;
        iface_b.value = bool_val;
        if (iface_folded) {
            const auto& p0 = body.proofs[0];
            if (p0.op != ir::Op::Brfalse || p0.target_il != 0x0au || p0.fallthrough_il != 0x08u ||
                p0.left.kind != ir::FactKind::I32 || p0.left.bits == 0u || !(p0.right == ir::Fact{}) ||
                body.blocks.size() != 2 || body.instructions.size() != 5 || body.sites.size() != 4 ||
                body.blocks[0].first != 0 || body.blocks[0].count != 3 || body.blocks[0].stack_height != 0 ||
                body.blocks[1].first != 3 || body.blocks[1].count != 2 || body.blocks[1].stack_height != 0) {
                reject(0x06u);
            }
            check_site(0, 0, 0x00u, ir::ManagedOp::Copy, 0, 6, 1, rt, empty, {});
            check_site(1, 1, 0x01u, ir::ManagedOp::Call, 6, 6, 1, bool_val, iface_b, {{6, rt}});
            check_scalar(2, ir::Op::Nop, 0, 0, 0, 0x06u);
            check_site(3, 2, 0x08u, ir::ManagedOp::Null, 0, 6, 0, null_ref, empty, {});
            check_site(4, 3, 0x09u, ir::ManagedOp::Return, 6, 0, 1, {}, empty, {{6, null_ref}});
            return;
        }
        const auto& p_gvar = noniface_folded ? body.proofs[1] : body.proofs[0];
        if (p_gvar.il_offset != 0x10u || p_gvar.op != ir::Op::Brfalse || !p_gvar.taken ||
            p_gvar.target_il != 0x7bu || p_gvar.fallthrough_il != 0x12u ||
            !(p_gvar.left == ir::Fact{ir::FactKind::I32, 0u}) || !(p_gvar.right == ir::Fact{})) {
            reject(0x10u);
        }
        if (noniface_folded) {
            const auto& p0 = body.proofs[0];
            if (p0.op != ir::Op::Brfalse || p0.target_il != 0x0au || p0.fallthrough_il != 0x08u ||
                !(p0.left == ir::Fact{ir::FactKind::I32, 0u}) || !(p0.right == ir::Fact{}) ||
                body.blocks.size() != 3 || body.instructions.size() != 9 || body.sites.size() != 7 ||
                body.blocks[0].first != 0 || body.blocks[0].count != 3 || body.blocks[0].stack_height != 0 ||
                body.blocks[1].first != 3 || body.blocks[1].count != 3 || body.blocks[1].stack_height != 0 ||
                body.blocks[2].first != 6 || body.blocks[2].count != 3 || body.blocks[2].stack_height != 0) {
                reject(0x06u);
            }
        } else {
            if (body.blocks.size() != 4 || body.instructions.size() != 11 || body.sites.size() != 9 ||
                body.blocks[0].first != 0 || body.blocks[0].count != 3 || body.blocks[0].stack_height != 0 ||
                body.blocks[1].first != 3 || body.blocks[1].count != 2 || body.blocks[1].stack_height != 0 ||
                body.blocks[2].first != 5 || body.blocks[2].count != 3 || body.blocks[2].stack_height != 0 ||
                body.blocks[3].first != 8 || body.blocks[3].count != 3 || body.blocks[3].stack_height != 0) {
                reject(0);
            }
        }
        const Index gvar_ins = noniface_folded ? 3u : 5u;
        const Index gvar_site = noniface_folded ? 2u : 4u;
        const Index par_ins = noniface_folded ? 6u : 8u;
        const Index par_site = noniface_folded ? 4u : 6u;
        const auto is_gvar = body.sites[gvar_site + 1u].binding.symbol;
        const auto get_par = body.sites[par_site + 1u].binding.symbol;
        if (!is_gvar || !get_par ||
            table.method(is_gvar).definition != types::Definition{image, 0x06000762u} ||
            table.method(get_par).definition != types::Definition{image, 0x06000837u}) {
            reject(0x0bu);
        }
        ir::ManagedBinding gvar_b;
        gvar_b.symbol = is_gvar;
        gvar_b.value = bool_val;
        gvar_b.parameters = {rt};
        gvar_b.service = static_cast<Index>(Service::RuntimeTypeIsGenericVariable);

        ir::ManagedBinding par_b;
        par_b.symbol = get_par;
        par_b.owner = rt;
        par_b.value = rt;

        check_site(0, 0, 0x00u, ir::ManagedOp::Copy, 0, 6, 1, rt, empty, {});
        check_site(1, 1, 0x01u, ir::ManagedOp::Call, 6, 6, 1, bool_val, iface_b, {{6, rt}});
        if (noniface_folded) {
            check_scalar(2, ir::Op::Br, 0, 0, 3, 0x06u);
        } else {
            check_scalar(2, ir::Op::Brfalse, 6, 0, 5, 0x06u);
            check_site(3, 2, 0x08u, ir::ManagedOp::Null, 0, 6, 0, null_ref, empty, {});
            check_site(4, 3, 0x09u, ir::ManagedOp::Return, 6, 0, 1, {}, empty, {{6, null_ref}});
        }
        check_site(gvar_ins, gvar_site, 0x0au, ir::ManagedOp::Copy, 0, 6, 1, rt, empty, {});
        check_site(gvar_ins + 1u, gvar_site + 1u, 0x0bu, ir::ManagedOp::Call, 6, 6, 1, bool_val, gvar_b, {{6, rt}});
        check_scalar(gvar_ins + 2u, ir::Op::Br, 0, 0, par_ins, 0x10u);
        check_site(par_ins, par_site, 0x7bu, ir::ManagedOp::Copy, 0, 6, 1, rt, empty, {});
        check_site(par_ins + 1u, par_site + 1u, 0x7cu, ir::ManagedOp::Call, 6, 6, 1, rt, par_b, {{6, rt}});
        check_site(par_ins + 2u, par_site + 2u, 0x81u, ir::ManagedOp::Return, 6, 0, 1, {}, empty, {{6, rt}});
        return;
    }
    if (check_contains_gp) {
        if (source.definition != method.definition || source.owner != method.owner ||
            !matches_contains_generic_variables_body(table, method.id)) {
            reject(0);
        }
        const auto image = source.definition.image;
        const ir::ValueType handle_ref{ir::Kind::ByRef, source.owner};
        const ir::ValueType bool_val{ir::Kind::I32, source.result};
        if (body.argument_count != 1 || body.local_count != 0 || !body.locals.empty() ||
            body.slot_count != 2 || !body.returns_value || !body.regions.empty() ||
            !body.proofs.empty() || body.blocks.size() != 1 ||
            body.blocks[0].first != 0 || body.blocks[0].count != 4 || body.blocks[0].stack_height != 0 ||
            body.instructions.size() != 4 || body.sites.size() != 4) {
            reject(0);
        }
        const auto checked_m = body.sites[1].binding.symbol;
        const auto icall_m = body.sites[2].binding.symbol;
        if (!checked_m || !icall_m ||
            table.method(checked_m).definition != types::Definition{image, 0x060006f6u} ||
            table.method(icall_m).definition != types::Definition{image, 0x06000765u}) {
            reject(0);
        }
        const ir::ValueType rt{ir::Kind::Ref, table.method(checked_m).result};
        const std::vector<ir::Root> base{{0, handle_ref}};
        const auto check_site = [&](Index ins_i, Index site_i, Index il, ir::ManagedOp op,
                                    Index src, Index dst, Index cnt, ir::ValueType res,
                                    const ir::ManagedBinding& expected,
                                    const std::vector<ir::Root>& extra_roots) {
            const auto& ins = body.instructions[ins_i];
            const auto& site = body.sites[site_i];
            std::vector<ir::Root> expected_roots = base;
            expected_roots.insert(expected_roots.end(), extra_roots.begin(), extra_roots.end());
            if (ins.op != ir::Op::Managed || ins.il_offset != il || ins.x != src || ins.y != site_i ||
                ins.z != cnt || site.op != op || site.il_offset != il || site.source != src ||
                site.destination != dst || site.count != cnt || !(site.result == res) ||
                !(site.binding == expected) || site.roots != expected_roots ||
                !site.switch_targets.empty()) {
                reject(il);
            }
        };
        const ir::ManagedBinding empty{};
        ir::ManagedBinding to_rt;
        to_rt.symbol = checked_m;
        to_rt.value = rt;
        to_rt.parameters = {handle_ref};
        to_rt.service = static_cast<Index>(Service::RuntimeTypeHandleToType);

        ir::ManagedBinding contains;
        contains.symbol = icall_m;
        contains.value = bool_val;
        contains.parameters = {rt};
        contains.service = static_cast<Index>(Service::RuntimeTypeContainsGenericVariables);

        ir::ManagedBinding ret_bind;
        ret_bind.value = bool_val;

        check_site(0, 0, 0x00u, ir::ManagedOp::Copy, 0, 1, 1, handle_ref, empty, {});
        check_site(1, 1, 0x01u, ir::ManagedOp::Call, 1, 1, 1, rt, to_rt, {{1, handle_ref}});
        check_site(2, 2, 0x06u, ir::ManagedOp::Call, 1, 1, 1, bool_val, contains, {{1, rt}});
        check_site(3, 3, 0x0bu, ir::ManagedOp::Return, 1, 0, 1, {}, ret_bind, {});
        return;
    }
    if (check_get_elem) {
        if (source.definition != method.definition || source.owner != method.owner ||
            !matches_get_element_type_body(table, method.id)) {
            reject(0);
        }
        const auto image = source.definition.image;
        const ir::ValueType rt{ir::Kind::Ref, source.parameters.front()};
        const ir::ValueType null_ref{ir::Kind::Ref, 0};
        if (body.argument_count != 1 || body.local_count != 1 || body.locals.size() != 1 ||
            body.locals[0].kind != ir::Kind::NativeInt || !body.locals[0].type ||
            table.type(body.locals[0].type).element != 0x18u ||
            body.slot_count != 4 || !body.returns_value || !body.regions.empty() ||
            !body.proofs.empty() || body.blocks.size() != 3 ||
            body.instructions.size() != 14 || body.sites.size() != 13) {
            reject(0);
        }
        const ir::ValueType nint_val = body.locals[0];
        if (body.blocks[0].first != 0 || body.blocks[0].count != 7 || body.blocks[0].stack_height != 0 ||
            body.blocks[1].first != 7 || body.blocks[1].count != 2 || body.blocks[1].stack_height != 0 ||
            body.blocks[2].first != 9 || body.blocks[2].count != 5 || body.blocks[2].stack_height != 0) {
            reject(0);
        }
        const auto check_scalar = [&](Index idx, ir::Op op, Index x, Index y, Index z, Index il) {
            const auto& ins = body.instructions[idx];
            if (ins.op != op || ins.x != x || ins.y != y || ins.z != z || ins.il_offset != il) {
                reject(il);
            }
        };
        check_scalar(6, ir::Op::BneUn, 2, 3, 9, 0x12u);

        const auto native_h = body.sites[1].binding.symbol;
        const auto elem_h = body.sites[2].binding.symbol;
        const auto zero_f = body.sites[5].binding.symbol;
        const auto from_h = body.sites[9].binding.symbol;
        const auto keep_alive = body.sites[11].binding.symbol;
        if (!native_h || !elem_h || !zero_f || !from_h || !keep_alive ||
            table.method(native_h).definition != types::Definition{image, 0x0600084eu} ||
            table.method(elem_h).definition != types::Definition{image, 0x06000728u} ||
            table.field(zero_f).definition != types::Definition{image, 0x04000554u} ||
            table.method(from_h).definition != types::Definition{image, 0x060006fau} ||
            table.method(keep_alive).definition != types::Definition{image, 0x060005e0u} ||
            table.method(keep_alive).parameters.size() != 1) {
            reject(0);
        }
        const ir::ValueType obj_val{ir::Kind::Ref, table.method(keep_alive).parameters.front()};
        const std::vector<ir::Root> base{{0, rt}};
        const auto check_site = [&](Index ins_i, Index site_i, Index il, ir::ManagedOp op,
                                    Index src, Index dst, Index cnt, ir::ValueType res,
                                    const ir::ManagedBinding& expected,
                                    const std::vector<ir::Root>& extra_roots) {
            const auto& ins = body.instructions[ins_i];
            const auto& site = body.sites[site_i];
            std::vector<ir::Root> expected_roots = base;
            expected_roots.insert(expected_roots.end(), extra_roots.begin(), extra_roots.end());
            if (ins.op != ir::Op::Managed || ins.il_offset != il || ins.x != src || ins.y != site_i ||
                ins.z != cnt || site.op != op || site.il_offset != il || site.source != src ||
                site.destination != dst || site.count != cnt || !(site.result == res) ||
                !(site.binding == expected) || site.roots != expected_roots ||
                !site.switch_targets.empty()) {
                reject(il);
            }
        };
        const ir::ManagedBinding empty{};
        ir::ManagedBinding get_native;
        get_native.symbol = native_h;
        get_native.value = rt;
        get_native.parameters = {rt};
        get_native.service = static_cast<Index>(Service::RuntimeTypeNativeHandle);

        ir::ManagedBinding elem_id;
        elem_id.symbol = elem_h;
        elem_id.value = nint_val;
        elem_id.parameters = {rt};
        elem_id.service = static_cast<Index>(Service::RuntimeTypeElementTypeId);

        ir::ManagedBinding load_zero;
        load_zero.symbol = zero_f;
        load_zero.owner = nint_val;
        load_zero.value = nint_val;

        ir::ManagedBinding from_elem;
        from_elem.symbol = from_h;
        from_elem.value = rt;
        from_elem.parameters = {nint_val};
        from_elem.service = static_cast<Index>(Service::RuntimeTypeFromElementId);

        ir::ManagedBinding keep_bind;
        keep_bind.symbol = keep_alive;
        keep_bind.parameters = {obj_val};

        check_site(0, 0, 0x00u, ir::ManagedOp::Copy, 0, 2, 1, rt, empty, {});
        check_site(1, 1, 0x01u, ir::ManagedOp::Call, 2, 2, 1, rt, get_native, {{2, rt}});
        check_site(2, 2, 0x06u, ir::ManagedOp::Call, 2, 2, 1, nint_val, elem_id, {{2, rt}});
        check_site(3, 3, 0x0bu, ir::ManagedOp::Copy, 2, 1, 1, nint_val, empty, {});
        check_site(4, 4, 0x0cu, ir::ManagedOp::Copy, 1, 2, 1, nint_val, empty, {});
        check_site(5, 5, 0x0du, ir::ManagedOp::LoadStatic, 0, 3, 0, nint_val, load_zero, {});
        check_site(7, 6, 0x14u, ir::ManagedOp::Null, 0, 2, 0, null_ref, empty, {});
        check_site(8, 7, 0x15u, ir::ManagedOp::Return, 2, 0, 1, {}, empty, {{2, null_ref}});
        check_site(9, 8, 0x16u, ir::ManagedOp::Copy, 1, 2, 1, nint_val, empty, {});
        check_site(10, 9, 0x17u, ir::ManagedOp::Call, 2, 2, 1, rt, from_elem, {});
        check_site(11, 10, 0x1cu, ir::ManagedOp::Copy, 0, 3, 1, rt, empty, {{2, rt}});
        check_site(12, 11, 0x1du, ir::ManagedOp::Call, 3, 0, 1, {}, keep_bind, {{2, rt}, {3, rt}});
        check_site(13, 12, 0x22u, ir::ManagedOp::Return, 2, 0, 1, {}, empty, {{2, rt}});
        return;
    }
    if (check_get_fn) {
        if (source.definition != method.definition || source.owner != method.owner ||
            !matches_runtime_type_get_full_name_body(table, method.id)) {
            reject(0);
        }
        const auto image = source.definition.image;
        const ir::ValueType cache_val{ir::Kind::Ref, source.owner};
        const ir::ValueType str_val{ir::Kind::Ref, source.result};
        const ir::ValueType str_ref{ir::Kind::ByRef, source.result};
        const ir::ValueType null_ref{ir::Kind::Ref, 0};
        if (body.argument_count != 1 || body.local_count != 0 || !body.locals.empty() ||
            body.slot_count != 4 || !body.returns_value || !body.regions.empty() ||
            !body.proofs.empty() || body.blocks.size() != 5 ||
            body.instructions.size() != 17 || body.sites.size() != 13) {
            reject(0);
        }
        if (body.blocks[0].first != 0 || body.blocks[0].count != 4 || body.blocks[0].stack_height != 0 ||
            body.blocks[1].first != 4 || body.blocks[1].count != 5 || body.blocks[1].stack_height != 1 ||
            body.blocks[2].first != 9 || body.blocks[2].count != 2 || body.blocks[2].stack_height != 0 ||
            body.blocks[3].first != 11 || body.blocks[3].count != 5 || body.blocks[3].stack_height != 0 ||
            body.blocks[4].first != 16 || body.blocks[4].count != 1 || body.blocks[4].stack_height != 1) {
            reject(0);
        }
        const auto check_scalar = [&](Index idx, ir::Op op, Index x, Index y, Index z, Index il) {
            const auto& ins = body.instructions[idx];
            if (ins.op != op || ins.x != x || ins.y != y || ins.z != z || ins.il_offset != il) {
                reject(il);
            }
        };
        check_scalar(3, ir::Op::Brtrue, 2, 0, 16, 0x07u);
        check_scalar(4, ir::Op::Nop, 0, 0, 0, 0x09u);
        check_scalar(8, ir::Op::Brtrue, 1, 0, 11, 0x15u);
        check_scalar(14, ir::Op::ConstI32, 3, 3, 0, 0x20u);

        const auto full_name_field = body.sites[1].binding.symbol;
        const auto rt_field = body.sites[4].binding.symbol;
        const auto compat_m = body.sites[5].binding.symbol;
        const auto construct_m = body.sites[11].binding.symbol;
        if (!full_name_field || !rt_field || !compat_m || !construct_m ||
            table.field(full_name_field).definition != types::Definition{image, 0x0400033au} ||
            table.field(full_name_field).owner != source.owner ||
            table.field(full_name_field).value != source.result ||
            table.field(rt_field).definition != types::Definition{image, 0x04000336u} ||
            table.field(rt_field).owner != source.owner ||
            table.method(compat_m).definition != types::Definition{image, 0x060008cau} ||
            table.method(compat_m).parameters.size() != 1 ||
            table.method(construct_m).definition != types::Definition{image, 0x06000900u} ||
            table.method(construct_m).owner != source.owner ||
            table.method(construct_m).result != source.result ||
            table.method(construct_m).parameters.size() != 2) {
            reject(0);
        }
        const auto rt_type = table.method(compat_m).parameters.front();
        const auto bool_type = table.method(compat_m).result;
        const auto flags_type = table.method(construct_m).parameters[1];
        const auto rt_def = table.scope().find_type(image, "System", "RuntimeType");
        const auto flags_def = table.scope().find_type(image, "System", "TypeNameFormatFlags");
        if (!rt_type || table.type(rt_type).definition != rt_def ||
            table.field(rt_field).value != rt_type ||
            !bool_type || table.type(bool_type).element != 0x02u ||
            !flags_type || table.type(flags_type).definition != flags_def) {
            reject(0);
        }
        const ir::ValueType rt_val{ir::Kind::Ref, rt_type};
        const ir::ValueType bool_val{ir::Kind::I32, bool_type};
        const ir::ValueType flags_val{ir::Kind::I32, flags_type};
        const std::vector<ir::Root> base{{0, cache_val}};
        const auto check_site = [&](Index ins_i, Index site_i, Index il, ir::ManagedOp op,
                                    Index src, Index dst, Index cnt, ir::ValueType res,
                                    const ir::ManagedBinding& expected,
                                    const std::vector<ir::Root>& extra_roots) {
            const auto& ins = body.instructions[ins_i];
            const auto& site = body.sites[site_i];
            std::vector<ir::Root> expected_roots = base;
            expected_roots.insert(expected_roots.end(), extra_roots.begin(), extra_roots.end());
            if (ins.op != ir::Op::Managed || ins.il_offset != il || ins.x != src || ins.y != site_i ||
                ins.z != cnt || site.op != op || site.il_offset != il || site.source != src ||
                site.destination != dst || site.count != cnt || !(site.result == res) ||
                !(site.binding == expected) || site.roots != expected_roots ||
                !site.switch_targets.empty()) {
                reject(il);
            }
        };
        const ir::ManagedBinding empty{};
        ir::ManagedBinding load_fn;
        load_fn.symbol = full_name_field;
        load_fn.owner = cache_val;
        load_fn.value = str_val;

        ir::ManagedBinding load_rt;
        load_rt.symbol = rt_field;
        load_rt.owner = cache_val;
        load_rt.value = rt_val;

        ir::ManagedBinding compat_b;
        compat_b.symbol = compat_m;
        compat_b.value = bool_val;
        compat_b.parameters = {rt_val};
        compat_b.service = static_cast<Index>(Service::RuntimeTypeFullNameRoundtripCompatible);

        ir::ManagedBinding addr_fn;
        addr_fn.symbol = full_name_field;
        addr_fn.owner = cache_val;
        addr_fn.value = str_val;

        ir::ManagedBinding construct_b;
        construct_b.symbol = construct_m;
        construct_b.owner = cache_val;
        construct_b.value = str_val;
        construct_b.parameters = {str_ref, flags_val};

        check_site(0, 0, 0x00u, ir::ManagedOp::Copy, 0, 1, 1, cache_val, empty, {});
        check_site(1, 1, 0x01u, ir::ManagedOp::LoadField, 1, 1, 1, str_val, load_fn, {{1, cache_val}});
        check_site(2, 2, 0x06u, ir::ManagedOp::Copy, 1, 2, 1, str_val, empty, {{1, str_val}});
        check_site(5, 3, 0x0au, ir::ManagedOp::Copy, 0, 1, 1, cache_val, empty, {});
        check_site(6, 4, 0x0bu, ir::ManagedOp::LoadField, 1, 1, 1, rt_val, load_rt, {{1, cache_val}});
        check_site(7, 5, 0x10u, ir::ManagedOp::Call, 1, 1, 1, bool_val, compat_b, {{1, rt_val}});
        check_site(9, 6, 0x17u, ir::ManagedOp::Null, 0, 1, 0, null_ref, empty, {});
        check_site(10, 7, 0x18u, ir::ManagedOp::Return, 1, 0, 1, {}, empty, {{1, null_ref}});
        check_site(11, 8, 0x19u, ir::ManagedOp::Copy, 0, 1, 1, cache_val, empty, {});
        check_site(12, 9, 0x1au, ir::ManagedOp::Copy, 0, 2, 1, cache_val, empty, {{1, cache_val}});
        check_site(13, 10, 0x1bu, ir::ManagedOp::FieldAddress, 2, 2, 1, str_ref, addr_fn, {{1, cache_val}, {2, cache_val}});
        check_site(15, 11, 0x21u, ir::ManagedOp::Call, 1, 1, 3, str_val, construct_b, {{1, cache_val}, {2, str_ref}});
        check_site(16, 12, 0x26u, ir::ManagedOp::Return, 1, 0, 1, {}, empty, {{1, str_val}});
        return;
    }
    if (check_get_ns) {
        if (source.definition != method.definition || source.owner != method.owner ||
            !matches_runtime_type_get_namespace_body(table, method.id)) {
            reject(0);
        }
        const auto image = source.definition.image;
        const ir::ValueType cache_val{ir::Kind::Ref, source.owner};
        const ir::ValueType str_val{ir::Kind::Ref, source.result};
        const ir::ValueType str_ref{ir::Kind::ByRef, source.result};
        const ir::ValueType null_ref{ir::Kind::Ref, 0};
        if (body.argument_count != 1 || body.local_count != 4 || body.locals.size() != 4 ||
            body.slot_count != 8 || !body.returns_value || !body.regions.empty() ||
            !body.proofs.empty() || body.blocks.size() != 7 ||
            body.instructions.size() != 39 || body.sites.size() != 36) {
            reject(0);
        }
        const auto type_def = table.scope().find_type(image, "System", "Type");
        const auto rt_def = table.scope().find_type(image, "System", "RuntimeType");
        const auto member_def = table.scope().find_type(image, "System.Reflection", "MemberInfo");
        const auto type_id = body.locals[0].type;
        const auto rt_id = body.locals[1].type;
        if (body.locals[0].kind != ir::Kind::Ref || !type_id ||
            table.type(type_id).element != 0u || table.type(type_id).definition != type_def ||
            body.locals[1].kind != ir::Kind::Ref || !rt_id ||
            table.type(rt_id).element != 0u || table.type(rt_id).definition != rt_def ||
            !(body.locals[2] == body.locals[1]) || !(body.locals[3] == str_val)) {
            reject(0);
        }
        if (body.blocks[0].first != 0 || body.blocks[0].count != 3 || body.blocks[0].stack_height != 0 ||
            body.blocks[1].first != 3 || body.blocks[1].count != 7 || body.blocks[1].stack_height != 0 ||
            body.blocks[2].first != 10 || body.blocks[2].count != 2 || body.blocks[2].stack_height != 0 ||
            body.blocks[3].first != 12 || body.blocks[3].count != 3 || body.blocks[3].stack_height != 0 ||
            body.blocks[4].first != 15 || body.blocks[4].count != 3 || body.blocks[4].stack_height != 0 ||
            body.blocks[5].first != 18 || body.blocks[5].count != 18 || body.blocks[5].stack_height != 0 ||
            body.blocks[6].first != 36 || body.blocks[6].count != 3 || body.blocks[6].stack_height != 0) {
            reject(0);
        }
        const auto check_scalar = [&](Index idx, ir::Op op, Index x, Index y, Index z, Index il) {
            const auto& ins = body.instructions[idx];
            if (ins.op != op || ins.x != x || ins.y != y || ins.z != z || ins.il_offset != il) {
                reject(il);
            }
        };
        check_scalar(2, ir::Op::Brtrue, 5, 0, 36, 0x06u);
        check_scalar(9, ir::Op::Brfalse, 5, 0, 15, 0x1au);
        check_scalar(17, ir::Op::Brtrue, 5, 0, 12, 0x2bu);

        const auto ns_field = body.sites[1].binding.symbol;
        const auto rt_field = body.sites[3].binding.symbol;
        const auto get_root = body.sites[4].binding.symbol;
        const auto is_fn = body.sites[7].binding.symbol;
        const auto get_decl = body.sites[11].binding.symbol;
        const auto is_nested = body.sites[14].binding.symbol;
        const auto get_mod = body.sites[17].binding.symbol;
        const auto get_imp = body.sites[21].binding.symbol;
        const auto get_tok = body.sites[25].binding.symbol;
        const auto get_ns = body.sites[26].binding.symbol;
        const auto to_str = body.sites[29].binding.symbol;
        const auto keep_alive = body.sites[32].binding.symbol;
        if (!ns_field || !rt_field || !get_root || !is_fn || !get_decl || !is_nested ||
            !get_mod || !get_imp || !get_tok || !get_ns || !to_str || !keep_alive ||
            table.field(ns_field).definition != types::Definition{image, 0x0400033du} ||
            table.field(ns_field).owner != source.owner ||
            table.field(ns_field).value != source.result ||
            table.field(rt_field).definition != types::Definition{image, 0x04000336u} ||
            table.field(rt_field).owner != source.owner ||
            table.field(rt_field).value != rt_id ||
            table.method(get_root).definition != types::Definition{image, 0x06000b42u} ||
            table.method(get_root).owner != type_id || table.method(get_root).result != type_id ||
            !table.method(get_root).parameters.empty() ||
            table.method(is_fn).definition != types::Definition{image, 0x06000aa0u} ||
            table.method(is_fn).owner != type_id || !table.method(is_fn).parameters.empty() ||
            table.method(get_decl).definition != types::Definition{image, 0x06008500u} ||
            table.method(get_decl).result != type_id || !table.method(get_decl).parameters.empty() ||
            table.method(is_nested).definition != types::Definition{image, 0x06000a8bu} ||
            table.method(is_nested).owner != type_id || !table.method(is_nested).parameters.empty() ||
            table.method(get_mod).definition != types::Definition{image, 0x060008d3u} ||
            table.method(get_mod).owner != rt_id || !table.method(get_mod).parameters.empty() ||
            table.method(get_imp).definition != types::Definition{image, 0x06008768u} ||
            !table.method(get_imp).parameters.empty() ||
            table.method(get_tok).definition != types::Definition{image, 0x0600850au} ||
            !table.method(get_tok).parameters.empty() ||
            table.method(get_ns).definition != types::Definition{image, 0x060084d4u} ||
            table.method(get_ns).parameters.size() != 1 ||
            table.method(to_str).definition != types::Definition{image, 0x060006efu} ||
            table.method(to_str).result != source.result || !table.method(to_str).parameters.empty() ||
            table.method(keep_alive).definition != types::Definition{image, 0x060005e0u} ||
            table.method(keep_alive).parameters.size() != 1) {
            reject(0);
        }
        const auto bool_type = table.method(is_fn).result;
        const auto i32_type = table.method(get_tok).result;
        const auto member_type = table.method(get_decl).owner;
        const auto obj_type = table.method(keep_alive).parameters.front();
        if (!bool_type || table.type(bool_type).element != 0x02u ||
            table.method(is_nested).result != bool_type ||
            !i32_type || table.type(i32_type).element != 0x08u ||
            table.method(get_ns).parameters.front() != i32_type ||
            !member_type || table.type(member_type).definition != member_def ||
            table.method(get_tok).owner != member_type ||
            !obj_type || table.type(obj_type).element != 0x1cu) {
            reject(0);
        }
        const ir::ValueType type_val{ir::Kind::Ref, type_id};
        const ir::ValueType rt_val{ir::Kind::Ref, rt_id};
        const ir::ValueType rt_ref{ir::Kind::ByRef, rt_id};
        const ir::ValueType bool_val{ir::Kind::I32, bool_type};
        const ir::ValueType i32_val{ir::Kind::I32, i32_type};
        const ir::ValueType member_val{ir::Kind::Ref, member_type};
        const ir::ValueType obj_val{ir::Kind::Ref, obj_type};
        const std::vector<ir::Root> base{{0, cache_val}, {1, type_val}, {2, rt_val}, {3, rt_val}, {4, str_val}};
        const auto check_site = [&](Index ins_i, Index site_i, Index il, ir::ManagedOp op,
                                    Index src, Index dst, Index cnt, ir::ValueType res,
                                    const ir::ManagedBinding& expected,
                                    const std::vector<ir::Root>& extra_roots) {
            const auto& ins = body.instructions[ins_i];
            const auto& site = body.sites[site_i];
            std::vector<ir::Root> expected_roots = base;
            expected_roots.insert(expected_roots.end(), extra_roots.begin(), extra_roots.end());
            if (ins.op != ir::Op::Managed || ins.il_offset != il || ins.x != src || ins.y != site_i ||
                ins.z != cnt || site.op != op || site.il_offset != il || site.source != src ||
                site.destination != dst || site.count != cnt || !(site.result == res) ||
                !(site.binding == expected) || site.roots != expected_roots ||
                !site.switch_targets.empty()) {
                reject(il);
            }
        };
        const ir::ManagedBinding empty{};
        ir::ManagedBinding load_ns;
        load_ns.symbol = ns_field;
        load_ns.owner = cache_val;
        load_ns.value = str_val;

        ir::ManagedBinding load_rt;
        load_rt.symbol = rt_field;
        load_rt.owner = cache_val;
        load_rt.value = rt_val;

        ir::ManagedBinding root_b;
        root_b.symbol = get_root;
        root_b.value = type_val;
        root_b.parameters = {type_val};
        root_b.service = static_cast<Index>(Service::RuntimeTypeRootView);

        ir::ManagedBinding fn_b;
        fn_b.symbol = is_fn;
        fn_b.value = bool_val;
        fn_b.parameters = {type_val};
        fn_b.service = static_cast<Index>(Service::RuntimeTypeIsFunctionPointer);

        ir::ManagedBinding decl_b;
        decl_b.symbol = get_decl;
        decl_b.value = type_val;
        decl_b.parameters = {member_val};
        decl_b.service = static_cast<Index>(Service::RuntimeTypeRootView);

        ir::ManagedBinding nested_b;
        nested_b.symbol = is_nested;
        nested_b.value = bool_val;
        nested_b.parameters = {type_val};
        nested_b.service = static_cast<Index>(Service::RuntimeTypeNamespaceSkipNested);

        ir::ManagedBinding cast_rt;
        cast_rt.symbol = rt_id;
        cast_rt.value = rt_val;

        ir::ManagedBinding mod_b;
        mod_b.symbol = get_mod;
        mod_b.value = rt_val;
        mod_b.parameters = {rt_val};
        mod_b.service = static_cast<Index>(Service::RuntimeTypeRootView);

        ir::ManagedBinding imp_b;
        imp_b.symbol = get_imp;
        imp_b.value = rt_val;
        imp_b.parameters = {rt_val};
        imp_b.service = static_cast<Index>(Service::RuntimeTypeRootView);

        ir::ManagedBinding tok_b;
        tok_b.symbol = get_tok;
        tok_b.value = i32_val;
        tok_b.parameters = {member_val};
        tok_b.service = static_cast<Index>(Service::RuntimeTypeMetadataToken);

        ir::ManagedBinding ns_b;
        ns_b.symbol = get_ns;
        ns_b.value = str_val;
        ns_b.parameters = {rt_ref, i32_val};
        ns_b.service = static_cast<Index>(Service::RuntimeTypeNamespace);

        ir::ManagedBinding to_str_b;
        to_str_b.symbol = to_str;
        to_str_b.value = str_val;
        to_str_b.parameters = {str_ref};
        to_str_b.service = static_cast<Index>(Service::RuntimeTypeNamespaceString);

        ir::ManagedBinding store_ns;
        store_ns.symbol = ns_field;
        store_ns.owner = cache_val;
        store_ns.value = str_val;

        ir::ManagedBinding keep_b;
        keep_b.symbol = keep_alive;
        keep_b.parameters = {obj_val};

        check_site(0, 0, 0x00u, ir::ManagedOp::Copy, 0, 5, 1, cache_val, empty, {});
        check_site(1, 1, 0x01u, ir::ManagedOp::LoadField, 5, 5, 1, str_val, load_ns, {{5, cache_val}});
        check_site(3, 2, 0x08u, ir::ManagedOp::Copy, 0, 5, 1, cache_val, empty, {});
        check_site(4, 3, 0x09u, ir::ManagedOp::LoadField, 5, 5, 1, rt_val, load_rt, {{5, cache_val}});
        check_site(5, 4, 0x0eu, ir::ManagedOp::Call, 5, 5, 1, type_val, root_b, {{5, rt_val}});
        check_site(6, 5, 0x13u, ir::ManagedOp::Copy, 5, 1, 1, type_val, empty, {{5, type_val}});
        check_site(7, 6, 0x14u, ir::ManagedOp::Copy, 1, 5, 1, type_val, empty, {});
        check_site(8, 7, 0x15u, ir::ManagedOp::Call, 5, 5, 1, bool_val, fn_b, {{5, type_val}});
        check_site(10, 8, 0x1cu, ir::ManagedOp::Null, 0, 5, 0, null_ref, empty, {});
        check_site(11, 9, 0x1du, ir::ManagedOp::Return, 5, 0, 1, {}, empty, {{5, null_ref}});
        check_site(12, 10, 0x1eu, ir::ManagedOp::Copy, 1, 5, 1, type_val, empty, {});
        check_site(13, 11, 0x1fu, ir::ManagedOp::Call, 5, 5, 1, type_val, decl_b, {{5, type_val}});
        check_site(14, 12, 0x24u, ir::ManagedOp::Copy, 5, 1, 1, type_val, empty, {{5, type_val}});
        check_site(15, 13, 0x25u, ir::ManagedOp::Copy, 1, 5, 1, type_val, empty, {});
        check_site(16, 14, 0x26u, ir::ManagedOp::Call, 5, 5, 1, bool_val, nested_b, {{5, type_val}});
        check_site(18, 15, 0x2du, ir::ManagedOp::Copy, 1, 5, 1, type_val, empty, {});
        check_site(19, 16, 0x2eu, ir::ManagedOp::CastClass, 5, 5, 1, rt_val, cast_rt, {{5, type_val}});
        check_site(20, 17, 0x33u, ir::ManagedOp::Call, 5, 5, 1, rt_val, mod_b, {{5, rt_val}});
        check_site(21, 18, 0x38u, ir::ManagedOp::Copy, 5, 2, 1, rt_val, empty, {{5, rt_val}});
        check_site(22, 19, 0x39u, ir::ManagedOp::Copy, 0, 5, 1, cache_val, empty, {});
        check_site(23, 20, 0x3au, ir::ManagedOp::Copy, 2, 6, 1, rt_val, empty, {{5, cache_val}});
        check_site(24, 21, 0x3bu, ir::ManagedOp::Call, 6, 6, 1, rt_val, imp_b, {{5, cache_val}, {6, rt_val}});
        check_site(25, 22, 0x40u, ir::ManagedOp::Copy, 6, 3, 1, rt_val, empty, {{5, cache_val}, {6, rt_val}});
        check_site(26, 23, 0x41u, ir::ManagedOp::Address, 3, 6, 1, rt_ref, empty, {{5, cache_val}});
        check_site(27, 24, 0x43u, ir::ManagedOp::Copy, 1, 7, 1, type_val, empty, {{5, cache_val}, {6, rt_ref}});
        check_site(28, 25, 0x44u, ir::ManagedOp::Call, 7, 7, 1, i32_val, tok_b, {{5, cache_val}, {6, rt_ref}, {7, type_val}});
        check_site(29, 26, 0x49u, ir::ManagedOp::Call, 6, 6, 2, str_val, ns_b, {{5, cache_val}, {6, rt_ref}});
        check_site(30, 27, 0x4eu, ir::ManagedOp::Copy, 6, 4, 1, str_val, empty, {{5, cache_val}, {6, str_val}});
        check_site(31, 28, 0x4fu, ir::ManagedOp::Address, 4, 6, 1, str_ref, empty, {{5, cache_val}});
        check_site(32, 29, 0x51u, ir::ManagedOp::Call, 6, 6, 1, str_val, to_str_b, {{5, cache_val}, {6, str_ref}});
        check_site(33, 30, 0x5cu, ir::ManagedOp::StoreField, 5, 0, 2, {}, store_ns, {{5, cache_val}, {6, str_val}});
        check_site(34, 31, 0x61u, ir::ManagedOp::Copy, 2, 5, 1, rt_val, empty, {});
        check_site(35, 32, 0x62u, ir::ManagedOp::Call, 5, 0, 1, {}, keep_b, {{5, rt_val}});
        check_site(36, 33, 0x67u, ir::ManagedOp::Copy, 0, 5, 1, cache_val, empty, {});
        check_site(37, 34, 0x68u, ir::ManagedOp::LoadField, 5, 5, 1, str_val, load_ns, {{5, cache_val}});
        check_site(38, 35, 0x6du, ir::ManagedOp::Return, 5, 0, 1, {}, empty, {{5, str_val}});
        return;
    }
    if (check_cor_elem) {
        if (source.definition != method.definition || source.owner != method.owner ||
            !matches_cor_element_type_body(table, method.id)) {
            reject(0);
        }
        const auto image = source.definition.image;
        const ir::ValueType rt{ir::Kind::Ref, source.owner};
        const ir::ValueType rt_ref{ir::Kind::ByRef, source.owner};
        const ir::ValueType cor_val{ir::Kind::I32, source.result};
        if (body.argument_count != 1 || body.local_count != 1 || body.locals.size() != 1 ||
            !(body.locals[0] == rt) || body.slot_count != 4 || !body.returns_value ||
            !body.regions.empty() || !body.proofs.empty() || body.blocks.size() != 1 ||
            body.blocks[0].first != 0 || body.blocks[0].count != 9 || body.blocks[0].stack_height != 0 ||
            body.instructions.size() != 9 || body.sites.size() != 8) {
            reject(0);
        }
        const auto& conv_ins = body.instructions[5];
        if (conv_ins.op != ir::Op::ConvU1 || conv_ins.x != 2 || conv_ins.y != 2 || conv_ins.z != 0 ||
            conv_ins.il_offset != 0x0eu) {
            reject(0x0eu);
        }
        const auto native_th = body.sites[1].binding.symbol;
        const auto get_cor = body.sites[4].binding.symbol;
        const auto keep_alive = body.sites[6].binding.symbol;
        const auto i32_type = body.sites[4].result.type;
        if (!native_th || !get_cor || !keep_alive || !i32_type ||
            table.type(i32_type).element != 0x08u ||
            table.method(native_th).definition != types::Definition{image, 0x0600084du} ||
            table.method(get_cor).definition != types::Definition{image, 0x06008172u} ||
            table.method(keep_alive).definition != types::Definition{image, 0x060005e0u} ||
            table.method(keep_alive).parameters.size() != 1) {
            reject(0);
        }
        const ir::ValueType i32_val{ir::Kind::I32, i32_type};
        const ir::ValueType obj_val{ir::Kind::Ref, table.method(keep_alive).parameters.front()};
        const std::vector<ir::Root> base{{0, rt}, {1, rt}};
        const auto check_site = [&](Index ins_i, Index site_i, Index il, ir::ManagedOp op,
                                    Index src, Index dst, Index cnt, ir::ValueType res,
                                    const ir::ManagedBinding& expected,
                                    const std::vector<ir::Root>& extra_roots) {
            const auto& ins = body.instructions[ins_i];
            const auto& site = body.sites[site_i];
            std::vector<ir::Root> expected_roots = base;
            expected_roots.insert(expected_roots.end(), extra_roots.begin(), extra_roots.end());
            if (ins.op != ir::Op::Managed || ins.il_offset != il || ins.x != src || ins.y != site_i ||
                ins.z != cnt || site.op != op || site.il_offset != il || site.source != src ||
                site.destination != dst || site.count != cnt || !(site.result == res) ||
                !(site.binding == expected) || site.roots != expected_roots ||
                !site.switch_targets.empty()) {
                reject(il);
            }
        };
        const ir::ManagedBinding empty{};
        ir::ManagedBinding get_native;
        get_native.symbol = native_th;
        get_native.value = rt;
        get_native.parameters = {rt};
        get_native.service = static_cast<Index>(Service::RuntimeTypeNativeHandle);

        ir::ManagedBinding cor_query;
        cor_query.symbol = get_cor;
        cor_query.value = i32_val;
        cor_query.parameters = {rt_ref};
        cor_query.service = static_cast<Index>(Service::RuntimeTypeCorElementType);

        ir::ManagedBinding keep_bind;
        keep_bind.symbol = keep_alive;
        keep_bind.parameters = {obj_val};

        ir::ManagedBinding ret_bind;
        ret_bind.value = cor_val;

        check_site(0, 0, 0x00u, ir::ManagedOp::Copy, 0, 2, 1, rt, empty, {});
        check_site(1, 1, 0x01u, ir::ManagedOp::Call, 2, 2, 1, rt, get_native, {{2, rt}});
        check_site(2, 2, 0x06u, ir::ManagedOp::Copy, 2, 1, 1, rt, empty, {{2, rt}});
        check_site(3, 3, 0x07u, ir::ManagedOp::Address, 1, 2, 1, rt_ref, empty, {});
        check_site(4, 4, 0x09u, ir::ManagedOp::Call, 2, 2, 1, i32_val, cor_query, {{2, rt_ref}});
        check_site(6, 5, 0x0fu, ir::ManagedOp::Copy, 0, 3, 1, rt, empty, {});
        check_site(7, 6, 0x10u, ir::ManagedOp::Call, 3, 0, 1, {}, keep_bind, {{3, rt}});
        check_site(8, 7, 0x15u, ir::ManagedOp::Return, 2, 0, 1, {}, ret_bind, {});
        return;
    }
    if (check_enum_cor) {
        if (source.definition != method.definition || source.owner != method.owner ||
            !matches_enum_cor_element_body(table, method.id)) {
            reject(0);
        }
        const auto image = source.definition.image;
        const ir::ValueType rt{ir::Kind::Ref, source.parameters.front()};
        const ir::ValueType rt_ref{ir::Kind::ByRef, source.parameters.front()};
        const ir::ValueType cor_val{ir::Kind::I32, source.result};
        if (body.argument_count != 1 || body.local_count != 1 || body.locals.size() != 1 ||
            !(body.locals[0] == rt) || body.slot_count != 4 || !body.returns_value ||
            !body.regions.empty() || !body.proofs.empty() || body.blocks.size() != 1 ||
            body.blocks[0].first != 0 || body.blocks[0].count != 9 || body.blocks[0].stack_height != 0 ||
            body.instructions.size() != 9 || body.sites.size() != 9) {
            reject(0);
        }
        const auto native_th = body.sites[1].binding.symbol;
        const auto as_mt = body.sites[4].binding.symbol;
        const auto prim_cor = body.sites[5].binding.symbol;
        const auto keep_alive = body.sites[7].binding.symbol;
        if (!native_th || !as_mt || !prim_cor || !keep_alive ||
            table.method(native_th).definition != types::Definition{image, 0x0600084du} ||
            table.method(as_mt).definition != types::Definition{image, 0x0600816eu} ||
            table.method(prim_cor).definition != types::Definition{image, 0x06008159u} ||
            table.method(keep_alive).definition != types::Definition{image, 0x060005e0u} ||
            table.method(keep_alive).parameters.size() != 1) {
            reject(0);
        }
        const ir::ValueType obj_val{ir::Kind::Ref, table.method(keep_alive).parameters.front()};
        const std::vector<ir::Root> base{{0, rt}, {1, rt}};
        const auto check_site = [&](Index ins_i, Index site_i, Index il, ir::ManagedOp op,
                                    Index src, Index dst, Index cnt, ir::ValueType res,
                                    const ir::ManagedBinding& expected,
                                    const std::vector<ir::Root>& extra_roots) {
            const auto& ins = body.instructions[ins_i];
            const auto& site = body.sites[site_i];
            std::vector<ir::Root> expected_roots = base;
            expected_roots.insert(expected_roots.end(), extra_roots.begin(), extra_roots.end());
            if (ins.op != ir::Op::Managed || ins.il_offset != il || ins.x != src || ins.y != site_i ||
                ins.z != cnt || site.op != op || site.il_offset != il || site.source != src ||
                site.destination != dst || site.count != cnt || !(site.result == res) ||
                !(site.binding == expected) || site.roots != expected_roots ||
                !site.switch_targets.empty()) {
                reject(il);
            }
        };
        const ir::ManagedBinding empty{};
        ir::ManagedBinding get_native;
        get_native.symbol = native_th;
        get_native.value = rt;
        get_native.parameters = {rt};
        get_native.service = static_cast<Index>(Service::RuntimeTypeNativeHandle);

        ir::ManagedBinding as_table;
        as_table.symbol = as_mt;
        as_table.value = rt;
        as_table.parameters = {rt_ref};
        as_table.service = static_cast<Index>(Service::RuntimeTypeAsTable);

        ir::ManagedBinding prim_query;
        prim_query.symbol = prim_cor;
        prim_query.value = cor_val;
        prim_query.parameters = {rt};
        prim_query.service = static_cast<Index>(Service::RuntimeTypePrimitiveCorElementType);

        ir::ManagedBinding keep_bind;
        keep_bind.symbol = keep_alive;
        keep_bind.parameters = {obj_val};

        ir::ManagedBinding ret_bind;
        ret_bind.value = cor_val;

        check_site(0, 0, 0x00u, ir::ManagedOp::Copy, 0, 2, 1, rt, empty, {});
        check_site(1, 1, 0x01u, ir::ManagedOp::Call, 2, 2, 1, rt, get_native, {{2, rt}});
        check_site(2, 2, 0x06u, ir::ManagedOp::Copy, 2, 1, 1, rt, empty, {{2, rt}});
        check_site(3, 3, 0x07u, ir::ManagedOp::Address, 1, 2, 1, rt_ref, empty, {});
        check_site(4, 4, 0x09u, ir::ManagedOp::Call, 2, 2, 1, rt, as_table, {{2, rt_ref}});
        check_site(5, 5, 0x0eu, ir::ManagedOp::Call, 2, 2, 1, cor_val, prim_query, {{2, rt}});
        check_site(6, 6, 0x13u, ir::ManagedOp::Copy, 0, 3, 1, rt, empty, {});
        check_site(7, 7, 0x14u, ir::ManagedOp::Call, 3, 0, 1, {}, keep_bind, {{3, rt}});
        check_site(8, 8, 0x19u, ir::ManagedOp::Return, 2, 0, 1, {}, ret_bind, {});
        return;
    }
    if (check_enum_under) {
        if (source.definition != method.definition || source.owner != method.owner ||
            !matches_enum_underlying_type_body(table, method.id)) {
            reject(0);
        }
        const auto image = source.definition.image;
        const ir::ValueType rt{ir::Kind::Ref, source.parameters.front()};
        const ir::ValueType rt_ref{ir::Kind::ByRef, source.parameters.front()};
        if (body.argument_count != 1 || body.local_count != 1 || body.locals.size() != 1 ||
            !(body.locals[0] == rt) || body.slot_count != 4 || !body.returns_value ||
            !body.regions.empty() || !body.proofs.empty() || body.blocks.size() != 1 ||
            body.blocks[0].first != 0 || body.blocks[0].count != 11 || body.blocks[0].stack_height != 0 ||
            body.instructions.size() != 11 || body.sites.size() != 11) {
            reject(0);
        }
        const auto under_field = body.sites[0].binding.symbol;
        const auto native_th = body.sites[2].binding.symbol;
        const auto as_mt = body.sites[5].binding.symbol;
        const auto prim_cor = body.sites[6].binding.symbol;
        const auto keep_alive = body.sites[9].binding.symbol;
        const auto rt_arr_type = body.sites[0].result.type;
        const auto cor_type = body.sites[6].result.type;
        const auto cor_def = scope.find_type(image, "System.Reflection", "CorElementType");
        if (!under_field || !native_th || !as_mt || !prim_cor || !keep_alive ||
            !rt_arr_type || !cor_type ||
            table.field(under_field).definition != types::Definition{image, 0x0400025cu} ||
            table.type(rt_arr_type).element != 0x1du ||
            table.type(rt_arr_type).arguments.size() != 1 ||
            table.type(rt_arr_type).arguments.front() != rt.type ||
            table.type(cor_type).definition != cor_def ||
            table.method(native_th).definition != types::Definition{image, 0x0600084du} ||
            table.method(as_mt).definition != types::Definition{image, 0x0600816eu} ||
            table.method(prim_cor).definition != types::Definition{image, 0x06008159u} ||
            table.method(prim_cor).result != cor_type ||
            table.method(keep_alive).definition != types::Definition{image, 0x060005e0u} ||
            table.method(keep_alive).parameters.size() != 1) {
            reject(0);
        }
        const ir::ValueType rt_arr{ir::Kind::Ref, rt_arr_type};
        const ir::ValueType cor_val{ir::Kind::I32, cor_type};
        const ir::ValueType obj_val{ir::Kind::Ref, table.method(keep_alive).parameters.front()};
        const std::vector<ir::Root> base{{0, rt}, {1, rt}};
        const auto check_site = [&](Index ins_i, Index site_i, Index il, ir::ManagedOp op,
                                    Index src, Index dst, Index cnt, ir::ValueType res,
                                    const ir::ManagedBinding& expected,
                                    const std::vector<ir::Root>& extra_roots) {
            const auto& ins = body.instructions[ins_i];
            const auto& site = body.sites[site_i];
            std::vector<ir::Root> expected_roots = base;
            expected_roots.insert(expected_roots.end(), extra_roots.begin(), extra_roots.end());
            if (ins.op != ir::Op::Managed || ins.il_offset != il || ins.x != src || ins.y != site_i ||
                ins.z != cnt || site.op != op || site.il_offset != il || site.source != src ||
                site.destination != dst || site.count != cnt || !(site.result == res) ||
                !(site.binding == expected) || site.roots != expected_roots ||
                !site.switch_targets.empty()) {
                reject(il);
            }
        };
        const ir::ManagedBinding empty{};
        ir::ManagedBinding load_static;
        load_static.symbol = under_field;
        load_static.owner = {ir::Kind::Ref, source.owner};
        load_static.value = rt_arr;

        ir::ManagedBinding get_native;
        get_native.symbol = native_th;
        get_native.value = rt;
        get_native.parameters = {rt};
        get_native.service = static_cast<Index>(Service::RuntimeTypeNativeHandle);

        ir::ManagedBinding as_table;
        as_table.symbol = as_mt;
        as_table.value = rt;
        as_table.parameters = {rt_ref};
        as_table.service = static_cast<Index>(Service::RuntimeTypeAsTable);

        ir::ManagedBinding prim_query;
        prim_query.symbol = prim_cor;
        prim_query.value = cor_val;
        prim_query.parameters = {rt};
        prim_query.service = static_cast<Index>(Service::RuntimeTypePrimitiveCorElementType);

        ir::ManagedBinding load_elem;
        load_elem.owner = rt_arr;
        load_elem.value = rt;

        ir::ManagedBinding keep_bind;
        keep_bind.symbol = keep_alive;
        keep_bind.parameters = {obj_val};

        check_site(0, 0, 0x00u, ir::ManagedOp::LoadStatic, 0, 2, 0, rt_arr, load_static, {});
        check_site(1, 1, 0x05u, ir::ManagedOp::Copy, 0, 3, 1, rt, empty, {{2, rt_arr}});
        check_site(2, 2, 0x06u, ir::ManagedOp::Call, 3, 3, 1, rt, get_native, {{2, rt_arr}, {3, rt}});
        check_site(3, 3, 0x0bu, ir::ManagedOp::Copy, 3, 1, 1, rt, empty, {{2, rt_arr}, {3, rt}});
        check_site(4, 4, 0x0cu, ir::ManagedOp::Address, 1, 3, 1, rt_ref, empty, {{2, rt_arr}});
        check_site(5, 5, 0x0eu, ir::ManagedOp::Call, 3, 3, 1, rt, as_table, {{2, rt_arr}, {3, rt_ref}});
        check_site(6, 6, 0x13u, ir::ManagedOp::Call, 3, 3, 1, cor_val, prim_query, {{2, rt_arr}, {3, rt}});
        check_site(7, 7, 0x18u, ir::ManagedOp::LoadElement, 2, 2, 2, rt, load_elem, {{2, rt_arr}});
        check_site(8, 8, 0x19u, ir::ManagedOp::Copy, 0, 3, 1, rt, empty, {{2, rt}});
        check_site(9, 9, 0x1au, ir::ManagedOp::Call, 3, 0, 1, {}, keep_bind, {{2, rt}, {3, rt}});
        check_site(10, 10, 0x1fu, ir::ManagedOp::Return, 2, 0, 1, {}, empty, {{2, rt}});
        return;
    }
    if (check_is_enum) {
        if (source.definition != method.definition || source.owner != method.owner ||
            !matches_is_enum_body(table, method.id)) {
            reject(0);
        }
        const auto image = source.definition.image;
        const ir::ValueType rt{ir::Kind::Ref, source.owner};
        const ir::ValueType rt_ref{ir::Kind::ByRef, source.owner};
        const ir::ValueType bool_val{ir::Kind::I32, source.result};
        if (body.argument_count != 1 || body.local_count != 2 || body.locals.size() != 2 ||
            !(body.locals[0] == rt) || body.locals[1].kind != ir::Kind::I32 ||
            !body.locals[1].type || table.type(body.locals[1].type).element != 0x08u ||
            body.slot_count != 5 || !body.returns_value || !body.regions.empty() ||
            !body.proofs.empty() || body.blocks.size() != 3 ||
            body.instructions.size() != 22 || body.sites.size() != 19) {
            reject(0);
        }
        const ir::ValueType i32_val = body.locals[1];
        const ir::ValueType i32_ref{ir::Kind::ByRef, i32_val.type};
        if (body.blocks[0].first != 0 || body.blocks[0].count != 6 || body.blocks[0].stack_height != 0 ||
            body.blocks[1].first != 6 || body.blocks[1].count != 5 || body.blocks[1].stack_height != 0 ||
            body.blocks[2].first != 11 || body.blocks[2].count != 11 || body.blocks[2].stack_height != 0) {
            reject(0);
        }
        const auto check_scalar = [&](Index idx, ir::Op op, Index x, Index y, Index z, Index il) {
            const auto& ins = body.instructions[idx];
            if (ins.op != op || ins.x != x || ins.y != y || ins.z != z || ins.il_offset != il) {
                reject(il);
            }
        };
        check_scalar(5, ir::Op::Brfalse, 3, 0, 11, 0x0eu);
        check_scalar(15, ir::Op::Move, 2, 4, 0, 0x32u);
        check_scalar(18, ir::Op::Ceq, 3, 3, 4, 0x3au);

        const auto native_th = body.sites[1].binding.symbol;
        const auto is_td = body.sites[4].binding.symbol;
        const auto from_handle = body.sites[7].binding.symbol;
        const auto is_sub = body.sites[8].binding.symbol;
        const auto as_mt = body.sites[11].binding.symbol;
        const auto parent_field = body.sites[12].binding.symbol;
        const auto th_of_enum = body.sites[13].binding.symbol;
        const auto keep_alive = body.sites[17].binding.symbol;
        const auto enum_def = scope.find_type(image, "System", "Enum");
        if (!native_th || !is_td || !from_handle || !is_sub || !as_mt ||
            !parent_field || !th_of_enum || !keep_alive ||
            table.method(native_th).definition != types::Definition{image, 0x0600084du} ||
            table.method(is_td).definition != types::Definition{image, 0x0600816du} ||
            table.method(from_handle).definition != types::Definition{image, 0x06000a81u} ||
            table.method(is_sub).definition != types::Definition{image, 0x06000b46u} ||
            table.method(as_mt).definition != types::Definition{image, 0x0600816eu} ||
            table.field(parent_field).definition != types::Definition{image, 0x0400160au} ||
            table.method(th_of_enum).definition != types::Definition{image, 0x06008170u} ||
            table.method(th_of_enum).arguments.size() != 1 ||
            table.type(table.method(th_of_enum).arguments.front()).definition != enum_def ||
            table.method(keep_alive).definition != types::Definition{image, 0x060005e0u} ||
            table.method(keep_alive).parameters.size() != 1) {
            reject(0);
        }
        const ir::ValueType type_val{ir::Kind::Ref, table.method(is_sub).owner};
        const ir::ValueType obj_val{ir::Kind::Ref, table.method(keep_alive).parameters.front()};
        const ir::ValueType handle_val = body.sites[6].result;
        const auto enum_tok_type = body.sites[6].binding.symbol;
        if (handle_val.kind != ir::Kind::Value || !handle_val.type || !enum_tok_type ||
            table.type(enum_tok_type).definition != enum_def ||
            table.method(from_handle).parameters.size() != 1 ||
            table.method(from_handle).parameters.front() != handle_val.type ||
            table.method(from_handle).result != type_val.type) {
            reject(0x11u);
        }
        validate_type_token(plan, method.id, body.sites[6]);
        const std::vector<ir::Root> base{{0, rt}, {1, rt}};
        const auto check_site = [&](Index ins_i, Index site_i, Index il, ir::ManagedOp op,
                                    Index src, Index dst, Index cnt, ir::ValueType res,
                                    const ir::ManagedBinding& expected,
                                    const std::vector<ir::Root>& extra_roots) {
            const auto& ins = body.instructions[ins_i];
            const auto& site = body.sites[site_i];
            std::vector<ir::Root> expected_roots = base;
            expected_roots.insert(expected_roots.end(), extra_roots.begin(), extra_roots.end());
            if (ins.op != ir::Op::Managed || ins.il_offset != il || ins.x != src || ins.y != site_i ||
                ins.z != cnt || site.op != op || site.il_offset != il || site.source != src ||
                site.destination != dst || site.count != cnt || !(site.result == res) ||
                !(site.binding == expected) || site.roots != expected_roots ||
                !site.switch_targets.empty()) {
                reject(il);
            }
        };
        const ir::ManagedBinding empty{};
        ir::ManagedBinding get_native;
        get_native.symbol = native_th;
        get_native.value = rt;
        get_native.parameters = {rt};
        get_native.service = static_cast<Index>(Service::RuntimeTypeNativeHandle);

        ir::ManagedBinding type_desc;
        type_desc.symbol = is_td;
        type_desc.value = bool_val;
        type_desc.parameters = {rt_ref};
        type_desc.service = static_cast<Index>(Service::RuntimeTypeIsTypeDesc);

        ir::ManagedBinding tok_bind;
        tok_bind.symbol = enum_tok_type;
        tok_bind.value = handle_val;

        ir::ManagedBinding from_bind;
        from_bind.symbol = from_handle;
        from_bind.value = type_val;
        from_bind.parameters = {handle_val};

        ir::ManagedBinding subclass_bind;
        subclass_bind.symbol = is_sub;
        subclass_bind.value = bool_val;
        subclass_bind.parameters = {type_val, type_val};
        subclass_bind.service = static_cast<Index>(Service::RuntimeTypeIsSubclassOf);

        ir::ManagedBinding as_table;
        as_table.symbol = as_mt;
        as_table.value = rt;
        as_table.parameters = {rt_ref};
        as_table.service = static_cast<Index>(Service::RuntimeTypeAsTable);

        ir::ManagedBinding parent_tag;
        parent_tag.symbol = parent_field;
        parent_tag.value = i32_val;
        parent_tag.parameters = {rt};
        parent_tag.service = static_cast<Index>(Service::RuntimeTypeParentEnumTag);

        ir::ManagedBinding enum_handle;
        enum_handle.symbol = th_of_enum;
        enum_handle.value = i32_val;
        enum_handle.service = static_cast<Index>(Service::RuntimeTypeEnumHandle);

        ir::ManagedBinding enum_table;
        enum_table.symbol = as_mt;
        enum_table.value = i32_val;
        enum_table.parameters = {i32_ref};
        enum_table.service = static_cast<Index>(Service::RuntimeTypeEnumTable);

        ir::ManagedBinding keep_bind;
        keep_bind.symbol = keep_alive;
        keep_bind.parameters = {obj_val};

        ir::ManagedBinding ret_bind;
        ret_bind.value = bool_val;

        check_site(0, 0, 0x00u, ir::ManagedOp::Copy, 0, 3, 1, rt, empty, {});
        check_site(1, 1, 0x01u, ir::ManagedOp::Call, 3, 3, 1, rt, get_native, {{3, rt}});
        check_site(2, 2, 0x06u, ir::ManagedOp::Copy, 3, 1, 1, rt, empty, {{3, rt}});
        check_site(3, 3, 0x07u, ir::ManagedOp::Address, 1, 3, 1, rt_ref, empty, {});
        check_site(4, 4, 0x09u, ir::ManagedOp::Call, 3, 3, 1, bool_val, type_desc, {{3, rt_ref}});
        check_site(6, 5, 0x10u, ir::ManagedOp::Copy, 0, 3, 1, rt, empty, {});
        check_site(7, 6, 0x11u, ir::ManagedOp::TypeToken, 0, 4, 0, handle_val, tok_bind, {{3, rt}});
        check_site(8, 7, 0x16u, ir::ManagedOp::Call, 4, 4, 1, type_val, from_bind, {{3, rt}, {4, handle_val}});
        check_site(9, 8, 0x1bu, ir::ManagedOp::Call, 3, 3, 2, bool_val, subclass_bind, {{3, rt}, {4, type_val}});
        check_site(10, 9, 0x20u, ir::ManagedOp::Return, 3, 0, 1, {}, ret_bind, {});
        check_site(11, 10, 0x21u, ir::ManagedOp::Address, 1, 3, 1, rt_ref, empty, {});
        check_site(12, 11, 0x23u, ir::ManagedOp::Call, 3, 3, 1, rt, as_table, {{3, rt_ref}});
        check_site(13, 12, 0x28u, ir::ManagedOp::Call, 3, 3, 1, i32_val, parent_tag, {{3, rt}});
        check_site(14, 13, 0x2du, ir::ManagedOp::Call, 4, 4, 0, i32_val, enum_handle, {});
        check_site(16, 14, 0x33u, ir::ManagedOp::Address, 2, 4, 1, i32_ref, empty, {});
        check_site(17, 15, 0x35u, ir::ManagedOp::Call, 4, 4, 1, i32_val, enum_table, {{4, i32_ref}});
        check_site(19, 16, 0x3cu, ir::ManagedOp::Copy, 0, 4, 1, rt, empty, {});
        check_site(20, 17, 0x3du, ir::ManagedOp::Call, 4, 0, 1, {}, keep_bind, {{4, rt}});
        check_site(21, 18, 0x42u, ir::ManagedOp::Return, 3, 0, 1, {}, ret_bind, {});
        return;
    }
    if (check_arr_val) {
        if (source.definition != method.definition || source.owner != method.owner ||
            !matches_array_value_of_element_body(table, method.id)) {
            reject(0);
        }
        const auto image = source.definition.image;
        const ir::ValueType arr_val{ir::Kind::Ref, source.owner};
        const ir::ValueType obj_val{ir::Kind::Ref, source.parameters.front()};
        if (body.argument_count != 2 || body.local_count != 0 || !body.locals.empty() ||
            body.slot_count != 4 || !body.returns_value || !body.regions.empty() ||
            !body.proofs.empty() || body.blocks.size() != 1 ||
            body.blocks[0].first != 0 || body.blocks[0].count != 7 || body.blocks[0].stack_height != 0 ||
            body.instructions.size() != 7 || body.sites.size() != 6) {
            reject(0);
        }
        const auto& ceq_ins = body.instructions[5];
        if (ceq_ins.op != ir::Op::Ceq || ceq_ins.x != 2 || ceq_ins.y != 2 || ceq_ins.z != 3 ||
            ceq_ins.il_offset != 0x11u) {
            reject(0x11u);
        }
        const auto get_mt = body.sites[1].binding.symbol;
        const auto elem_field = body.sites[2].binding.symbol;
        const auto i32_type = body.sites[2].result.type;
        if (!get_mt || !elem_field || !i32_type || table.type(i32_type).element != 0x08u ||
            table.method(get_mt).definition != types::Definition{image, 0x0600811bu} ||
            table.field(elem_field).definition != types::Definition{image, 0x0400160cu}) {
            reject(0);
        }
        const ir::ValueType i32_val{ir::Kind::I32, i32_type};
        const std::vector<ir::Root> base{{0, arr_val}, {1, obj_val}};
        const auto check_site = [&](Index ins_i, Index site_i, Index il, ir::ManagedOp op,
                                    Index src, Index dst, Index cnt, ir::ValueType res,
                                    const ir::ManagedBinding& expected,
                                    const std::vector<ir::Root>& extra_roots) {
            const auto& ins = body.instructions[ins_i];
            const auto& site = body.sites[site_i];
            std::vector<ir::Root> expected_roots = base;
            expected_roots.insert(expected_roots.end(), extra_roots.begin(), extra_roots.end());
            if (ins.op != ir::Op::Managed || ins.il_offset != il || ins.x != src || ins.y != site_i ||
                ins.z != cnt || site.op != op || site.il_offset != il || site.source != src ||
                site.destination != dst || site.count != cnt || !(site.result == res) ||
                !(site.binding == expected) || site.roots != expected_roots ||
                !site.switch_targets.empty()) {
                reject(il);
            }
        };
        const ir::ManagedBinding empty{};
        ir::ManagedBinding arr_table;
        arr_table.symbol = get_mt;
        arr_table.value = arr_val;
        arr_table.parameters = {arr_val};
        arr_table.service = static_cast<Index>(Service::ArrayElementTableView);

        ir::ManagedBinding elem_id;
        elem_id.symbol = elem_field;
        elem_id.value = i32_val;
        elem_id.parameters = {arr_val};
        elem_id.service = static_cast<Index>(Service::ArrayElementTypeId);

        ir::ManagedBinding obj_id;
        obj_id.symbol = get_mt;
        obj_id.value = i32_val;
        obj_id.parameters = {obj_val};
        obj_id.service = static_cast<Index>(Service::ObjectTypeId);

        ir::ManagedBinding ret_bind;
        ret_bind.value = {ir::Kind::I32, source.result};

        check_site(0, 0, 0x00u, ir::ManagedOp::Copy, 0, 2, 1, arr_val, empty, {});
        check_site(1, 1, 0x01u, ir::ManagedOp::Call, 2, 2, 1, arr_val, arr_table, {{2, arr_val}});
        check_site(2, 2, 0x06u, ir::ManagedOp::Call, 2, 2, 1, i32_val, elem_id, {{2, arr_val}});
        check_site(3, 3, 0x0bu, ir::ManagedOp::Copy, 1, 3, 1, obj_val, empty, {});
        check_site(4, 4, 0x0cu, ir::ManagedOp::Call, 3, 3, 1, i32_val, obj_id, {{3, obj_val}});
        check_site(6, 5, 0x13u, ir::ManagedOp::Return, 2, 0, 1, {}, ret_bind, {});
        return;
    }
    if (check_get_inst_pub) {
        if (source.definition != method.definition || source.owner != method.owner ||
            !matches_get_instantiation_public_body(table, method.id)) {
            reject(0);
        }
        const auto image = source.definition.image;
        const ir::ValueType handle_val{ir::Kind::Value, source.owner};
        const ir::ValueType handle_ref{ir::Kind::ByRef, source.owner};
        const ir::ValueType arr_val{ir::Kind::Ref, source.result};
        const ir::ValueType arr_ref{ir::Kind::ByRef, source.result};
        const ir::ValueType null_ref{ir::Kind::Ref, 0};
        if (body.argument_count != 1 || body.local_count != 2 || body.locals.size() != 2 ||
            !(body.locals[0] == arr_val) || !(body.locals[1] == handle_val) ||
            body.slot_count != 6 || !body.returns_value || !body.regions.empty() ||
            !body.proofs.empty() || body.blocks.size() != 1 ||
            body.blocks[0].first != 0 || body.blocks[0].count != 13 || body.blocks[0].stack_height != 0 ||
            body.instructions.size() != 13 || body.sites.size() != 12) {
            reject(0);
        }
        const auto& flag_ins = body.instructions[9];
        if (flag_ins.op != ir::Op::ConstI32 || flag_ins.x != 5 || flag_ins.y != 0 || flag_ins.z != 0 ||
            flag_ins.il_offset != 0x17u) {
            reject(0x17u);
        }
        const auto native_h = body.sites[3].binding.symbol;
        const auto qcall_ctor = body.sites[6].binding.symbol;
        const auto create_h = body.sites[8].binding.symbol;
        const auto qcall = body.sites[9].binding.symbol;
        if (!native_h || !qcall_ctor || !create_h || !qcall ||
            table.method(native_h).definition != types::Definition{image, 0x060006f5u} ||
            table.method(qcall_ctor).definition != types::Definition{image, 0x060083bfu} ||
            table.method(create_h).definition != types::Definition{image, 0x060083b6u} ||
            table.method(create_h).arguments.size() != 1 ||
            table.method(create_h).arguments.front() != source.result ||
            table.method(qcall).definition != types::Definition{image, 0x06000752u} ||
            table.method(qcall).parameters.size() != 3) {
            reject(0);
        }
        const ir::ValueType flag_val{ir::Kind::I32, table.method(qcall).parameters[2]};
        const std::vector<ir::Root> base{{0, handle_ref}, {1, arr_val}, {2, handle_val}};
        const auto check_site = [&](Index ins_i, Index site_i, Index il, ir::ManagedOp op,
                                    Index src, Index dst, Index cnt, ir::ValueType res,
                                    const ir::ManagedBinding& expected,
                                    const std::vector<ir::Root>& extra_roots) {
            const auto& ins = body.instructions[ins_i];
            const auto& site = body.sites[site_i];
            std::vector<ir::Root> expected_roots = base;
            expected_roots.insert(expected_roots.end(), extra_roots.begin(), extra_roots.end());
            if (ins.op != ir::Op::Managed || ins.il_offset != il || ins.x != src || ins.y != site_i ||
                ins.z != cnt || site.op != op || site.il_offset != il || site.source != src ||
                site.destination != dst || site.count != cnt || !(site.result == res) ||
                !(site.binding == expected) || site.roots != expected_roots ||
                !site.switch_targets.empty()) {
                reject(il);
            }
        };
        const ir::ManagedBinding empty{};
        ir::ManagedBinding native_checked;
        native_checked.symbol = native_h;
        native_checked.value = handle_val;
        native_checked.parameters = {handle_ref};
        native_checked.service = static_cast<Index>(Service::RuntimeTypeHandleChecked);

        ir::ManagedBinding handle_borrow;
        handle_borrow.symbol = qcall_ctor;
        handle_borrow.value = handle_ref;
        handle_borrow.parameters = {handle_ref};
        handle_borrow.service = static_cast<Index>(Service::TypeHandleBorrow);

        ir::ManagedBinding slot_borrow;
        slot_borrow.symbol = create_h;
        slot_borrow.value = arr_ref;
        slot_borrow.parameters = {arr_ref};
        slot_borrow.service = static_cast<Index>(Service::RuntimeTypeArraySlotBorrow);

        ir::ManagedBinding get_inst;
        get_inst.symbol = qcall;
        get_inst.parameters = {handle_ref, arr_ref, flag_val};
        get_inst.service = static_cast<Index>(Service::RuntimeTypeGetInstantiation);

        check_site(0, 0, 0x00u, ir::ManagedOp::Null, 0, 3, 0, null_ref, empty, {});
        check_site(1, 1, 0x01u, ir::ManagedOp::Copy, 3, 1, 1, arr_val, empty, {{3, null_ref}});
        check_site(2, 2, 0x02u, ir::ManagedOp::Copy, 0, 3, 1, handle_ref, empty, {});
        check_site(3, 3, 0x03u, ir::ManagedOp::Call, 3, 3, 1, handle_val, native_checked, {{3, handle_ref}});
        check_site(4, 4, 0x08u, ir::ManagedOp::Copy, 3, 2, 1, handle_val, empty, {{3, handle_val}});
        check_site(5, 5, 0x09u, ir::ManagedOp::Address, 2, 3, 1, handle_ref, empty, {});
        check_site(6, 6, 0x0bu, ir::ManagedOp::Call, 3, 3, 1, handle_ref, handle_borrow, {{3, handle_ref}});
        check_site(7, 7, 0x10u, ir::ManagedOp::Address, 1, 4, 1, arr_ref, empty, {{3, handle_ref}});
        check_site(8, 8, 0x12u, ir::ManagedOp::Call, 4, 4, 1, arr_ref, slot_borrow,
                   {{3, handle_ref}, {4, arr_ref}});
        check_site(10, 9, 0x18u, ir::ManagedOp::Call, 3, 0, 3, {}, get_inst,
                   {{3, handle_ref}, {4, arr_ref}});
        check_site(11, 10, 0x1du, ir::ManagedOp::Copy, 1, 3, 1, arr_val, empty, {});
        check_site(12, 11, 0x1eu, ir::ManagedOp::Return, 3, 0, 1, {}, empty, {{3, arr_val}});
        return;
    }
    if (check_is_visible) {
        if (source.definition != method.definition || source.owner != method.owner ||
            !matches_is_visible_body(table, method.id)) {
            reject(0);
        }
        const auto image = source.definition.image;
        const ir::ValueType rt{ir::Kind::Ref, source.parameters.front()};
        const ir::ValueType rt_ref{ir::Kind::ByRef, source.parameters.front()};
        const ir::ValueType bool_val{ir::Kind::I32, source.result};
        if (body.argument_count != 1 || body.local_count != 0 || !body.locals.empty() ||
            body.slot_count != 3 || !body.returns_value || !body.regions.empty() ||
            !body.proofs.empty() || body.blocks.size() != 1 ||
            body.blocks[0].first != 0 || body.blocks[0].count != 4 || body.blocks[0].stack_height != 0 ||
            body.instructions.size() != 4 || body.sites.size() != 4) {
            reject(0);
        }
        const auto qcall_ctor = body.sites[1].binding.symbol;
        const auto helper = body.sites[2].binding.symbol;
        if (!qcall_ctor || !helper ||
            table.method(qcall_ctor).definition != types::Definition{image, 0x060083beu} ||
            table.method(helper).definition != types::Definition{image, 0x06000746u}) {
            reject(0);
        }
        const std::vector<ir::Root> base{{0, rt}};
        const auto check_site = [&](Index ins_i, Index site_i, Index il, ir::ManagedOp op,
                                    Index src, Index dst, Index cnt, ir::ValueType res,
                                    const ir::ManagedBinding& expected,
                                    const std::vector<ir::Root>& extra_roots) {
            const auto& ins = body.instructions[ins_i];
            const auto& site = body.sites[site_i];
            std::vector<ir::Root> expected_roots = base;
            expected_roots.insert(expected_roots.end(), extra_roots.begin(), extra_roots.end());
            if (ins.op != ir::Op::Managed || ins.il_offset != il || ins.x != src || ins.y != site_i ||
                ins.z != cnt || site.op != op || site.il_offset != il || site.source != src ||
                site.destination != dst || site.count != cnt || !(site.result == res) ||
                !(site.binding == expected) || site.roots != expected_roots ||
                !site.switch_targets.empty()) {
                reject(il);
            }
        };
        const ir::ManagedBinding empty{};
        ir::ManagedBinding rt_borrow;
        rt_borrow.symbol = qcall_ctor;
        rt_borrow.value = rt_ref;
        rt_borrow.parameters = {rt_ref};
        rt_borrow.service = static_cast<Index>(Service::RuntimeTypeRefBorrow);

        ir::ManagedBinding is_vis;
        is_vis.symbol = helper;
        is_vis.value = bool_val;
        is_vis.parameters = {rt_ref};
        is_vis.service = static_cast<Index>(Service::RuntimeTypeIsVisible);

        ir::ManagedBinding ret_bind;
        ret_bind.value = bool_val;

        check_site(0, 0, 0x00u, ir::ManagedOp::Address, 0, 1, 1, rt_ref, empty, {});
        check_site(1, 1, 0x02u, ir::ManagedOp::Call, 1, 1, 1, rt_ref, rt_borrow, {{1, rt_ref}});
        check_site(2, 2, 0x07u, ir::ManagedOp::Call, 1, 1, 1, bool_val, is_vis, {{1, rt_ref}});
        check_site(3, 3, 0x0cu, ir::ManagedOp::Return, 1, 0, 1, {}, ret_bind, {});
        return;
    }
    if (check_get_declaring) {
        if (source.definition != method.definition || source.owner != method.owner ||
            !matches_get_declaring_type_body(table, method.id)) {
            reject(0);
        }
        const auto image = source.definition.image;
        const ir::ValueType rt{ir::Kind::Ref, source.parameters.front()};
        const ir::ValueType rt_ref{ir::Kind::ByRef, source.parameters.front()};
        const ir::ValueType null_ref{ir::Kind::Ref, 0};
        const auto cor_def = scope.find_type(image, "System.Reflection", "CorElementType");
        if (body.argument_count != 1 || body.local_count != 4 || body.locals.size() != 4 ||
            body.locals[0].kind != ir::Kind::NativeInt || !body.locals[0].type ||
            table.type(body.locals[0].type).element != 0x18u ||
            !(body.locals[1] == rt) ||
            body.locals[2].kind != ir::Kind::I32 || !body.locals[2].type ||
            table.type(body.locals[2].type).definition != cor_def ||
            body.locals[3].kind != ir::Kind::I32 || !body.locals[3].type ||
            table.type(body.locals[3].type).element != 0x02u ||
            body.slot_count != 7 || !body.returns_value || !body.regions.empty() ||
            !body.proofs.empty() || body.blocks.size() != 11 ||
            body.instructions.size() != 44 || body.sites.size() != 26) {
            reject(0);
        }
        const ir::ValueType nint_val = body.locals[0];
        const ir::ValueType bool_val = body.locals[3];
        const Index expected_first[11] = {0, 8, 15, 18, 21, 23, 25, 30, 34, 37, 39};
        const Index expected_count[11] = {8, 7, 3, 3, 2, 2, 5, 4, 3, 2, 5};
        for (Index b = 0; b < 11u; ++b) {
            if (body.blocks[b].first != expected_first[b] ||
                body.blocks[b].count != expected_count[b] ||
                body.blocks[b].stack_height != 0) {
                reject(0);
            }
        }
        const auto check_scalar = [&](Index idx, ir::Op op, Index x, Index y, Index z, Index il) {
            const auto& ins = body.instructions[idx];
            if (ins.op != op || ins.x != x || ins.y != y || ins.z != z || ins.il_offset != il) {
                reject(il);
            }
        };
        check_scalar(7, ir::Op::Brfalse, 5, 0, 30, 0x14u);
        check_scalar(10, ir::Op::ConvU1, 5, 5, 0, 0x1du);
        check_scalar(11, ir::Op::Move, 3, 5, 0, 0x1eu);
        check_scalar(12, ir::Op::ConvU1, 5, 3, 0, 0x1fu);
        check_scalar(13, ir::Op::ConstI32, 6, 0x13u, 0, 0x20u);
        check_scalar(14, ir::Op::Beq, 5, 6, 18, 0x22u);
        check_scalar(15, ir::Op::ConvU1, 5, 3, 0, 0x24u);
        check_scalar(16, ir::Op::ConstI32, 6, 0x1eu, 0, 0x25u);
        check_scalar(17, ir::Op::BneUn, 5, 6, 21, 0x27u);
        check_scalar(18, ir::Op::ConstI32, 5, 1, 0, 0x29u);
        check_scalar(19, ir::Op::Move, 4, 5, 0, 0x2au);
        check_scalar(20, ir::Op::Br, 0, 0, 23, 0x2bu);
        check_scalar(21, ir::Op::ConstI32, 5, 0, 0, 0x2du);
        check_scalar(22, ir::Op::Move, 4, 5, 0, 0x2eu);
        check_scalar(23, ir::Op::ConvU1, 5, 4, 0, 0x2fu);
        check_scalar(24, ir::Op::Brfalse, 5, 0, 34, 0x30u);
        check_scalar(29, ir::Op::Br, 0, 0, 34, 0x3eu);
        check_scalar(36, ir::Op::BneUn, 5, 6, 39, 0x52u);

        const auto zero_f = body.sites[0].binding.symbol;
        const auto native_th = body.sites[3].binding.symbol;
        const auto is_td = body.sites[6].binding.symbol;
        const auto get_cor = body.sites[8].binding.symbol;
        const auto native_h = body.sites[10].binding.symbol;
        const auto gvar_h = body.sites[11].binding.symbol;
        const auto decl_h = body.sites[15].binding.symbol;
        const auto from_h = body.sites[22].binding.symbol;
        const auto keep_alive = body.sites[24].binding.symbol;
        if (!zero_f || !native_th || !is_td || !get_cor || !native_h || !gvar_h || !decl_h ||
            !from_h || !keep_alive ||
            table.field(zero_f).definition != types::Definition{image, 0x04000554u} ||
            table.method(native_th).definition != types::Definition{image, 0x0600084du} ||
            table.method(is_td).definition != types::Definition{image, 0x0600816du} ||
            table.method(get_cor).definition != types::Definition{image, 0x06008172u} ||
            table.method(native_h).definition != types::Definition{image, 0x0600084eu} ||
            table.method(gvar_h).definition != types::Definition{image, 0x0600074du} ||
            table.method(decl_h).definition != types::Definition{image, 0x0600074eu} ||
            table.method(from_h).definition != types::Definition{image, 0x060006fau} ||
            table.method(keep_alive).definition != types::Definition{image, 0x060005e0u} ||
            table.method(keep_alive).parameters.size() != 1) {
            reject(0);
        }
        const ir::ValueType i32_val{ir::Kind::I32, table.method(get_cor).result};
        const ir::ValueType obj_val{ir::Kind::Ref, table.method(keep_alive).parameters.front()};
        const std::vector<ir::Root> base{{0, rt}, {2, rt}};
        const auto check_site = [&](Index ins_i, Index site_i, Index il, ir::ManagedOp op,
                                    Index src, Index dst, Index cnt, ir::ValueType res,
                                    const ir::ManagedBinding& expected,
                                    const std::vector<ir::Root>& extra_roots) {
            const auto& ins = body.instructions[ins_i];
            const auto& site = body.sites[site_i];
            std::vector<ir::Root> expected_roots = base;
            expected_roots.insert(expected_roots.end(), extra_roots.begin(), extra_roots.end());
            if (ins.op != ir::Op::Managed || ins.il_offset != il || ins.x != src || ins.y != site_i ||
                ins.z != cnt || site.op != op || site.il_offset != il || site.source != src ||
                site.destination != dst || site.count != cnt || !(site.result == res) ||
                !(site.binding == expected) || site.roots != expected_roots ||
                !site.switch_targets.empty()) {
                reject(il);
            }
        };
        const ir::ManagedBinding empty{};
        ir::ManagedBinding load_zero;
        load_zero.symbol = zero_f;
        load_zero.owner = nint_val;
        load_zero.value = nint_val;

        ir::ManagedBinding get_native_th;
        get_native_th.symbol = native_th;
        get_native_th.value = rt;
        get_native_th.parameters = {rt};
        get_native_th.service = static_cast<Index>(Service::RuntimeTypeNativeHandle);

        ir::ManagedBinding type_desc;
        type_desc.symbol = is_td;
        type_desc.value = bool_val;
        type_desc.parameters = {rt_ref};
        type_desc.service = static_cast<Index>(Service::RuntimeTypeIsTypeDesc);

        ir::ManagedBinding cor_elem;
        cor_elem.symbol = get_cor;
        cor_elem.value = i32_val;
        cor_elem.parameters = {rt_ref};
        cor_elem.service = static_cast<Index>(Service::RuntimeTypeCorElementType);

        ir::ManagedBinding get_native_h;
        get_native_h.symbol = native_h;
        get_native_h.value = rt;
        get_native_h.parameters = {rt};
        get_native_h.service = static_cast<Index>(Service::RuntimeTypeNativeHandle);

        ir::ManagedBinding gvar_decl;
        gvar_decl.symbol = gvar_h;
        gvar_decl.value = nint_val;
        gvar_decl.parameters = {rt};
        gvar_decl.service = static_cast<Index>(Service::RuntimeTypeDeclaringTypeId);

        ir::ManagedBinding type_decl;
        type_decl.symbol = decl_h;
        type_decl.value = nint_val;
        type_decl.parameters = {rt};
        type_decl.service = static_cast<Index>(Service::RuntimeTypeDeclaringTypeId);

        ir::ManagedBinding from_decl;
        from_decl.symbol = from_h;
        from_decl.value = rt;
        from_decl.parameters = {nint_val};
        from_decl.service = static_cast<Index>(Service::RuntimeTypeFromDeclaringId);

        ir::ManagedBinding keep_bind;
        keep_bind.symbol = keep_alive;
        keep_bind.parameters = {obj_val};

        check_site(0, 0, 0x00u, ir::ManagedOp::LoadStatic, 0, 5, 0, nint_val, load_zero, {});
        check_site(1, 1, 0x05u, ir::ManagedOp::Copy, 5, 1, 1, nint_val, empty, {});
        check_site(2, 2, 0x06u, ir::ManagedOp::Copy, 0, 5, 1, rt, empty, {});
        check_site(3, 3, 0x07u, ir::ManagedOp::Call, 5, 5, 1, rt, get_native_th, {{5, rt}});
        check_site(4, 4, 0x0cu, ir::ManagedOp::Copy, 5, 2, 1, rt, empty, {{5, rt}});
        check_site(5, 5, 0x0du, ir::ManagedOp::Address, 2, 5, 1, rt_ref, empty, {});
        check_site(6, 6, 0x0fu, ir::ManagedOp::Call, 5, 5, 1, bool_val, type_desc, {{5, rt_ref}});
        check_site(8, 7, 0x16u, ir::ManagedOp::Address, 2, 5, 1, rt_ref, empty, {});
        check_site(9, 8, 0x18u, ir::ManagedOp::Call, 5, 5, 1, i32_val, cor_elem, {{5, rt_ref}});
        check_site(25, 9, 0x32u, ir::ManagedOp::Copy, 0, 5, 1, rt, empty, {});
        check_site(26, 10, 0x33u, ir::ManagedOp::Call, 5, 5, 1, rt, get_native_h, {{5, rt}});
        check_site(27, 11, 0x38u, ir::ManagedOp::Call, 5, 5, 1, nint_val, gvar_decl, {{5, rt}});
        check_site(28, 12, 0x3du, ir::ManagedOp::Copy, 5, 1, 1, nint_val, empty, {});
        check_site(30, 13, 0x40u, ir::ManagedOp::Copy, 0, 5, 1, rt, empty, {});
        check_site(31, 14, 0x41u, ir::ManagedOp::Call, 5, 5, 1, rt, get_native_h, {{5, rt}});
        check_site(32, 15, 0x46u, ir::ManagedOp::Call, 5, 5, 1, nint_val, type_decl, {{5, rt}});
        check_site(33, 16, 0x4bu, ir::ManagedOp::Copy, 5, 1, 1, nint_val, empty, {});
        check_site(34, 17, 0x4cu, ir::ManagedOp::Copy, 1, 5, 1, nint_val, empty, {});
        check_site(35, 18, 0x4du, ir::ManagedOp::LoadStatic, 0, 6, 0, nint_val, load_zero, {});
        check_site(37, 19, 0x54u, ir::ManagedOp::Null, 0, 5, 0, null_ref, empty, {});
        check_site(38, 20, 0x55u, ir::ManagedOp::Return, 5, 0, 1, {}, empty, {{5, null_ref}});
        check_site(39, 21, 0x56u, ir::ManagedOp::Copy, 1, 5, 1, nint_val, empty, {});
        check_site(40, 22, 0x57u, ir::ManagedOp::Call, 5, 5, 1, rt, from_decl, {});
        check_site(41, 23, 0x5cu, ir::ManagedOp::Copy, 0, 6, 1, rt, empty, {{5, rt}});
        check_site(42, 24, 0x5du, ir::ManagedOp::Call, 6, 0, 1, {}, keep_bind, {{5, rt}, {6, rt}});
        check_site(43, 25, 0x62u, ir::ManagedOp::Return, 5, 0, 1, {}, empty, {{5, rt}});
        return;
    }
    if (check_is_instance_of) {
        if (source.definition != method.definition || source.owner != method.owner ||
            !matches_is_instance_of_type_body(table, method.id)) {
            reject(0);
        }
        const auto image = source.definition.image;
        const ir::ValueType rt{ir::Kind::Ref, source.owner};
        const ir::ValueType rt_ref{ir::Kind::ByRef, source.owner};
        const ir::ValueType obj_val{ir::Kind::Ref, source.parameters.front()};
        const ir::ValueType bool_val{ir::Kind::I32, source.result};
        const ir::ValueType null_ref{ir::Kind::Ref, 0};
        if (body.argument_count != 2 || body.local_count != 1 || body.locals.size() != 1 ||
            !(body.locals[0] == rt) || body.slot_count != 5 || !body.returns_value ||
            !body.regions.empty() || !body.proofs.empty() || body.blocks.size() != 1 ||
            body.blocks[0].first != 0 || body.blocks[0].count != 14 || body.blocks[0].stack_height != 0 ||
            body.instructions.size() != 14 || body.sites.size() != 11) {
            reject(0);
        }
        const auto check_scalar = [&](Index idx, ir::Op op, Index x, Index y, Index z, Index il) {
            const auto& ins = body.instructions[idx];
            if (ins.op != op || ins.x != x || ins.y != y || ins.z != z || ins.il_offset != il) {
                reject(il);
            }
        };
        check_scalar(8, ir::Op::Ceq, 3, 3, 4, 0x15u);
        check_scalar(9, ir::Op::ConstI32, 4, 0, 0, 0x17u);
        check_scalar(10, ir::Op::Ceq, 3, 3, 4, 0x18u);

        const auto native_h = body.sites[1].binding.symbol;
        const auto to_ptr = body.sites[4].binding.symbol;
        const auto is_inst = body.sites[6].binding.symbol;
        const auto keep_alive = body.sites[9].binding.symbol;
        if (!native_h || !to_ptr || !is_inst || !keep_alive ||
            table.method(native_h).definition != types::Definition{image, 0x0600084eu} ||
            table.method(to_ptr).definition != types::Definition{image, 0x06001846u} ||
            table.method(is_inst).definition != types::Definition{image, 0x06008092u} ||
            table.method(keep_alive).definition != types::Definition{image, 0x060005e0u}) {
            reject(0);
        }
        const std::vector<ir::Root> base{{0, rt}, {1, obj_val}, {2, rt}};
        const auto check_site = [&](Index ins_i, Index site_i, Index il, ir::ManagedOp op,
                                    Index src, Index dst, Index cnt, ir::ValueType res,
                                    const ir::ManagedBinding& expected,
                                    const std::vector<ir::Root>& extra_roots) {
            const auto& ins = body.instructions[ins_i];
            const auto& site = body.sites[site_i];
            std::vector<ir::Root> expected_roots = base;
            expected_roots.insert(expected_roots.end(), extra_roots.begin(), extra_roots.end());
            if (ins.op != ir::Op::Managed || ins.il_offset != il || ins.x != src || ins.y != site_i ||
                ins.z != cnt || site.op != op || site.il_offset != il || site.source != src ||
                site.destination != dst || site.count != cnt || !(site.result == res) ||
                !(site.binding == expected) || site.roots != expected_roots ||
                !site.switch_targets.empty()) {
                reject(il);
            }
        };
        const ir::ManagedBinding empty{};
        ir::ManagedBinding get_native;
        get_native.symbol = native_h;
        get_native.value = rt;
        get_native.parameters = {rt};
        get_native.service = static_cast<Index>(Service::RuntimeTypeNativeHandle);

        ir::ManagedBinding ptr_view;
        ptr_view.symbol = to_ptr;
        ptr_view.value = rt;
        ptr_view.parameters = {rt_ref};
        ptr_view.service = static_cast<Index>(Service::RuntimeTypeHandlePointerView);

        ir::ManagedBinding cast_any;
        cast_any.symbol = is_inst;
        cast_any.value = obj_val;
        cast_any.parameters = {rt, obj_val};
        cast_any.service = static_cast<Index>(Service::RuntimeTypeIsInstanceOf);

        ir::ManagedBinding keep_bind;
        keep_bind.symbol = keep_alive;
        keep_bind.parameters = {obj_val};

        ir::ManagedBinding ret_bind;
        ret_bind.value = bool_val;

        check_site(0, 0, 0x00u, ir::ManagedOp::Copy, 0, 3, 1, rt, empty, {});
        check_site(1, 1, 0x01u, ir::ManagedOp::Call, 3, 3, 1, rt, get_native, {{3, rt}});
        check_site(2, 2, 0x06u, ir::ManagedOp::Copy, 3, 2, 1, rt, empty, {{3, rt}});
        check_site(3, 3, 0x07u, ir::ManagedOp::Address, 2, 3, 1, rt_ref, empty, {});
        check_site(4, 4, 0x09u, ir::ManagedOp::Call, 3, 3, 1, rt, ptr_view, {{3, rt_ref}});
        check_site(5, 5, 0x0eu, ir::ManagedOp::Copy, 1, 4, 1, obj_val, empty, {{3, rt}});
        check_site(6, 6, 0x0fu, ir::ManagedOp::Call, 3, 3, 2, obj_val, cast_any, {{3, rt}, {4, obj_val}});
        check_site(7, 7, 0x14u, ir::ManagedOp::Null, 0, 4, 0, null_ref, empty, {{3, obj_val}});
        check_site(11, 8, 0x1au, ir::ManagedOp::Copy, 0, 4, 1, rt, empty, {});
        check_site(12, 9, 0x1bu, ir::ManagedOp::Call, 4, 0, 1, {}, keep_bind, {{4, rt}});
        check_site(13, 10, 0x20u, ir::ManagedOp::Return, 3, 0, 1, {}, ret_bind, {});
        return;
    }
    if (check_get_obj_val) {
        if (source.definition != method.definition || source.owner != method.owner ||
            !matches_get_object_value_body(table, method.id)) {
            reject(0);
        }
        const auto image = source.definition.image;
        const ir::ValueType obj_val{ir::Kind::Ref, source.parameters.front()};
        const ir::ValueType null_ref{ir::Kind::Ref, 0};
        if (body.argument_count != 1 || body.local_count != 1 || body.locals.size() != 1 ||
            !(body.locals[0] == obj_val) || body.slot_count != 3 || !body.returns_value ||
            !body.regions.empty()) {
            reject(0);
        }
        const auto is_truthy_ref = [](ir::FactKind k) {
            return k == ir::FactKind::NonNull || k == ir::FactKind::Array ||
                   k == ir::FactKind::StringLiteral || k == ir::FactKind::NonEmptyString ||
                   k == ir::FactKind::Type;
        };
        const std::vector<ir::Root> base{{0, obj_val}, {1, obj_val}};
        const auto check_site = [&](Index ins_i, Index site_i, Index il, ir::ManagedOp op,
                                    Index src, Index dst, Index cnt, ir::ValueType res,
                                    const ir::ManagedBinding& expected,
                                    const std::vector<ir::Root>& extra_roots) {
            const auto& ins = body.instructions[ins_i];
            const auto& site = body.sites[site_i];
            std::vector<ir::Root> expected_roots = base;
            expected_roots.insert(expected_roots.end(), extra_roots.begin(), extra_roots.end());
            if (ins.op != ir::Op::Managed || ins.il_offset != il || ins.x != src || ins.y != site_i ||
                ins.z != cnt || site.op != op || site.il_offset != il || site.source != src ||
                site.destination != dst || site.count != cnt || !(site.result == res) ||
                !(site.binding == expected) || site.roots != expected_roots ||
                !site.switch_targets.empty()) {
                reject(il);
            }
        };
        const auto check_scalar = [&](Index idx, ir::Op op, Index x, Index y, Index z, Index il) {
            const auto& ins = body.instructions[idx];
            if (ins.op != op || ins.x != x || ins.y != y || ins.z != z || ins.il_offset != il) {
                reject(il);
            }
        };
        const bool dynamic = body.proofs.empty();
        const bool folded_null = body.proofs.size() == 1 && body.proofs[0].il_offset == 0x01u &&
                                 body.proofs[0].op == ir::Op::Brtrue && !body.proofs[0].taken &&
                                 body.proofs[0].target_il == 0x05u &&
                                 body.proofs[0].fallthrough_il == 0x03u &&
                                 body.proofs[0].left.kind == ir::FactKind::Null &&
                                 body.proofs[0].right == ir::Fact{};
        const bool folded_nonnull = body.proofs.size() == 1 && body.proofs[0].il_offset == 0x01u &&
                                    body.proofs[0].op == ir::Op::Brtrue && body.proofs[0].taken &&
                                    body.proofs[0].target_il == 0x05u &&
                                    body.proofs[0].fallthrough_il == 0x03u &&
                                    is_truthy_ref(body.proofs[0].left.kind) &&
                                    body.proofs[0].right == ir::Fact{};
        if (!dynamic && !folded_null && !folded_nonnull) {
            reject(0);
        }
        const ir::ManagedBinding empty{};
        if (folded_null) {
            if (body.blocks.size() != 2 || body.instructions.size() != 4 || body.sites.size() != 3 ||
                body.blocks[0].first != 0 || body.blocks[0].count != 2 || body.blocks[0].stack_height != 0 ||
                body.blocks[1].first != 2 || body.blocks[1].count != 2 || body.blocks[1].stack_height != 0) {
                reject(0);
            }
            check_site(0, 0, 0x00u, ir::ManagedOp::Copy, 0, 2, 1, obj_val, empty, {});
            check_scalar(1, ir::Op::Nop, 0, 0, 0, 0x01u);
            check_site(2, 1, 0x03u, ir::ManagedOp::Null, 0, 2, 0, null_ref, empty, {});
            check_site(3, 2, 0x04u, ir::ManagedOp::Return, 2, 0, 1, {}, empty, {{2, null_ref}});
            return;
        }
        const Index tail_ins = dynamic ? 4u : 2u;
        const Index tail_site = dynamic ? 3u : 1u;
        if (dynamic) {
            if (body.blocks.size() != 6 || body.instructions.size() != 18 || body.sites.size() != 15 ||
                body.blocks[0].first != 0 || body.blocks[0].count != 2 || body.blocks[0].stack_height != 0 ||
                body.blocks[1].first != 2 || body.blocks[1].count != 2 || body.blocks[1].stack_height != 0 ||
                body.blocks[2].first != 4 || body.blocks[2].count != 6 || body.blocks[2].stack_height != 0 ||
                body.blocks[3].first != 10 || body.blocks[3].count != 3 || body.blocks[3].stack_height != 0 ||
                body.blocks[4].first != 13 || body.blocks[4].count != 2 || body.blocks[4].stack_height != 0 ||
                body.blocks[5].first != 15 || body.blocks[5].count != 3 || body.blocks[5].stack_height != 0) {
                reject(0);
            }
        } else {
            if (body.blocks.size() != 5 || body.instructions.size() != 16 || body.sites.size() != 13 ||
                body.blocks[0].first != 0 || body.blocks[0].count != 2 || body.blocks[0].stack_height != 0 ||
                body.blocks[1].first != 2 || body.blocks[1].count != 6 || body.blocks[1].stack_height != 0 ||
                body.blocks[2].first != 8 || body.blocks[2].count != 3 || body.blocks[2].stack_height != 0 ||
                body.blocks[3].first != 11 || body.blocks[3].count != 2 || body.blocks[3].stack_height != 0 ||
                body.blocks[4].first != 13 || body.blocks[4].count != 3 || body.blocks[4].stack_height != 0) {
                reject(0);
            }
        }
        const auto get_mt = body.sites[tail_site + 1u].binding.symbol;
        const auto is_vt = body.sites[tail_site + 4u].binding.symbol;
        const auto is_prim = body.sites[tail_site + 6u].binding.symbol;
        const auto clone_m = body.sites[tail_site + 10u].binding.symbol;
        if (!get_mt || !is_vt || !is_prim || !clone_m ||
            table.method(get_mt).definition != types::Definition{image, 0x0600811bu} ||
            table.method(is_vt).definition != types::Definition{image, 0x0600814cu} ||
            table.method(is_prim).definition != types::Definition{image, 0x0600814fu} ||
            table.method(clone_m).definition != types::Definition{image, 0x060006ecu}) {
            reject(0);
        }
        const ir::ValueType bool_val{ir::Kind::I32, table.method(is_vt).result};
        ir::ManagedBinding mt_view;
        mt_view.symbol = get_mt;
        mt_view.value = obj_val;
        mt_view.parameters = {obj_val};
        mt_view.service = static_cast<Index>(Service::ObjectTableView);

        ir::ManagedBinding vt_b;
        vt_b.symbol = is_vt;
        vt_b.value = bool_val;
        vt_b.parameters = {obj_val};
        vt_b.service = static_cast<Index>(Service::ObjectIsValueType);

        ir::ManagedBinding prim_b;
        prim_b.symbol = is_prim;
        prim_b.value = bool_val;
        prim_b.parameters = {obj_val};
        prim_b.service = static_cast<Index>(Service::ObjectIsPrimitive);

        ir::ManagedBinding clone_b;
        clone_b.symbol = clone_m;
        clone_b.owner = obj_val;
        clone_b.value = obj_val;
        clone_b.receiver_type = obj_val.type;

        check_site(0, 0, 0x00u, ir::ManagedOp::Copy, 0, 2, 1, obj_val, empty, {});
        if (dynamic) {
            check_scalar(1, ir::Op::Brtrue, 2, 0, 4, 0x01u);
            check_site(2, 1, 0x03u, ir::ManagedOp::Null, 0, 2, 0, null_ref, empty, {});
            check_site(3, 2, 0x04u, ir::ManagedOp::Return, 2, 0, 1, {}, empty, {{2, null_ref}});
        } else {
            check_scalar(1, ir::Op::Br, 0, 0, 2, 0x01u);
        }
        check_site(tail_ins + 0u, tail_site + 0u, 0x05u, ir::ManagedOp::Copy, 0, 2, 1, obj_val, empty, {});
        check_site(tail_ins + 1u, tail_site + 1u, 0x06u, ir::ManagedOp::Call, 2, 2, 1, obj_val, mt_view, {{2, obj_val}});
        check_site(tail_ins + 2u, tail_site + 2u, 0x0bu, ir::ManagedOp::Copy, 2, 1, 1, obj_val, empty, {{2, obj_val}});
        check_site(tail_ins + 3u, tail_site + 3u, 0x0cu, ir::ManagedOp::Copy, 1, 2, 1, obj_val, empty, {});
        check_site(tail_ins + 4u, tail_site + 4u, 0x0du, ir::ManagedOp::Call, 2, 2, 1, bool_val, vt_b, {{2, obj_val}});
        check_scalar(tail_ins + 5u, ir::Op::Brfalse, 2, 0, tail_ins + 9u, 0x12u);
        check_site(tail_ins + 6u, tail_site + 5u, 0x14u, ir::ManagedOp::Copy, 1, 2, 1, obj_val, empty, {});
        check_site(tail_ins + 7u, tail_site + 6u, 0x15u, ir::ManagedOp::Call, 2, 2, 1, bool_val, prim_b, {{2, obj_val}});
        check_scalar(tail_ins + 8u, ir::Op::Brfalse, 2, 0, tail_ins + 11u, 0x1au);
        check_site(tail_ins + 9u, tail_site + 7u, 0x1cu, ir::ManagedOp::Copy, 0, 2, 1, obj_val, empty, {});
        check_site(tail_ins + 10u, tail_site + 8u, 0x1du, ir::ManagedOp::Return, 2, 0, 1, {}, empty, {{2, obj_val}});
        check_site(tail_ins + 11u, tail_site + 9u, 0x1eu, ir::ManagedOp::Copy, 0, 2, 1, obj_val, empty, {});
        check_site(tail_ins + 12u, tail_site + 10u, 0x1fu, ir::ManagedOp::CallVirt, 2, 2, 1, obj_val, clone_b, {{2, obj_val}});
        check_site(tail_ins + 13u, tail_site + 11u, 0x24u, ir::ManagedOp::Return, 2, 0, 1, {}, empty, {{2, obj_val}});
        return;
    }
    if (check_rh_equals) {
        if (source.definition != method.definition || source.owner != method.owner ||
            !matches_runtime_helpers_equals_body(table, method.id)) {
            reject(0);
        }
        const auto image = source.definition.image;
        const ir::ValueType obj_val{ir::Kind::Ref, source.parameters[0]};
        const ir::ValueType bool_val{ir::Kind::I32, source.result};
        if (body.argument_count != 2 || body.local_count != 1 || body.locals.size() != 1 ||
            body.locals[0].kind != ir::Kind::I32 || !body.locals[0].type ||
            table.type(body.locals[0].type).element != 0x08u ||
            body.slot_count != 5 || !body.returns_value || !body.regions.empty()) {
            reject(0);
        }
        const ir::ValueType i32_val = body.locals[0];
        const auto is_truthy_ref = [](ir::FactKind k) {
            return k == ir::FactKind::NonNull || k == ir::FactKind::Array ||
                   k == ir::FactKind::StringLiteral || k == ir::FactKind::NonEmptyString ||
                   k == ir::FactKind::Type;
        };
        bool has_p07 = false, p07_taken = false;
        bool has_p0a = false, p0a_taken = false;
        for (const auto& p : body.proofs) {
            if (p.il_offset == 0x07u && !has_p07 && !has_p0a &&
                p.op == ir::Op::Brfalse && p.target_il == 0x0cu && p.fallthrough_il == 0x09u &&
                p.right == ir::Fact{} &&
                (p.taken ? p.left.kind == ir::FactKind::Null : is_truthy_ref(p.left.kind))) {
                has_p07 = true;
                p07_taken = p.taken;
            } else if (p.il_offset == 0x0au && !has_p0a && !(has_p07 && p07_taken) &&
                       p.op == ir::Op::Brtrue && p.target_il == 0x0eu && p.fallthrough_il == 0x0cu &&
                       p.right == ir::Fact{} &&
                       (p.taken ? is_truthy_ref(p.left.kind) : p.left.kind == ir::FactKind::Null)) {
                has_p0a = true;
                p0a_taken = p.taken;
            } else {
                reject(p.il_offset);
            }
        }
        const bool live_chk1 = !(has_p07 && p07_taken);
        const bool live_ret_f0 = !has_p07 || p07_taken || !has_p0a || !p0a_taken;
        const bool live_tail = live_chk1 && !(has_p0a && !p0a_taken);

        struct BlockSpec { Index first; Index count; };
        std::vector<BlockSpec> expected_blocks;
        Index cur_ins = 0;
        const auto add_block = [&](Index count) {
            const Index start = cur_ins;
            expected_blocks.push_back({start, count});
            cur_ins += count;
            return start;
        };
        add_block(3);  // B_cmp (0x00..0x02)
        add_block(2);  // B_ret_true (0x04..0x05)
        const Index ins_chk0 = add_block(2);
        const Index ins_chk1 = live_chk1 ? add_block(2) : 0u;
        const Index ins_ret_f0 = live_ret_f0 ? add_block(2) : 0u;
        const Index ins_tail = live_tail ? add_block(6) : 0u;
        if (live_tail) {
            add_block(2);  // B_ret_false1
            add_block(4);  // B_mt
            add_block(2);  // B_ret_false2
            add_block(4);  // B_eq
        }
        const Index expected_sites = 4u + (live_chk1 ? 1u : 0u) + (live_ret_f0 ? 1u : 0u) +
                                     (live_tail ? 11u : 0u);
        if (body.blocks.size() != expected_blocks.size() ||
            body.instructions.size() != cur_ins ||
            body.sites.size() != expected_sites) {
            reject(0);
        }
        for (Index b = 0; b < expected_blocks.size(); ++b) {
            if (body.blocks[b].first != expected_blocks[b].first ||
                body.blocks[b].count != expected_blocks[b].count ||
                body.blocks[b].stack_height != 0) {
                reject(0);
            }
        }
        const std::vector<ir::Root> base{{0, obj_val}, {1, obj_val}};
        const auto check_site = [&](Index ins_i, Index site_i, Index il, ir::ManagedOp op,
                                    Index src, Index dst, Index cnt, ir::ValueType res,
                                    const ir::ManagedBinding& expected,
                                    const std::vector<ir::Root>& extra_roots) {
            const auto& ins = body.instructions[ins_i];
            const auto& site = body.sites[site_i];
            std::vector<ir::Root> expected_roots = base;
            expected_roots.insert(expected_roots.end(), extra_roots.begin(), extra_roots.end());
            if (ins.op != ir::Op::Managed || ins.il_offset != il || ins.x != src || ins.y != site_i ||
                ins.z != cnt || site.op != op || site.il_offset != il || site.source != src ||
                site.destination != dst || site.count != cnt || !(site.result == res) ||
                !(site.binding == expected) || site.roots != expected_roots ||
                !site.switch_targets.empty()) {
                reject(il);
            }
        };
        const auto check_scalar = [&](Index idx, ir::Op op, Index x, Index y, Index z, Index il) {
            const auto& ins = body.instructions[idx];
            if (ins.op != op || ins.x != x || ins.y != y || ins.z != z || ins.il_offset != il) {
                reject(il);
            }
        };
        const ir::ManagedBinding empty{};
        ir::ManagedBinding ret_bind;
        ret_bind.value = bool_val;

        Index si = 0;
        check_site(0, si++, 0x00u, ir::ManagedOp::Copy, 0, 3, 1, obj_val, empty, {});
        check_site(1, si++, 0x01u, ir::ManagedOp::Copy, 1, 4, 1, obj_val, empty, {{3, obj_val}});
        check_scalar(2, ir::Op::BneUn, 3, 4, ins_chk0, 0x02u);
        check_scalar(3, ir::Op::ConstI32, 3, 1, 0, 0x04u);
        check_site(4, si++, 0x05u, ir::ManagedOp::Return, 3, 0, 1, {}, ret_bind, {});

        check_site(ins_chk0, si++, 0x06u, ir::ManagedOp::Copy, 0, 3, 1, obj_val, empty, {});
        if (!has_p07) {
            check_scalar(ins_chk0 + 1u, ir::Op::Brfalse, 3, 0, ins_ret_f0, 0x07u);
        } else if (p07_taken) {
            check_scalar(ins_chk0 + 1u, ir::Op::Br, 0, 0, ins_ret_f0, 0x07u);
        } else {
            check_scalar(ins_chk0 + 1u, ir::Op::Nop, 0, 0, 0, 0x07u);
        }

        if (live_chk1) {
            check_site(ins_chk1, si++, 0x09u, ir::ManagedOp::Copy, 1, 3, 1, obj_val, empty, {});
            if (!has_p0a) {
                check_scalar(ins_chk1 + 1u, ir::Op::Brtrue, 3, 0, ins_tail, 0x0au);
            } else if (p0a_taken) {
                check_scalar(ins_chk1 + 1u, ir::Op::Br, 0, 0, ins_tail, 0x0au);
            } else {
                check_scalar(ins_chk1 + 1u, ir::Op::Nop, 0, 0, 0, 0x0au);
            }
        }
        if (live_ret_f0) {
            check_scalar(ins_ret_f0, ir::Op::ConstI32, 3, 0, 0, 0x0cu);
            check_site(ins_ret_f0 + 1u, si++, 0x0du, ir::ManagedOp::Return, 3, 0, 1, {}, ret_bind, {});
        }
        if (live_tail) {
            const auto get_mt = body.sites[si + 1u].binding.symbol;
            const auto is_vt = body.sites[si + 2u].binding.symbol;
            const auto content_eq = body.sites[si + 9u].binding.symbol;
            if (!get_mt || !is_vt || !content_eq ||
                table.method(get_mt).definition != types::Definition{image, 0x0600811bu} ||
                table.method(is_vt).definition != types::Definition{image, 0x0600814cu} ||
                table.method(content_eq).definition != types::Definition{image, 0x0600810au}) {
                reject(0x0eu);
            }
            ir::ManagedBinding obj_tid;
            obj_tid.symbol = get_mt;
            obj_tid.value = i32_val;
            obj_tid.parameters = {obj_val};
            obj_tid.service = static_cast<Index>(Service::ObjectTypeId);

            ir::ManagedBinding vt_b;
            vt_b.symbol = is_vt;
            vt_b.value = bool_val;
            vt_b.parameters = {i32_val};
            vt_b.service = static_cast<Index>(Service::TypeIdIsValueType);

            ir::ManagedBinding eq_b;
            eq_b.symbol = content_eq;
            eq_b.value = bool_val;
            eq_b.parameters = {obj_val, obj_val};
            eq_b.service = static_cast<Index>(Service::RuntimeHelpersContentEquals);

            check_site(ins_tail + 0u, si++, 0x0eu, ir::ManagedOp::Copy, 0, 3, 1, obj_val, empty, {});
            check_site(ins_tail + 1u, si++, 0x0fu, ir::ManagedOp::Call, 3, 3, 1, i32_val, obj_tid, {{3, obj_val}});
            check_scalar(ins_tail + 2u, ir::Op::Move, 2, 3, 0, 0x14u);
            check_scalar(ins_tail + 3u, ir::Op::Move, 3, 2, 0, 0x15u);
            check_site(ins_tail + 4u, si++, 0x16u, ir::ManagedOp::Call, 3, 3, 1, bool_val, vt_b, {});
            check_scalar(ins_tail + 5u, ir::Op::Brtrue, 3, 0, ins_tail + 8u, 0x1bu);
            check_scalar(ins_tail + 6u, ir::Op::ConstI32, 3, 0, 0, 0x1du);
            check_site(ins_tail + 7u, si++, 0x1eu, ir::ManagedOp::Return, 3, 0, 1, {}, ret_bind, {});
            check_scalar(ins_tail + 8u, ir::Op::Move, 3, 2, 0, 0x1fu);
            check_site(ins_tail + 9u, si++, 0x20u, ir::ManagedOp::Copy, 1, 4, 1, obj_val, empty, {});
            check_site(ins_tail + 10u, si++, 0x21u, ir::ManagedOp::Call, 4, 4, 1, i32_val, obj_tid, {{4, obj_val}});
            check_scalar(ins_tail + 11u, ir::Op::Beq, 3, 4, ins_tail + 14u, 0x26u);
            check_scalar(ins_tail + 12u, ir::Op::ConstI32, 3, 0, 0, 0x28u);
            check_site(ins_tail + 13u, si++, 0x29u, ir::ManagedOp::Return, 3, 0, 1, {}, ret_bind, {});
            check_site(ins_tail + 14u, si++, 0x2au, ir::ManagedOp::Copy, 0, 3, 1, obj_val, empty, {});
            check_site(ins_tail + 15u, si++, 0x2bu, ir::ManagedOp::Copy, 1, 4, 1, obj_val, empty, {{3, obj_val}});
            check_site(ins_tail + 16u, si++, 0x2cu, ir::ManagedOp::Call, 3, 3, 2, bool_val, eq_b, {{3, obj_val}, {4, obj_val}});
            check_site(ins_tail + 17u, si++, 0x31u, ir::ManagedOp::Return, 3, 0, 1, {}, ret_bind, {});
        }
        return;
    }

    // Also catch deletion of both operation tags in a previously valid Object.GetType plan.
    if (!has_get_type && (!method.owner || table.type(method.owner).element != 0x1c ||
        table.type(table.method(method.id).result).definition !=
            scope.find_type(method.definition.image, "System", "Type"))) return;
    if (source.definition != method.definition || source.owner != method.owner ||
        bcl::net10::classify_service(scope, source.definition, {Service::ObjectGetType}) != Service::ObjectGetType ||
        body.argument_count != 1 || body.local_count || !body.locals.empty() || body.slot_count != 3 ||
        !body.returns_value || !body.regions.empty() || !body.proofs.empty() || body.blocks.size() != 1 ||
        body.blocks.front().first || body.blocks.front().stack_height ||
        body.blocks.front().count != body.instructions.size() || body.instructions.size() != body.sites.size()) {
        reject(0);
    }
    const auto il = scope.image(source.definition.image).body(source.definition.token).il;
    const ir::ValueType receiver{ir::Kind::Ref, source.owner};
    std::vector<ir::Root> roots{{0, receiver}};
    Index offset = 0;
    enum class Stage { Receiver, Produce, Resolve, Reload, KeepAlive, Return, Done };
    auto stage = Stage::Receiver;
    for (Index i = 0; i < body.sites.size(); ++i) {
        const auto& site = body.sites[i];
        const auto& ins = body.instructions[i];
        if (offset >= il.size || site.il_offset != offset || ins.il_offset != offset ||
            ins.op != ir::Op::Managed || ins.x != site.source || ins.y != i || ins.z != site.count ||
            site.count != 1 || site.roots != roots || !site.switch_targets.empty()) reject(offset);
        const auto& binding = site.binding;
        const auto opcode = il.data[offset];
        switch (stage) {
        case Stage::Receiver: case Stage::Reload:
            if (opcode != 0x02 || site.op != ir::ManagedOp::Copy || site.source ||
                site.destination != roots.size() || !(site.result == receiver) ||
                !(binding == ir::ManagedBinding{})) reject(offset);
            roots.push_back({site.destination, receiver});
            stage = stage == Stage::Receiver ? Stage::Produce : Stage::KeepAlive;
            ++offset;
            break;
        case Stage::Produce: case Stage::Resolve: case Stage::KeepAlive: {
            if (opcode != 0x28 || il.size - offset < 5 || site.op != ir::ManagedOp::Call ||
                !binding.symbol || site.source + 1 != roots.size()) reject(offset);
            const auto& target = table.method(binding.symbol);
            const auto operation = stage == Stage::Produce ? Service::TypeReceiver :
                                   stage == Stage::Resolve ? Service::ResolveRuntimeType : Service::Managed;
            if (target.definition != types::Definition{source.definition.image, operand(il.data + offset)} ||
                bcl::net10::object_type_operation(scope, source.definition, target.definition, offset) != operation) {
                reject(offset);
            }
            ir::ManagedBinding expected;
            expected.symbol = binding.symbol;
            expected.service = static_cast<Index>(operation);
            expected.parameters.push_back(receiver);
            if (stage != Stage::KeepAlive) {
                expected.value = stage == Stage::Produce ? receiver : ir::ValueType{ir::Kind::Ref, target.result};
                if (site.destination != site.source) reject(offset);
                roots.back().value = expected.value;
                stage = stage == Stage::Produce ? Stage::Resolve : Stage::Reload;
            } else {
                if (site.destination) reject(offset);
                roots.pop_back();
                stage = Stage::Return;
            }
            if (!(site.result == expected.value) || !(binding == expected)) reject(offset);
            offset += 5;
            break;
        }
        case Stage::Return:
            if (opcode != 0x2a || site.op != ir::ManagedOp::Return || site.source + 1 != roots.size() ||
                site.destination || site.result.kind != ir::Kind::Void ||
                !(binding == ir::ManagedBinding{})) reject(offset);
            stage = Stage::Done;
            ++offset;
            break;
        case Stage::Done:
            reject(offset);
        }
    }
    if (offset != il.size || stage != Stage::Done) reject(offset);
}

bool valid_runtime_type_site(const types::InstantiationTable& table, types::MethodId caller,
                             const ir::ManagedSite& site) {
    const auto op = static_cast<Service>(site.binding.service);
    if (site.op != ir::ManagedOp::Call || !site.binding.symbol || !(site.result == site.binding.value)) {
        return false;
    }
    const auto& source = table.method(caller);
    const auto image = source.definition.image;
    if (is_cache_service(op)) {
        if (!matches_get_cache_body(table, caller) || site.count != 1 || site.source != 2 ||
            site.destination != 2 || site.roots.size() != 3 || !site.roots[1].value.type ||
            table.type(site.roots[1].value.type).element != 0x1cu) {
            return false;
        }
        const ir::ValueType rt{ir::Kind::Ref, source.owner};
        const ir::ValueType cache{ir::Kind::Ref, source.result};
        const ir::ValueType obj{ir::Kind::Ref, site.roots[1].value.type};
        ir::ManagedBinding expected;
        expected.symbol = site.binding.symbol;
        expected.service = site.binding.service;
        const ir::ValueType slot2 = op == Service::RuntimeTypeCacheCast ? obj : rt;
        if (!(site.roots[0] == ir::Root{0, rt}) || !(site.roots[1] == ir::Root{1, obj}) ||
            !(site.roots[2] == ir::Root{2, slot2})) {
            return false;
        }
        if (op == Service::RuntimeTypeCachePresent) {
            if (site.il_offset != 0x01u ||
                table.field(expected.symbol).definition != types::Definition{image, 0x04000321u} ||
                site.result.kind != ir::Kind::NativeInt || !site.result.type ||
                table.type(site.result.type).element != 0x18u) {
                return false;
            }
            expected.value = site.result;
            expected.parameters = {rt};
            return site.binding == expected;
        }
        if (op == Service::RuntimeTypeCacheView) {
            if (site.il_offset != 0x0eu ||
                table.field(expected.symbol).definition != types::Definition{image, 0x04000321u}) {
                return false;
            }
            expected.value = rt;
            expected.parameters = {rt};
            return site.binding == expected;
        }
        if (op == Service::RuntimeTypeCacheResolve) {
            if (site.il_offset != 0x13u ||
                table.method(expected.symbol).definition != types::Definition{image, 0x06007aaau}) {
                return false;
            }
            expected.value = obj;
            expected.parameters = {rt};
            return site.binding == expected;
        }
        const auto& as_method = table.method(expected.symbol);
        if (site.il_offset != 0x1du ||
            as_method.definition != types::Definition{image, 0x06008361u} ||
            as_method.arguments.size() != 1 || as_method.arguments.front() != source.result) {
            return false;
        }
        expected.value = cache;
        expected.parameters = {obj};
        return site.binding == expected;
    }
    if (is_type_name_service(op) ||
        ((op == Service::StringSlotBorrow || is_handle_borrow_service(op)) &&
         source.definition.token == 0x06000749u)) {
        if (!matches_construct_name_body(table, caller)) return false;
        const ir::ValueType handle_val{ir::Kind::Value, source.owner};
        const ir::ValueType handle_ref{ir::Kind::ByRef, source.owner};
        const ir::ValueType str_val{ir::Kind::Ref, source.result};
        const ir::ValueType str_ref{ir::Kind::ByRef, source.result};
        const ir::ValueType flags{ir::Kind::I32, source.parameters.front()};
        ir::ManagedBinding expected;
        expected.symbol = site.binding.symbol;
        expected.service = site.binding.service;
        if (op == Service::RuntimeTypeHandleChecked) {
            expected.value = {ir::Kind::Value, source.owner};
            expected.parameters = {handle_ref};
            return site.il_offset == 0x03u && site.source == 4 && site.destination == 4 &&
                   site.count == 1 && site.binding == expected &&
                   site.roots == std::vector<ir::Root>{{0, handle_ref}, {2, str_val}, {3, handle_val}, {4, handle_ref}} &&
                   table.method(expected.symbol).definition == types::Definition{image, 0x060006f5u};
        }
        if (op == Service::TypeHandleBorrow) {
            expected.value = handle_ref;
            expected.parameters = {handle_ref};
            const std::vector<ir::Root> roots{{0, handle_ref}, {2, str_val}, {3, handle_val}, {4, handle_ref}};
            return site.il_offset == 0x0bu && site.source == 4 && site.destination == 4 &&
                   site.count == 1 && site.binding == expected && site.roots == roots &&
                   table.method(expected.symbol).definition == types::Definition{image, 0x060083bfu};
        }
        if (op == Service::StringSlotBorrow) {
            expected.value = str_ref;
            expected.parameters = {str_ref};
            const std::vector<ir::Root> roots{
                {0, handle_ref}, {2, str_val}, {3, handle_val}, {4, handle_ref}, {6, str_ref}
            };
            return site.il_offset == 0x13u && site.source == 6 && site.destination == 6 &&
                   site.count == 1 && site.binding == expected && site.roots == roots &&
                   table.method(expected.symbol).definition == types::Definition{image, 0x060083b4u};
        }
        expected.parameters = {handle_ref, flags, str_ref};
        const std::vector<ir::Root> roots{
            {0, handle_ref}, {2, str_val}, {3, handle_val}, {4, handle_ref}, {6, str_ref}
        };
        return site.il_offset == 0x18u && site.source == 4 && site.destination == 0 &&
               site.count == 3 && site.binding == expected && site.roots == roots &&
               table.method(expected.symbol).definition == types::Definition{image, 0x06000748u};
    }
    if (is_assembly_name_service(op) ||
        (op == Service::StringSlotBorrow && source.definition.token == 0x060085d8u)) {
        if (!matches_assembly_full_name_body(table, caller)) return false;
        const ir::ValueType asm_val{ir::Kind::Ref, source.owner};
        const ir::ValueType asm_ref{ir::Kind::ByRef, source.owner};
        const ir::ValueType str_val{ir::Kind::Ref, source.result};
        const ir::ValueType str_ref{ir::Kind::ByRef, source.result};
        ir::ManagedBinding expected;
        expected.symbol = site.binding.symbol;
        expected.service = site.binding.service;
        if (op == Service::AssemblyHandleBorrow) {
            expected.value = asm_ref;
            expected.parameters = {asm_ref};
            const std::vector<ir::Root> roots{{0, asm_val}, {1, str_val}, {2, asm_val}, {3, asm_ref}};
            return site.il_offset == 0x0eu && site.source == 3 && site.destination == 3 &&
                   site.count == 1 && site.binding == expected && site.roots == roots &&
                   table.method(expected.symbol).definition == types::Definition{image, 0x060083bdu};
        }
        if (op == Service::StringSlotBorrow) {
            expected.value = str_ref;
            expected.parameters = {str_ref};
            const std::vector<ir::Root> roots{
                {0, asm_val}, {1, str_val}, {2, asm_val}, {3, asm_ref}, {4, str_ref}
            };
            return site.il_offset == 0x15u && site.source == 4 && site.destination == 4 &&
                   site.count == 1 && site.binding == expected && site.roots == roots &&
                   table.method(expected.symbol).definition == types::Definition{image, 0x060083b4u};
        }
        expected.parameters = {asm_ref, str_ref};
        const std::vector<ir::Root> roots{
            {0, asm_val}, {1, str_val}, {2, asm_val}, {3, asm_ref}, {4, str_ref}
        };
        return site.il_offset == 0x1au && site.source == 3 && site.destination == 0 &&
               site.count == 2 && site.binding == expected && site.roots == roots &&
               table.method(expected.symbol).definition == types::Definition{image, 0x060085d7u};
    }
    if (is_alloc_array_service(op)) {
        if (!matches_allocate_new_array_body(table, caller)) return false;
        const auto elem = source.arguments.front();
        const auto arr = source.result;
        const auto& arr_type = table.type(arr);
        if (!valid_array_element_shape(table, elem) || types::is_byref_like(table, elem) ||
            arr_type.element != 0x1du ||
            arr_type.arguments.size() != 1 || arr_type.arguments.front() != elem ||
            arr_type.open_definition) {
            return false;
        }
        const Index tail_il = source.definition.token == 0x06000615u ? 0x0bu : 0x08u;
        const auto handle_def = table.scope().find_type(image, "System", "RuntimeTypeHandle");
        const ir::ValueType arr_val{ir::Kind::Ref, arr};
        const ir::ValueType arr_ref{ir::Kind::ByRef, arr};
        ir::ManagedBinding expected;
        expected.symbol = site.binding.symbol;
        expected.service = site.binding.service;
        if (op == Service::ArrayTypeHandleView) {
            if (site.result.kind != ir::Kind::Value || !site.result.type ||
                table.type(site.result.type).definition != handle_def) {
                return false;
            }
            const ir::ValueType handle_val = site.result;
            expected.value = handle_val;
            expected.parameters = {handle_val};
            const std::vector<ir::Root> roots{{3, arr_val}, {4, handle_val}};
            return site.il_offset == tail_il + 0x11u && site.source == 4 && site.destination == 4 &&
                   site.count == 1 && site.binding == expected && site.roots == roots &&
                   table.method(expected.symbol).definition == types::Definition{image, 0x060006fdu};
        }
        if (site.roots.size() != 3 || site.roots[1].slot != 4 ||
            site.roots[1].value.kind != ir::Kind::Value || !site.roots[1].value.type ||
            table.type(site.roots[1].value.type).definition != handle_def) {
            return false;
        }
        const ir::ValueType handle_val = site.roots[1].value;
        const std::vector<ir::Root> roots{{3, arr_val}, {4, handle_val}, {7, arr_ref}};
        if (op == Service::ArraySlotBorrow) {
            expected.value = arr_ref;
            expected.parameters = {arr_ref};
            const auto& create_method = table.method(expected.symbol);
            return site.il_offset == tail_il + 0x1au && site.source == 7 && site.destination == 7 &&
                   site.count == 1 && site.binding == expected && site.roots == roots &&
                   create_method.definition == types::Definition{image, 0x060083b6u} &&
                   create_method.arguments.size() == 1 && create_method.arguments.front() == arr;
        }
        if (site.binding.parameters.size() != 4 ||
            site.binding.parameters[2].kind != ir::Kind::I32 || !site.binding.parameters[2].type ||
            table.type(site.binding.parameters[2].type).definition != types::Definition{image, 0x02000099u}) {
            return false;
        }
        expected.parameters = {
            handle_val, ir::ValueType{ir::Kind::I32, source.parameters[0]},
            site.binding.parameters[2], arr_ref
        };
        return site.il_offset == tail_il + 0x1fu && site.source == 4 && site.destination == 0 &&
               site.count == 4 && site.binding == expected && site.roots == roots &&
               table.method(expected.symbol).definition == types::Definition{image, 0x060005cbu};
    }
    if (is_exception_message_service(op) ||
        (op == Service::StringSlotBorrow && source.definition.token == 0x060005a4u)) {
        if (!matches_exception_native_message_body(table, caller)) return false;
        const ir::ValueType str_val{ir::Kind::Ref, source.result};
        const ir::ValueType str_ref{ir::Kind::ByRef, source.result};
        const ir::ValueType kind_val{ir::Kind::I32, source.parameters.front()};
        const std::vector<ir::Root> roots{{1, str_val}, {3, str_ref}};
        ir::ManagedBinding expected;
        expected.symbol = site.binding.symbol;
        expected.service = site.binding.service;
        if (op == Service::StringSlotBorrow) {
            expected.value = str_ref;
            expected.parameters = {str_ref};
            return site.il_offset == 0x05u && site.source == 3 && site.destination == 3 &&
                   site.count == 1 && site.binding == expected && site.roots == roots &&
                   table.method(expected.symbol).definition == types::Definition{image, 0x060083b4u};
        }
        expected.parameters = {kind_val, str_ref};
        return site.il_offset == 0x0au && site.source == 2 && site.destination == 0 &&
               site.count == 2 && site.binding == expected && site.roots == roots &&
               table.method(expected.symbol).definition == types::Definition{image, 0x060005a5u};
    }
    if (is_type_query_service(op) ||
        (is_handle_borrow_service(op) && source.definition.token == 0x06000754u)) {
        if (!site.switch_targets.empty()) return false;
        const bool is_actual_enum = matches_is_actual_enum_body(table, caller);
        const bool is_actual_iface = !is_actual_enum && matches_is_actual_interface_body(table, caller);
        const bool is_gen = !is_actual_enum && !is_actual_iface && matches_runtime_type_is_generic_type_body(table, caller);
        const bool is_gtd = !is_actual_enum && !is_actual_iface && !is_gen && matches_runtime_type_is_generic_type_definition_body(table, caller);
        const bool is_cgt = !is_actual_enum && !is_actual_iface && !is_gen && !is_gtd && matches_is_constructed_generic_body(table, caller);
        const bool is_brl = !is_actual_enum && !is_actual_iface && !is_gen && !is_gtd && !is_cgt && matches_is_byref_like_body(table, caller);
        const bool is_cor_elem = !is_actual_enum && !is_actual_iface && !is_gen && !is_gtd && !is_cgt && !is_brl &&
                                 matches_cor_element_type_body(table, caller);
        const bool is_enum_cor = !is_actual_enum && !is_actual_iface && !is_gen && !is_gtd && !is_cgt && !is_brl && !is_cor_elem &&
                                 matches_enum_cor_element_body(table, caller);
        const bool is_enum_under = !is_actual_enum && !is_actual_iface && !is_gen && !is_gtd && !is_cgt && !is_brl &&
                                   !is_cor_elem && !is_enum_cor && matches_enum_underlying_type_body(table, caller);
        const bool is_enum = !is_actual_enum && !is_actual_iface && !is_gen && !is_gtd && !is_cgt && !is_brl &&
                             !is_cor_elem && !is_enum_cor && !is_enum_under && matches_is_enum_body(table, caller);
        const bool is_vt = !is_actual_enum && !is_actual_iface && !is_gen && !is_gtd && !is_cgt && !is_brl &&
                           !is_cor_elem && !is_enum_cor && !is_enum_under && !is_enum &&
                           matches_is_value_type_body(table, caller);
        const bool is_attr = !is_vt && matches_get_attributes_body(table, caller);
        const bool is_gvar = !is_vt && !is_attr && matches_is_generic_parameter_body(table, caller);
        const bool is_ufn = !is_vt && !is_attr && !is_gvar && matches_is_unmanaged_fnptr_body(table, caller);
        const bool is_cast = !is_vt && !is_attr && !is_gvar && !is_ufn && matches_can_cast_to_body(table, caller);
        const bool is_equiv = !is_vt && !is_attr && !is_gvar && !is_ufn && !is_cast &&
                              matches_is_equivalent_to_body(table, caller);
        const bool is_parent = !is_vt && !is_attr && !is_gvar && !is_ufn && !is_cast && !is_equiv &&
                               matches_get_parent_type_body(table, caller);
        const bool is_base = !is_vt && !is_attr && !is_gvar && !is_ufn && !is_cast && !is_equiv && !is_parent &&
                             matches_get_base_type_body(table, caller);
        const bool is_cgp = !is_vt && !is_attr && !is_gvar && !is_ufn && !is_cast && !is_equiv && !is_parent &&
                            !is_base && matches_contains_generic_variables_body(table, caller);
        const bool is_elem = !is_vt && !is_attr && !is_gvar && !is_ufn && !is_cast && !is_equiv && !is_parent &&
                             !is_base && !is_cgp && matches_get_element_type_body(table, caller);
        const bool is_inst_pub = !is_vt && !is_attr && !is_gvar && !is_ufn && !is_cast && !is_equiv && !is_parent &&
                                 !is_base && !is_cgp && !is_elem && matches_get_instantiation_public_body(table, caller);
        const bool is_vis = !is_vt && !is_attr && !is_gvar && !is_ufn && !is_cast && !is_equiv && !is_parent &&
                            !is_base && !is_cgp && !is_elem && !is_inst_pub && matches_is_visible_body(table, caller);
        const bool is_decl = !is_vt && !is_attr && !is_gvar && !is_ufn && !is_cast && !is_equiv && !is_parent &&
                             !is_base && !is_cgp && !is_elem && !is_inst_pub && !is_vis &&
                             matches_get_declaring_type_body(table, caller);
        const bool is_inst_of = !is_vt && !is_attr && !is_gvar && !is_ufn && !is_cast && !is_equiv && !is_parent &&
                                !is_base && !is_cgp && !is_elem && !is_inst_pub && !is_vis && !is_decl &&
                                matches_is_instance_of_type_body(table, caller);
        ir::ManagedBinding expected;
        expected.symbol = site.binding.symbol;
        expected.service = site.binding.service;
        if (is_inst_pub) {
            const ir::ValueType handle_val{ir::Kind::Value, source.owner};
            const ir::ValueType handle_ref{ir::Kind::ByRef, source.owner};
            const ir::ValueType arr_val{ir::Kind::Ref, source.result};
            const ir::ValueType arr_ref{ir::Kind::ByRef, source.result};
            if (op == Service::RuntimeTypeHandleChecked) {
                expected.value = handle_val;
                expected.parameters = {handle_ref};
                return site.il_offset == 0x03u && site.source == 3 && site.destination == 3 &&
                       site.count == 1 && site.binding == expected &&
                       site.roots == std::vector<ir::Root>{{0, handle_ref}, {1, arr_val}, {2, handle_val}, {3, handle_ref}} &&
                       table.method(expected.symbol).definition == types::Definition{image, 0x060006f5u};
            }
            if (op == Service::TypeHandleBorrow) {
                expected.value = handle_ref;
                expected.parameters = {handle_ref};
                return site.il_offset == 0x0bu && site.source == 3 && site.destination == 3 &&
                       site.count == 1 && site.binding == expected &&
                       site.roots == std::vector<ir::Root>{{0, handle_ref}, {1, arr_val}, {2, handle_val}, {3, handle_ref}} &&
                       table.method(expected.symbol).definition == types::Definition{image, 0x060083bfu};
            }
            const std::vector<ir::Root> roots{
                {0, handle_ref}, {1, arr_val}, {2, handle_val}, {3, handle_ref}, {4, arr_ref}
            };
            if (op == Service::RuntimeTypeArraySlotBorrow) {
                expected.value = arr_ref;
                expected.parameters = {arr_ref};
                const auto& create_m = table.method(expected.symbol);
                return site.il_offset == 0x12u && site.source == 4 && site.destination == 4 &&
                       site.count == 1 && site.binding == expected && site.roots == roots &&
                       create_m.definition == types::Definition{image, 0x060083b6u} &&
                       create_m.arguments.size() == 1 && create_m.arguments.front() == source.result;
            }
            if (op != Service::RuntimeTypeGetInstantiation) return false;
            const auto& qcall_m = table.method(expected.symbol);
            if (qcall_m.definition != types::Definition{image, 0x06000752u} ||
                qcall_m.parameters.size() != 3) {
                return false;
            }
            expected.parameters = {handle_ref, arr_ref, {ir::Kind::I32, qcall_m.parameters[2]}};
            return site.il_offset == 0x18u && site.source == 3 && site.destination == 0 &&
                   site.count == 3 && site.binding == expected && site.roots == roots;
        }
        if (is_vis) {
            const ir::ValueType rt{ir::Kind::Ref, source.parameters.front()};
            const ir::ValueType rt_ref{ir::Kind::ByRef, source.parameters.front()};
            const ir::ValueType bool_val{ir::Kind::I32, source.result};
            const std::vector<ir::Root> roots{{0, rt}, {1, rt_ref}};
            if (op == Service::RuntimeTypeRefBorrow) {
                expected.value = rt_ref;
                expected.parameters = {rt_ref};
                return site.il_offset == 0x02u && site.source == 1 && site.destination == 1 &&
                       site.count == 1 && site.binding == expected && site.roots == roots &&
                       table.method(expected.symbol).definition == types::Definition{image, 0x060083beu};
            }
            if (op != Service::RuntimeTypeIsVisible) return false;
            expected.value = bool_val;
            expected.parameters = {rt_ref};
            return site.il_offset == 0x07u && site.source == 1 && site.destination == 1 &&
                   site.count == 1 && site.binding == expected && site.roots == roots &&
                   table.method(expected.symbol).definition == types::Definition{image, 0x06000746u};
        }
        if (is_decl) {
            const ir::ValueType rt{ir::Kind::Ref, source.parameters.front()};
            const ir::ValueType rt_ref{ir::Kind::ByRef, source.parameters.front()};
            if (op == Service::RuntimeTypeNativeHandle) {
                expected.value = rt;
                expected.parameters = {rt};
                const auto def = table.method(expected.symbol).definition;
                const bool ok_site =
                    (site.il_offset == 0x07u && def == types::Definition{image, 0x0600084du}) ||
                    ((site.il_offset == 0x33u || site.il_offset == 0x41u) &&
                     def == types::Definition{image, 0x0600084eu});
                return ok_site && site.source == 5 && site.destination == 5 && site.count == 1 &&
                       site.binding == expected &&
                       site.roots == std::vector<ir::Root>{{0, rt}, {2, rt}, {5, rt}};
            }
            if (op == Service::RuntimeTypeIsTypeDesc) {
                if (site.result.kind != ir::Kind::I32 || !site.result.type ||
                    table.type(site.result.type).element != 0x02u) {
                    return false;
                }
                expected.value = site.result;
                expected.parameters = {rt_ref};
                return site.il_offset == 0x0fu && site.source == 5 && site.destination == 5 &&
                       site.count == 1 && site.binding == expected &&
                       site.roots == std::vector<ir::Root>{{0, rt}, {2, rt}, {5, rt_ref}} &&
                       table.method(expected.symbol).definition == types::Definition{image, 0x0600816du};
            }
            if (op == Service::RuntimeTypeCorElementType) {
                if (site.result.kind != ir::Kind::I32 || !site.result.type ||
                    table.type(site.result.type).element != 0x08u) {
                    return false;
                }
                expected.value = site.result;
                expected.parameters = {rt_ref};
                return site.il_offset == 0x18u && site.source == 5 && site.destination == 5 &&
                       site.count == 1 && site.binding == expected &&
                       site.roots == std::vector<ir::Root>{{0, rt}, {2, rt}, {5, rt_ref}} &&
                       table.method(expected.symbol).definition == types::Definition{image, 0x06008172u};
            }
            if (op == Service::RuntimeTypeDeclaringTypeId) {
                if (site.result.kind != ir::Kind::NativeInt || !site.result.type ||
                    table.type(site.result.type).element != 0x18u) {
                    return false;
                }
                expected.value = site.result;
                expected.parameters = {rt};
                const auto def = table.method(expected.symbol).definition;
                const bool ok_site =
                    (site.il_offset == 0x38u && def == types::Definition{image, 0x0600074du}) ||
                    (site.il_offset == 0x46u && def == types::Definition{image, 0x0600074eu});
                return ok_site && site.source == 5 && site.destination == 5 && site.count == 1 &&
                       site.binding == expected &&
                       site.roots == std::vector<ir::Root>{{0, rt}, {2, rt}, {5, rt}};
            }
            if (op != Service::RuntimeTypeFromDeclaringId ||
                site.binding.parameters.size() != 1 ||
                site.binding.parameters.front().kind != ir::Kind::NativeInt ||
                !site.binding.parameters.front().type ||
                table.type(site.binding.parameters.front().type).element != 0x18u) {
                return false;
            }
            expected.value = rt;
            expected.parameters = {site.binding.parameters.front()};
            return site.il_offset == 0x57u && site.source == 5 && site.destination == 5 &&
                   site.count == 1 && site.binding == expected &&
                   site.roots == std::vector<ir::Root>{{0, rt}, {2, rt}} &&
                   table.method(expected.symbol).definition == types::Definition{image, 0x060006fau};
        }
        if (is_inst_of) {
            const ir::ValueType rt{ir::Kind::Ref, source.owner};
            const ir::ValueType rt_ref{ir::Kind::ByRef, source.owner};
            const ir::ValueType obj_val{ir::Kind::Ref, source.parameters.front()};
            if (op == Service::RuntimeTypeNativeHandle) {
                expected.value = rt;
                expected.parameters = {rt};
                return site.il_offset == 0x01u && site.source == 3 && site.destination == 3 &&
                       site.count == 1 && site.binding == expected &&
                       site.roots == std::vector<ir::Root>{{0, rt}, {1, obj_val}, {2, rt}, {3, rt}} &&
                       table.method(expected.symbol).definition == types::Definition{image, 0x0600084eu};
            }
            if (op == Service::RuntimeTypeHandlePointerView) {
                expected.value = rt;
                expected.parameters = {rt_ref};
                return site.il_offset == 0x09u && site.source == 3 && site.destination == 3 &&
                       site.count == 1 && site.binding == expected &&
                       site.roots == std::vector<ir::Root>{{0, rt}, {1, obj_val}, {2, rt}, {3, rt_ref}} &&
                       table.method(expected.symbol).definition == types::Definition{image, 0x06001846u};
            }
            if (op != Service::RuntimeTypeIsInstanceOf) return false;
            expected.value = obj_val;
            expected.parameters = {rt, obj_val};
            return site.il_offset == 0x0fu && site.source == 3 && site.destination == 3 &&
                   site.count == 2 && site.binding == expected &&
                   site.roots == std::vector<ir::Root>{{0, rt}, {1, obj_val}, {2, rt}, {3, rt}, {4, obj_val}} &&
                   table.method(expected.symbol).definition == types::Definition{image, 0x06008092u};
        }
        if (is_attr || is_gvar || is_ufn) {
            const Service want = is_attr ? Service::RuntimeTypeAttributes
                               : is_gvar ? Service::RuntimeTypeIsGenericVariable
                                         : Service::RuntimeTypeIsUnmanagedFunctionPointer;
            const Index callee_tok = is_attr ? 0x06000727u : is_gvar ? 0x06000762u : 0x06000731u;
            if (op != want) return false;
            const ir::ValueType rt{ir::Kind::Ref, source.owner};
            const ir::ValueType ret_val{ir::Kind::I32, source.result};
            expected.value = ret_val;
            expected.parameters = {rt};
            return site.il_offset == 0x01u && site.source == 1 && site.destination == 1 &&
                   site.count == 1 && site.binding == expected &&
                   site.roots == std::vector<ir::Root>{{0, rt}, {1, rt}} &&
                   table.method(expected.symbol).definition == types::Definition{image, callee_tok};
        }
        if (is_cast) {
            const ir::ValueType rt{ir::Kind::Ref, source.parameters[0]};
            const ir::ValueType bool_val{ir::Kind::I32, source.result};
            if (op == Service::RuntimeTypeNativeHandle) {
                expected.value = rt;
                expected.parameters = {rt};
                if (table.method(expected.symbol).definition != types::Definition{image, 0x0600084du}) return false;
                if (site.il_offset == 0x01u) {
                    return site.source == 2 && site.destination == 2 && site.count == 1 &&
                           site.binding == expected &&
                           site.roots == std::vector<ir::Root>{{0, rt}, {1, rt}, {2, rt}};
                }
                return site.il_offset == 0x07u && site.source == 3 && site.destination == 3 &&
                       site.count == 1 && site.binding == expected &&
                       site.roots == std::vector<ir::Root>{{0, rt}, {1, rt}, {2, rt}, {3, rt}};
            }
            if (op != Service::RuntimeTypeCanCastTo) return false;
            expected.value = bool_val;
            expected.parameters = {rt, rt};
            return site.il_offset == 0x0cu && site.source == 2 && site.destination == 2 &&
                   site.count == 2 && site.binding == expected &&
                   site.roots == std::vector<ir::Root>{{0, rt}, {1, rt}, {2, rt}, {3, rt}} &&
                   table.method(expected.symbol).definition == types::Definition{image, 0x06008174u};
        }
        if (is_equiv) {
            const ir::ValueType rt{ir::Kind::Ref, source.parameters[0]};
            const ir::ValueType rt_ref{ir::Kind::ByRef, source.parameters[0]};
            if (op == Service::RuntimeTypeRefBorrow) {
                expected.value = rt_ref;
                expected.parameters = {rt_ref};
                if (table.method(expected.symbol).definition != types::Definition{image, 0x060083beu}) return false;
                if (site.il_offset == 0x02u) {
                    return site.source == 2 && site.destination == 2 && site.count == 1 &&
                           site.binding == expected &&
                           site.roots == std::vector<ir::Root>{{0, rt}, {1, rt}, {2, rt_ref}};
                }
                return site.il_offset == 0x09u && site.source == 3 && site.destination == 3 &&
                       site.count == 1 && site.binding == expected &&
                       site.roots == std::vector<ir::Root>{{0, rt}, {1, rt}, {2, rt_ref}, {3, rt_ref}};
            }
            if (op != Service::RuntimeTypeIsEquivalentTo) return false;
            const auto& qcall_m = table.method(expected.symbol);
            if (qcall_m.definition != types::Definition{image, 0x0600076cu}) return false;
            expected.value = {ir::Kind::I32, qcall_m.result};
            expected.parameters = {rt_ref, rt_ref};
            return site.il_offset == 0x0eu && site.source == 2 && site.destination == 2 &&
                   site.count == 2 && site.binding == expected &&
                   site.roots == std::vector<ir::Root>{{0, rt}, {1, rt}, {2, rt_ref}, {3, rt_ref}};
        }
        if (is_base) {
            if (op != Service::RuntimeTypeIsGenericVariable) return false;
            const ir::ValueType rt{ir::Kind::Ref, source.owner};
            const auto& target_gvar = table.method(expected.symbol);
            if (target_gvar.definition != types::Definition{image, 0x06000762u} ||
                site.roots.size() != 5 || site.roots[1].slot != 1 ||
                site.roots[1].value.kind != ir::Kind::Ref || !site.roots[1].value.type) {
                return false;
            }
            const auto& ta = table.type(site.roots[1].value.type);
            if (ta.element != 0x1du || ta.arguments.size() != 1 ||
                table.type(ta.arguments.front()).definition != table.scope().find_type(image, "System", "Type")) {
                return false;
            }
            const ir::ValueType bool_val{ir::Kind::I32, target_gvar.result};
            expected.value = bool_val;
            expected.parameters = {rt};
            const std::vector<ir::Root> roots{{0, rt}, {1, site.roots[1].value}, {2, rt}, {4, rt}, {6, rt}};
            return site.il_offset == 0x0bu && site.source == 6 && site.destination == 6 &&
                   site.count == 1 && site.binding == expected && site.roots == roots;
        }
        if (is_cgp) {
            const ir::ValueType handle_ref{ir::Kind::ByRef, source.owner};
            const ir::ValueType bool_val{ir::Kind::I32, source.result};
            const auto& target_m = table.method(expected.symbol);
            if (op == Service::RuntimeTypeHandleToType) {
                if (target_m.definition != types::Definition{image, 0x060006f6u}) return false;
                const ir::ValueType rt{ir::Kind::Ref, target_m.result};
                expected.value = rt;
                expected.parameters = {handle_ref};
                return site.il_offset == 0x01u && site.source == 1 && site.destination == 1 &&
                       site.count == 1 && site.binding == expected &&
                       site.roots == std::vector<ir::Root>{{0, handle_ref}, {1, handle_ref}};
            }
            if (op != Service::RuntimeTypeContainsGenericVariables ||
                target_m.definition != types::Definition{image, 0x06000765u} ||
                target_m.parameters.size() != 1) {
                return false;
            }
            const ir::ValueType rt{ir::Kind::Ref, target_m.parameters.front()};
            expected.value = bool_val;
            expected.parameters = {rt};
            return site.il_offset == 0x06u && site.source == 1 && site.destination == 1 &&
                   site.count == 1 && site.binding == expected &&
                   site.roots == std::vector<ir::Root>{{0, handle_ref}, {1, rt}};
        }
        if (is_elem) {
            const ir::ValueType rt{ir::Kind::Ref, source.parameters.front()};
            if (op == Service::RuntimeTypeNativeHandle) {
                expected.value = rt;
                expected.parameters = {rt};
                return site.il_offset == 0x01u && site.source == 2 && site.destination == 2 &&
                       site.count == 1 && site.binding == expected &&
                       site.roots == std::vector<ir::Root>{{0, rt}, {2, rt}} &&
                       table.method(expected.symbol).definition == types::Definition{image, 0x0600084eu};
            }
            if (op == Service::RuntimeTypeElementTypeId) {
                if (site.result.kind != ir::Kind::NativeInt || !site.result.type ||
                    table.type(site.result.type).element != 0x18u) {
                    return false;
                }
                expected.value = site.result;
                expected.parameters = {rt};
                return site.il_offset == 0x06u && site.source == 2 && site.destination == 2 &&
                       site.count == 1 && site.binding == expected &&
                       site.roots == std::vector<ir::Root>{{0, rt}, {2, rt}} &&
                       table.method(expected.symbol).definition == types::Definition{image, 0x06000728u};
            }
            if (op != Service::RuntimeTypeFromElementId ||
                site.binding.parameters.size() != 1 ||
                site.binding.parameters.front().kind != ir::Kind::NativeInt ||
                !site.binding.parameters.front().type ||
                table.type(site.binding.parameters.front().type).element != 0x18u) {
                return false;
            }
            expected.value = rt;
            expected.parameters = {site.binding.parameters.front()};
            return site.il_offset == 0x17u && site.source == 2 && site.destination == 2 &&
                   site.count == 1 && site.binding == expected &&
                   site.roots == std::vector<ir::Root>{{0, rt}} &&
                   table.method(expected.symbol).definition == types::Definition{image, 0x060006fau};
        }
        if (!is_actual_enum && !is_actual_iface && !is_gen && !is_gtd && !is_cgt && !is_brl &&
            !is_cor_elem && !is_enum_cor && !is_enum_under && !is_enum && !is_vt && !is_parent) {
            return false;
        }
        const types::TypeId rt_id = (is_enum_cor || is_enum_under) ? source.parameters.front() : source.owner;
        const ir::ValueType rt{ir::Kind::Ref, rt_id};
        const ir::ValueType rt_ref{ir::Kind::ByRef, rt_id};
        const Index slot = (is_actual_enum || is_enum || is_enum_under || is_parent) ? 3u : 2u;
        std::vector<ir::Root> prefix{{0, rt}, {1, rt}};
        if (is_enum_under) {
            if (site.roots.size() < 3 || site.roots[2].slot != 2 || site.roots[2].value.kind != ir::Kind::Ref ||
                !site.roots[2].value.type) {
                return false;
            }
            const auto& arr_info = table.type(site.roots[2].value.type);
            if (arr_info.element != 0x1du || arr_info.arguments.size() != 1 ||
                arr_info.arguments.front() != rt_id) {
                return false;
            }
            prefix.push_back(site.roots[2]);
        }
        const auto with_extra = [&](std::initializer_list<ir::Root> extra) {
            auto r = prefix;
            r.insert(r.end(), extra.begin(), extra.end());
            return r;
        };
        if (op == Service::RuntimeTypeNativeHandle) {
            const Index il = is_enum_under ? 0x06u : 0x01u;
            expected.value = rt;
            expected.parameters = {rt};
            return site.il_offset == il && site.source == slot && site.destination == slot &&
                   site.count == 1 && site.binding == expected && site.roots == with_extra({{slot, rt}}) &&
                   table.method(expected.symbol).definition == types::Definition{image, 0x0600084du};
        }
        if (op == Service::RuntimeTypeCorElementType) {
            if (!is_cor_elem || site.result.kind != ir::Kind::I32 || !site.result.type ||
                table.type(site.result.type).element != 0x08u) {
                return false;
            }
            expected.value = site.result;
            expected.parameters = {rt_ref};
            return site.il_offset == 0x09u && site.source == 2 && site.destination == 2 &&
                   site.count == 1 && site.binding == expected && site.roots == with_extra({{2, rt_ref}}) &&
                   table.method(expected.symbol).definition == types::Definition{image, 0x06008172u};
        }
        if (op == Service::RuntimeTypePrimitiveCorElementType) {
            if (!is_enum_cor && !is_enum_under) return false;
            const auto cor_def = table.scope().find_type(image, "System.Reflection", "CorElementType");
            if (site.result.kind != ir::Kind::I32 || !site.result.type ||
                table.type(site.result.type).definition != cor_def ||
                table.method(expected.symbol).definition != types::Definition{image, 0x06008159u} ||
                table.method(expected.symbol).result != site.result.type) {
                return false;
            }
            const Index il = is_enum_under ? 0x13u : 0x0eu;
            expected.value = site.result;
            expected.parameters = {rt};
            return site.il_offset == il && site.source == slot && site.destination == slot &&
                   site.count == 1 && site.binding == expected && site.roots == with_extra({{slot, rt}});
        }
        if (op == Service::RuntimeTypeAsTable) {
            if (is_cor_elem) return false;
            const Index il = (is_enum || is_vt) ? 0x23u
                           : is_parent ? 0x14u
                           : is_enum_cor ? 0x09u
                           : is_enum_under ? 0x0eu
                                           : 0x12u;
            expected.value = rt;
            expected.parameters = {rt_ref};
            return site.il_offset == il && site.source == slot && site.destination == slot &&
                   site.count == 1 && site.binding == expected && site.roots == with_extra({{slot, rt_ref}}) &&
                   table.method(expected.symbol).definition == types::Definition{image, 0x0600816eu};
        }
        if (is_parent) {
            if (op == Service::RuntimeTypeIsTypeDesc) {
                if (site.result.kind != ir::Kind::I32 || !site.result.type ||
                    table.type(site.result.type).element != 0x02u) {
                    return false;
                }
                expected.value = site.result;
                expected.parameters = {rt_ref};
                return site.il_offset == 0x09u && site.source == 3 && site.destination == 3 &&
                       site.count == 1 && site.binding == expected && site.roots == with_extra({{3, rt_ref}}) &&
                       table.method(expected.symbol).definition == types::Definition{image, 0x0600816du};
            }
            if (op == Service::RuntimeTypeParentTypeId) {
                if (site.result.kind != ir::Kind::NativeInt || !site.result.type ||
                    table.type(site.result.type).element != 0x18u) {
                    return false;
                }
                expected.value = site.result;
                expected.parameters = {rt};
                return site.il_offset == 0x19u && site.source == 3 && site.destination == 3 &&
                       site.count == 1 && site.binding == expected && site.roots == with_extra({{3, rt}}) &&
                       table.field(expected.symbol).definition == types::Definition{image, 0x0400160au};
            }
            if (op != Service::RuntimeTypeFromParentId ||
                site.binding.parameters.size() != 1 ||
                site.binding.parameters.front().kind != ir::Kind::NativeInt ||
                !site.binding.parameters.front().type ||
                table.type(site.binding.parameters.front().type).element != 0x18u) {
                return false;
            }
            expected.value = rt;
            expected.parameters = {site.binding.parameters.front()};
            return site.il_offset == 0x27u && site.source == 3 && site.destination == 3 &&
                   site.count == 1 && site.binding == expected && site.roots == prefix &&
                   table.method(expected.symbol).definition == types::Definition{image, 0x060006fcu};
        }
        if (!is_actual_enum && !is_actual_iface && !is_gen && !is_gtd && !is_cgt && !is_brl &&
            !is_enum && !is_vt) {
            return false;
        }
        const ir::ValueType bool_val{ir::Kind::I32, source.result};
        if (op == Service::RuntimeTypeIsTypeDesc) {
            expected.value = bool_val;
            expected.parameters = {rt_ref};
            return site.il_offset == 0x09u && site.source == slot && site.destination == slot &&
                   site.count == 1 && site.binding == expected && site.roots == with_extra({{slot, rt_ref}}) &&
                   table.method(expected.symbol).definition == types::Definition{image, 0x0600816du};
        }
        if (op == Service::RuntimeTypeIsInterface ||
            op == Service::RuntimeTypeHasInstantiation ||
            op == Service::RuntimeTypeIsGenericTypeDefinition ||
            op == Service::RuntimeTypeIsConstructedGenericType ||
            op == Service::RuntimeTypeIsByRefLike) {
            const bool match_kind = (op == Service::RuntimeTypeIsInterface && is_actual_iface) ||
                                    (op == Service::RuntimeTypeHasInstantiation && is_gen) ||
                                    (op == Service::RuntimeTypeIsGenericTypeDefinition && is_gtd) ||
                                    (op == Service::RuntimeTypeIsConstructedGenericType && is_cgt) ||
                                    (op == Service::RuntimeTypeIsByRefLike && is_brl);
            if (!match_kind) return false;
            const Index tok = is_gen ? 0x06008152u
                            : is_gtd ? 0x06008153u
                            : is_cgt ? 0x06008154u
                            : is_brl ? 0x0600814eu
                                     : 0x0600814bu;
            expected.value = bool_val;
            expected.parameters = {rt};
            return site.il_offset == 0x17u && site.source == 2 && site.destination == 2 &&
                   site.count == 1 && site.binding == expected && site.roots == with_extra({{2, rt}}) &&
                   table.method(expected.symbol).definition == types::Definition{image, tok};
        }
        if (op == Service::RuntimeTypeIsValueType) {
            if (!is_vt) return false;
            expected.value = bool_val;
            expected.parameters = {rt};
            return site.il_offset == 0x28u && site.source == 2 && site.destination == 2 &&
                   site.count == 1 && site.binding == expected && site.roots == with_extra({{2, rt}}) &&
                   table.method(expected.symbol).definition == types::Definition{image, 0x0600814cu};
        }
        if (op == Service::RuntimeTypeIsSubclassOf) {
            if (!is_enum && !is_vt) return false;
            const auto& target_sub = table.method(expected.symbol);
            if (target_sub.definition != types::Definition{image, 0x06000b46u}) return false;
            const ir::ValueType type_val{ir::Kind::Ref, target_sub.owner};
            expected.value = bool_val;
            expected.parameters = {type_val, type_val};
            return site.il_offset == 0x1bu && site.source == slot && site.destination == slot &&
                   site.count == 2 && site.binding == expected &&
                   site.roots == with_extra({{slot, rt}, {slot + 1u, type_val}});
        }
        if ((!is_actual_enum && !is_enum) || site.result.kind != ir::Kind::I32 || !site.result.type ||
            table.type(site.result.type).element != 0x08u) {
            return false;
        }
        const ir::ValueType i32_val = site.result;
        const ir::ValueType i32_ref{ir::Kind::ByRef, i32_val.type};
        if (op == Service::RuntimeTypeParentEnumTag) {
            const Index il = is_enum ? 0x28u : 0x17u;
            expected.value = i32_val;
            expected.parameters = {rt};
            return site.il_offset == il && site.source == 3 && site.destination == 3 &&
                   site.count == 1 && site.binding == expected && site.roots == with_extra({{3, rt}}) &&
                   table.field(expected.symbol).definition == types::Definition{image, 0x0400160au};
        }
        if (op == Service::RuntimeTypeEnumHandle) {
            const Index il = is_enum ? 0x2du : 0x1cu;
            expected.value = i32_val;
            const auto& th_of = table.method(expected.symbol);
            return site.il_offset == il && site.source == 4 && site.destination == 4 &&
                   site.count == 0 && site.binding == expected && site.roots == prefix &&
                   th_of.definition == types::Definition{image, 0x06008170u} &&
                   th_of.arguments.size() == 1 &&
                   table.type(th_of.arguments.front()).definition ==
                       table.scope().find_type(image, "System", "Enum");
        }
        if (op != Service::RuntimeTypeEnumTable) {
            return false;
        }
        const Index il = is_enum ? 0x35u : 0x24u;
        expected.value = i32_val;
        expected.parameters = {i32_ref};
        return site.il_offset == il && site.source == 4 && site.destination == 4 &&
               site.count == 1 && site.binding == expected && site.roots == with_extra({{4, i32_ref}}) &&
               table.method(expected.symbol).definition == types::Definition{image, 0x0600816eu};
    }
    if (is_namespace_service(op)) {
        if (!site.switch_targets.empty()) return false;
        const auto rt_def = table.scope().find_type(image, "System", "RuntimeType");
        const ir::ValueType cache_val{ir::Kind::Ref, source.owner};
        const auto& target = table.method(site.binding.symbol);
        ir::ManagedBinding expected;
        expected.symbol = site.binding.symbol;
        expected.service = site.binding.service;
        if (op == Service::RuntimeTypeFullNameRoundtripCompatible) {
            if (!matches_runtime_type_get_full_name_body(table, caller) ||
                target.definition != types::Definition{image, 0x060008cau} ||
                target.parameters.size() != 1 || !target.parameters.front() ||
                table.type(target.parameters.front()).element != 0u ||
                table.type(target.parameters.front()).definition != rt_def ||
                !target.result || table.type(target.result).element != 0x02u) {
                return false;
            }
            const ir::ValueType rt_val{ir::Kind::Ref, target.parameters.front()};
            const ir::ValueType bool_val{ir::Kind::I32, target.result};
            expected.parameters = {rt_val};
            expected.value = bool_val;
            const std::vector<ir::Root> expected_roots{{0, cache_val}, {1, rt_val}};
            return site.il_offset == 0x10u && site.source == 1 && site.destination == 1 &&
                   site.count == 1 && site.result == bool_val && site.binding == expected &&
                   site.roots == expected_roots;
        }
        if (!matches_runtime_type_get_namespace_body(table, caller)) return false;
        const auto type_def = table.scope().find_type(image, "System", "Type");
        const auto member_def = table.scope().find_type(image, "System.Reflection", "MemberInfo");
        const ir::ValueType str_val{ir::Kind::Ref, source.result};
        const ir::ValueType str_ref{ir::Kind::ByRef, source.result};
        if (site.roots.size() < 5 ||
            !(site.roots[0] == ir::Root{0, cache_val}) ||
            site.roots[1].slot != 1 || site.roots[1].value.kind != ir::Kind::Ref ||
            !site.roots[1].value.type || table.type(site.roots[1].value.type).element != 0u ||
            table.type(site.roots[1].value.type).definition != type_def ||
            site.roots[2].slot != 2 || site.roots[2].value.kind != ir::Kind::Ref ||
            !site.roots[2].value.type || table.type(site.roots[2].value.type).element != 0u ||
            table.type(site.roots[2].value.type).definition != rt_def ||
            !(site.roots[3] == ir::Root{3, site.roots[2].value}) ||
            !(site.roots[4] == ir::Root{4, str_val})) {
            return false;
        }
        const ir::ValueType type_val = site.roots[1].value;
        const ir::ValueType rt_val = site.roots[2].value;
        const ir::ValueType rt_ref{ir::Kind::ByRef, rt_val.type};
        const std::vector<ir::Root> prefix(site.roots.begin(), site.roots.begin() + 5);
        const auto with_extra = [&](std::initializer_list<ir::Root> extra) {
            auto r = prefix;
            r.insert(r.end(), extra.begin(), extra.end());
            return r;
        };
        if (op == Service::RuntimeTypeRootView) {
            if (site.il_offset == 0x0eu) {
                if (target.definition != types::Definition{image, 0x06000b42u} ||
                    target.owner != type_val.type || target.result != type_val.type ||
                    !target.parameters.empty()) {
                    return false;
                }
                expected.parameters = {type_val};
                expected.value = type_val;
                return site.source == 5 && site.destination == 5 && site.count == 1 &&
                       site.result == type_val && site.binding == expected &&
                       site.roots == with_extra({{5, rt_val}});
            }
            if (site.il_offset == 0x1fu) {
                if (target.definition != types::Definition{image, 0x06008500u} ||
                    !target.owner || table.type(target.owner).element != 0u ||
                    table.type(target.owner).definition != member_def ||
                    target.result != type_val.type || !target.parameters.empty()) {
                    return false;
                }
                expected.parameters = {{ir::Kind::Ref, target.owner}};
                expected.value = type_val;
                return site.source == 5 && site.destination == 5 && site.count == 1 &&
                       site.result == type_val && site.binding == expected &&
                       site.roots == with_extra({{5, type_val}});
            }
            if (site.il_offset == 0x33u) {
                if (target.definition != types::Definition{image, 0x060008d3u} ||
                    target.owner != rt_val.type || !target.parameters.empty()) {
                    return false;
                }
                expected.parameters = {rt_val};
                expected.value = rt_val;
                return site.source == 5 && site.destination == 5 && site.count == 1 &&
                       site.result == rt_val && site.binding == expected &&
                       site.roots == with_extra({{5, rt_val}});
            }
            if (site.il_offset == 0x3bu) {
                if (target.definition != types::Definition{image, 0x06008768u} ||
                    !target.parameters.empty()) {
                    return false;
                }
                expected.parameters = {rt_val};
                expected.value = rt_val;
                return site.source == 6 && site.destination == 6 && site.count == 1 &&
                       site.result == rt_val && site.binding == expected &&
                       site.roots == with_extra({{5, cache_val}, {6, rt_val}});
            }
            return false;
        }
        if (op == Service::RuntimeTypeIsFunctionPointer) {
            if (target.definition != types::Definition{image, 0x06000aa0u} ||
                target.owner != type_val.type || !target.parameters.empty() ||
                !target.result || table.type(target.result).element != 0x02u) {
                return false;
            }
            const ir::ValueType bool_val{ir::Kind::I32, target.result};
            expected.parameters = {type_val};
            expected.value = bool_val;
            return site.il_offset == 0x15u && site.source == 5 && site.destination == 5 &&
                   site.count == 1 && site.result == bool_val && site.binding == expected &&
                   site.roots == with_extra({{5, type_val}});
        }
        if (op == Service::RuntimeTypeNamespaceSkipNested) {
            if (target.definition != types::Definition{image, 0x06000a8bu} ||
                target.owner != type_val.type || !target.parameters.empty() ||
                !target.result || table.type(target.result).element != 0x02u) {
                return false;
            }
            const ir::ValueType bool_val{ir::Kind::I32, target.result};
            expected.parameters = {type_val};
            expected.value = bool_val;
            return site.il_offset == 0x26u && site.source == 5 && site.destination == 5 &&
                   site.count == 1 && site.result == bool_val && site.binding == expected &&
                   site.roots == with_extra({{5, type_val}});
        }
        if (op == Service::RuntimeTypeMetadataToken) {
            if (target.definition != types::Definition{image, 0x0600850au} ||
                !target.owner || table.type(target.owner).element != 0u ||
                table.type(target.owner).definition != member_def ||
                !target.parameters.empty() || !target.result ||
                table.type(target.result).element != 0x08u) {
                return false;
            }
            const ir::ValueType i32_val{ir::Kind::I32, target.result};
            expected.parameters = {{ir::Kind::Ref, target.owner}};
            expected.value = i32_val;
            return site.il_offset == 0x44u && site.source == 7 && site.destination == 7 &&
                   site.count == 1 && site.result == i32_val && site.binding == expected &&
                   site.roots == with_extra({{5, cache_val}, {6, rt_ref}, {7, type_val}});
        }
        if (op == Service::RuntimeTypeNamespace) {
            if (target.definition != types::Definition{image, 0x060084d4u} ||
                target.parameters.size() != 1 || !target.parameters.front() ||
                table.type(target.parameters.front()).element != 0x08u) {
                return false;
            }
            const ir::ValueType i32_val{ir::Kind::I32, target.parameters.front()};
            expected.parameters = {rt_ref, i32_val};
            expected.value = str_val;
            return site.il_offset == 0x49u && site.source == 6 && site.destination == 6 &&
                   site.count == 2 && site.result == str_val && site.binding == expected &&
                   site.roots == with_extra({{5, cache_val}, {6, rt_ref}});
        }
        if (op == Service::RuntimeTypeNamespaceString) {
            if (target.definition != types::Definition{image, 0x060006efu} ||
                !target.parameters.empty() || target.result != source.result) {
                return false;
            }
            expected.parameters = {str_ref};
            expected.value = str_val;
            return site.il_offset == 0x51u && site.source == 6 && site.destination == 6 &&
                   site.count == 1 && site.result == str_val && site.binding == expected &&
                   site.roots == with_extra({{5, cache_val}, {6, str_ref}});
        }
        return false;
    }
    if (is_array_value_type_service(op) ||
        (op == Service::ObjectTypeId && source.definition.token == 0x0600026eu)) {
        if (!matches_array_value_of_element_body(table, caller)) return false;
        const ir::ValueType arr_val{ir::Kind::Ref, source.owner};
        const ir::ValueType obj_val{ir::Kind::Ref, source.parameters.front()};
        ir::ManagedBinding expected;
        expected.symbol = site.binding.symbol;
        expected.service = site.binding.service;
        if (op == Service::ArrayElementTableView) {
            expected.value = arr_val;
            expected.parameters = {arr_val};
            const std::vector<ir::Root> roots{{0, arr_val}, {1, obj_val}, {2, arr_val}};
            return site.il_offset == 0x01u && site.source == 2 && site.destination == 2 &&
                   site.count == 1 && site.binding == expected && site.roots == roots &&
                   table.method(expected.symbol).definition == types::Definition{image, 0x0600811bu};
        }
        if (site.result.kind != ir::Kind::I32 || !site.result.type ||
            table.type(site.result.type).element != 0x08u) {
            return false;
        }
        const ir::ValueType i32_val = site.result;
        if (op == Service::ArrayElementTypeId) {
            expected.value = i32_val;
            expected.parameters = {arr_val};
            const std::vector<ir::Root> roots{{0, arr_val}, {1, obj_val}, {2, arr_val}};
            return site.il_offset == 0x06u && site.source == 2 && site.destination == 2 &&
                   site.count == 1 && site.binding == expected && site.roots == roots &&
                   table.field(expected.symbol).definition == types::Definition{image, 0x0400160cu};
        }
        if (op != Service::ObjectTypeId) {
            return false;
        }
        expected.value = i32_val;
        expected.parameters = {obj_val};
        const std::vector<ir::Root> roots{{0, arr_val}, {1, obj_val}, {3, obj_val}};
        return site.il_offset == 0x0cu && site.source == 3 && site.destination == 3 &&
               site.count == 1 && site.binding == expected && site.roots == roots &&
               table.method(expected.symbol).definition == types::Definition{image, 0x0600811bu};
    }
    if (is_runtime_helpers_service(op) ||
        (op == Service::ObjectTypeId && source.definition.token == 0x06008109u)) {
        if (!site.switch_targets.empty()) return false;
        ir::ManagedBinding expected;
        expected.symbol = site.binding.symbol;
        expected.service = site.binding.service;
        if (matches_get_object_value_body(table, caller)) {
            const ir::ValueType obj_val{ir::Kind::Ref, source.parameters.front()};
            const std::vector<ir::Root> roots{{0, obj_val}, {1, obj_val}, {2, obj_val}};
            if (op == Service::ObjectTableView) {
                expected.value = obj_val;
                expected.parameters = {obj_val};
                return site.il_offset == 0x06u && site.source == 2 && site.destination == 2 &&
                       site.count == 1 && site.binding == expected && site.roots == roots &&
                       table.method(expected.symbol).definition == types::Definition{image, 0x0600811bu};
            }
            if (op != Service::ObjectIsValueType && op != Service::ObjectIsPrimitive) return false;
            if (site.result.kind != ir::Kind::I32 || !site.result.type ||
                table.type(site.result.type).element != 0x02u) {
                return false;
            }
            const Index il = op == Service::ObjectIsValueType ? 0x0du : 0x15u;
            const Index tok = op == Service::ObjectIsValueType ? 0x0600814cu : 0x0600814fu;
            expected.value = site.result;
            expected.parameters = {obj_val};
            return site.il_offset == il && site.source == 2 && site.destination == 2 &&
                   site.count == 1 && site.binding == expected && site.roots == roots &&
                   table.method(expected.symbol).definition == types::Definition{image, tok};
        }
        if (matches_runtime_helpers_equals_body(table, caller)) {
            const ir::ValueType obj_val{ir::Kind::Ref, source.parameters[0]};
            const ir::ValueType bool_val{ir::Kind::I32, source.result};
            if (op == Service::ObjectTypeId) {
                if (site.result.kind != ir::Kind::I32 || !site.result.type ||
                    table.type(site.result.type).element != 0x08u ||
                    table.method(expected.symbol).definition != types::Definition{image, 0x0600811bu}) {
                    return false;
                }
                expected.value = site.result;
                expected.parameters = {obj_val};
                if (site.il_offset == 0x0fu) {
                    return site.source == 3 && site.destination == 3 && site.count == 1 &&
                           site.binding == expected &&
                           site.roots == std::vector<ir::Root>{{0, obj_val}, {1, obj_val}, {3, obj_val}};
                }
                return site.il_offset == 0x21u && site.source == 4 && site.destination == 4 &&
                       site.count == 1 && site.binding == expected &&
                       site.roots == std::vector<ir::Root>{{0, obj_val}, {1, obj_val}, {4, obj_val}};
            }
            if (op == Service::TypeIdIsValueType) {
                if (site.binding.parameters.size() != 1 ||
                    site.binding.parameters.front().kind != ir::Kind::I32 ||
                    !site.binding.parameters.front().type ||
                    table.type(site.binding.parameters.front().type).element != 0x08u) {
                    return false;
                }
                expected.value = bool_val;
                expected.parameters = {site.binding.parameters.front()};
                return site.il_offset == 0x16u && site.source == 3 && site.destination == 3 &&
                       site.count == 1 && site.binding == expected &&
                       site.roots == std::vector<ir::Root>{{0, obj_val}, {1, obj_val}} &&
                       table.method(expected.symbol).definition == types::Definition{image, 0x0600814cu};
            }
            if (op != Service::RuntimeHelpersContentEquals) return false;
            expected.value = bool_val;
            expected.parameters = {obj_val, obj_val};
            return site.il_offset == 0x2cu && site.source == 3 && site.destination == 3 &&
                   site.count == 2 && site.binding == expected &&
                   site.roots == std::vector<ir::Root>{{0, obj_val}, {1, obj_val}, {3, obj_val}, {4, obj_val}} &&
                   table.method(expected.symbol).definition == types::Definition{image, 0x0600810au};
        }
        return false;
    }
    return false;
}

bool valid_array_element_cor_type_site(const types::InstantiationTable& table, types::MethodId caller,
                                       const ir::ManagedSite& site) {
    if ((site.op != ir::ManagedOp::CallVirt && site.op != ir::ManagedOp::Call) ||
        static_cast<Service>(site.binding.service) != Service::ArrayElementCorType ||
        !site.binding.symbol || site.count != 1 || site.source != site.destination ||
        !(site.result == site.binding.value) || !site.switch_targets.empty()) {
        return false;
    }
    const auto& source = table.method(caller);
    const auto& target = table.method(site.binding.symbol);
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || source.definition.image != *core || !scope.is_framework(*core) ||
        target.definition != types::Definition{*core, 0x0600026cu} ||
        !target.arguments.empty() || !target.parameters.empty()) {
        return false;
    }
    const auto& image = scope.image(*core);
    const auto& rows = image.tables();
    const auto caller_owner = image.method(source.definition.token).owner;
    const auto owner_name = rows.string(rows.column(caller_owner, 1));
    const auto owner_ns = rows.string(rows.column(caller_owner, 2));
    if (owner_ns != "System" || (owner_name != "Array" && owner_name != "Buffer")) {
        return false;
    }
    if (bcl::net10::classify_service_at(scope, source.definition, target.definition) !=
        Service::ArrayElementCorType) {
        return false;
    }
    const auto il = scope.image(*core).body(source.definition.token).il;
    const std::uint8_t opcode = site.op == ir::ManagedOp::CallVirt ? 0x6fu : 0x28u;
    if (site.il_offset >= il.size || il.size - site.il_offset < 5 || il.data[site.il_offset] != opcode ||
        operand(il.data + site.il_offset) != 0x0600026cu) {
        return false;
    }
    ir::ManagedBinding expected;
    expected.symbol = site.binding.symbol;
    expected.owner = {ir::Kind::Ref, target.owner};
    expected.value = {ir::Kind::I32, target.result};
    expected.receiver_type = site.binding.receiver_type;
    expected.service = static_cast<Index>(Service::ArrayElementCorType);
    if (!(site.binding == expected)) {
        return false;
    }
    if (site.op == ir::ManagedOp::Call) {
        if (site.binding.receiver_type != 0) return false;
    } else if (site.binding.receiver_type != 0 && site.binding.receiver_type != target.owner &&
               table.type(site.binding.receiver_type).element != 0x1du) {
        return false;
    }
    bool rooted = false;
    for (const auto& root : site.roots) {
        if (root.slot != site.source) continue;
        if (rooted || root.value.kind != ir::Kind::Ref) return false;
        rooted = true;
    }
    return rooted;
}

void verify_runtime_field(types::InstantiationTable& table, types::FieldId id) {
    const auto& field = table.field(id);
    // The sealed object has a managed identity. CoreCLR native fields have
    // no readable representation here, including RuntimeType.m_handle.
    if (field.definition.image == table.scope().core_library() && field.definition.token == 0x040017c1) {
        throw Failure{Error::Unsupported, "RuntimeAssembly identity requires a scoped QCall borrow"};
    }
    if (!(field.flags & 0x10) && field.definition.image == table.scope().core_library() &&
        field.owner == table.core_type("RuntimeType")) {
        throw Failure{Error::Unsupported, "RuntimeType native fields are unavailable"};
    }
}

void validate_type_token(const CallPlan& plan, types::MethodId caller, const ir::ManagedSite& site) {
    const auto found = plan.type_tokens.find({caller, site.il_offset});
    if (site.op != ir::ManagedOp::TypeToken || found == plan.type_tokens.end() || !plan.instances || site.count) {
        throw Failure{Error::Unsupported, "unverified type handle site"};
    }
    const ir::ValueType handle{ir::Kind::Value, found->second.handle};
    ir::ManagedBinding expected;
    expected.symbol = found->second.represented;
    expected.value = handle;
    if (!(site.result == handle) || !(site.binding == expected)) {
        throw Failure{Error::Unsupported, "unverified type handle site"};
    }
}

}  // namespace novaclr::prepare
