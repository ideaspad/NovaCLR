#include "span_return.h"

#include "type_query_internal.h"
#include "types/assignability.h"

#include <algorithm>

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
        // Reject byref stores, duplication, locals, returns, joins and side
        // exits before the projected address can reach the executable graph.
        const auto read = i + 1 < method.instructions.size() && query_detail::single_block(method, i, 2)
            ? query_detail::site_at(method, i + 1) : nullptr;
        if (!read || read->op != ManagedOp::LoadIndirect || read->source != call->destination ||
            read->count != 1 || read->binding.value.type != call->result.type) {
            throw Failure{Error::Unsupported, "Readonly indexer requires an immediate load",
                          unknown_offset, call->il_offset};
        }
    }
}

}  // namespace novaclr::bcl::net10
