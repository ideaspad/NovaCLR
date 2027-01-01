#include "span_return.h"

#include "type_query_internal.h"
#include "metadata/cli_signature.h"
#include "types/assignability.h"
#include "types/layout_table.h"

#include <algorithm>
#include <vector>

namespace novaclr::bcl::net10 {
namespace {

using types::InstantiationTable;
using types::TypeId;
using types::Definition;
constexpr std::uint32_t span = 0x020001c7;
constexpr std::uint32_t read_only = 0x020001c0;

// FrameworkInput verifies the entire file digest. Select the reviewed
// win-x64 10.0.14 metadata and IL together. Nothing here grants rights to
// a user type with a matching name, a forwarded reference or another build.
bool trusted(const types::BindingScope& scope, Definition member) {
    if (scope.core_library() != member.image || !scope.is_framework(member.image)) {
        return false;
    }
    constexpr std::uint8_t mvid[] = {
        0x16, 0x76, 0xf8, 0x47, 0x44, 0xcc, 0xdb, 0x40,
        0x91, 0xdb, 0xa3, 0x91, 0x40, 0x06, 0x00, 0x03
    };
    const auto& tables = scope.image(member.image).tables();
    const auto id = tables.guid(tables.column(1, 2));
    return id.size == sizeof(mvid) && std::equal(id.data, id.data + id.size, mvid);
}

bool span_cast_value_type(const InstantiationTable& table, TypeId id) {
    if (!id) {
        return false;
    }
    const auto& info = table.type(id);
    if (info.open_definition || !table.is_value_type(id) || types::is_byref_like(table, id) ||
        info.element == 0x01u || info.element == 0x0fu || info.element == 0x10u ||
        info.element == 0x16u || info.element == 0x1bu) {
        return false;
    }
    if (!info.element) {
        const auto& scope = table.scope();
        const auto core = scope.core_library();
        if (core && info.definition.image == *core && scope.is_framework(*core)) {
            if (info.definition == scope.find_type(*core, "System", "RuntimeArgumentHandle") ||
                info.definition == scope.find_type(*core, "System", "ArgIterator")) {
                return false;
            }
        }
    }
    return true;
}

constexpr std::uint8_t kCastSpanIl[113] = {
    0x28, 0x92, 0x00, 0x00, 0x2b, 0x2c, 0x0f, 0xd0, 0x2b, 0x00, 0x00, 0x1b, 0x28, 0x81, 0x0a, 0x00,
    0x06, 0x28, 0x48, 0x24, 0x00, 0x06, 0x28, 0x97, 0x11, 0x00, 0x2b, 0x2c, 0x0f, 0xd0, 0x32, 0x00,
    0x00, 0x1b, 0x28, 0x81, 0x0a, 0x00, 0x06, 0x28, 0x48, 0x24, 0x00, 0x06, 0xfe, 0x1c, 0x2b, 0x00,
    0x00, 0x1b, 0x0a, 0xfe, 0x1c, 0x32, 0x00, 0x00, 0x1b, 0x0b, 0x0f, 0x00, 0x28, 0x3f, 0x04, 0x00,
    0x0a, 0x0c, 0x06, 0x07, 0x33, 0x04, 0x08, 0x0d, 0x2b, 0x14, 0x06, 0x17, 0x33, 0x06, 0x08, 0x07,
    0x5c, 0x0d, 0x2b, 0x0a, 0x08, 0x6e, 0x06, 0x6e, 0x5a, 0x07, 0x6e, 0x5c, 0x84, 0x0d, 0x0f, 0x00,
    0x7b, 0x89, 0x07, 0x00, 0x0a, 0x28, 0x0c, 0x01, 0x00, 0x2b, 0x09, 0x73, 0x7a, 0x00, 0x00, 0x0a,
    0x2a
};

constexpr std::uint8_t kCastReadOnlyIl[112] = {
    0x28, 0x92, 0x00, 0x00, 0x2b, 0x2c, 0x0f, 0xd0, 0x2b, 0x00, 0x00, 0x1b, 0x28, 0x81, 0x0a, 0x00,
    0x06, 0x28, 0x48, 0x24, 0x00, 0x06, 0x28, 0x97, 0x11, 0x00, 0x2b, 0x2c, 0x0f, 0xd0, 0x32, 0x00,
    0x00, 0x1b, 0x28, 0x81, 0x0a, 0x00, 0x06, 0x28, 0x48, 0x24, 0x00, 0x06, 0xfe, 0x1c, 0x2b, 0x00,
    0x00, 0x1b, 0x0a, 0xfe, 0x1c, 0x32, 0x00, 0x00, 0x1b, 0x0b, 0x0f, 0x00, 0x28, 0x43, 0x04, 0x00,
    0x0a, 0x0c, 0x06, 0x07, 0x33, 0x04, 0x08, 0x0d, 0x2b, 0x14, 0x06, 0x17, 0x33, 0x06, 0x08, 0x07,
    0x5c, 0x0d, 0x2b, 0x0a, 0x08, 0x6e, 0x06, 0x6e, 0x5a, 0x07, 0x6e, 0x5c, 0x84, 0x0d, 0x02, 0x28,
    0x9f, 0x02, 0x00, 0x2b, 0x28, 0x0c, 0x01, 0x00, 0x2b, 0x09, 0x73, 0xda, 0x19, 0x00, 0x0a, 0x2a
};

bool span_cast_body(const InstantiationTable& table, types::MethodId caller, bool expect_readonly) {
    if (!caller) {
        return false;
    }
    const auto& method = table.method(caller);
    const auto def = method.definition;
    const auto& scope = table.scope();
    const std::uint32_t expected_token = expect_readonly ? 0x06007bb3u : 0x06007bb2u;
    if (def.token != expected_token || !trusted(scope, def) ||
        !(method.flags & 0x10u) || method.vararg ||
        method.arguments.size() != 2u || method.parameters.size() != 1u) {
        return false;
    }
    const auto from = method.arguments[0];
    const auto to = method.arguments[1];
    if (!span_cast_value_type(table, from) || !span_cast_value_type(table, to)) {
        return false;
    }
    const std::uint32_t span_tok = expect_readonly ? read_only : span;
    const auto& param_span = table.type(method.parameters[0]);
    const auto& res_span = table.type(method.result);
    if (param_span.definition != Definition{def.image, span_tok} ||
        param_span.arguments.size() != 1u || param_span.arguments[0] != from ||
        res_span.definition != Definition{def.image, span_tok} ||
        res_span.arguments.size() != 1u || res_span.arguments[0] != to) {
        return false;
    }
    const auto& image = scope.image(def.image);
    const auto info = image.method(def.token);
    if (!info.rva || info.name != "Cast" || info.flags != 0x96u || info.impl_flags != 0x100u ||
        info.owner != scope.find_type(def.image, "System.Runtime.InteropServices", "MemoryMarshal").token) {
        return false;
    }
    const auto body = image.body(def.token);
    if (body.has_eh || body.local_signature != 0x11000a10u) {
        return false;
    }
    constexpr std::uint8_t kLocals[6] = {0x07u, 0x04u, 0x09u, 0x09u, 0x09u, 0x08u};
    const auto& tables = image.tables();
    const auto lsig = tables.blob(tables.column(body.local_signature, 0));
    if (lsig.size != sizeof(kLocals) || !std::equal(kLocals, kLocals + sizeof(kLocals), lsig.data)) {
        return false;
    }
    const auto* expected_il = expect_readonly ? kCastReadOnlyIl : kCastSpanIl;
    const std::size_t expected_size = expect_readonly ? sizeof(kCastReadOnlyIl) : sizeof(kCastSpanIl);
    return body.il.size == expected_size &&
           std::equal(expected_il, expected_il + expected_size, body.il.data);
}

}  // namespace

bool read_only_span(const InstantiationTable& table, TypeId type) {
    if (!type) {
        return false;
    }
    const auto& value = table.type(type);
    return value.definition.token == read_only && value.arguments.size() == 1 &&
           trusted(table.scope(), value.definition);
}

bool indexed_span_return(InstantiationTable& table, types::MethodId caller) {
    const auto& method = table.method(caller);
    const auto def = method.definition;
    const auto& scope = table.scope();
    const bool immutable = method.read_only_index;
    if (def.token != (immutable ? 0x06001cd9u : 0x06001e79u) || !trusted(scope, def)) {
        return false;
    }
    const auto& owner = table.type(method.owner);
    const auto& image = scope.image(def.image);
    const auto info = image.method(def.token);
    if (owner.definition != Definition{def.image, immutable ? read_only : span} ||
        owner.arguments.size() != 1 || !method.arguments.empty() ||
        method.parameters.size() != 1 || method.parameters.front() != table.primitive(8) ||
        method.result != table.byref(owner.arguments.front()) ||
        info.name != "get_Item" || info.flags != 0x886 || info.impl_flags != 0x100) {
        return false;
    }
    // The IL verifier checks the complete instruction and branch shape.
    // Resolve its four operands in this substitution, including Add<T>.
    const auto body = image.body(def.token);
    if (body.has_eh || body.local_signature || body.il.size != 28) {
        return false;
    }
    const auto operand = [&](std::uint32_t offset) { return query_detail::operand(body.il.data + offset); };
    const auto length_id = table.bind_field(caller, operand(2));
    const auto fail_id = table.bind_method(caller, operand(9));
    const auto reference_id = table.bind_field(caller, operand(15));
    const auto add_id = table.bind_method(caller, operand(22));
    const auto& length = table.field(length_id);
    const auto& fail = table.method(fail_id);
    const auto& reference = table.field(reference_id);
    const auto& add = table.method(add_id);
    return length.owner == method.owner && length.value == table.primitive(8) &&
           reference.owner == method.owner && reference.value == method.result &&
           fail.definition == Definition{def.image, 0x06002449} &&
           add.arguments == owner.arguments && add.result == method.result &&
           add.parameters.size() == 2 && add.parameters[0] == method.result &&
           add.parameters[1] == table.primitive(0x18) &&
           query_detail::has_projection(scope, add.definition, Service::AddNativeInt);
}

bool span_covariance_site(const InstantiationTable& table, types::MethodId caller,
                          const ir::ManagedBinding& binding, std::uint32_t offset) {
    using ir::Kind;
    using ir::ValueType;
    const auto& method = table.method(caller);
    const auto def = method.definition;
    if (offset != 7 || def.token != 0x06001ce2 || !trusted(table.scope(), def) ||
        !binding.symbol || binding.owner.kind != Kind::Void || binding.parameters.size() != 1 ||
        method.parameters.size() != 1 || method.arguments.size() != 1 || method.owner != method.result ||
        !read_only_span(table, method.result) || !read_only_span(table, method.parameters[0])) {
        return false;
    }
    const auto& target = table.method(binding.symbol);
    const auto source = method.arguments.front();
    const auto dest = table.type(method.result).arguments.front();
    return table.type(method.parameters.front()).arguments == method.arguments &&
           target.arguments.size() == 2 && target.arguments[0] == source && target.arguments[1] == dest &&
           binding.parameters.front() == ValueType{Kind::ByRef, source} &&
           binding.value == ValueType{Kind::ByRef, dest} &&
           query_detail::has_projection(table.scope(), target.definition, Service::ReinterpretByRef);
}

SpanReturnKind borrowed_span_return_kind(InstantiationTable& table, types::MethodId caller) {
    const auto& method = table.method(caller);
    const auto source = method.definition;
    const auto& scope = table.scope();
    if (!trusted(scope, source)) {
        return SpanReturnKind::None;
    }
    const auto& result = table.type(method.result);
    const auto& owner = table.type(method.owner);
    if (result.definition.image != source.image || result.arguments.size() != 1 ||
        (result.definition.token != span && result.definition.token != read_only) ||
        owner.definition.image != source.image) {
        return SpanReturnKind::None;
    }
    const auto& image = scope.image(source.image);
    const auto declaration = image.method(source.token);
    if (declaration.owner != owner.definition.token || !declaration.rva) {
        return SpanReturnKind::None;
    }
    const auto body = image.body(source.token);
    if (source.token == 0x0600194a) {
        // MemoryExtensions.AsSpan<T>(T[], int). The null branch returns a
        // default Span<T> local by value; the non-null branch checks array
        // covariance and start bounds, then offsets GetArrayDataReference<T>
        // via Unsafe.Add<T> directly into Span<T>::.ctor(ref T, int).
        constexpr std::uint8_t il[] = {
            0x02, 0x2d, 0x12, 0x03, 0x2c, 0x05, 0x28, 0x4a, 0x24, 0x00, 0x06,
            0x12, 0x00, 0xfe, 0x15, 0x36, 0x00, 0x00, 0x1b, 0x06, 0x2a,
            0xd0, 0x2b, 0x00, 0x00, 0x1b, 0x28, 0x81, 0x0a, 0x00, 0x06,
            0x28, 0xcc, 0x0a, 0x00, 0x06, 0x2d, 0x1c,
            0x02, 0x6f, 0xeb, 0x06, 0x00, 0x06, 0xd0, 0x35, 0x00, 0x00, 0x1b,
            0x28, 0x81, 0x0a, 0x00, 0x06, 0x28, 0x36, 0x0b, 0x00, 0x06,
            0x2c, 0x05, 0x28, 0x47, 0x24, 0x00, 0x06,
            0x03, 0x02, 0x8e, 0x69, 0x36, 0x05, 0x28, 0x4a, 0x24, 0x00, 0x06,
            0x02, 0x28, 0x30, 0x00, 0x00, 0x2b, 0x03, 0xe0, 0x28, 0x4a, 0x00, 0x00, 0x2b,
            0x02, 0x8e, 0x69, 0x03, 0x59, 0x73, 0x70, 0x00, 0x00, 0x0a, 0x2a
        };
        if (body.has_eh || !body.local_signature || body.il.size != sizeof(il) ||
            !std::equal(body.il.data, body.il.data + body.il.size, il)) {
            return SpanReturnKind::None;
        }
        const auto element = result.arguments.front();
        const auto array = table.szarray(element);
        const auto byref = table.byref(element);
        const auto i32 = table.primitive(8);
        const auto locals = table.locals(caller);
        const auto data_id = table.bind_method(caller, 0x2b000030);
        const auto add_id = table.bind_method(caller, 0x2b00004a);
        const auto ctor_id = table.bind_method(caller, 0x0a000070);
        const auto& method_ref = table.method(caller);
        const auto& result_ref = table.type(method_ref.result);
        const auto& data = table.method(data_id);
        const auto& add = table.method(add_id);
        const auto& ctor = table.method(ctor_id);
        const bool ok = (method_ref.flags & 0x10) && method_ref.arguments == result_ref.arguments &&
               method_ref.parameters.size() == 2 && method_ref.parameters[0] == array &&
               method_ref.parameters[1] == i32 && result_ref.definition.token == span &&
               locals.size() == 1 && locals[0] == method_ref.result &&
               data.arguments == method_ref.arguments && data.parameters.size() == 1 &&
               data.parameters[0] == array && data.result == byref &&
               query_detail::has_projection(scope, data.definition, Service::ArrayData) &&
               add.arguments == method_ref.arguments && add.parameters.size() == 2 &&
               add.parameters[0] == byref && add.parameters[1] == table.primitive(0x18) &&
               add.result == byref &&
               query_detail::has_projection(scope, add.definition, Service::AddNativeInt) &&
               ctor.owner == method_ref.result && ctor.parameters.size() == 2 &&
               ctor.parameters[0] == byref && ctor.parameters[1] == i32;
        return ok ? SpanReturnKind::FromObject : SpanReturnKind::None;
    }
    if (source.token == 0x0600194d) {
        // MemoryExtensions.AsSpan(string). The null branch returns a
        // zero-initialized local by value, never its address. The other
        // branch passes String.GetRawStringData() and Length to the
        // ReadOnlySpan<char> constructor. Verify both origins together.
        constexpr std::uint8_t il[] = {
            0x02, 0x2d, 0x0a, 0x12, 0x00, 0xfe, 0x15, 0x0b, 0x00, 0x00, 0x1b, 0x06, 0x2a,
            0x02, 0x6f, 0xbf, 0x09, 0x00, 0x06, 0x02, 0x6f, 0xe2, 0x09, 0x00, 0x06,
            0x73, 0xf5, 0x01, 0x00, 0x0a, 0x2a
        };
        if (body.has_eh || !body.local_signature || body.il.size != sizeof(il) ||
            !std::equal(body.il.data, body.il.data + body.il.size, il)) {
            return SpanReturnKind::None;
        }
        const auto text = table.core_type("String");
        const auto character = table.primitive(3);
        const auto data_id = table.bind_method(caller, 0x060009bf);
        const auto length_id = table.bind_method(caller, 0x060009e2);
        const auto ctor_id = table.bind_method(caller, 0x0a0001f5);
        const auto char_ref = table.byref(character);
        const auto i32_t = table.primitive(8);
        const auto locals = table.locals(caller);
        const auto& method_ref = table.method(caller);
        const auto& result_ref = table.type(method_ref.result);
        const auto& data = table.method(data_id);
        const auto& length = table.method(length_id);
        const auto& ctor = table.method(ctor_id);
        const bool ok = (method_ref.flags & 0x10) && method_ref.arguments.empty() && method_ref.parameters.size() == 1 &&
               method_ref.parameters[0] == text && result_ref.definition.token == read_only &&
               result_ref.arguments.front() == character && locals.size() == 1 && locals[0] == method_ref.result &&
               data.owner == text && data.parameters.empty() && data.result == char_ref &&
               length.owner == text && length.parameters.empty() && length.result == i32_t &&
               ctor.owner == method_ref.result && ctor.parameters.size() == 2 &&
               ctor.parameters[0] == data.result && ctor.parameters[1] == length.result;
        return ok ? SpanReturnKind::FromReadonlyObject : SpanReturnKind::None;
    }
    if (source.token == 0x060002ed) {
        // Array.UnsafeArrayAsSpan<T>(Array, int, int): authenticated CoreLib
        // fixed-width primitive span view derived strictly from arg 0 (Array).
        constexpr std::uint8_t il[] = {
            0x02, 0x28, 0xaa, 0x7b, 0x00, 0x06, 0x28, 0x88, 0x00, 0x00, 0x2b,
            0x02, 0x6f, 0x68, 0x02, 0x00, 0x06, 0x73, 0x70, 0x00, 0x00, 0x0a,
            0x0a, 0x12, 0x00, 0x03, 0x04, 0x28, 0x7e, 0x00, 0x00, 0x0a, 0x2a
        };
        if (body.has_eh || !body.local_signature || body.il.size != sizeof(il) ||
            !std::equal(body.il.data, body.il.data + body.il.size, il)) {
            return SpanReturnKind::None;
        }
        const auto elem = result.arguments.front();
        const auto& et = table.type(elem);
        const bool fixed_prim = !et.open_definition && et.arguments.empty() &&
            ((et.element >= 0x02 && et.element <= 0x0d) || et.element == 0x18 || et.element == 0x19) &&
            table.primitive(et.element) == elem;
        if (!fixed_prim) return SpanReturnKind::None;
        const auto arr_t = table.core_type("Array");
        const auto byte_t = table.primitive(5);
        const auto byte_ref = table.byref(byte_t);
        const auto elem_ref = table.byref(elem);
        const auto i32_t = table.primitive(8);
        const auto locals = table.locals(caller);
        const auto data_id = table.bind_method(caller, 0x06007baa);
        const auto cast_id = table.bind_method(caller, 0x2b000088);
        const auto len_id = table.bind_method(caller, 0x06000268);
        const auto ctor_id = table.bind_method(caller, 0x0a000070);
        const auto slice_id = table.bind_method(caller, 0x0a00007e);
        const auto& method_ref = table.method(caller);
        const auto& result_ref = table.type(method_ref.result);
        const auto& data = table.method(data_id);
        const auto& cast = table.method(cast_id);
        const auto& len = table.method(len_id);
        const auto& ctor = table.method(ctor_id);
        const auto& slice = table.method(slice_id);
        const bool ok = (method_ref.flags & 0x10) && method_ref.owner == arr_t &&
               method_ref.arguments == result_ref.arguments && result_ref.definition.token == span &&
               method_ref.parameters.size() == 3 && method_ref.parameters[0] == arr_t &&
               method_ref.parameters[1] == i32_t && method_ref.parameters[2] == i32_t &&
               locals.size() == 1 && locals[0] == method_ref.result &&
               data.parameters.size() == 1 && data.parameters[0] == arr_t && data.result == byte_ref &&
               matches_array_projection(scope, data.definition, Service::ArrayPayload) &&
               cast.arguments.size() == 2 && cast.arguments[0] == byte_t && cast.arguments[1] == elem &&
               cast.parameters.size() == 1 && cast.parameters[0] == byte_ref && cast.result == elem_ref &&
               query_detail::has_projection(scope, cast.definition, Service::ReinterpretByRef) &&
               len.owner == arr_t && len.parameters.empty() && len.result == i32_t &&
               ctor.owner == method_ref.result && ctor.parameters.size() == 2 &&
               ctor.parameters[0] == elem_ref && ctor.parameters[1] == i32_t &&
               slice.owner == method_ref.result && slice.result == method_ref.result &&
               slice.parameters.size() == 2 && slice.parameters[0] == i32_t && slice.parameters[1] == i32_t;
        return ok ? SpanReturnKind::FromObject : SpanReturnKind::None;
    }
    if (source.token == 0x06007bb3u) {
        // MemoryMarshal.Cast<TFrom, TTo>(ReadOnlySpan<TFrom>): reinterprets an
        // unmanaged value-type ReadOnlySpan<TFrom> as ReadOnlySpan<TTo> via
        // GetReference<TFrom> + Service::ReadonlyBytes (forcing .read_only()).
        if (!span_cast_body(table, caller, true)) {
            return SpanReturnKind::None;
        }
        const auto from = method.arguments[0];
        const auto to = method.arguments[1];
        const auto from_ref = table.byref(from);
        const auto to_ref = table.byref(to);
        const auto u32_t = table.primitive(9);
        const auto i32_t = table.primitive(8);
        const auto locals = table.locals(caller);
        const auto contains_from_id = table.bind_method(caller, 0x2b000092u);
        const auto contains_to_id = table.bind_method(caller, 0x2b001197u);
        const auto length_id = table.bind_method(caller, 0x0a000443u);
        const auto get_ref_id = table.bind_method(caller, 0x2b00029fu);
        const auto cast_id = table.bind_method(caller, 0x2b00010cu);
        const auto ctor_id = table.bind_method(caller, 0x0a0019dau);
        const auto& method_ref = table.method(caller);
        const auto& contains_from = table.method(contains_from_id);
        const auto& contains_to = table.method(contains_to_id);
        const auto& length = table.method(length_id);
        const auto& get_ref = table.method(get_ref_id);
        const auto& cast = table.method(cast_id);
        const auto& ctor = table.method(ctor_id);
        const bool ok = locals.size() == 4u && locals[0] == u32_t && locals[1] == u32_t &&
               locals[2] == u32_t && locals[3] == i32_t &&
               contains_from.arguments.size() == 1u && contains_from.arguments[0] == from &&
               contains_from.parameters.empty() && table.type(contains_from.result).element == 2u &&
               query_detail::has_projection(scope, contains_from.definition, Service::ContainsReferences) &&
               contains_to.arguments.size() == 1u && contains_to.arguments[0] == to &&
               contains_to.parameters.empty() && table.type(contains_to.result).element == 2u &&
               query_detail::has_projection(scope, contains_to.definition, Service::ContainsReferences) &&
               length.owner == method_ref.parameters[0] && length.definition.token == 0x06001cdau &&
               length.result == i32_t && length.parameters.empty() &&
               get_ref.definition == Definition{source.image, 0x06007bafu} &&
               get_ref.arguments.size() == 1u && get_ref.arguments[0] == from &&
               get_ref.parameters.size() == 1u && get_ref.parameters[0] == method_ref.parameters[0] &&
               get_ref.result == from_ref &&
               cast.arguments.size() == 2u && cast.arguments[0] == from && cast.arguments[1] == to &&
               cast.parameters.size() == 1u && cast.parameters[0] == from_ref && cast.result == to_ref &&
               query_detail::has_projection(scope, cast.definition, Service::ReinterpretByRef) &&
               ctor.owner == method_ref.result && ctor.definition.token == 0x06001cd8u &&
               ctor.parameters.size() == 2u && ctor.parameters[0] == to_ref && ctor.parameters[1] == i32_t;
        return ok ? SpanReturnKind::FromEmbedded : SpanReturnKind::None;
    }
    if (body.has_eh || body.local_signature) {
        return SpanReturnKind::None;
    }

    // These MethodDefs designate immutable, individually reviewed IL bodies.
    // Any newly supported build must re-establish the origin of the returned
    // field on every path. Normal IL verification and execution still apply.
    const auto element = result.arguments.front();
    const bool is_static = (method.flags & 0x10) != 0;
    switch (source.token) {
    case 0x06007bac: {  // MemoryMarshal.AsBytes<T>(ReadOnlySpan<T>)
        // Reinterprets a closed fixed-width integral primitive ReadOnlySpan<T>
        // as ReadOnlySpan<byte> via GetReference<T> + Service::ReadonlyBytes.
        if (!is_static || result.definition.token != read_only || table.type(element).element != 5 ||
            method.arguments.size() != 1 || method.parameters.size() != 1 ||
            !read_only_span(table, method.parameters[0]) ||
            table.type(method.parameters[0]).arguments != method.arguments) {
            return SpanReturnKind::None;
        }
        const auto input_elem = method.arguments.front();
        const auto code = table.type(input_elem).element;
        if (code < 0x02 || code > 0x0b || table.type(input_elem).open_definition ||
            !table.type(input_elem).arguments.empty()) {
            return SpanReturnKind::None;
        }
        constexpr std::uint8_t il[] = {
            0x28, 0x92, 0x00, 0x00, 0x2b, 0x2c, 0x0f, 0xd0, 0x2b, 0x00, 0x00, 0x1b, 0x28, 0x81, 0x0a, 0x00,
            0x06, 0x28, 0x48, 0x24, 0x00, 0x06, 0x02, 0x28, 0x9f, 0x02, 0x00, 0x2b, 0x28, 0x55, 0x00, 0x00,
            0x2b, 0x0f, 0x00, 0x28, 0x43, 0x04, 0x00, 0x0a, 0xfe, 0x1c, 0x2b, 0x00, 0x00, 0x1b, 0xd8, 0x73,
            0xd5, 0x19, 0x00, 0x0a, 0x2a
        };
        if (body.il.size != sizeof(il) || !std::equal(il, il + sizeof(il), body.il.data)) {
            return SpanReturnKind::None;
        }
        const auto contains_id = table.bind_method(caller, 0x2b000092);
        const auto get_ref_id = table.bind_method(caller, 0x2b00029f);
        const auto cast_id = table.bind_method(caller, 0x2b000055);
        const auto length_id = table.bind_method(caller, 0x0a000443);
        const auto ctor_id = table.bind_method(caller, 0x0a0019d5);
        const auto input_ref = table.byref(input_elem);
        const auto byte_ref = table.byref(element);
        const auto i32_t = table.primitive(8);
        const auto& method_ref = table.method(caller);
        const auto& contains_refs = table.method(contains_id);
        const auto& get_ref = table.method(get_ref_id);
        const auto& cast = table.method(cast_id);
        const auto& length = table.method(length_id);
        const auto& ctor = table.method(ctor_id);
        const bool ok = contains_refs.arguments == method_ref.arguments && contains_refs.parameters.empty() &&
               table.type(contains_refs.result).element == 2 &&
               query_detail::has_projection(scope, contains_refs.definition, Service::ContainsReferences) &&
               get_ref.definition == Definition{source.image, 0x06007baf} &&
               get_ref.arguments == method_ref.arguments && get_ref.parameters.size() == 1 &&
               get_ref.parameters[0] == method_ref.parameters[0] && get_ref.result == input_ref &&
               cast.arguments.size() == 2 && cast.arguments[0] == input_elem && cast.arguments[1] == element &&
               cast.parameters.size() == 1 && cast.parameters[0] == input_ref && cast.result == byte_ref &&
               query_detail::has_projection(scope, cast.definition, Service::ReinterpretByRef) &&
               length.owner == method_ref.parameters[0] && length.definition.token == 0x06001cda &&
               length.result == i32_t && length.parameters.empty() &&
               ctor.owner == method_ref.result && ctor.definition.token == 0x06001cd8 &&
               ctor.parameters.size() == 2 && ctor.parameters[0] == byte_ref &&
               ctor.parameters[1] == length.result;
        return ok ? SpanReturnKind::FromEmbedded : SpanReturnKind::None;
    }
    case 0x06001ce2: {  // ReadOnlySpan<T>.CastUp<TDerived>(ReadOnlySpan<TDerived>)
        // A covariant reference may be read, never stored through the wider
        // view. The original constructor receives only the input's borrow
        // and length. Do not infer this from the generic constraint alone.
        if (!is_static || method.owner != method.result || result.definition.token != read_only ||
            method.arguments.size() != 1 || method.parameters.size() != 1 ||
            !read_only_span(table, method.parameters[0]) ||
            table.type(method.parameters[0]).arguments != method.arguments) {
            return SpanReturnKind::None;
        }
        const auto derived = method.arguments.front();
        if (table.is_value_type(derived) || table.is_value_type(element) ||
            !types::compatible(table, derived, element)) {
            return SpanReturnKind::None;
        }
        constexpr std::uint8_t il[] = {
            0x0f, 0, 0x7b, 0x88, 7, 0, 0x0a, 0x28, 0xb6, 4, 0, 0x2b, 0x0f, 0,
            0x28, 0x43, 4, 0, 0x0a, 0x73, 0x19, 8, 0, 0x0a, 0x2a
        };
        if (body.has_eh || body.local_signature || body.il.size != sizeof(il) ||
            !std::equal(il, il + sizeof(il), body.il.data)) {
            return SpanReturnKind::None;
        }
        const auto field_id = table.bind_field(caller, 0x0a000788);
        const auto length_id = table.bind_method(caller, 0x0a000443);
        const auto ctor_id = table.bind_method(caller, 0x0a000819);
        const auto derived_ref = table.byref(derived);
        const auto elem_ref = table.byref(element);
        const auto i32_t = table.primitive(8);
        const auto& method_ref = table.method(caller);
        const auto& field = table.field(field_id);
        const auto& length = table.method(length_id);
        const auto& ctor = table.method(ctor_id);
        const bool ok = field.owner == method_ref.parameters.front() && field.value == derived_ref &&
               length.owner == field.owner && length.definition.token == 0x06001cda &&
               length.result == i32_t && length.parameters.empty() &&
               ctor.owner == method_ref.result && ctor.definition.token == 0x06001cd8 &&
               ctor.parameters.size() == 2 && ctor.parameters[0] == elem_ref &&
               ctor.parameters[1] == length.result;
        return ok ? SpanReturnKind::FromEmbedded : SpanReturnKind::None;
    }
    case 0x0600a585:  // InlineArrayAsReadOnlySpan<TBuffer, TElement>
    case 0x0600a586:  // InlineArrayAsSpan<TBuffer, TElement>
    case 0x06007bb4:  // MemoryMarshal.CreateSpan<T>
    case 0x06007bb5: {  // MemoryMarshal.CreateReadOnlySpan<T>
        // Both wrappers use only the incoming ref, via AsRef and/or As.
        // Its actual bounds and permissions survive reinterpretation. In
        // particular the length argument cannot expand the VM's window.
        const bool buffer = source.token == 0x0600a585 || source.token == 0x0600a586;
        const bool immutable = source.token == 0x0600a585 || source.token == 0x06007bb5;
        const bool ok = is_static && method.arguments.size() == (buffer ? 2u : 1u) &&
               method.arguments.back() == element && method.parameters.size() == 2 &&
               method.parameters[0] == table.byref(method.arguments.front()) &&
               method.parameters[1] == table.primitive(8) &&
               result.definition.token == (immutable ? read_only : span);
        if (!ok) return SpanReturnKind::None;
        return immutable ? SpanReturnKind::FromReadonlyArgument : SpanReturnKind::FromArgument;
    }
    case 0x060019d6: {  // MemoryExtensions.AsSpan<T>(T[])
        const bool ok = is_static && method.arguments == result.arguments &&
               method.parameters.size() == 1 && method.parameters[0] == table.szarray(element) &&
               result.definition.token == span;
        return ok ? SpanReturnKind::FromObject : SpanReturnKind::None;
    }
    }
    if (!method.arguments.empty()) {
        return SpanReturnKind::None;
    }
    switch (source.token) {
    case 0x06001e7f:  // Span<T>.op_Implicit(T[])
    case 0x06001cdf: {  // ReadOnlySpan<T>.op_Implicit(T[])
        // ldarg.0, newobj .ctor(T[]), ret. Null produces a default span.
        const bool ok = is_static && method.parameters.size() == 1 &&
               method.parameters[0] == table.szarray(element) && method.owner == method.result;
        if (!ok) return SpanReturnKind::None;
        return source.token == 0x06001cdf ? SpanReturnKind::FromReadonlyObject : SpanReturnKind::FromObject;
    }
    case 0x06001e89: {  // Span<T> -> ReadOnlySpan<T>
        // The temporary argument address feeds ldfld _reference. Only that
        // field's value and _length reach the returned constructor.
        const bool ok = is_static && method.parameters.size() == 1 && method.parameters[0] == method.owner &&
               owner.definition.token == span && owner.arguments == result.arguments &&
               result.definition.token == read_only;
        return ok ? SpanReturnKind::FromEmbedded : SpanReturnKind::None;
    }
    case 0x06001e8b:  // Span<T>.Slice(int)
    case 0x06001e8c:  // Span<T>.Slice(int, int)
    case 0x06001ce9:  // ReadOnlySpan<T>.Slice(int)
    case 0x06001cea: {  // ReadOnlySpan<T>.Slice(int, int)
        // Only Unsafe.Add(ref this._reference, start) contributes a borrow.
        const bool ok = !is_static && method.result == method.owner &&
               method.parameters.size() == ((source.token & 1) ? 1u : 2u) &&
               std::all_of(method.parameters.begin(), method.parameters.end(),
                           [&](TypeId type) { return type == table.primitive(8); });
        return ok ? SpanReturnKind::FromInstance : SpanReturnKind::None;
    }
    case 0x060082ba: {  // DefaultInterpolatedStringHandler.get_Text
        // this._chars.Slice(0, this._pos), then the conversion above.
        const bool ok = !is_static && owner.arguments.empty() && method.parameters.empty() &&
               result.definition.token == read_only && element == table.primitive(3);
        return ok ? SpanReturnKind::FromInstance : SpanReturnKind::None;
    }
    default:
        return SpanReturnKind::None;
    }
}

bool borrowed_span_return(InstantiationTable& table, types::MethodId caller) {
    return borrowed_span_return_kind(table, caller) != SpanReturnKind::None;
}

bool span_cast_caller(const InstantiationTable& table, types::MethodId caller, bool read_only_flag) {
    return span_cast_body(table, caller, read_only_flag);
}

bool span_cast_site(const InstantiationTable& table, types::MethodId caller,
                    const ir::ManagedBinding& binding, std::uint32_t offset) {
    using ir::Kind;
    using ir::ValueType;
    const bool is_ro = span_cast_body(table, caller, true);
    const bool is_rw = !is_ro && span_cast_body(table, caller, false);
    const auto expected_svc = static_cast<std::uint32_t>(
        is_ro ? Service::ReadonlyBytes : Service::ReinterpretByRef);
    if ((!is_ro && !is_rw) || offset != (is_ro ? 0x64u : 0x65u) ||
        (binding.service != 0u && binding.service != expected_svc) ||
        !binding.symbol || !(binding.owner == ValueType{}) ||
        binding.constrained_type || binding.receiver_type ||
        binding.constructor || binding.delegate || binding.function ||
        binding.string_length != UINT32_MAX || binding.writes_last_argument ||
        binding.writes_receiver || binding.numeric != ir::Numeric::None ||
        binding.unaligned || binding.readonly_element ||
        binding.transfer != ir::CallTransfer::Normal || binding.vararg_start != UINT32_MAX ||
        binding.returns_typed_reference || binding.argument_frame || binding.nonzero_result ||
        binding.host_callback || binding.readonly_field || binding.readonly_receiver ||
        binding.parameters.size() != 1u) {
        return false;
    }
    const auto& method = table.method(caller);
    const auto from = method.arguments[0];
    const auto to = method.arguments[1];
    const auto& target = table.method(binding.symbol);
    return target.arguments.size() == 2u && target.arguments[0] == from && target.arguments[1] == to &&
           target.parameters.size() == 1u &&
           binding.parameters[0] == ValueType{Kind::ByRef, from, false} &&
           binding.value == ValueType{Kind::ByRef, to, false} &&
           query_detail::has_projection(table.scope(), target.definition, Service::ReinterpretByRef);
}

bool has_byref_like_attribute(const types::BindingScope& scope, Definition def) {
    const auto core = scope.core_library();
    if (!core || !def.token) {
        return false;
    }
    const auto byref_attr = scope.find_type(*core, "System.Runtime.CompilerServices",
                                            "IsByRefLikeAttribute");
    if (!byref_attr.token) {
        return false;
    }
    const auto& image = scope.image(def.image);
    const auto& tables = image.tables();
    const auto rows = tables.rows(12);
    if (!rows) {
        return false;
    }
    const auto parent = ((def.token & 0x00ffffffu) << 5) | 3u;
    std::uint32_t lo = 1;
    std::uint32_t hi = rows + 1;
    while (lo < hi) {
        const auto mid = lo + (hi - lo) / 2;
        if (tables.column(0x0c000000u | mid, 0) < parent) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    for (auto row = lo; row <= rows; ++row) {
        const auto token = 0x0c000000u | row;
        if (tables.column(token, 0) != parent) break;
        const auto coded = tables.column(token, 1);
        const auto tag = coded & 7u;
        Definition owner{};
        if (tag == 2) {
            const auto ctor = 0x06000000u | (coded >> 3);
            if ((coded >> 3) && (coded >> 3) <= tables.rows(6)) {
                owner = {def.image, image.method(ctor).owner};
            }
        } else if (tag == 3) {
            const auto ctor = 0x0a000000u | (coded >> 3);
            if ((coded >> 3) && (coded >> 3) <= tables.rows(10) &&
                (tables.column(ctor, 0) & 7u) <= 1u) {
                const auto resolved = scope.method(def.image, ctor);
                if (resolved.token) {
                    owner = {resolved.image, scope.image(resolved.image).method(resolved.token).owner};
                }
            }
        }
        if (owner == byref_attr) {
            return true;
        }
    }
    return false;
}

bool is_fixed_primitive_element(std::uint8_t element) noexcept {
    return (element >= 0x02u && element <= 0x0du) || element == 0x18u || element == 0x19u;
}

// Pure-const recursive structural check on nominal value-type declarations
// (no interning, callable from publication-time validators). Rejects AutoLayout
// structs (including nested Auto fields and [InlineArray] wrappers), generic
// structs (including Nullable<T> and nested Nullable<byte>), ByRefLike structs,
// and any reference/pointer/fnptr/typedref field.
bool span_cast_def_valid(const types::BindingScope& scope, Definition def,
                         std::vector<Definition>& stack_seen, std::uint32_t depth) {
    const auto core = scope.core_library();
    if (!core || !def.token || (def.token >> 24) != 2u || depth > 32u) {
        return false;
    }
    if (def.image == *core && scope.is_framework(*core)) {
        if (def == scope.find_type(*core, "System", "RuntimeArgumentHandle") ||
            def == scope.find_type(*core, "System", "ArgIterator") ||
            def == scope.find_type(*core, "System", "Nullable`1")) {
            return false;
        }
    }
    const auto& image = scope.image(def.image);
    const auto& tables = image.tables();
    const auto rid = def.token & 0x00ffffffu;
    if (!rid || rid > tables.rows(2)) {
        return false;
    }
    const auto flags = tables.column(def.token, 0);
    if ((flags & 0x20u) != 0u) {
        return false;
    }
    const auto ext_coded = tables.column(def.token, 3);
    const auto ext_tag = ext_coded & 3u;
    const auto ext_rid = ext_coded >> 2;
    if (!ext_rid || ext_tag > 1u) {
        return false;
    }
    const auto ext_tok = ((ext_tag == 0u) ? 0x02000000u : 0x01000000u) | ext_rid;
    const auto base_def = scope.type(def.image, ext_tok);
    const auto vt_def = scope.find_type(*core, "System", "ValueType");
    const auto enum_def = scope.find_type(*core, "System", "Enum");
    const bool is_enum = base_def == enum_def;
    if (!is_enum && base_def != vt_def) {
        return false;
    }
    if (has_byref_like_attribute(scope, def)) {
        return false;
    }
    const auto layout_bits = flags & 0x18u;
    if (is_enum) {
        if (layout_bits != 0x00u) return false;
    } else if (layout_bits != 0x08u && layout_bits != 0x10u) {
        return false;
    }
    if (std::find(stack_seen.begin(), stack_seen.end(), def) != stack_seen.end()) {
        return false;
    }
    stack_seen.push_back(def);
    const auto first = tables.column(def.token, 4);
    const auto end = rid == tables.rows(2) ? tables.rows(4) + 1 : tables.column(def.token + 1, 4);
    std::uint32_t instance_fields = 0;
    bool ok = true;
    for (auto row = first; row < end; ++row) {
        const auto ftok = 0x04000000u | row;
        const auto fflags = tables.column(ftok, 0);
        if (fflags & 0x10u) continue;  // static
        ++instance_fields;
        const auto parsed = metadata::parse_signature(tables.blob(tables.column(ftok, 2)),
                                                      metadata::SignatureKind::Field);
        const auto& ft = parsed.return_type;
        if (is_enum) {
            if (instance_fields != 1u || ft.element < 0x04u || ft.element > 0x0bu) {
                ok = false;
                break;
            }
            continue;
        }
        if (is_fixed_primitive_element(ft.element)) {
            continue;
        }
        if (ft.element == 0x11u && ft.token != 0u && ft.children.empty()) {
            const auto field_def = scope.type(def.image, ft.token);
            if (!span_cast_def_valid(scope, field_def, stack_seen, depth + 1u)) {
                ok = false;
                break;
            }
            continue;
        }
        ok = false;
        break;
    }
    stack_seen.pop_back();
    return ok && instance_fields > 0u && (!is_enum || instance_fields == 1u);
}

bool span_cast_decl_valid(const InstantiationTable& table, TypeId id) {
    if (!span_cast_value_type(table, id)) {
        return false;
    }
    const auto& info = table.type(id);
    if (info.element != 0u) {
        return info.arguments.empty() && is_fixed_primitive_element(info.element);
    }
    if (!info.arguments.empty() || !info.definition.token) {
        return false;
    }
    std::vector<Definition> seen;
    return span_cast_def_valid(table.scope(), info.definition, seen, 0u);
}

bool valid_span_cast_layouts(InstantiationTable& table, types::LayoutTable& layouts,
                             TypeId from, TypeId to) {
    if (!layouts.belongs_to(table) || !span_cast_decl_valid(table, from) ||
        !span_cast_decl_valid(table, to)) {
        return false;
    }
    std::vector<TypeId> stack_seen;
    const auto check_elem = [&](auto&& self, TypeId id, std::uint32_t depth) -> bool {
        if (depth > 32u || !span_cast_value_type(table, id) || layouts.nullable(id).has_value()) {
            return false;
        }
        const auto& info = table.type(id);
        if (!info.element && !info.arguments.empty()) {
            return false;
        }
        const auto& stack = layouts.stack(id);
        const auto& storage = layouts.storage(id);
        if (!storage.reference_offsets().empty() || storage.contains_functions() ||
            !stack.borrow_offsets.empty() || storage.size_bytes() == 0u ||
            storage.size_bytes() != stack.layout.size_bytes() ||
            !storage.fully_covered() || storage.rule() == types::LayoutRule::Auto) {
            return false;
        }
        if (info.element != 0u) {
            return true;
        }
        if (std::find(stack_seen.begin(), stack_seen.end(), id) != stack_seen.end()) {
            return false;
        }
        stack_seen.push_back(id);
        const auto fields = table.instance_fields(id);
        bool ok = true;
        for (const auto fid : fields) {
            if (!self(self, table.field(fid).value, depth + 1u)) {
                ok = false;
                break;
            }
        }
        stack_seen.pop_back();
        return ok;
    };
    return check_elem(check_elem, from, 0u) && check_elem(check_elem, to, 0u);
}

bool valid_span_cast_site(const InstantiationTable& table, types::MethodId caller,
                          const ir::ManagedSite& site, const ir::CheckedMethod* checked) {
    const bool is_ro = span_cast_body(table, caller, true);
    const bool is_rw = !is_ro && span_cast_body(table, caller, false);
    if (!is_ro && !is_rw) {
        return false;
    }
    const auto& method = table.method(caller);
    if (!span_cast_decl_valid(table, method.arguments[0]) ||
        !span_cast_decl_valid(table, method.arguments[1])) {
        return false;
    }
    const auto expected_svc = static_cast<std::uint32_t>(
        is_ro ? Service::ReadonlyBytes : Service::ReinterpretByRef);
    if (site.op != ir::ManagedOp::Call || site.count != 1u || site.source != site.destination ||
        !(site.result == site.binding.value) || site.binding.service != expected_svc ||
        !span_cast_site(table, caller, site.binding, site.il_offset)) {
        return false;
    }
    bool rooted = false;
    for (const auto& root : site.roots) {
        if (root.slot == site.source) {
            if (rooted || !(root.value == site.binding.parameters[0])) {
                return false;
            }
            rooted = true;
        }
    }
    if (!rooted) {
        return false;
    }
    if (!checked) {
        return true;
    }
    std::uint32_t matches = 0;
    std::uint32_t pos = 0;
    for (std::uint32_t i = 0; i < checked->instructions.size(); ++i) {
        const auto& ins = checked->instructions[i];
        if (ins.op != ir::Op::Managed || ins.il_offset != site.il_offset) continue;
        if (ins.y >= checked->sites.size()) return false;
        const auto& s = checked->sites[ins.y];
        if (s.il_offset == ins.il_offset && s.source == ins.x && s.count == ins.z &&
            s.op == site.op && s.binding == site.binding && s.source == site.source &&
            s.destination == site.destination && s.count == site.count && s.result == site.result) {
            ++matches;
            pos = i;
        } else {
            return false;
        }
    }
    if (matches != 1u) {
        return false;
    }
    if (is_ro) {
        if (pos == 0u || !query_detail::single_block(*checked, pos - 1u, 2u)) {
            return false;
        }
        const auto* prev = query_detail::site_at(*checked, pos - 1u);
        const auto core = table.scope().core_library();
        if (!prev || !core || prev->op != ir::ManagedOp::Call || prev->binding.service ||
            prev->count != 1u || prev->source != prev->destination ||
            prev->destination != site.source || prev->il_offset + 5u != site.il_offset ||
            !(prev->result == site.binding.parameters[0]) ||
            !prev->binding.symbol ||
            table.method(prev->binding.symbol).definition != Definition{*core, 0x06007bafu}) {
            return false;
        }
    }
    return true;
}

void validate_read_only_indices(const types::InstantiationTable& table, const ir::CheckedMethod& method) {
    using ir::ManagedOp;
    for (std::uint32_t i = 0; i < method.instructions.size(); ++i) {
        const auto call = query_detail::site_at(method, i);
        if (!call || call->op != ManagedOp::Call || call->binding.service ||
            !table.method(call->binding.symbol).read_only_index ||
            !read_only_span(table, table.method(call->binding.symbol).owner)) continue;
        // A verified read-only pinned char indexer (e.g. fixed (char* p = ros))
        // carries readonly_byref=true into an immediately following same-block
        // store into a declared readonly_byref local.
        if (call->result.readonly_byref && call->binding.value.readonly_byref &&
            call->result.kind == ir::Kind::ByRef && call->result.type &&
            table.type(call->result.type).element == 3u) {
            const auto store = i + 1 < method.instructions.size() && query_detail::single_block(method, i, 2)
                ? query_detail::site_at(method, i + 1) : nullptr;
            const auto first_local = method.argument_count;
            if (store && store->op == ManagedOp::Copy && !store->binding.service &&
                store->count == 1 && store->source == call->destination &&
                store->destination >= first_local &&
                store->destination - first_local < method.locals.size() &&
                method.locals[store->destination - first_local] ==
                    ir::ValueType{ir::Kind::ByRef, call->result.type, true}) {
                continue;
            }
        }
        // Reject byref stores, duplication, locals, joins and side exits before
        // the projected address can reach the executable graph. Returning a
        // verified readonly byref directly from a readonly-byref method (such
        // as ReadOnlySpan<T>.Enumerator.Current) preserves mutability control.
        const auto read = i + 1 < method.instructions.size() && query_detail::single_block(method, i, 2)
            ? query_detail::site_at(method, i + 1) : nullptr;
        if (read && read->op == ManagedOp::Return && read->count == 1 &&
            read->source == call->destination &&
            call->result.readonly_byref && call->binding.value.readonly_byref) {
            continue;
        }
        if (!read || read->op != ManagedOp::LoadIndirect || read->source != call->destination ||
            read->count != 1 || read->binding.value.type != call->result.type) {
            throw Failure{Error::Unsupported, "Readonly indexer requires an immediate load",
                          unknown_offset, call->il_offset};
        }
    }
}

}  // namespace novaclr::bcl::net10
