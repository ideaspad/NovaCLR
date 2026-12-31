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

bool is_type_name_service(Service op) noexcept {
    return op == Service::TypeHandleBorrow || op == Service::ConstructTypeName;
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
           op == Service::RuntimeTypeIsSubclassOf;
}

bool is_array_value_type_service(Service op) noexcept {
    return op == Service::ArrayElementTableView || op == Service::ArrayElementTypeId ||
           op == Service::ObjectTypeId;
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
        if (full_inst) {
            throw Failure{Error::Unsupported, "Assembly-qualified generic type name is unsupported"};
        }
        append_utf16(out, "[");
        for (std::size_t i = 0; i < type.arguments.size(); ++i) {
            if (i) append_utf16(out, ",");
            format_type_recursive(table, type.arguments[i], 1u, depth + 1, out);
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
        view.qcall_handle_ = {ir::Kind::Value, table.method(qcall_ctor).owner};
        view.string_handle_ = {ir::Kind::Value, table.method(str_ctor).owner};
        const ir::ValueType flags{ir::Kind::I32, flags_type};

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
        kind_ == Kind::IsEnum) {
        for (auto& site : method.sites) {
            const auto found = uses_.find(site.il_offset);
            if (found == uses_.end()) continue;
            const auto& use = found->second;
            auto expected_bind = use.binding;
            if (use.op == ir::ManagedOp::CallVirt) {
                expected_bind.receiver_type = runtime_type_.type;
            }
            if (site.op != use.op || !(site.result == use.binding.value) || !(site.binding == expected_bind)) {
                throw Failure{Error::Unsupported, "Invalid runtime type query lowering",
                              unknown_offset, site.il_offset};
            }
            if (site.binding.owner.kind != ir::Kind::Void) {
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
            op == Service::StringSlotBorrow) {
            const auto target = op == Service::StringSlotBorrow ? string_ref_ : handle_ref_;
            site.op = ir::ManagedOp::Call;
            site.result = target;
            site.binding.owner = {};
            site.binding.constructor = false;
            site.binding.value = target;
            site.binding.parameters = {target};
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
    const auto rt_off = layouts.field_offset(identity.runtime_type);
    const auto name_off = layouts.field_offset(identity.name);
    const auto str_off = layouts.field_offset(identity.to_string);
    const auto global_off = layouts.field_offset(identity.is_global);
    if (word != 8 || cache.target().align64_bytes != 8 || cache.alignment_bytes() != word ||
        rt_off + word > cache.size_bytes() || !contains(rt_off) ||
        name_off + word > cache.size_bytes() || !contains(name_off) ||
        str_off + word > cache.size_bytes() || !contains(str_off) ||
        rt_off == name_off || rt_off == str_off || name_off == str_off ||
        global_off >= cache.size_bytes() || contains(global_off)) {
        throw Failure{Error::Unsupported, "Unsupported authenticated RuntimeTypeCache layout"};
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
        const auto& base_info = table.type(base);
        if (!base_info.arguments.empty()) return false;
        const auto& scope = table.scope();
        const auto base_def = base_info.definition.token
            ? base_info.definition
            : (base_info.element == 0x0eu && scope.core_library()
                   ? scope.find_type(*scope.core_library(), "System", "String")
                   : types::Definition{});
        if (!base_def.token) return false;
        auto cur = table.type(sub).definition;
        for (unsigned depth = 0; depth < 64u && cur.token; ++depth) {
            const auto& tables = scope.image(cur.image).tables();
            const auto coded = tables.column(cur.token, 3);
            if (!coded) return false;
            if ((coded & 3u) >= 2u) {
                throw Failure{Error::Unsupported, "Open generic base subclass check is unsupported"};
            }
            const Index tag = (coded & 3u) ? 0x01000000u : 0x02000000u;
            cur = scope.type(cur.image, tag | (coded >> 2));
            if (cur == base_def) return true;
        }
        return false;
    }
    types::TypeId cur = sub;
    for (unsigned depth = 0; depth < 64u && cur; ++depth) {
        cur = (table.type(cur).element == 0x14u) ? table.core_type("Array") : table.base_type(cur);
        if (cur == base) return true;
    }
    return false;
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
    return is_cache_service(op) || is_type_name_service(op) || is_assembly_name_service(op) ||
           is_alloc_array_service(op) || is_exception_message_service(op) ||
           is_type_query_service(op) || is_array_value_type_service(op) ||
           op == Service::StringSlotBorrow;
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
    bool has_alloc = false, has_exc_msg = false, has_type_query = false, has_arr_val = false;
    bool has_string_slot = false;
    for (const auto& site : body.sites) {
        const auto operation = static_cast<Service>(site.binding.service);
        if (operation == Service::TypeReceiver || operation == Service::ResolveRuntimeType) {
            has_get_type = true;
        } else if (is_cache_service(operation)) {
            has_cache = true;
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
        } else if (is_array_value_type_service(operation)) {
            has_arr_val = true;
        } else if (operation == Service::StringSlotBorrow) {
            has_string_slot = true;
        }
    }
    const auto reject = [&](Index offset) {
        throw Failure{Error::Unsupported, "Invalid runtime type consumer chain", unknown_offset, offset,
                      method.definition.token, 0, method.definition.image};
    };
    const bool projected = has_get_type || has_cache || has_type_name || has_asm_name ||
                           has_alloc || has_exc_msg || has_type_query || has_arr_val ||
                           has_string_slot;
    if (!plan.instances || method.definition.image != plan.instances->scope().core_library()) {
        if (projected) reject(0);
        return;
    }
    const unsigned families = unsigned(has_get_type) + unsigned(has_cache) +
                              unsigned(has_type_name) + unsigned(has_asm_name) +
                              unsigned(has_alloc) + unsigned(has_exc_msg) +
                              unsigned(has_type_query) + unsigned(has_arr_val);
    if (families > 1u) {
        reject(0);
    }
    if (has_string_slot && (has_get_type || has_cache || has_alloc || has_type_query || has_arr_val ||
        (method.definition.token != 0x06000749u && method.definition.token != 0x060085d8u &&
         method.definition.token != 0x060005a4u))) {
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
        method.definition.token == 0x06000895u || method.definition.token == 0x060004cfu ||
        method.definition.token == 0x060004d1u || method.definition.token == 0x06000882u;
    if (has_type_query && !is_known_type_query) {
        reject(0);
    }
    const bool check_actual_enum = method.definition.token == 0x06000883u;
    const bool check_actual_iface = method.definition.token == 0x06000884u;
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
        native_bind.owner = handle_val;
        native_bind.value = handle_val;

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
        if (source.definition != method.definition || source.owner != method.owner ||
            !matches_is_actual_interface_body(table, method.id)) {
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
            table.method(is_iface).definition != types::Definition{image, 0x0600814bu} ||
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
        iface_query.service = static_cast<Index>(Service::RuntimeTypeIsInterface);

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
        (op == Service::StringSlotBorrow && source.definition.token == 0x06000749u)) {
        if (!matches_construct_name_body(table, caller)) return false;
        const ir::ValueType handle_val{ir::Kind::Value, source.owner};
        const ir::ValueType handle_ref{ir::Kind::ByRef, source.owner};
        const ir::ValueType str_val{ir::Kind::Ref, source.result};
        const ir::ValueType str_ref{ir::Kind::ByRef, source.result};
        const ir::ValueType flags{ir::Kind::I32, source.parameters.front()};
        ir::ManagedBinding expected;
        expected.symbol = site.binding.symbol;
        expected.service = site.binding.service;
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
    if (is_type_query_service(op)) {
        const bool is_actual_enum = matches_is_actual_enum_body(table, caller);
        const bool is_actual_iface = !is_actual_enum && matches_is_actual_interface_body(table, caller);
        const bool is_cor_elem = !is_actual_enum && !is_actual_iface && matches_cor_element_type_body(table, caller);
        const bool is_enum_cor = !is_actual_enum && !is_actual_iface && !is_cor_elem &&
                                 matches_enum_cor_element_body(table, caller);
        const bool is_enum_under = !is_actual_enum && !is_actual_iface && !is_cor_elem && !is_enum_cor &&
                                   matches_enum_underlying_type_body(table, caller);
        const bool is_enum = !is_actual_enum && !is_actual_iface && !is_cor_elem && !is_enum_cor &&
                             !is_enum_under && matches_is_enum_body(table, caller);
        if (!is_actual_enum && !is_actual_iface && !is_cor_elem && !is_enum_cor && !is_enum_under && !is_enum) {
            return false;
        }
        const types::TypeId rt_id = (is_enum_cor || is_enum_under) ? source.parameters.front() : source.owner;
        const ir::ValueType rt{ir::Kind::Ref, rt_id};
        const ir::ValueType rt_ref{ir::Kind::ByRef, rt_id};
        const Index slot = (is_actual_enum || is_enum || is_enum_under) ? 3u : 2u;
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
        ir::ManagedBinding expected;
        expected.symbol = site.binding.symbol;
        expected.service = site.binding.service;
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
            const Index il = is_enum ? 0x23u : is_enum_cor ? 0x09u : is_enum_under ? 0x0eu : 0x12u;
            expected.value = rt;
            expected.parameters = {rt_ref};
            return site.il_offset == il && site.source == slot && site.destination == slot &&
                   site.count == 1 && site.binding == expected && site.roots == with_extra({{slot, rt_ref}}) &&
                   table.method(expected.symbol).definition == types::Definition{image, 0x0600816eu};
        }
        if (!is_actual_enum && !is_actual_iface && !is_enum) return false;
        const ir::ValueType bool_val{ir::Kind::I32, source.result};
        if (op == Service::RuntimeTypeIsTypeDesc) {
            expected.value = bool_val;
            expected.parameters = {rt_ref};
            return site.il_offset == 0x09u && site.source == slot && site.destination == slot &&
                   site.count == 1 && site.binding == expected && site.roots == with_extra({{slot, rt_ref}}) &&
                   table.method(expected.symbol).definition == types::Definition{image, 0x0600816du};
        }
        if (op == Service::RuntimeTypeIsInterface) {
            if (!is_actual_iface) return false;
            expected.value = bool_val;
            expected.parameters = {rt};
            return site.il_offset == 0x17u && site.source == 2 && site.destination == 2 &&
                   site.count == 1 && site.binding == expected && site.roots == with_extra({{2, rt}}) &&
                   table.method(expected.symbol).definition == types::Definition{image, 0x0600814bu};
        }
        if (op == Service::RuntimeTypeIsSubclassOf) {
            if (!is_enum) return false;
            const auto& target_sub = table.method(expected.symbol);
            if (target_sub.definition != types::Definition{image, 0x06000b46u}) return false;
            const ir::ValueType type_val{ir::Kind::Ref, target_sub.owner};
            expected.value = bool_val;
            expected.parameters = {type_val, type_val};
            return site.il_offset == 0x1bu && site.source == 3 && site.destination == 3 &&
                   site.count == 2 && site.binding == expected &&
                   site.roots == with_extra({{3, rt}, {4, type_val}});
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
    if (is_array_value_type_service(op)) {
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
