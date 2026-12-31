#include "array_assignment.h"

#include "service_catalog.h"
#include "base/floating.h"
#include "il/decode.h"
#include "types/assignability.h"
#include "types/layout_table.h"
#include "vm/managed_access.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"
#include "vm/object_ops.h"

#include <algorithm>
#include <cstring>
#include <initializer_list>

namespace novaclr::bcl::net10 {
namespace {

using Id = std::uint32_t;
using ir::Kind;
using ir::ValueType;
using ir::ManagedOp;
using ir::Fact;
using ir::FactKind;
using Table = types::InstantiationTable;

constexpr Id assignment = static_cast<Id>(Service::ArrayAssignmentQuery);
constexpr Id primitive_assignment = static_cast<Id>(Service::ArrayPrimitiveAssignmentQuery);
constexpr Id get_value_query = static_cast<Id>(Service::ArrayGetValueQuery);
constexpr Id box_array_element = static_cast<Id>(Service::BoxArrayElement);
constexpr Id classify = 0x06000265u;
constexpr Id internal_get_value = 0x06000266u;
constexpr Id internal_set_value = 0x06000267u;
constexpr Id unbox_each = 0x06000282u;
constexpr Id box_each = 0x06000283u;
constexpr Id cast_each = 0x06000284u;
constexpr Id widen_each = 0x06000285u;

void require(bool valid, Id offset = unknown_offset) {
    if (!valid) {
        throw Failure{Error::Unsupported, "Unproven array assignment projection", unknown_offset, offset};
    }
}

bool caller_role(const types::BindingScope& scope, types::Definition def, Id role) {
    if (def.token != role || def.image != scope.core_library() || !scope.is_framework(def.image)) {
        return false;
    }
    const auto m = scope.image(def.image).method(def.token);
    const auto signature = [&](std::initializer_list<std::uint8_t> bytes) {
        return m.signature.size == bytes.size() && std::equal(bytes.begin(), bytes.end(), m.signature.data);
    };
    if (m.owner != scope.find_type(def.image, "System", "Array").token || m.impl_flags) {
        return false;
    }
    if (role == internal_get_value) {
        return m.flags == 0x83u && m.name == "InternalGetValue" &&
               signature({0x20, 0x01, 0x1c, 0x18});
    }
    if (role == internal_set_value) {
        return m.flags == 0x81u && m.name == "InternalSetValue" &&
               signature({0x20, 0x02, 0x01, 0x1c, 0x18});
    }
    if (m.flags != 0x91u) {
        return false;
    }
    if (role == classify) {
        return m.name == "CanAssignArrayType" &&
               signature({0, 2, 0x11, 0x81, 0xd8, 0x12, 0x81, 0xd0, 0x12, 0x81, 0xd0});
    }
    const auto copy_sig = signature({0, 5, 1, 0x12, 0x81, 0xd0, 8, 0x12, 0x81, 0xd0, 8, 8});
    if (!copy_sig) {
        return false;
    }
    switch (role) {
    case unbox_each: return m.name == "CopyImplUnBoxEachElement";
    case box_each:   return m.name == "CopyImplBoxEachElement";
    case cast_each:  return m.name == "CopyImplCastCheckEachElement";
    case widen_each: return m.name == "CopyImplPrimitiveWiden";
    default:         return false;
    }
}

Id exact(Fact fact) {
    // Both consumers read an element descriptor before returning. A
    // possible null can only fault and cannot invalidate a return fact.
    return fact.kind == FactKind::Array || fact.kind == FactKind::NonNull ||
           fact.kind == FactKind::MaybeArray ? fact.element_type : 0;
}

bool reference(const Table& table, Id id) {
    if (!id) {
        return false;
    }
    const auto& t = table.type(id);
    return t.element == 0x1du || (t.definition.token && !table.is_value_type(id));
}

bool is_type_desc_element(const Table& table, Id id) {
    if (!id) {
        return false;
    }
    const auto code = table.type(id).element;
    return code == 0x0fu || code == 0x1bu;
}

Id nullable_underlying(const Table& table, Id id) {
    if (!id) {
        return 0;
    }
    const auto& t = table.type(id);
    const auto core = table.scope().core_library();
    if (core && !t.element && !t.open_definition && t.arguments.size() == 1u &&
        t.definition == table.scope().find_type(*core, "System", "Nullable`1")) {
        return t.arguments.front();
    }
    return 0;
}

std::uint8_t primitive_cor_element_const(const Table& table, Id id) {
    if (!id) {
        return 0;
    }
    const auto& t = table.type(id);
    if (t.open_definition) {
        return 0;
    }
    if (t.element) {
        if (!t.arguments.empty()) {
            return 0;
        }
        const auto code = t.element;
        return ((code >= 0x02u && code <= 0x0du) || code == 0x18u || code == 0x19u) ? code : 0u;
    }
    if (!t.definition.token || !table.is_value_type(id)) {
        return 0;
    }
    return types::enum_underlying_element(table, id);
}

bool is_primitive_element(const Table& table, Id id) {
    return primitive_cor_element_const(table, id) != 0u;
}

bool is_true_primitive(const Table& table, Id id) {
    if (!id) {
        return false;
    }
    const auto& t = table.type(id);
    if (t.open_definition || !t.arguments.empty()) {
        return false;
    }
    const auto code = t.element;
    return (code >= 0x02u && code <= 0x0du) || code == 0x18u || code == 0x19u;
}

bool value_type_metadata_scan(Table& table, Id id, bool& has_ref, bool& has_fn_or_ptr, Id depth = 0u) {
    if (!id || depth > 32u) {
        return false;
    }
    const auto& t = table.type(id);
    if (t.open_definition) {
        return false;
    }
    if (t.element == 0x0fu || t.element == 0x1bu) {
        has_fn_or_ptr = true;
        return true;
    }
    if (t.element == 0x01u || t.element == 0x10u || t.element == 0x16u) {
        return false;
    }
    if (t.element == 0x1du || t.element == 0x0eu || t.element == 0x1cu) {
        has_ref = true;
        return true;
    }
    if (t.element != 0u) {
        return true;
    }
    if (!table.is_value_type(id)) {
        has_ref = true;
        return true;
    }
    if (types::is_byref_like(table, id)) {
        return false;
    }
    for (const auto fid : table.instance_fields(id)) {
        if (!value_type_metadata_scan(table, table.field(fid).value, has_ref, has_fn_or_ptr, depth + 1u)) {
            return false;
        }
    }
    return true;
}

Id exact_nonnull_object_type(Table& table, Fact fact) {
    if ((fact.kind == FactKind::NonNull || fact.kind == FactKind::Fresh) && fact.object_type) {
        return fact.object_type;
    }
    if (fact.kind == FactKind::StringLiteral || fact.kind == FactKind::NonEmptyString) {
        return table.primitive(0x0eu);
    }
    if (fact.kind == FactKind::Array && fact.element_type) {
        return table.szarray(fact.element_type);
    }
    return 0;
}

bool is_interface(const Table& table, Id id) {
    const auto def = table.type(id).definition;
    return def.token && (table.scope().image(def.image).tables().column(def.token, 0) & 0x20u);
}

std::uint8_t normalized_integral_cor(std::uint8_t cor) noexcept {
    const std::uint32_t bit = (0x02000aa0u >> (cor & 31u)) & 1u;
    return static_cast<std::uint8_t>((cor - bit) & 0xffu);
}

bool can_primitive_widen(std::uint8_t from_cor, std::uint8_t to_cor) noexcept {
    static constexpr std::uint16_t kWidenMask[14] = {
        0x0000u, 0x0000u, 0x0004u, 0x3F88u, 0x3550u, 0x3FE8u, 0x3540u,
        0x3F88u, 0x3500u, 0x3E00u, 0x3400u, 0x3800u, 0x3000u, 0x2000u
    };
    if (from_cor >= 14u) {
        return from_cor == to_cor;
    }
    if (to_cor >= 16u) {
        return false;
    }
    return (kWidenMask[from_cor] & (1u << to_cor)) != 0u;
}

std::uint32_t primitive_cor_size(std::uint8_t cor) noexcept {
    switch (cor) {
    case 0x04u: case 0x05u: return 1u;
    case 0x03u: case 0x06u: case 0x07u: return 2u;
    case 0x08u: case 0x09u: case 0x0cu: return 4u;
    case 0x0au: case 0x0bu: case 0x0du: return 8u;
    default: return 0u;
    }
}

std::uint8_t reduced_class(const Table& table, Fact fact) {
    if (fact.kind == FactKind::MaybeReducedArray) {
        switch (fact.bits) {
        case 0x04u: case 0x06u: case 0x08u: case 0x0au: case 0x18u:
            return static_cast<std::uint8_t>(fact.bits);
        default:
            return 0;
        }
    }
    if (const auto elem = exact(fact)) {
        return reduced_integral_element(table, elem);
    }
    return 0;
}

enum class Query {
    View, Element, Same, TypeDesc, CanCast, TableView, Value, Primitive,
    ElementKind, Interface, CastTarget, Check, ReferenceView, Box,
    IsNullable, ContainsGc, UnboxNullable, BoxedRawData, PrimitiveWiden,
    GcFieldBytes, FieldBytes, ZeroWindowView, ObjectTypeHandle,
    IsInstanceOfAny, TruePrimitive, CanPrimitiveWiden
};

// The digest of FrameworkInput authenticates the full body, including the
// exact use of each private local. Check the declarations separately. No
// other CoreLib version or user assembly can acquire these projections.
std::optional<Query> try_query(const Table& table, Id id) {
    if (!id) return std::nullopt;
    const auto& scope = table.scope();
    const auto& target = table.method(id);
    const auto def = target.definition;
    if (def.image != scope.core_library() || !scope.is_framework(def.image)) {
        return std::nullopt;
    }
    const auto m = scope.image(def.image).method(def.token);
    const auto check = [&](Query kind, std::string_view ns, std::string_view type, std::string_view name,
                           Id flags, Id impl,
                           std::initializer_list<std::uint8_t> bytes) -> std::optional<Query> {
        if (m.owner == scope.find_type(def.image, ns, type).token && m.name == name &&
            m.flags == flags && m.impl_flags == impl && m.signature.size == bytes.size() &&
            std::equal(bytes.begin(), bytes.end(), m.signature.data)) {
            return kind;
        }
        return std::nullopt;
    };
    constexpr std::string_view kSys = "System";
    constexpr std::string_view kCs = "System.Runtime.CompilerServices";
    constexpr std::string_view kRefl = "System.Reflection";
    switch (def.token) {
    case 0x0600811bu:
        if (!matches_array_projection(scope, def, Service::ArrayTypeView)) return std::nullopt;
        return Query::View;
    case 0x06008157u:
        return check(Query::Element, kCs, "MethodTable", "GetArrayElementTypeHandle", 0x86u, 0x100u,
                     {0x20, 0, 0x11, 0x9c, 0x4c});
    case 0x06008171u:
        return check(Query::Same, kCs, "TypeHandle", "AreSameType", 0x96u, 0u,
                     {0, 2, 2, 0x11, 0x9c, 0x4c, 0x11, 0x9c, 0x4c});
    case 0x0600816du:
        return check(Query::TypeDesc, kCs, "TypeHandle", "get_IsTypeDesc", 0x886u, 0x100u, {0x20, 0, 2});
    case 0x06008173u:
        return check(Query::CanCast, kCs, "TypeHandle", "CanCastTo", 0x86u, 0x100u,
                     {0x20, 1, 2, 0x11, 0x9c, 0x4c});
    case 0x0600816eu:
        return check(Query::TableView, kCs, "TypeHandle", "AsMethodTable", 0x86u, 0x100u,
                     {0x20, 0, 0x0f, 0x11, 0x9c, 0x34});
    case 0x0600814cu:
        return check(Query::Value, kCs, "MethodTable", "get_IsValueType", 0x886u, 0u, {0x20, 0, 2});
    case 0x0600814fu:
        return check(Query::Primitive, kCs, "MethodTable", "get_IsPrimitive", 0x886u, 0u, {0x20, 0, 2});
    case 0x06008159u:
        return check(Query::ElementKind, kCs, "MethodTable", "GetPrimitiveCorElementType", 0x86u, 0x1000u,
                     {0x20, 0, 0x11, 0xa0, 0x80});
    case 0x0600814bu:
        return check(Query::Interface, kCs, "MethodTable", "get_IsInterface", 0x886u, 0u, {0x20, 0, 2});
    case 0x0600026du:
        return check(Query::CastTarget, kSys, "Array", "get_ElementMethodTable", 0x881u, 0u,
                     {0x20, 0, 0x0f, 0x11, 0x9c, 0x34});
    case 0x06008096u:
        return check(Query::Check, kCs, "CastHelpers", "ChkCastAny", 0x93u, 0u, {0, 2, 0x1c, 0x0f, 1, 0x1c});
    case 0x0600811au:
        return check(Query::Box, kCs, "RuntimeHelpers", "Box", 0x93u, 0u,
                     {0x00, 0x02, 0x1c, 0x0f, 0x11, 0x9c, 0x34, 0x10, 0x05});
    case 0x0600814du:
        return check(Query::IsNullable, kCs, "MethodTable", "get_IsNullable", 0x886u, 0x100u, {0x20, 0, 2});
    case 0x06008143u:
        return check(Query::ContainsGc, kCs, "MethodTable", "get_ContainsGCPointers", 0x886u, 0u, {0x20, 0, 2});
    case 0x060080a9u:
        return check(Query::UnboxNullable, kCs, "CastHelpers", "Unbox_Nullable", 0x93u, 0u,
                     {0x00, 0x03, 0x01, 0x10, 0x05, 0x0f, 0x11, 0x9c, 0x34, 0x1c});
    case 0x06008114u:
        return check(Query::BoxedRawData, kCs, "RuntimeHelpers", "GetRawData", 0x93u, 0u,
                     {0x00, 0x01, 0x10, 0x05, 0x1c});
    case 0x060088aau:
        return check(Query::PrimitiveWiden, kRefl, "InvokeUtils", "PrimitiveWiden", 0x96u, 0x100u,
                     {0x00, 0x04, 0x01, 0x10, 0x05, 0x10, 0x05, 0x11, 0xa0, 0x80, 0x11, 0xa0, 0x80});
    case 0x0600815du:
        return check(Query::GcFieldBytes, kCs, "MethodTable", "GetNumInstanceFieldBytesIfContainsGCPointers",
                     0x86u, 0x100u, {0x20, 0x00, 0x09});
    case 0x06008158u:
        return check(Query::FieldBytes, kCs, "MethodTable", "GetNumInstanceFieldBytes",
                     0x86u, 0x1000u, {0x20, 0x00, 0x09});
    case 0x06008170u:
        if (target.arguments.size() == 1u && table.type(target.arguments[0]).element == 0x1cu) {
            return check(Query::ObjectTypeHandle, kCs, "TypeHandle", "TypeHandleOf",
                         0x96u, 0x100u, {0x10, 0x01, 0x00, 0x11, 0x9c, 0x4c});
        }
        return std::nullopt;
    case 0x06008092u:
        return check(Query::IsInstanceOfAny, kCs, "CastHelpers", "IsInstanceOfAny",
                     0x93u, 0u, {0x00, 0x02, 0x1c, 0x0f, 0x01, 0x1c});
    case 0x06008150u:
        return check(Query::TruePrimitive, kCs, "MethodTable", "get_IsTruePrimitive",
                     0x886u, 0u, {0x20, 0x00, 0x02});
    case 0x0600812eu:
        return check(Query::CanPrimitiveWiden, kCs, "RuntimeHelpers", "CanPrimitiveWiden",
                     0x93u, 0x100u, {0x00, 0x02, 0x02, 0x11, 0xa0, 0x80, 0x11, 0xa0, 0x80});
    default:
        if (target.arguments.size() == 2u &&
            table.type(target.arguments[0]).element == 5u &&
            table.type(target.arguments[1]).element == 0x1cu &&
            classify_service(scope, def, {Service::ReinterpretByRef}) == Service::ReinterpretByRef) {
            return Query::ReferenceView;
        }
        if (target.arguments.size() == 2u &&
            table.type(target.arguments[0]).element == 5u &&
            table.type(target.arguments[1]).element == 0x18u &&
            classify_service(scope, def, {Service::ReinterpretByRef}) == Service::ReinterpretByRef) {
            return Query::ZeroWindowView;
        }
        return std::nullopt;
    }
}

Query query(const Table& table, Id id) {
    const auto q = try_query(table, id);
    require(q.has_value());
    return *q;
}

Id any_sz_array_element(vm::ManagedHeap& heap, gc::ObjectRef array) {
    if (!array.address) {
        throw vm::ObjectFault{vm::FaultKind::NullReference};
    }
    auto& table = heap.instances();
    const auto& type = table.type(heap.type_id(array));
    require(heap.heap().type(array).shape == gc::HeapShape::Array &&
            type.element == 0x1du && type.arguments.size() == 1u && !type.open_definition);
    return type.arguments.front();
}

Id array_element(vm::ManagedHeap& heap, gc::ObjectRef array) {
    const auto elem = any_sz_array_element(heap, array);
    require(reference(heap.instances(), elem));
    return elem;
}

Id any_array_element(vm::ManagedHeap& heap, gc::ObjectRef array) {
    const auto elem = any_sz_array_element(heap, array);
    require(!is_type_desc_element(heap.instances(), elem));
    return elem;
}

Id primitive_array_element(vm::ManagedHeap& heap, gc::ObjectRef array) {
    const auto elem = any_array_element(heap, array);
    require(reduced_integral_element(heap.instances(), elem) != 0u &&
            heap.heap().layout(array).reference_offsets().empty());
    return elem;
}

bool is_normalized_integral_helper(const Table& table, types::MethodId symbol) {
    if (!symbol) return false;
    const auto& target = table.method(symbol);
    if (target.parameters.size() != 1u || !target.arguments.empty()) return false;
    const auto& scope = table.scope();
    const auto def = target.definition;
    if (def.image != scope.core_library() || !scope.is_framework(def.image)) return false;
    const auto& image = scope.image(def.image);
    const auto m = image.method(def.token);
    if (!m.rva || m.owner != scope.find_type(def.image, "System", "Array").token ||
        m.flags != 0x91u || m.impl_flags) return false;
    const auto body = image.body(def.token);
    if (body.has_eh || body.il.size != 18u) return false;
    const auto code = il::decode(body.il);
    using il::Code;
    bool ok = code.size() == 13u &&
              code[0].code == Code::LdcI4 && code[0].operand == 0x02000aa0u &&
              code[1].code == Code::Ldarg && code[1].operand == 0u &&
              code[2].code == Code::LdcI4 && code[2].operand == 31u &&
              code[3].code == Code::And && code[4].code == Code::Shr &&
              code[5].code == Code::LdcI4 && code[5].operand == 1u &&
              code[6].code == Code::And &&
              code[7].code == Code::Stloc && code[7].operand == 0u &&
              code[8].code == Code::Ldarg && code[8].operand == 0u &&
              code[9].code == Code::Ldloc && code[9].operand == 0u &&
              code[10].code == Code::Sub && code[11].code == Code::ConvU1 &&
              code[12].code == Code::Ret;
    for (std::size_t i = 0; ok && i < code.size(); ++i) {
        ok = code[i].prefixes.empty();
    }
    return ok;
}

std::uint64_t widen_primitive_bits(std::uint64_t raw, std::uint8_t src_cor, std::uint8_t dst_cor) {
#if defined(_M_X64) || defined(__x86_64__)
    const floating::FloatingEnvironment fp_env;
#endif
    const auto f32_bits = [](float f) noexcept -> std::uint64_t {
        std::uint32_t u = 0;
        std::memcpy(&u, &f, sizeof(u));
        return u;
    };
    const auto f64_bits = [](double d) noexcept -> std::uint64_t {
        std::uint64_t u = 0;
        std::memcpy(&u, &d, sizeof(u));
        return u;
    };
    switch (src_cor) {
    case 0x05u: {  // byte (U1)
        const auto v = static_cast<std::uint8_t>(raw);
        switch (dst_cor) {
        case 0x03u: case 0x06u: case 0x07u:
        case 0x08u: case 0x09u: case 0x0au: case 0x0bu:
            return static_cast<std::uint64_t>(v);
        case 0x0cu: return f32_bits(static_cast<float>(v));
        case 0x0du: return f64_bits(static_cast<double>(v));
        default: break;
        }
        break;
    }
    case 0x04u: {  // sbyte (I1)
        const auto v = static_cast<std::int8_t>(static_cast<std::uint8_t>(raw));
        switch (dst_cor) {
        case 0x06u: return static_cast<std::uint16_t>(static_cast<std::int16_t>(v));
        case 0x08u: return static_cast<std::uint32_t>(static_cast<std::int32_t>(v));
        case 0x0au: return static_cast<std::uint64_t>(static_cast<std::int64_t>(v));
        case 0x0cu: return f32_bits(static_cast<float>(v));
        case 0x0du: return f64_bits(static_cast<double>(v));
        default: break;
        }
        break;
    }
    case 0x03u: case 0x07u: {  // char (Char) / ushort (U2)
        const auto v = static_cast<std::uint16_t>(raw);
        switch (dst_cor) {
        case 0x03u: case 0x07u:
        case 0x08u: case 0x09u: case 0x0au: case 0x0bu:
            return static_cast<std::uint64_t>(v);
        case 0x0cu: return f32_bits(static_cast<float>(v));
        case 0x0du: return f64_bits(static_cast<double>(v));
        default: break;
        }
        break;
    }
    case 0x06u: {  // short (I2)
        const auto v = static_cast<std::int16_t>(static_cast<std::uint16_t>(raw));
        switch (dst_cor) {
        case 0x08u: return static_cast<std::uint32_t>(static_cast<std::int32_t>(v));
        case 0x0au: return static_cast<std::uint64_t>(static_cast<std::int64_t>(v));
        case 0x0cu: return f32_bits(static_cast<float>(v));
        case 0x0du: return f64_bits(static_cast<double>(v));
        default: break;
        }
        break;
    }
    case 0x09u: {  // uint (U4)
        const auto v = static_cast<std::uint32_t>(raw);
        switch (dst_cor) {
        case 0x0au: case 0x0bu: return static_cast<std::uint64_t>(v);
        case 0x0cu: return f32_bits(static_cast<float>(v));
        case 0x0du: return f64_bits(static_cast<double>(v));
        default: break;
        }
        break;
    }
    case 0x08u: {  // int (I4)
        const auto v = static_cast<std::int32_t>(static_cast<std::uint32_t>(raw));
        switch (dst_cor) {
        case 0x0au: return static_cast<std::uint64_t>(static_cast<std::int64_t>(v));
        case 0x0cu: return f32_bits(static_cast<float>(v));
        case 0x0du: return f64_bits(static_cast<double>(v));
        default: break;
        }
        break;
    }
    case 0x0bu: {  // ulong (U8)
        switch (dst_cor) {
        case 0x0cu: return f32_bits(static_cast<float>(raw));
        case 0x0du: return f64_bits(static_cast<double>(raw));
        default: break;
        }
        break;
    }
    case 0x0au: {  // long (I8)
        const auto v = static_cast<std::int64_t>(raw);
        switch (dst_cor) {
        case 0x0cu: return f32_bits(static_cast<float>(v));
        case 0x0du: return f64_bits(static_cast<double>(v));
        default: break;
        }
        break;
    }
    case 0x0cu: {  // float (R4)
        if (dst_cor == 0x0du) {
            const auto u32 = static_cast<std::uint32_t>(raw);
            float f = 0.0f;
            std::memcpy(&f, &u32, sizeof(f));
            return f64_bits(static_cast<double>(f));
        }
        break;
    }
    default:
        break;
    }
    throw Failure{Error::Unsupported, "Unsupported primitive array widening conversion"};
}

bool matches_checked_site(const ir::CheckedMethod& checked, const ir::ManagedSite& site) {
    Id matches = 0;
    for (const auto& ins : checked.instructions) {
        if (ins.op != ir::Op::Managed || ins.il_offset != site.il_offset) continue;
        if (ins.y >= checked.sites.size()) return false;
        const auto& s = checked.sites[ins.y];
        if (s.il_offset == ins.il_offset && s.source == ins.x && s.count == ins.z &&
            s.op == site.op && s.binding == site.binding && s.source == site.source &&
            s.destination == site.destination && s.count == site.count && s.result == site.result) {
            ++matches;
        } else {
            return false;
        }
    }
    return matches == 1u;
}

bool roots_cover_managed_params(const ir::ManagedSite& site) {
    for (Id i = 0; i < site.count; ++i) {
        const auto p = site.binding.parameters[i];
        if (p.kind == Kind::Ref || p.kind == Kind::ByRef) {
            const bool rooted = std::any_of(site.roots.begin(), site.roots.end(), [&](const ir::Root& r) {
                return r.slot == site.source + i && r.value == p;
            });
            if (!rooted) return false;
        }
    }
    return true;
}

bool clean_call_binding(const ir::ManagedSite& site) {
    const auto& b = site.binding;
    return site.op == ManagedOp::Call && b.owner == ValueType{} &&
           !b.constrained_type && !b.receiver_type && !b.constructor && !b.delegate &&
           !b.function && b.string_length == UINT32_MAX && !b.writes_last_argument &&
           !b.writes_receiver && b.numeric == ir::Numeric::None && !b.unaligned &&
           !b.readonly_element && b.transfer == ir::CallTransfer::Normal &&
           b.vararg_start == UINT32_MAX && !b.returns_typed_reference && !b.argument_frame &&
           !b.nonzero_result && !b.host_callback && !b.readonly_field && !b.readonly_receiver &&
           site.result == b.value && site.count == b.parameters.size() &&
           site.source <= UINT32_MAX - site.count &&
           (b.value.kind == Kind::Void || site.source == site.destination);
}

}  // namespace

std::uint8_t reduced_integral_element(const types::InstantiationTable& table, types::TypeId element) {
    if (!element) {
        return 0;
    }
    const auto& type = table.type(element);
    if (type.open_definition) {
        return 0;
    }
    std::uint8_t code = type.element;
    if (!code) {
        if (!type.definition.token || !table.is_value_type(element)) {
            return 0;
        }
        code = types::enum_underlying_element(table, element);
    }
    switch (code) {
    case 0x04u: case 0x05u: return 0x04u;
    case 0x06u: case 0x07u: return 0x06u;
    case 0x08u: case 0x09u: return 0x08u;
    case 0x0au: case 0x0bu: return 0x0au;
    case 0x18u: case 0x19u: return 0x18u;
    default: return 0;
    }
}

bool array_element_can_cast(types::InstantiationTable& table, types::TypeId from, types::TypeId to) {
    if (!from || !to) {
        return false;
    }
    if (from == to) {
        return true;
    }
    if (is_type_desc_element(table, from) || is_type_desc_element(table, to)) {
        return false;
    }
    // Value-type destination (including Nullable<U>) requires exact identity.
    // Never delegate int -> Nullable<int> to types::can_cast (which treats
    // boxing/unboxing assignability as true). Nullable<T> itself derives only
    // from ValueType -> Object and implements zero interfaces (matching CoreCLR
    // TypeHandle::CanCastTo), which types::can_cast already enforces without
    // unwrapping Nullable<T>.
    if (table.is_value_type(to)) {
        return false;
    }
    return types::can_cast(table, from, to);
}

std::optional<ValueType> ArrayAssignmentProof::local(Id index) const {
    if (index < 32u && (view_mask_ & (1u << index)) != 0u) {
        return array_;
    }
    if (index < 32u && (type_id_mask_ & (1u << index)) != 0u) {
        return type_id_;
    }
    return std::nullopt;
}

std::optional<ir::ManagedBinding> ArrayAssignmentProof::binding(ManagedOp op, Id token, Id offset) const {
    const auto found = uses_.find(offset);
    if (found == uses_.end()) {
        return std::nullopt;
    }
    require(found->second.op == op && found->second.token == token, offset);
    return found->second.binding;
}

std::optional<Fact> ArrayAssignmentProof::fold(Table& table, const ir::ManagedBinding& binding,
                                               const Fact* args, Id count) const {
    if (set_value_ && binding.service == assignment && !binding.constrained_type &&
        binding.owner.kind == Kind::Void && (count == 0u || args != nullptr)) {
        const auto q = try_query(table, binding.symbol);
        if (q) {
            const auto u32_t = table.primitive(0x09u);
            const auto obj_t = table.primitive(0x1cu);
            switch (*q) {
            case Query::TypeDesc:
                if (count == 1u) return Fact{FactKind::I32, 0u};
                break;
            case Query::ObjectTypeHandle:
                if (count == 0u) return Fact{FactKind::I32, obj_t};
                break;
            case Query::TableView:
                if (count == 1u && binding.parameters.size() == 1u) {
                    if (binding.parameters[0] == ValueType{Kind::ByRef, u32_t}) {
                        return Fact{FactKind::I32, obj_t};
                    }
                    if (set_element_ != 0u &&
                        binding.parameters[0] == ValueType{Kind::ByRef, table.core_type("Array")}) {
                        return Fact{FactKind::I32, set_element_};
                    }
                }
                break;
            case Query::Value:
                if (count == 1u && args[0].kind == FactKind::I32 && args[0].bits != 0u) {
                    return Fact{FactKind::I32, table.is_value_type(args[0].bits) ? 1u : 0u};
                }
                break;
            case Query::ContainsGc:
                if (count == 1u && args[0].kind == FactKind::I32 && args[0].bits != 0u &&
                    table.is_value_type(args[0].bits)) {
                    bool has_ref = false;
                    bool has_fn = false;
                    if (value_type_metadata_scan(table, args[0].bits, has_ref, has_fn) && !has_fn) {
                        return Fact{FactKind::I32, has_ref ? 1u : 0u};
                    }
                }
                break;
            case Query::IsNullable:
                if (count == 1u && args[0].kind == FactKind::I32 && args[0].bits != 0u) {
                    return Fact{FactKind::I32, nullable_underlying(table, args[0].bits) != 0u ? 1u : 0u};
                }
                break;
            case Query::IsInstanceOfAny:
                if (count == 2u) {
                    if (args[1].kind == FactKind::Null) {
                        return Fact{FactKind::Null};
                    }
                    if (args[0].kind == FactKind::I32 && args[0].bits != 0u) {
                        if (const Id actual = exact_nonnull_object_type(table, args[1])) {
                            return types::can_cast(table, actual, args[0].bits)
                                ? Fact{FactKind::NonNull, 0u, 0u, actual}
                                : Fact{FactKind::Null};
                        }
                    }
                }
                break;
            case Query::View:
                if (count == 1u && binding.value == type_id_) {
                    if (const Id actual = exact_nonnull_object_type(table, args[0])) {
                        return Fact{FactKind::I32, actual};
                    }
                }
                break;
            case Query::Primitive:
                if (count == 1u && args[0].kind == FactKind::I32 && args[0].bits != 0u) {
                    return Fact{FactKind::I32, is_primitive_element(table, args[0].bits) ? 1u : 0u};
                }
                break;
            case Query::TruePrimitive:
                if (count == 1u && args[0].kind == FactKind::I32 && args[0].bits != 0u) {
                    return Fact{FactKind::I32, is_true_primitive(table, args[0].bits) ? 1u : 0u};
                }
                break;
            case Query::ElementKind:
                if (count == 1u && args[0].kind == FactKind::I32 && args[0].bits != 0u) {
                    if (const auto code = primitive_cor_element_const(table, args[0].bits)) {
                        return Fact{FactKind::I32, code};
                    }
                }
                break;
            case Query::CanPrimitiveWiden:
                if (count == 2u && args[0].kind == FactKind::I32 && args[1].kind == FactKind::I32) {
                    return Fact{FactKind::I32,
                                can_primitive_widen(static_cast<std::uint8_t>(args[0].bits),
                                                    static_cast<std::uint8_t>(args[1].bits)) ? 1u : 0u};
                }
                break;
            default:
                break;
            }
        }
    }
    if (binding.service == get_value_query && count == 1u && !binding.constrained_type &&
        binding.owner.kind == Kind::Void && binding.value.kind == Kind::I32 &&
        value_element_.has_value() && try_query(table, binding.symbol) == Query::Value) {
        return Fact{FactKind::I32, *value_element_ ? 1u : 0u};
    }
    if (binding.service == assignment && count == 1u && !binding.constrained_type &&
        binding.owner.kind == Kind::Void && binding.value.kind == Kind::I32 &&
        nullable_element_.has_value() && try_query(table, binding.symbol) == Query::IsNullable) {
        return Fact{FactKind::I32, *nullable_element_ ? 1u : 0u};
    }
    if (ref_only_ && binding.service == assignment && count == 1u && !binding.constrained_type &&
        binding.owner.kind == Kind::Void && binding.value.kind == Kind::I32) {
        const auto q = try_query(table, binding.symbol);
        if (q && (*q == Query::Value || *q == Query::Primitive || *q == Query::TypeDesc)) {
            return Fact{FactKind::I32, 0u};
        }
    }
    if (!reduced_ || !norm_ || !args || count != 1u || binding.service || binding.constrained_type ||
        binding.owner.kind != Kind::Void || binding.symbol != norm_ ||
        binding.value.kind != Kind::I32 || binding.parameters.size() != 1u ||
        binding.parameters[0].kind != Kind::I32 ||
        table.method(binding.symbol).result != binding.value.type) {
        return std::nullopt;
    }
    return Fact{FactKind::I32, reduced_};
}

void ArrayAssignmentProof::lower(ir::CheckedMethod& method) const {
    if (uses_.empty()) {
        return;
    }
    for (auto& site : method.sites) {
        const auto use = uses_.find(site.il_offset);
        if (use == uses_.end()) {
            continue;
        }
        require(site.op == use->second.op && site.binding == use->second.binding &&
                site.result == site.binding.value, site.il_offset);
        if (site.op == ManagedOp::CallVirt) {
            require(site.count == 1u && site.binding.owner == array_, site.il_offset);
            site.op = ManagedOp::Call;
            site.binding.owner = {};
            site.binding.receiver_type = 0;
            site.binding.parameters = {array_};
        } else if (site.op == ManagedOp::LoadField) {
            require(site.count == 1u && site.binding.owner == array_ &&
                    site.binding.service == static_cast<Id>(Service::ArrayComponentSize),
                    site.il_offset);
            site.op = ManagedOp::Call;
            site.binding.owner = {};
            site.binding.receiver_type = 0;
            site.binding.parameters = {array_};
            site.binding.value = site.result;
        }
        require(site.count == site.binding.parameters.size(), site.il_offset);
    }
}

ArrayAssignmentProof prove_assignment(Table& table, types::MethodId caller,
                                       const std::vector<types::TypeId>& locals,
                                       const std::vector<Fact>& inputs) {
    ArrayAssignmentProof proof;
    const auto& scope = table.scope();
    const auto source = table.method(caller).definition;
    const auto mt_def = scope.core_library()
        ? scope.find_type(*scope.core_library(), "System.Runtime.CompilerServices", "MethodTable")
        : types::Definition{};
    const auto th_def = scope.core_library()
        ? scope.find_type(*scope.core_library(), "System.Runtime.CompilerServices", "TypeHandle")
        : types::Definition{};
    const auto is_mt_ptr = [&](types::TypeId id) {
        const auto& t = table.type(id);
        return t.element == 0x0fu && t.arguments.size() == 1u &&
               table.type(t.arguments.front()).definition == mt_def;
    };
    const auto is_byref_elem = [&](types::TypeId id, std::uint8_t el) {
        const auto& t = table.type(id);
        return t.element == 0x10u && t.arguments.size() == 1u &&
               table.type(t.arguments.front()).element == el;
    };

    if (caller_role(scope, source, internal_get_value)) {
        const auto body = scope.image(source.image).body(source.token);
        require(!body.has_eh && body.il.size == 106u && locals.size() == 6u &&
                locals == table.locals(caller) && inputs.size() == 2u);
        const auto array = ValueType{Kind::Ref, table.core_type("Array")};
        const auto object = ValueType{Kind::Ref, table.primitive(0x1cu)};
        const auto bytes = ValueType{Kind::ByRef, table.primitive(0x05u)};
        const auto boolean = ValueType{Kind::I32, table.primitive(0x02u)};
        const auto uint16_val = ValueType{Kind::I32, table.primitive(0x07u)};
        require(is_mt_ptr(locals[0]) && table.type(locals[1]).definition == th_def &&
                is_byref_elem(locals[2], 0x05u) && table.type(locals[3]).element == 0x1cu &&
                is_mt_ptr(locals[4]) && is_byref_elem(locals[5], 0x05u));
        proof.array_ = array;
        proof.view_mask_ = (1u << 0) | (1u << 1) | (1u << 4);
        if (const auto elem = exact(inputs[0])) {
            if (is_type_desc_element(table, elem)) {
                throw Failure{Error::Unsupported, "Pointer array elements cannot be boxed via Array.GetValue"};
            }
            proof.value_element_ = table.is_value_type(elem);
        } else if (inputs[0].kind == FactKind::MaybeReducedArray && reduced_class(table, inputs[0]) != 0u) {
            proof.value_element_ = true;
        }
        const auto decoded = il::decode(body.il);
        using il::Code;
        require(decoded.size() == 43u);
        for (const auto& ins : decoded) {
            require(ins.prefixes.empty(), ins.il_offset);
            switch (ins.code) {
            case Code::Starg: case Code::Ldarga: case Code::StindRef: case Code::StindI1:
            case Code::StindI2: case Code::StindI4: case Code::StindI8: case Code::StindR4:
            case Code::StindR8: case Code::StindI: case Code::Stobj: case Code::Initobj:
            case Code::Cpobj: case Code::Cpblk: case Code::Initblk: case Code::Calli:
            case Code::Jmp: case Code::Switch: case Code::Leave:
                require(false, ins.il_offset);
                break;
            case Code::Stloc: {
                if (ins.operand == 0u || ins.operand == 1u || ins.operand == 4u) {
                    const bool ok = (ins.il_offset == 0x06u && ins.operand == 0u) ||
                                    (ins.il_offset == 0x0du && ins.operand == 1u) ||
                                    (ins.il_offset == 0x2cu && ins.operand == 4u);
                    require(ok, ins.il_offset);
                }
                break;
            }
            case Code::Ldloca:
                require(ins.operand == 1u && (ins.il_offset == 0x0eu || ins.il_offset == 0x25u),
                        ins.il_offset);
                break;
            default:
                break;
            }
        }
        const auto expect = [&](std::size_t idx, Id off, Code code, Id operand = unknown_offset) {
            const auto& ins = decoded[idx];
            require(ins.il_offset == off && ins.code == code &&
                    (operand == unknown_offset || ins.operand == operand), off);
        };
        expect(0, 0x00u, Code::Ldarg, 0u);
        expect(1, 0x01u, Code::Call);
        expect(2, 0x06u, Code::Stloc, 0u);
        expect(3, 0x07u, Code::Ldloc, 0u);
        expect(4, 0x08u, Code::Call);
        expect(5, 0x0du, Code::Stloc, 1u);
        expect(6, 0x0eu, Code::Ldloca, 1u);
        expect(7, 0x10u, Code::Call);
        expect(8, 0x15u, Code::Brfalse, 0x1eu);
        expect(9, 0x17u, Code::LdcI4);
        expect(10, 0x19u, Code::Call);
        expect(11, 0x1eu, Code::Ldarg, 0u);
        expect(12, 0x1fu, Code::Call);
        expect(13, 0x24u, Code::Stloc, 2u);
        expect(14, 0x25u, Code::Ldloca, 1u);
        expect(15, 0x27u, Code::Call);
        expect(16, 0x2cu, Code::Stloc, 4u);
        expect(17, 0x2eu, Code::Ldloc, 4u);
        expect(18, 0x30u, Code::Call);
        expect(19, 0x35u, Code::Brfalse, 0x54u);
        expect(20, 0x37u, Code::Ldloc, 2u);
        expect(21, 0x38u, Code::Ldarg, 1u);
        expect(22, 0x39u, Code::Ldloc, 0u);
        expect(23, 0x3au, Code::Ldfld);
        expect(24, 0x3fu, Code::ConvU);
        expect(25, 0x40u, Code::Mul);
        expect(26, 0x41u, Code::Call);
        expect(27, 0x46u, Code::Stloc, 5u);
        expect(28, 0x48u, Code::Ldloc, 4u);
        expect(29, 0x4au, Code::Ldloc, 5u);
        expect(30, 0x4cu, Code::Call);
        expect(31, 0x51u, Code::Stloc, 3u);
        expect(32, 0x52u, Code::Br, 0x62u);
        expect(33, 0x54u, Code::Ldloc, 2u);
        expect(34, 0x55u, Code::Call);
        expect(35, 0x5au, Code::Ldarg, 1u);
        expect(36, 0x5bu, Code::Call);
        expect(37, 0x60u, Code::LdindRef);
        expect(38, 0x61u, Code::Stloc, 3u);
        expect(39, 0x62u, Code::Ldarg, 0u);
        expect(40, 0x63u, Code::Call);
        expect(41, 0x68u, Code::Ldloc, 3u);
        expect(42, 0x69u, Code::Ret);
        const auto add_call = [&](std::size_t idx, Id service, Query expected_q,
                                  std::vector<ValueType> params, ValueType value) {
            const auto& ins = decoded[idx];
            ir::ManagedBinding b;
            b.symbol = table.bind_method(caller, ins.operand);
            types::validate_method_constraints(table, b.symbol);
            require(query(table, b.symbol) == expected_q, ins.il_offset);
            b.service = service;
            b.parameters = std::move(params);
            b.value = value;
            require(proof.uses_.emplace(ins.il_offset,
                                        ArrayAssignmentProof::Use{ManagedOp::Call, ins.operand, b}).second,
                    ins.il_offset);
        };
        add_call(1, static_cast<Id>(Service::ArrayTypeView), Query::View, {array}, array);
        add_call(4, get_value_query, Query::Element, {array}, array);
        add_call(7, get_value_query, Query::TypeDesc, {{Kind::ByRef, array.type}}, boolean);
        {
            const auto& ins = decoded[12];
            ir::ManagedBinding b;
            b.symbol = table.bind_method(caller, ins.operand);
            types::validate_method_constraints(table, b.symbol);
            require(matches_array_projection(scope, table.method(b.symbol).definition, Service::ArrayPayload),
                    ins.il_offset);
            b.service = static_cast<Id>(Service::ArrayPayload);
            b.parameters = {array};
            b.value = bytes;
            require(proof.uses_.emplace(ins.il_offset,
                                        ArrayAssignmentProof::Use{ManagedOp::Call, ins.operand, b}).second,
                    ins.il_offset);
        }
        add_call(15, get_value_query, Query::TableView, {{Kind::ByRef, array.type}}, array);
        add_call(18, get_value_query, Query::Value, {array}, boolean);
        {
            const auto& ins = decoded[23];
            ir::ManagedBinding b;
            b.symbol = table.bind_field(caller, ins.operand);
            require(matches_array_projection(scope, table.field(b.symbol).definition, Service::ArrayComponentSize),
                    ins.il_offset);
            b.service = static_cast<Id>(Service::ArrayComponentSize);
            b.owner = array;
            b.value = uint16_val;
            require(proof.uses_.emplace(ins.il_offset,
                                        ArrayAssignmentProof::Use{ManagedOp::LoadField, ins.operand, b}).second,
                    ins.il_offset);
        }
        add_call(30, box_array_element, Query::Box, {array, bytes}, object);
        add_call(34, get_value_query, Query::ReferenceView, {bytes}, {Kind::ByRef, object.type});
        require(proof.uses_.size() == 9u);
        return proof;
    }

    if (caller_role(scope, source, internal_set_value)) {
        constexpr std::uint8_t kSetValueIl[455] = {
            0x02, 0x28, 0x1b, 0x81, 0x00, 0x06, 0x0a, 0x06, 0x28, 0x57, 0x81, 0x00, 0x06, 0x0b,
            0x12, 0x01, 0x28, 0x6d, 0x81, 0x00, 0x06, 0x2c, 0x07, 0x1f, 0x43, 0x28, 0x80, 0x24,
            0x00, 0x06, 0x02, 0x28, 0xaa, 0x7b, 0x00, 0x06, 0x0c, 0x12, 0x01, 0x28, 0x6e, 0x81,
            0x00, 0x06, 0x0d, 0x03, 0x2d, 0x6e, 0x09, 0x28, 0x4c, 0x81, 0x00, 0x06, 0x2c, 0x53,
            0x08, 0x04, 0x06, 0x7b, 0x06, 0x16, 0x00, 0x04, 0xe0, 0x5a, 0x28, 0x28, 0x00, 0x00,
            0x2b, 0x13, 0x04, 0x09, 0x28, 0x43, 0x81, 0x00, 0x06, 0x2c, 0x23, 0x09, 0x28, 0x5d,
            0x81, 0x00, 0x06, 0xe0, 0x13, 0x05, 0x11, 0x04, 0x28, 0x2b, 0x00, 0x00, 0x2b, 0x11,
            0x05, 0x20, 0x08, 0x00, 0x00, 0x00, 0xd3, 0x5c, 0x28, 0xb7, 0x1e, 0x00, 0x06, 0x38,
            0x4c, 0x01, 0x00, 0x00, 0x09, 0x28, 0x58, 0x81, 0x00, 0x06, 0xe0, 0x13, 0x06, 0x11,
            0x04, 0x11, 0x06, 0x28, 0xac, 0x1e, 0x00, 0x06, 0x38, 0x35, 0x01, 0x00, 0x00, 0x08,
            0x28, 0x29, 0x00, 0x00, 0x2b, 0x04, 0x28, 0x2a, 0x00, 0x00, 0x2b, 0x14, 0x51, 0x38,
            0x22, 0x01, 0x00, 0x00, 0x09, 0x28, 0x4c, 0x81, 0x00, 0x06, 0x2d, 0x38, 0x09, 0x28,
            0x2c, 0x00, 0x00, 0x2b, 0x13, 0x07, 0x12, 0x07, 0x28, 0x6e, 0x81, 0x00, 0x06, 0x2e,
            0x14, 0x09, 0x03, 0x28, 0x92, 0x80, 0x00, 0x06, 0x2d, 0x0b, 0x28, 0x2a, 0x22, 0x00,
            0x06, 0x73, 0xc0, 0x18, 0x00, 0x06, 0x7a, 0x08, 0x28, 0x29, 0x00, 0x00, 0x2b, 0x04,
            0x28, 0x2a, 0x00, 0x00, 0x2b, 0x03, 0x51, 0x38, 0xe2, 0x00, 0x00, 0x00, 0x08, 0x04,
            0x06, 0x7b, 0x06, 0x16, 0x00, 0x04, 0xe0, 0x5a, 0x28, 0x28, 0x00, 0x00, 0x2b, 0x13,
            0x08, 0x09, 0x03, 0x28, 0x92, 0x80, 0x00, 0x06, 0x2c, 0x55, 0x09, 0x28, 0x4d, 0x81,
            0x00, 0x06, 0x2c, 0x0e, 0x11, 0x08, 0x09, 0x03, 0x28, 0xa9, 0x80, 0x00, 0x06, 0x38,
            0xb2, 0x00, 0x00, 0x00, 0x09, 0x28, 0x43, 0x81, 0x00, 0x06, 0x2c, 0x1d, 0x09, 0x28,
            0x5d, 0x81, 0x00, 0x06, 0xe0, 0x13, 0x09, 0x11, 0x08, 0x03, 0x28, 0x14, 0x81, 0x00,
            0x06, 0x11, 0x09, 0x28, 0x6c, 0x03, 0x00, 0x06, 0x38, 0x8d, 0x00, 0x00, 0x00, 0x09,
            0x28, 0x58, 0x81, 0x00, 0x06, 0xe0, 0x13, 0x0a, 0x11, 0x08, 0x03, 0x28, 0x14, 0x81,
            0x00, 0x06, 0x11, 0x0a, 0x28, 0xab, 0x1e, 0x00, 0x06, 0x2b, 0x73, 0x03, 0x28, 0x1b,
            0x81, 0x00, 0x06, 0x25, 0x28, 0x4f, 0x81, 0x00, 0x06, 0x2c, 0x08, 0x09, 0x28, 0x50,
            0x81, 0x00, 0x06, 0x2d, 0x0b, 0x28, 0x2a, 0x22, 0x00, 0x06, 0x73, 0xc0, 0x18, 0x00,
            0x06, 0x7a, 0x28, 0x59, 0x81, 0x00, 0x06, 0x13, 0x0b, 0x09, 0x28, 0x59, 0x81, 0x00,
            0x06, 0x13, 0x0c, 0x11, 0x0b, 0x11, 0x0c, 0x28, 0x2e, 0x81, 0x00, 0x06, 0x2d, 0x0b,
            0x28, 0x17, 0x20, 0x00, 0x06, 0x73, 0x87, 0x0c, 0x00, 0x06, 0x7a, 0x11, 0x0b, 0x11,
            0x0c, 0x33, 0x16, 0x11, 0x08, 0x03, 0x28, 0x14, 0x81, 0x00, 0x06, 0x06, 0x7b, 0x06,
            0x16, 0x00, 0x04, 0xe0, 0x28, 0xab, 0x1e, 0x00, 0x06, 0x2b, 0x11, 0x03, 0x28, 0x14,
            0x81, 0x00, 0x06, 0x11, 0x08, 0x11, 0x0b, 0x11, 0x0c, 0x28, 0xaa, 0x88, 0x00, 0x06,
            0x02, 0x28, 0xe0, 0x05, 0x00, 0x06, 0x2a
        };
        const auto body = scope.image(source.image).body(source.token);
        require(!body.has_eh && body.il.size == sizeof(kSetValueIl) &&
                std::equal(kSetValueIl, kSetValueIl + sizeof(kSetValueIl), body.il.data) &&
                locals.size() == 13u && locals == table.locals(caller) && inputs.size() == 3u);
        const auto cor_def = scope.find_type(source.image, "System.Reflection", "CorElementType");
        require(is_mt_ptr(locals[0]) && table.type(locals[1]).definition == th_def &&
                is_byref_elem(locals[2], 0x05u) && is_mt_ptr(locals[3]) &&
                is_byref_elem(locals[4], 0x05u) && table.type(locals[5]).element == 0x19u &&
                table.type(locals[6]).element == 0x19u && table.type(locals[7]).definition == th_def &&
                is_byref_elem(locals[8], 0x05u) && table.type(locals[9]).element == 0x19u &&
                table.type(locals[10]).element == 0x19u &&
                table.type(locals[11]).definition == cor_def && locals[12] == locals[11]);
        const auto array = ValueType{Kind::Ref, table.core_type("Array")};
        const auto object = ValueType{Kind::Ref, table.primitive(0x1cu)};
        const auto bytes = ValueType{Kind::ByRef, table.primitive(0x05u)};
        const auto nint_ref = ValueType{Kind::ByRef, table.primitive(0x18u)};
        const auto boolean = ValueType{Kind::I32, table.primitive(0x02u)};
        const auto uint16_val = ValueType{Kind::I32, table.primitive(0x07u)};
        const auto type_id_val = ValueType{Kind::I32, table.primitive(0x09u)};
        const auto cor_val = ValueType{Kind::I32, locals[11]};
        proof.array_ = array;
        proof.type_id_ = type_id_val;
        proof.view_mask_ = (1u << 0) | (1u << 1);
        proof.type_id_mask_ = (1u << 3) | (1u << 7);
        proof.set_value_ = true;
        if (const auto elem = exact(inputs[0])) {
            if (is_type_desc_element(table, elem)) {
                throw Failure{Error::Unsupported, "Pointer array elements cannot be stored via Array.SetValue"};
            }
            bool has_ref = false;
            bool has_fn_or_ptr = false;
            if (!value_type_metadata_scan(table, elem, has_ref, has_fn_or_ptr) || has_fn_or_ptr) {
                throw Failure{Error::Unsupported, "Function-pointer array elements cannot be stored via Array.SetValue"};
            }
            proof.set_element_ = elem;
        }
        const auto add_call = [&](Id offset, Id token, Id service, Query expected_q,
                                  std::vector<ValueType> params, ValueType value) {
            ir::ManagedBinding b;
            b.symbol = table.bind_method(caller, token);
            types::validate_method_constraints(table, b.symbol);
            require(query(table, b.symbol) == expected_q, offset);
            b.service = service;
            b.parameters = std::move(params);
            b.value = value;
            require(proof.uses_.emplace(offset, ArrayAssignmentProof::Use{ManagedOp::Call, token, b}).second,
                    offset);
        };
        const auto add_comp_size = [&](Id offset) {
            ir::ManagedBinding b;
            b.symbol = table.bind_field(caller, 0x04001606u);
            require(matches_array_projection(scope, table.field(b.symbol).definition, Service::ArrayComponentSize),
                    offset);
            b.service = static_cast<Id>(Service::ArrayComponentSize);
            b.owner = array;
            b.value = uint16_val;
            require(proof.uses_.emplace(offset, ArrayAssignmentProof::Use{ManagedOp::LoadField, 0x04001606u, b}).second,
                    offset);
        };
        add_call(0x01u, 0x0600811bu, static_cast<Id>(Service::ArrayTypeView), Query::View, {array}, array);
        add_call(0x08u, 0x06008157u, assignment, Query::Element, {array}, array);
        add_call(0x10u, 0x0600816du, assignment, Query::TypeDesc, {{Kind::ByRef, array.type}}, boolean);
        {
            ir::ManagedBinding b;
            b.symbol = table.bind_method(caller, 0x06007baau);
            types::validate_method_constraints(table, b.symbol);
            require(matches_array_projection(scope, table.method(b.symbol).definition, Service::ArrayPayload),
                    0x1fu);
            b.service = static_cast<Id>(Service::ArrayPayload);
            b.parameters = {array};
            b.value = bytes;
            require(proof.uses_.emplace(0x1fu, ArrayAssignmentProof::Use{ManagedOp::Call, 0x06007baau, b}).second,
                    0x1fu);
        }
        add_call(0x27u, 0x0600816eu, assignment, Query::TableView, {{Kind::ByRef, array.type}}, type_id_val);
        add_call(0x31u, 0x0600814cu, assignment, Query::Value, {type_id_val}, boolean);
        add_comp_size(0x3bu);
        add_call(0x4au, 0x06008143u, assignment, Query::ContainsGc, {type_id_val}, boolean);
        add_call(0x52u, 0x0600815du, assignment, Query::GcFieldBytes, {type_id_val}, type_id_val);
        add_call(0x5cu, 0x2b00002bu, assignment, Query::ZeroWindowView, {bytes}, nint_ref);
        add_call(0x75u, 0x06008158u, assignment, Query::FieldBytes, {type_id_val}, type_id_val);
        add_call(0x8cu, 0x2b000029u, assignment, Query::ReferenceView, {bytes}, {Kind::ByRef, object.type});
        add_call(0x9fu, 0x0600814cu, assignment, Query::Value, {type_id_val}, boolean);
        add_call(0xa7u, 0x2b00002cu, assignment, Query::ObjectTypeHandle, {}, type_id_val);
        add_call(0xb0u, 0x0600816eu, assignment, Query::TableView, {{Kind::ByRef, type_id_val.type}}, type_id_val);
        add_call(0xb9u, 0x06008092u, assignment, Query::IsInstanceOfAny, {type_id_val, object}, object);
        add_call(0xccu, 0x2b000029u, assignment, Query::ReferenceView, {bytes}, {Kind::ByRef, object.type});
        add_comp_size(0xe1u);
        add_call(0xf1u, 0x06008092u, assignment, Query::IsInstanceOfAny, {type_id_val, object}, object);
        add_call(0xf9u, 0x0600814du, assignment, Query::IsNullable, {type_id_val}, boolean);
        add_call(0x104u, 0x060080a9u, assignment, Query::UnboxNullable, {bytes, type_id_val, object}, {});
        add_call(0x10fu, 0x06008143u, assignment, Query::ContainsGc, {type_id_val}, boolean);
        add_call(0x117u, 0x0600815du, assignment, Query::GcFieldBytes, {type_id_val}, type_id_val);
        add_call(0x122u, 0x06008114u, assignment, Query::BoxedRawData, {object}, bytes);
        add_call(0x134u, 0x06008158u, assignment, Query::FieldBytes, {type_id_val}, type_id_val);
        add_call(0x13fu, 0x06008114u, assignment, Query::BoxedRawData, {object}, bytes);
        add_call(0x14eu, 0x0600811bu, assignment, Query::View, {object}, type_id_val);
        add_call(0x154u, 0x0600814fu, assignment, Query::Primitive, {type_id_val}, boolean);
        add_call(0x15cu, 0x06008150u, assignment, Query::TruePrimitive, {type_id_val}, boolean);
        add_call(0x16eu, 0x06008159u, assignment, Query::ElementKind, {type_id_val}, cor_val);
        add_call(0x176u, 0x06008159u, assignment, Query::ElementKind, {type_id_val}, cor_val);
        add_call(0x181u, 0x0600812eu, assignment, Query::CanPrimitiveWiden, {cor_val, cor_val}, boolean);
        add_call(0x19cu, 0x06008114u, assignment, Query::BoxedRawData, {object}, bytes);
        add_comp_size(0x1a2u);
        add_call(0x1b0u, 0x06008114u, assignment, Query::BoxedRawData, {object}, bytes);
        add_call(0x1bbu, 0x060088aau, assignment, Query::PrimitiveWiden, {bytes, bytes, cor_val, cor_val}, {});
        require(proof.uses_.size() == 36u);
        return proof;
    }

    if (caller_role(scope, source, unbox_each)) {
        constexpr std::uint8_t kUnboxIl[173] = {
            0x04, 0x28, 0x1b, 0x81, 0x00, 0x06, 0x04, 0x6f, 0x6d, 0x02, 0x00, 0x06, 0x0a, 0x7b,
            0x06, 0x16, 0x00, 0x04, 0xe0, 0x0b, 0x02, 0x28, 0xaa, 0x7b, 0x00, 0x06, 0x28, 0x29,
            0x00, 0x00, 0x2b, 0x03, 0x28, 0x35, 0x00, 0x00, 0x2b, 0x0c, 0x04, 0x28, 0xaa, 0x7b,
            0x00, 0x06, 0x05, 0xd3, 0x07, 0x5a, 0x28, 0x33, 0x00, 0x00, 0x2b, 0x0d, 0x16, 0x13,
            0x04, 0x2b, 0x6b, 0x08, 0x11, 0x04, 0x28, 0x35, 0x00, 0x00, 0x2b, 0x50, 0x13, 0x05,
            0x06, 0x28, 0x4d, 0x81, 0x00, 0x06, 0x2c, 0x0b, 0x09, 0x06, 0x11, 0x05, 0x28, 0xa9,
            0x80, 0x00, 0x06, 0x2b, 0x3f, 0x11, 0x05, 0x2c, 0x0a, 0x11, 0x05, 0x28, 0x1b, 0x81,
            0x00, 0x06, 0x06, 0x2e, 0x0b, 0x28, 0x24, 0x22, 0x00, 0x06, 0x73, 0xc0, 0x18, 0x00,
            0x06, 0x7a, 0x06, 0x28, 0x43, 0x81, 0x00, 0x06, 0x2c, 0x10, 0x09, 0x11, 0x05, 0x28,
            0x14, 0x81, 0x00, 0x06, 0x07, 0x28, 0x6c, 0x03, 0x00, 0x06, 0x2b, 0x0e, 0x09, 0x11,
            0x05, 0x28, 0x14, 0x81, 0x00, 0x06, 0x07, 0x28, 0xab, 0x1e, 0x00, 0x06, 0x09, 0x07,
            0x28, 0x33, 0x00, 0x00, 0x2b, 0x0d, 0x11, 0x04, 0x17, 0x58, 0x13, 0x04, 0x11, 0x04,
            0x0e, 0x04, 0x32, 0x8f, 0x2a
        };
        const auto body = scope.image(source.image).body(source.token);
        require(!body.has_eh && body.il.size == sizeof(kUnboxIl) &&
                std::equal(kUnboxIl, kUnboxIl + sizeof(kUnboxIl), body.il.data) &&
                locals.size() == 6u && locals == table.locals(caller) && inputs.size() == 5u);
        require(is_mt_ptr(locals[0]) && table.type(locals[1]).element == 0x19u &&
                is_byref_elem(locals[2], 0x1cu) && is_byref_elem(locals[3], 0x05u) &&
                table.type(locals[4]).element == 0x08u && table.type(locals[5]).element == 0x1cu);
        const auto array = ValueType{Kind::Ref, table.core_type("Array")};
        const auto object = ValueType{Kind::Ref, table.primitive(0x1cu)};
        const auto bytes = ValueType{Kind::ByRef, table.primitive(0x05u)};
        const auto boolean = ValueType{Kind::I32, table.primitive(0x02u)};
        const auto uint16_val = ValueType{Kind::I32, table.primitive(0x07u)};
        const auto type_id_val = ValueType{Kind::I32, table.primitive(0x09u)};
        proof.array_ = array;
        proof.type_id_ = type_id_val;
        proof.type_id_mask_ = 1u << 0;
        if (const auto elem = exact(inputs[2])) {
            proof.nullable_element_ = nullable_underlying(table, elem) != 0u;
        }
        const auto add_call = [&](Id offset, Id token, Id service, Query expected_q,
                                  std::vector<ValueType> params, ValueType value) {
            ir::ManagedBinding b;
            b.symbol = table.bind_method(caller, token);
            types::validate_method_constraints(table, b.symbol);
            require(query(table, b.symbol) == expected_q, offset);
            b.service = service;
            b.parameters = std::move(params);
            b.value = value;
            require(proof.uses_.emplace(offset, ArrayAssignmentProof::Use{ManagedOp::Call, token, b}).second,
                    offset);
        };
        const auto add_payload = [&](Id offset, Id token) {
            ir::ManagedBinding b;
            b.symbol = table.bind_method(caller, token);
            types::validate_method_constraints(table, b.symbol);
            require(matches_array_projection(scope, table.method(b.symbol).definition, Service::ArrayPayload),
                    offset);
            b.service = static_cast<Id>(Service::ArrayPayload);
            b.parameters = {array};
            b.value = bytes;
            require(proof.uses_.emplace(offset, ArrayAssignmentProof::Use{ManagedOp::Call, token, b}).second,
                    offset);
        };
        add_call(0x01u, 0x0600811bu, static_cast<Id>(Service::ArrayTypeView), Query::View, {array}, array);
        {
            ir::ManagedBinding b;
            b.symbol = table.bind_method(caller, 0x0600026du);
            types::validate_method_constraints(table, b.symbol);
            require(query(table, b.symbol) == Query::CastTarget, 0x07u);
            b.service = assignment;
            b.owner = array;
            b.receiver_type = array.type;
            b.value = type_id_val;
            require(proof.uses_.emplace(0x07u, ArrayAssignmentProof::Use{ManagedOp::CallVirt, 0x0600026du, b}).second,
                    0x07u);
        }
        {
            ir::ManagedBinding b;
            b.symbol = table.bind_field(caller, 0x04001606u);
            require(matches_array_projection(scope, table.field(b.symbol).definition, Service::ArrayComponentSize),
                    0x0du);
            b.service = static_cast<Id>(Service::ArrayComponentSize);
            b.owner = array;
            b.value = uint16_val;
            require(proof.uses_.emplace(0x0du, ArrayAssignmentProof::Use{ManagedOp::LoadField, 0x04001606u, b}).second,
                    0x0du);
        }
        add_payload(0x15u, 0x06007baau);
        add_call(0x1au, 0x2b000029u, assignment, Query::ReferenceView, {bytes}, {Kind::ByRef, object.type});
        add_payload(0x27u, 0x06007baau);
        add_call(0x47u, 0x0600814du, assignment, Query::IsNullable, {type_id_val}, boolean);
        add_call(0x52u, 0x060080a9u, assignment, Query::UnboxNullable, {bytes, type_id_val, object}, {});
        add_call(0x5fu, 0x0600811bu, assignment, Query::View, {object}, type_id_val);
        add_call(0x73u, 0x06008143u, assignment, Query::ContainsGc, {type_id_val}, boolean);
        add_call(0x7du, 0x06008114u, assignment, Query::BoxedRawData, {object}, bytes);
        add_call(0x8du, 0x06008114u, assignment, Query::BoxedRawData, {object}, bytes);
        require(proof.uses_.size() == 12u);
        return proof;
    }

    if (caller_role(scope, source, box_each)) {
        constexpr std::uint8_t kBoxIl[100] = {
            0x02, 0x28, 0x1b, 0x81, 0x00, 0x06, 0x02, 0x6f, 0x6d, 0x02, 0x00, 0x06, 0x0a, 0x7b,
            0x06, 0x16, 0x00, 0x04, 0xe0, 0x0b, 0x02, 0x28, 0xaa, 0x7b, 0x00, 0x06, 0x03, 0xd3,
            0x07, 0x5a, 0x28, 0x33, 0x00, 0x00, 0x2b, 0x0c, 0x04, 0x28, 0xaa, 0x7b, 0x00, 0x06,
            0x28, 0x29, 0x00, 0x00, 0x2b, 0x05, 0x28, 0x35, 0x00, 0x00, 0x2b, 0x0d, 0x16, 0x13,
            0x04, 0x2b, 0x22, 0x06, 0x08, 0x28, 0x1a, 0x81, 0x00, 0x06, 0x13, 0x05, 0x09, 0x11,
            0x04, 0x28, 0x35, 0x00, 0x00, 0x2b, 0x11, 0x05, 0x51, 0x08, 0x07, 0x28, 0x33, 0x00,
            0x00, 0x2b, 0x0c, 0x11, 0x04, 0x17, 0x58, 0x13, 0x04, 0x11, 0x04, 0x0e, 0x04, 0x32,
            0xd8, 0x2a
        };
        const auto body = scope.image(source.image).body(source.token);
        require(!body.has_eh && body.il.size == sizeof(kBoxIl) &&
                std::equal(kBoxIl, kBoxIl + sizeof(kBoxIl), body.il.data) &&
                locals.size() == 6u && locals == table.locals(caller) && inputs.size() == 5u);
        require(is_mt_ptr(locals[0]) && table.type(locals[1]).element == 0x19u &&
                is_byref_elem(locals[2], 0x05u) && is_byref_elem(locals[3], 0x1cu) &&
                table.type(locals[4]).element == 0x08u && table.type(locals[5]).element == 0x1cu);
        const auto array = ValueType{Kind::Ref, table.core_type("Array")};
        const auto object = ValueType{Kind::Ref, table.primitive(0x1cu)};
        const auto bytes = ValueType{Kind::ByRef, table.primitive(0x05u)};
        const auto uint16_val = ValueType{Kind::I32, table.primitive(0x07u)};
        proof.array_ = array;
        proof.view_mask_ = 1u << 0;
        const auto add_call = [&](Id offset, Id token, Id service, Query expected_q,
                                  std::vector<ValueType> params, ValueType value) {
            ir::ManagedBinding b;
            b.symbol = table.bind_method(caller, token);
            types::validate_method_constraints(table, b.symbol);
            require(query(table, b.symbol) == expected_q, offset);
            b.service = service;
            b.parameters = std::move(params);
            b.value = value;
            require(proof.uses_.emplace(offset, ArrayAssignmentProof::Use{ManagedOp::Call, token, b}).second,
                    offset);
        };
        const auto add_payload = [&](Id offset, Id token) {
            ir::ManagedBinding b;
            b.symbol = table.bind_method(caller, token);
            types::validate_method_constraints(table, b.symbol);
            require(matches_array_projection(scope, table.method(b.symbol).definition, Service::ArrayPayload),
                    offset);
            b.service = static_cast<Id>(Service::ArrayPayload);
            b.parameters = {array};
            b.value = bytes;
            require(proof.uses_.emplace(offset, ArrayAssignmentProof::Use{ManagedOp::Call, token, b}).second,
                    offset);
        };
        add_call(0x01u, 0x0600811bu, static_cast<Id>(Service::ArrayTypeView), Query::View, {array}, array);
        {
            ir::ManagedBinding b;
            b.symbol = table.bind_method(caller, 0x0600026du);
            types::validate_method_constraints(table, b.symbol);
            require(query(table, b.symbol) == Query::CastTarget, 0x07u);
            b.service = assignment;
            b.owner = array;
            b.receiver_type = array.type;
            b.value = array;
            require(proof.uses_.emplace(0x07u, ArrayAssignmentProof::Use{ManagedOp::CallVirt, 0x0600026du, b}).second,
                    0x07u);
        }
        {
            ir::ManagedBinding b;
            b.symbol = table.bind_field(caller, 0x04001606u);
            require(matches_array_projection(scope, table.field(b.symbol).definition, Service::ArrayComponentSize),
                    0x0du);
            b.service = static_cast<Id>(Service::ArrayComponentSize);
            b.owner = array;
            b.value = uint16_val;
            require(proof.uses_.emplace(0x0du, ArrayAssignmentProof::Use{ManagedOp::LoadField, 0x04001606u, b}).second,
                    0x0du);
        }
        add_payload(0x15u, 0x06007baau);
        add_payload(0x25u, 0x06007baau);
        add_call(0x2au, 0x2b000029u, assignment, Query::ReferenceView, {bytes}, {Kind::ByRef, object.type});
        add_call(0x3du, 0x0600811au, box_array_element, Query::Box, {array, bytes}, object);
        require(proof.uses_.size() == 7u);
        return proof;
    }

    if (caller_role(scope, source, widen_each)) {
        constexpr std::uint8_t kWidenIl[123] = {
            0x02, 0x6f, 0x6c, 0x02, 0x00, 0x06, 0x0a, 0x04, 0x6f, 0x6c, 0x02, 0x00, 0x06, 0x0b,
            0x02, 0x28, 0x1b, 0x81, 0x00, 0x06, 0x7b, 0x06, 0x16, 0x00, 0x04, 0xe0, 0x0c, 0x04,
            0x28, 0x1b, 0x81, 0x00, 0x06, 0x7b, 0x06, 0x16, 0x00, 0x04, 0xe0, 0x0d, 0x02, 0x28,
            0xaa, 0x7b, 0x00, 0x06, 0x03, 0xd3, 0x08, 0x5a, 0x28, 0x2f, 0x00, 0x00, 0x2b, 0x13,
            0x04, 0x04, 0x28, 0xaa, 0x7b, 0x00, 0x06, 0x05, 0xd3, 0x09, 0x5a, 0x28, 0x2f, 0x00,
            0x00, 0x2b, 0x13, 0x05, 0x16, 0x13, 0x06, 0x2b, 0x25, 0x11, 0x04, 0x11, 0x05, 0x06,
            0x07, 0x28, 0xaa, 0x88, 0x00, 0x06, 0x11, 0x04, 0x08, 0x28, 0x33, 0x00, 0x00, 0x2b,
            0x13, 0x04, 0x11, 0x05, 0x09, 0x28, 0x33, 0x00, 0x00, 0x2b, 0x13, 0x05, 0x11, 0x06,
            0x17, 0x58, 0x13, 0x06, 0x11, 0x06, 0x0e, 0x04, 0x32, 0xd5, 0x2a
        };
        const auto body = scope.image(source.image).body(source.token);
        require(!body.has_eh && body.il.size == sizeof(kWidenIl) &&
                std::equal(kWidenIl, kWidenIl + sizeof(kWidenIl), body.il.data) &&
                locals.size() == 7u && locals == table.locals(caller) && inputs.size() == 5u);
        const auto cor_def = scope.find_type(source.image, "System.Reflection", "CorElementType");
        require(table.type(locals[0]).definition == cor_def && locals[1] == locals[0] &&
                table.type(locals[2]).element == 0x19u && table.type(locals[3]).element == 0x19u &&
                is_byref_elem(locals[4], 0x05u) && is_byref_elem(locals[5], 0x05u) &&
                table.type(locals[6]).element == 0x08u);
        const auto array = ValueType{Kind::Ref, table.core_type("Array")};
        const auto bytes = ValueType{Kind::ByRef, table.primitive(0x05u)};
        const auto cor_val = ValueType{Kind::I32, locals[0]};
        proof.array_ = array;
        const auto add_payload = [&](Id offset) {
            ir::ManagedBinding b;
            b.symbol = table.bind_method(caller, 0x06007baau);
            types::validate_method_constraints(table, b.symbol);
            require(matches_array_projection(scope, table.method(b.symbol).definition, Service::ArrayPayload),
                    offset);
            b.service = static_cast<Id>(Service::ArrayPayload);
            b.parameters = {array};
            b.value = bytes;
            require(proof.uses_.emplace(offset, ArrayAssignmentProof::Use{ManagedOp::Call, 0x06007baau, b}).second,
                    offset);
        };
        // IL_000f/0014/001c/0021 (GetMethodTable + ComponentSize) are already
        // projected by ArrayViewProof since 0x06000285 has no MethodTable* locals.
        add_payload(0x29u);
        add_payload(0x3au);
        {
            ir::ManagedBinding b;
            b.symbol = table.bind_method(caller, 0x060088aau);
            types::validate_method_constraints(table, b.symbol);
            require(query(table, b.symbol) == Query::PrimitiveWiden, 0x55u);
            b.service = assignment;
            b.parameters = {bytes, bytes, cor_val, cor_val};
            b.value = {};
            require(proof.uses_.emplace(0x55u, ArrayAssignmentProof::Use{ManagedOp::Call, 0x060088aau, b}).second,
                    0x55u);
        }
        require(proof.uses_.size() == 3u);
        return proof;
    }

    const bool classifier = caller_role(scope, source, classify);
    if (!classifier && !caller_role(scope, source, cast_each)) {
        return proof;
    }
    const auto body = scope.image(source.image).body(source.token);
    require(!body.has_eh && body.il.size == (classifier ? 266u : 83u) &&
            locals.size() == (classifier ? 6u : 5u) && locals == table.locals(caller) &&
            inputs.size() == (classifier ? 2u : 5u));
    if (!classifier) {
        constexpr std::uint8_t kCastIl[83] = {
            0x04, 0x6f, 0x6d, 0x02, 0x00, 0x06, 0x0a, 0x02, 0x28, 0xaa, 0x7b, 0x00, 0x06, 0x28,
            0x29, 0x00, 0x00, 0x2b, 0x03, 0x28, 0x35, 0x00, 0x00, 0x2b, 0x0b, 0x04, 0x28, 0xaa,
            0x7b, 0x00, 0x06, 0x28, 0x29, 0x00, 0x00, 0x2b, 0x05, 0x28, 0x35, 0x00, 0x00, 0x2b,
            0x0c, 0x16, 0x0d, 0x2b, 0x1e, 0x07, 0x09, 0x28, 0x35, 0x00, 0x00, 0x2b, 0x50, 0x13,
            0x04, 0x08, 0x09, 0x28, 0x35, 0x00, 0x00, 0x2b, 0x06, 0x11, 0x04, 0x28, 0x96, 0x80,
            0x00, 0x06, 0x51, 0x09, 0x17, 0x58, 0x0d, 0x09, 0x0e, 0x04, 0x32, 0xdd, 0x2a
        };
        require(std::equal(kCastIl, kCastIl + sizeof(kCastIl), body.il.data) &&
                is_mt_ptr(locals[0]) && is_byref_elem(locals[1], 0x1cu) &&
                is_byref_elem(locals[2], 0x1cu) && table.type(locals[3]).element == 0x08u &&
                table.type(locals[4]).element == 0x1cu);
    }
    const bool ref_pair = reference(table, exact(inputs[0])) &&
                          reference(table, exact(inputs[classifier ? 1 : 2]));
    const std::uint8_t r0 = classifier ? reduced_class(table, inputs[0]) : 0u;
    const bool prim_pair = !ref_pair && classifier &&
                           r0 != 0u && r0 == reduced_class(table, inputs[1]);
    const Id query_service = prim_pair ? primitive_assignment : assignment;
    proof.ref_only_ = classifier && ref_pair;
    const auto array = ValueType{Kind::Ref, table.core_type("Array")};
    const auto object = ValueType{Kind::Ref, table.primitive(0x1cu)};
    const auto bytes = ValueType{Kind::ByRef, table.primitive(5u)};
    proof.array_ = array;
    const Id view_count = classifier ? 4u : 1u;
    proof.view_mask_ = (1u << view_count) - 1u;
    for (Id i = 0; i < view_count; ++i) {
        const auto& t = table.type(locals[i]);
        const bool handle = classifier && i < 2u;
        require(handle ? t.definition == th_def : is_mt_ptr(locals[i]));
    }
    if (classifier) {
        const auto cor_def = scope.find_type(source.image, "System.Reflection", "CorElementType");
        require(table.type(locals[4]).definition == cor_def && locals[5] == locals[4]);
    }
    const auto decoded = il::decode(body.il);
    for (const auto& ins : decoded) {
        require(ins.prefixes.empty(), ins.il_offset);
        const bool receiver = ins.code == il::Code::Callvirt;
        if (!receiver && ins.code != il::Code::Call) {
            continue;
        }
        const Id offset = ins.il_offset;
        if (classifier ? (offset == 0xbdu || offset == 0xc4u || offset == 0xd1u)
                       : (offset == 0x13u || offset == 0x25u || offset == 0x31u || offset == 0x3bu)) {
            continue; // Normal arithmetic helpers and Unsafe.Add<object>.
        }
        ir::ManagedBinding b;
        b.symbol = table.bind_method(caller, ins.operand);
        types::validate_method_constraints(table, b.symbol);
        b.parameters = {array};
        if (!classifier && (offset == 8u || offset == 0x1au)) {
            require(matches_array_projection(scope, table.method(b.symbol).definition, Service::ArrayPayload), offset);
            b.service = static_cast<Id>(Service::ArrayPayload);
            b.value = bytes;
        } else {
            const auto q = query(table, b.symbol);
            require(receiver == (q == Query::CastTarget), offset);
            b.service = query_service;
            b.value = {Kind::I32, table.primitive(2u)};
            switch (q) {
            case Query::View: case Query::Element:
                b.value = array;
                break;
            case Query::TableView: case Query::CanCast: case Query::TypeDesc:
                b.parameters.front().kind = Kind::ByRef;
                if (q == Query::TableView) {
                    b.value = array;
                } else if (q == Query::CanCast) {
                    b.parameters.push_back(array);
                }
                break;
            case Query::Same:
                b.parameters.push_back(array);
                break;
            case Query::ElementKind:
                b.value = {Kind::I32, locals[4]};
                break;
            case Query::CastTarget:
                b.parameters.clear();
                b.owner = b.value = array;
                b.receiver_type = array.type;
                break;
            case Query::Check:
                b.parameters.push_back(object);
                b.value = object;
                break;
            case Query::Value: case Query::Primitive: case Query::Interface:
                break;
            case Query::ReferenceView:
                b.parameters = {bytes};
                b.value = {Kind::ByRef, object.type};
                break;
            default:
                require(false, offset);
                break;
            }
        }
        const auto op = receiver ? ManagedOp::CallVirt : ManagedOp::Call;
        require(proof.uses_.emplace(offset, ArrayAssignmentProof::Use{op, ins.operand, b}).second);
    }
    require(proof.uses_.size() == (classifier ? 25u : 6u));
    if (classifier) {
        using il::Code;
        const auto bad_target = [](Id t) {
            return (t > 0x00u && t <= 0x17u) || (t > 0x43u && t <= 0x52u) || (t > 0xabu && t <= 0xc4u);
        };
        const auto use_query = [&](Id off) -> std::optional<Query> {
            const auto it = proof.uses_.find(off);
            if (it == proof.uses_.end()) return std::nullopt;
            return try_query(table, it->second.binding.symbol);
        };
        std::map<Id, std::size_t> by_off;
        for (std::size_t i = 0; i < decoded.size(); ++i) {
            by_off.emplace(decoded[i].il_offset, i);
        }
        Id stloc_count = 0;
        for (std::size_t i = 0; i < decoded.size(); ++i) {
            const auto& ins = decoded[i];
            if ((ins.code >= Code::Br && ins.code <= Code::BltUn) || ins.code == Code::Leave) {
                require(!bad_target(ins.operand), ins.il_offset);
            } else if (ins.code == Code::Switch) {
                for (const auto t : ins.targets) require(!bad_target(t), ins.il_offset);
            }
            switch (ins.code) {
            case Code::Starg: case Code::Ldarga: case Code::StindRef: case Code::StindI1:
            case Code::StindI2: case Code::StindI4: case Code::StindI8: case Code::StindR4:
            case Code::StindR8: case Code::StindI: case Code::Stobj: case Code::Initobj:
            case Code::Cpobj: case Code::Cpblk: case Code::Initblk: case Code::Calli:
            case Code::Jmp:
                require(false, ins.il_offset);
                break;
            case Code::Stloc: {
                const bool allowed = (ins.il_offset == 0x0bu && ins.operand == 0u) ||
                                     (ins.il_offset == 0x17u && ins.operand == 1u) ||
                                     (ins.il_offset == 0x4au && ins.operand == 2u) ||
                                     (ins.il_offset == 0x52u && ins.operand == 3u) ||
                                     (ins.il_offset == 0xb1u && ins.operand == 4u) ||
                                     (ins.il_offset == 0xb9u && ins.operand == 5u);
                require(allowed, ins.il_offset);
                ++stloc_count;
                break;
            }
            case Code::Ldloca: {
                require(ins.operand <= 1u && i + 1 < decoded.size(), ins.il_offset);
                const auto& next = decoded[i + 1];
                if (next.code == Code::Call) {
                    const auto q = use_query(next.il_offset);
                    require(q && (*q == Query::TypeDesc || *q == Query::TableView), ins.il_offset);
                } else {
                    require(next.code == Code::Ldloc && next.operand <= 1u && i + 2 < decoded.size() &&
                            decoded[i + 2].code == Code::Call &&
                            use_query(decoded[i + 2].il_offset) == Query::CanCast, ins.il_offset);
                }
                break;
            }
            default:
                break;
            }
        }
        require(stloc_count == 6u);
        const auto at = [&](Id off, Code c, Id op = unknown_offset) {
            const auto it = by_off.find(off);
            require(it != by_off.end() && decoded[it->second].code == c &&
                    (op == unknown_offset || decoded[it->second].operand == op), off);
        };
        at(0x00u, Code::Ldarg, 0u); at(0x01u, Code::Call); at(0x06u, Code::Call); at(0x0bu, Code::Stloc, 0u);
        at(0x0cu, Code::Ldarg, 1u); at(0x0du, Code::Call); at(0x12u, Code::Call); at(0x17u, Code::Stloc, 1u);
        at(0x43u, Code::Ldloca, 0u); at(0x45u, Code::Call); at(0x4au, Code::Stloc, 2u);
        at(0x4bu, Code::Ldloca, 1u); at(0x4du, Code::Call); at(0x52u, Code::Stloc, 3u);
        at(0xabu, Code::Ldloc, 2u); at(0xacu, Code::Call); at(0xb1u, Code::Stloc, 4u);
        at(0xb3u, Code::Ldloc, 3u); at(0xb4u, Code::Call); at(0xb9u, Code::Stloc, 5u);
        at(0xbbu, Code::Ldloc, 4u); at(0xbdu, Code::Call);
        at(0xc2u, Code::Ldloc, 5u); at(0xc4u, Code::Call);
        require(use_query(0x01u) == Query::View && use_query(0x0du) == Query::View &&
                use_query(0x06u) == Query::Element && use_query(0x12u) == Query::Element &&
                use_query(0x45u) == Query::TableView && use_query(0x4du) == Query::TableView &&
                use_query(0xacu) == Query::ElementKind && use_query(0xb4u) == Query::ElementKind);
        if (prim_pair) {
            const auto norm0 = table.bind_method(caller, decoded[by_off.at(0xbdu)].operand);
            const auto norm1 = table.bind_method(caller, decoded[by_off.at(0xc4u)].operand);
            require(norm0 == norm1 && is_normalized_integral_helper(table, norm0) &&
                    normalized_integral_cor(r0) == r0 &&
                    normalized_integral_cor(static_cast<std::uint8_t>(r0 + 1u)) == r0);
            for (const auto& ins : decoded) {
                if ((ins.code == Code::Call || ins.code == Code::Callvirt) &&
                    ins.il_offset != 0xbdu && ins.il_offset != 0xc4u) {
                    require(table.bind_method(caller, ins.operand) != norm0, ins.il_offset);
                }
            }
            proof.reduced_ = r0;
            proof.norm_ = norm0;
        }
    }
    return proof;
}

std::optional<Fact> fold_assignment(Table& table, const ir::ManagedBinding& binding,
                                     const Fact* args, Id count) {
    if (!args || !binding.symbol || count != binding.parameters.size() || binding.owner.kind != Kind::Void) {
        return std::nullopt;
    }
    if (binding.service == get_value_query && count == 1u) {
        const auto q = query(table, binding.symbol);
        if (q == Query::TypeDesc) {
            return Fact{FactKind::I32, 0u};
        }
    }
    if (binding.service == primitive_assignment && count == 1u) {
        const auto q = query(table, binding.symbol);
        if (q == Query::TypeDesc || q == Query::Interface) {
            return Fact{FactKind::I32, 0u};
        }
        if (q == Query::Value || q == Query::Primitive) {
            return Fact{FactKind::I32, 1u};
        }
        if (q == Query::ElementKind) {
            if (const auto elem = exact(args[0])) {
                const auto code = primitive_cor_element_const(table, elem);
                if (code) {
                    return Fact{FactKind::I32, code};
                }
            }
            return Fact{FactKind::BelowUnsigned, 26u};
        }
    }
    if (!binding.service && count == 1u && !binding.constrained_type && binding.value.kind == Kind::I32 &&
        args[0].kind == FactKind::I32 && binding.parameters.size() == 1u &&
        binding.parameters[0].kind == Kind::I32 && is_normalized_integral_helper(table, binding.symbol)) {
        return Fact{FactKind::I32, normalized_integral_cor(static_cast<std::uint8_t>(args[0].bits))};
    }
    if (binding.service || count != 2u || binding.constrained_type || binding.value.kind != Kind::I32 ||
        !caller_role(table.scope(), table.method(binding.symbol).definition, classify) ||
        table.method(binding.symbol).result != binding.value.type ||
        !(binding.parameters[0] == ValueType{Kind::Ref, table.core_type("Array")}) ||
        !(binding.parameters[1] == binding.parameters[0])) {
        return std::nullopt;
    }
    const auto r0 = reduced_class(table, args[0]);
    if (r0 != 0u && r0 == reduced_class(table, args[1])) {
        return Fact{FactKind::I32, 0u};
    }
    const auto from = exact(args[0]);
    const auto to = exact(args[1]);
    if (!from || !to || table.type(from).open_definition || table.type(to).open_definition) {
        return std::nullopt;
    }
    // Exact normal-return fact mirroring CanAssignArrayType (06000265).
    // The original call and all checked branches remain in checked IR.
    if (from == to) {
        return Fact{FactKind::I32, 0u};
    }
    if (is_type_desc_element(table, from) || is_type_desc_element(table, to)) {
        return Fact{FactKind::I32, array_element_can_cast(table, from, to) ? 0u : 1u};
    }
    const bool from_val = table.is_value_type(from);
    const bool to_val = table.is_value_type(to);
    if (from_val && !to_val) {
        return Fact{FactKind::I32, array_element_can_cast(table, from, to) ? 3u : 1u};
    }
    if (!from_val && to_val) {
        return Fact{FactKind::I32,
                    (array_element_can_cast(table, from, to) || array_element_can_cast(table, to, from))
                        ? 4u : 1u};
    }
    const auto from_cor = primitive_cor_element_const(table, from);
    const auto to_cor = primitive_cor_element_const(table, to);
    if (from_cor != 0u && to_cor != 0u) {
        if (normalized_integral_cor(from_cor) == normalized_integral_cor(to_cor)) {
            return Fact{FactKind::I32, 0u};
        }
        return Fact{FactKind::I32, can_primitive_widen(from_cor, to_cor) ? 5u : 1u};
    }
    if (array_element_can_cast(table, from, to)) {
        return Fact{FactKind::I32, 0u};
    }
    if (array_element_can_cast(table, to, from) || is_interface(table, to) || is_interface(table, from)) {
        return Fact{FactKind::I32, 2u};
    }
    return Fact{FactKind::I32, 1u};
}

void execute_assignment_query(const ir::ManagedSite& site, vm::ManagedValues& values,
                              vm::ManagedHeap& heap, types::LayoutTable& layouts,
                              bool* wrote_heap) {
    auto& table = heap.instances();
    const bool prim = site.binding.service == primitive_assignment;
    const bool get_val = site.binding.service == get_value_query;
    require((site.binding.service == assignment || prim || get_val) && &layouts == &heap.layouts() &&
            values.belongs_to(heap.heap()) && site.op == ManagedOp::Call &&
            site.binding.owner.kind == Kind::Void && site.result == site.binding.value &&
            !site.binding.constrained_type);
    const auto q = query(table, site.binding.symbol);
    const auto first = site.source;
    const auto dst = site.destination;
    const Id expected_arity =
        (q == Query::PrimitiveWiden) ? 4u :
        (q == Query::UnboxNullable) ? 3u :
        (q == Query::CanCast || q == Query::Same || q == Query::Check ||
         q == Query::IsInstanceOfAny || q == Query::CanPrimitiveWiden) ? 2u :
        (q == Query::ObjectTypeHandle) ? 0u : 1u;
    require(site.count == expected_arity && site.count == site.binding.parameters.size() &&
            first <= UINT32_MAX - site.count);
    if (get_val) {
        require(expected_arity == 1u);
        if (q == Query::ReferenceView) {
            require(site.binding.parameters[0] == ValueType{Kind::ByRef, table.primitive(0x05u)} &&
                    site.result == ValueType{Kind::ByRef, table.primitive(0x1cu)});
            const auto src_addr = values.address(first);
            const auto owner = src_addr.owner();
            array_element(heap, owner);
            const auto len = heap.heap().length(owner);
            const auto full = values.view(vm::ManagedAccess::elements(heap.heap(), owner, 0, len));
            const auto word_bytes = layouts.storage(table.primitive(0x1cu)).size_bytes();
            require(src_addr.are_same(full) &&
                    static_cast<std::uint64_t>(src_addr.size_bytes()) ==
                        static_cast<std::uint64_t>(len) * word_bytes);
            values.set_address(dst, src_addr.read_only());
            return;
        }
        const bool address = q == Query::TypeDesc || q == Query::TableView;
        const auto array_type = table.core_type("Array");
        require(site.binding.parameters[0] == ValueType{address ? Kind::ByRef : Kind::Ref, array_type});
        const auto array = address ? values.address(first).load_reference() : values.reference(first);
        const auto element = any_array_element(heap, array);
        switch (q) {
        case Query::Element: case Query::TableView:
            require(site.result == ValueType{Kind::Ref, array_type});
            values.set_reference(dst, array);
            return;
        case Query::TypeDesc:
            values.set_bits(dst, 0u);
            return;
        case Query::Value:
            values.set_bits(dst, table.is_value_type(element) ? 1u : 0u);
            return;
        default:
            throw Failure{Error::Unsupported, "Unexpected array get-value query"};
        }
    }
    if (prim) {
        if (q == Query::ReferenceView || q == Query::CastTarget || q == Query::Check ||
            q == Query::CanCast || q == Query::IsNullable || q == Query::ContainsGc ||
            q == Query::UnboxNullable || q == Query::BoxedRawData || q == Query::PrimitiveWiden ||
            q == Query::GcFieldBytes || q == Query::FieldBytes || q == Query::ZeroWindowView ||
            q == Query::ObjectTypeHandle || q == Query::IsInstanceOfAny ||
            q == Query::TruePrimitive || q == Query::CanPrimitiveWiden) {
            throw Failure{Error::Unsupported, "Reference assignment query is forbidden on primitive arrays"};
        }
        const bool address = q == Query::TypeDesc || q == Query::TableView;
        const auto array_type = table.core_type("Array");
        const bool pair = q == Query::Same;
        require(site.binding.parameters[0] == ValueType{address ? Kind::ByRef : Kind::Ref, array_type} &&
                (!pair || site.binding.parameters[1] == ValueType{Kind::Ref, array_type}));
        const auto array = address ? values.address(first).load_reference() : values.reference(first);
        const auto element = primitive_array_element(heap, array);
        switch (q) {
        case Query::View: case Query::Element: case Query::TableView:
            require(site.result == ValueType{Kind::Ref, array_type});
            values.set_reference(dst, array);
            return;
        case Query::TypeDesc: case Query::Interface:
            values.set_bits(dst, 0u);
            return;
        case Query::Value: case Query::Primitive:
            values.set_bits(dst, 1u);
            return;
        case Query::Same: {
            const auto other = primitive_array_element(heap, values.reference(first + 1));
            values.set_bits(dst, element == other ? 1u : 0u);
            return;
        }
        case Query::ElementKind: {
            const auto code = primitive_cor_element_const(table, element);
            require(code != 0u);
            values.set_bits(dst, code);
            return;
        }
        default:
            throw Failure{Error::Unsupported, "Unexpected primitive array assignment query"};
        }
    }

    // Generalized Service::ArrayAssignmentQuery (06000265, 06000282-06000285).
    const auto array_type = table.core_type("Array");
    const auto obj_type = table.primitive(0x1cu);
    const auto byte_type = table.primitive(0x05u);
    const auto u32_type = table.primitive(0x09u);

    if (q == Query::ReferenceView) {
        require(site.binding.parameters[0] == ValueType{Kind::ByRef, byte_type} &&
                site.result == ValueType{Kind::ByRef, obj_type} &&
                (site.il_offset == 0x0du || site.il_offset == 0x1au ||
                 site.il_offset == 0x1fu || site.il_offset == 0x2au ||
                 site.il_offset == 0x8cu || site.il_offset == 0xccu));
        const auto src_addr = values.address(first);
        const auto owner = src_addr.owner();
        const auto elem = array_element(heap, owner);
        const auto len = heap.heap().length(owner);
        const auto full = values.view(vm::ManagedAccess::elements(heap.heap(), owner, 0, len));
        const auto word_bytes = layouts.storage(obj_type).size_bytes();
        require(src_addr.are_same(full) &&
                static_cast<std::uint64_t>(src_addr.size_bytes()) ==
                    static_cast<std::uint64_t>(len) * word_bytes);
        if (site.il_offset == 0x0du || site.il_offset == 0x1au) {
            // Source-array reference views (0x06000284 IL_000d, 0x06000282 IL_001a)
            // are strictly read-only; never expose a writable object& into a covariant array.
            values.set_address(dst, src_addr.read_only());
        } else if (site.il_offset == 0x8cu || site.il_offset == 0xccu) {
            // InternalSetValue (0x06000267): runtime defense-in-depth verifying arg 0
            // ownership and arg 1 null / covariant assignability even under folded branches.
            require(owner == values.reference(0));
            const auto val = values.reference(1);
            if (site.il_offset == 0x8cu) {
                require(!val.address);
            } else if (val.address && !types::can_cast(table, heap.type_id(val), elem)) {
                throw Failure{Error::Unsupported, "Unverified covariant array element store"};
            }
            values.copy(dst, first);
        } else {
            values.copy(dst, first);
        }
        return;
    }

    if (q == Query::ZeroWindowView) {
        require(site.il_offset == 0x5cu &&
                site.binding.parameters[0] == ValueType{Kind::ByRef, byte_type} &&
                site.result == ValueType{Kind::ByRef, table.primitive(0x18u)});
        require(!values.reference(1).address);
        if (values.is_null(first) || values.is_null_byref(first)) {
            throw vm::ObjectFault{vm::FaultKind::NullReference};
        }
        const auto src_addr = values.address(first);
        const auto owner = src_addr.owner();
        require(owner == values.reference(0));
        const auto elem = any_array_element(heap, owner);
        require(!table.type(elem).open_definition && table.is_value_type(elem) &&
                !types::is_byref_like(table, elem));
        const auto& storage = layouts.storage(elem);
        const auto elem_size = storage.size_bytes();
        const auto arr_len = heap.heap().length(owner);
        require(elem_size != 0u && arr_len != 0u && !storage.reference_offsets().empty() &&
                !storage.contains_functions() && src_addr.size_bytes() >= elem_size);
        const auto base = values.view(vm::ManagedAccess::elements(heap.heap(), owner, 0, arr_len));
        const auto dist = static_cast<std::int64_t>(base.byte_distance(src_addr));
        require(dist >= 0 &&
                static_cast<std::uint64_t>(dist) < static_cast<std::uint64_t>(arr_len) * elem_size &&
                (static_cast<std::uint64_t>(dist) % elem_size) == 0u);
        values.set_address(dst, src_addr.slice(0, elem_size).stage_zero_window(storage));
        return;
    }

    if (q == Query::ObjectTypeHandle) {
        require(site.result == ValueType{Kind::I32, u32_type});
        values.set_bits(dst, obj_type);
        return;
    }

    if (q == Query::TableView && site.result == ValueType{Kind::I32, u32_type}) {
        if (site.binding.parameters[0] == ValueType{Kind::ByRef, array_type}) {
            const auto arr = values.address(first).load_reference();
            const auto elem = any_array_element(heap, arr);
            require(!table.type(elem).open_definition && !types::is_byref_like(table, elem));
            if (table.is_value_type(elem) && layouts.storage(elem).contains_functions()) {
                throw Failure{Error::Unsupported, "Function-pointer array elements cannot be stored via Array.SetValue"};
            }
            values.set_bits(dst, elem);
            return;
        }
        require(site.binding.parameters[0] == ValueType{Kind::ByRef, u32_type});
        const auto v = static_cast<Id>(values.address(first).load_bits());
        require(v == obj_type);
        values.set_bits(dst, v);
        return;
    }

    if (q == Query::IsInstanceOfAny) {
        require(site.binding.parameters[0] == ValueType{Kind::I32, u32_type} &&
                site.binding.parameters[1] == ValueType{Kind::Ref, obj_type} &&
                site.result == ValueType{Kind::Ref, obj_type});
        const auto elem = static_cast<Id>(values.load_bits(first));
        require(elem != 0u && !table.type(elem).open_definition &&
                !is_type_desc_element(table, elem) && !types::is_byref_like(table, elem));
        const auto val = values.reference(first + 1);
        if (val.address && types::can_cast(table, heap.type_id(val), elem)) {
            values.set_reference(dst, val);
        } else {
            values.set_reference(dst, {});
        }
        return;
    }

    if (q == Query::CanPrimitiveWiden) {
        const auto core = table.scope().core_library();
        require(core.has_value());
        const auto cor_def = table.scope().find_type(*core, "System.Reflection", "CorElementType");
        require(site.binding.parameters[0].kind == Kind::I32 &&
                site.binding.parameters[0].type != 0u &&
                table.type(site.binding.parameters[0].type).definition == cor_def &&
                site.binding.parameters[1] == site.binding.parameters[0] &&
                site.result == ValueType{Kind::I32, table.primitive(0x02u)});
        const auto src_cor = static_cast<std::uint8_t>(values.load_bits(first));
        const auto dst_cor = static_cast<std::uint8_t>(values.load_bits(first + 1));
        values.set_bits(dst, can_primitive_widen(src_cor, dst_cor) ? 1u : 0u);
        return;
    }

    if (q == Query::GcFieldBytes || q == Query::FieldBytes) {
        require(site.binding.parameters[0] == ValueType{Kind::I32, u32_type} &&
                site.result == ValueType{Kind::I32, u32_type});
        const auto elem = static_cast<Id>(values.load_bits(first));
        require(elem != 0u && !table.type(elem).open_definition &&
                table.is_value_type(elem) && !types::is_byref_like(table, elem));
        const auto& storage = layouts.storage(elem);
        const auto sz = storage.size_bytes();
        require(sz != 0u && !storage.contains_functions());
        if (site.il_offset == 0x52u || site.il_offset == 0x75u) {
            require(!values.reference(1).address);
        }
        if (q == Query::GcFieldBytes) {
            require(!storage.reference_offsets().empty());
            const auto word = storage.target().pointer_bytes;
            require((word == 8u || word == 4u) && (sz % word) == 0u);
            // IL_0052 feeds CoreLib's win-x64 hardcoded `ldc.i4 8; div.un` before ClearWithReferences.
            const auto scale = (site.il_offset == 0x52u) ? (8u / word) : 1u;
            require(sz <= UINT32_MAX / scale);
            values.set_bits(dst, sz * scale);
        } else {
            require(storage.reference_offsets().empty());
            values.set_bits(dst, sz);
        }
        return;
    }

    if ((q == Query::Value || q == Query::Primitive || q == Query::TruePrimitive) &&
        site.binding.parameters[0] == ValueType{Kind::I32, u32_type}) {
        require(site.result == ValueType{Kind::I32, table.primitive(0x02u)});
        const auto elem = static_cast<Id>(values.load_bits(first));
        require(elem != 0u && !table.type(elem).open_definition &&
                !is_type_desc_element(table, elem) && !types::is_byref_like(table, elem));
        bool ans = false;
        if (q == Query::Value) {
            ans = table.is_value_type(elem);
        } else if (q == Query::Primitive) {
            ans = is_primitive_element(table, elem);
        } else {
            ans = is_true_primitive(table, elem);
        }
        values.set_bits(dst, ans ? 1u : 0u);
        return;
    }

    if (q == Query::ElementKind && site.binding.parameters[0] == ValueType{Kind::I32, u32_type}) {
        const auto core = table.scope().core_library();
        require(core.has_value());
        const auto cor_def = table.scope().find_type(*core, "System.Reflection", "CorElementType");
        require(site.result.kind == Kind::I32 && site.result.type != 0u &&
                table.type(site.result.type).definition == cor_def);
        const auto elem = static_cast<Id>(values.load_bits(first));
        const auto code = primitive_cor_element_const(table, elem);
        require(code != 0u);
        values.set_bits(dst, code);
        return;
    }

    if (q == Query::IsNullable || q == Query::ContainsGc) {
        require(site.binding.parameters[0] == ValueType{Kind::I32, u32_type} &&
                site.result == ValueType{Kind::I32, table.primitive(0x02u)});
        const auto elem = static_cast<Id>(values.load_bits(first));
        require(elem != 0u && !table.type(elem).open_definition &&
                table.is_value_type(elem) && !types::is_byref_like(table, elem));
        if (q == Query::IsNullable) {
            values.set_bits(dst, layouts.nullable(elem).has_value() ? 1u : 0u);
        } else {
            const auto& storage = layouts.storage(elem);
            values.set_bits(dst, (!storage.reference_offsets().empty() || storage.contains_functions()) ? 1u : 0u);
        }
        return;
    }

    if (q == Query::BoxedRawData) {
        require(site.binding.parameters[0] == ValueType{Kind::Ref, obj_type} &&
                site.result == ValueType{Kind::ByRef, byte_type});
        const auto box = values.reference(first);
        if (!box.address) {
            throw vm::ObjectFault{vm::FaultKind::NullReference};
        }
        require(heap.heap().type(box).shape == gc::HeapShape::Box);
        if (site.il_offset == 0x122u || site.il_offset == 0x13fu ||
            site.il_offset == 0x19cu || site.il_offset == 0x1b0u) {
            // InternalSetValue (0x06000267): runtime defense-in-depth verifying arg 0/arg 1
            // nominal compatibility, GC-map alignment, and fnptr refusal even under folded branches.
            require(box == values.reference(1));
            const auto elem = any_array_element(heap, values.reference(0));
            const auto box_type = heap.type_id(box);
            const auto& elem_storage = layouts.storage(elem);
            require(table.is_value_type(elem) && !elem_storage.contains_functions());
            if (site.il_offset == 0x122u) {
                require(box_type == elem && !layouts.nullable(elem).has_value() &&
                        !elem_storage.reference_offsets().empty());
            } else if (site.il_offset == 0x13fu) {
                require(box_type == elem && !layouts.nullable(elem).has_value() &&
                        elem_storage.reference_offsets().empty());
            } else if (site.il_offset == 0x19cu) {
                const auto src_cor = primitive_cor_element_const(table, box_type);
                const auto dst_cor = primitive_cor_element_const(table, elem);
                require(is_true_primitive(table, elem) && src_cor != 0u && src_cor == dst_cor &&
                        elem_storage.size_bytes() == layouts.storage(box_type).size_bytes());
            } else {
                const auto src_cor = primitive_cor_element_const(table, box_type);
                const auto dst_cor = primitive_cor_element_const(table, elem);
                require(is_true_primitive(table, elem) && src_cor != 0u && dst_cor != 0u &&
                        src_cor != dst_cor && can_primitive_widen(src_cor, dst_cor));
            }
        }
        values.set_address(dst, values.view(vm::ManagedAccess::payload(heap.heap(), box)).read_only());
        return;
    }

    if (q == Query::UnboxNullable) {
        require(site.binding.parameters[0] == ValueType{Kind::ByRef, byte_type} &&
                site.binding.parameters[1] == ValueType{Kind::I32, u32_type} &&
                site.binding.parameters[2] == ValueType{Kind::Ref, obj_type} &&
                site.result == ValueType{});
        if (values.is_null(first) || values.is_null_byref(first)) {
            throw vm::ObjectFault{vm::FaultKind::NullReference};
        }
        const auto dst_addr = values.address(first);
        const auto dst_elem = static_cast<Id>(values.load_bits(first + 1));
        const auto box = values.reference(first + 2);
        const auto owner = dst_addr.owner();
        const auto owner_elem = any_array_element(heap, owner);
        require(owner_elem == dst_elem);
        if (site.il_offset == 0x104u) {
            require(!layouts.storage(dst_elem).contains_functions());
        }
        const auto shape = layouts.nullable(dst_elem);
        require(shape.has_value());
        const auto inner = shape->underlying;
        require(!table.type(inner).open_definition && table.is_value_type(inner) &&
                !types::is_byref_like(table, inner) && !layouts.nullable(inner).has_value());
        const auto elem_size = layouts.storage(dst_elem).size_bytes();
        const auto arr_len = heap.heap().length(owner);
        require(elem_size != 0u && arr_len != 0u && dst_addr.size_bytes() >= elem_size);
        if (elem_size > vm::ManagedAccess::max_batch_bytes) {
            throw Failure{Error::LimitExceeded, "UnboxNullable payload exceeds transfer batch limit"};
        }
        const auto base = values.view(vm::ManagedAccess::elements(heap.heap(), owner, 0, arr_len));
        const auto dist = static_cast<std::int64_t>(base.byte_distance(dst_addr));
        require(dist >= 0 &&
                static_cast<std::uint64_t>(dist) < static_cast<std::uint64_t>(arr_len) * elem_size &&
                (static_cast<std::uint64_t>(dist) % elem_size) == 0u);
        if (!box.address) {
            dst_addr.slice(0, elem_size).clear();
            if (wrote_heap) *wrote_heap = true;
            return;
        }
        if (heap.heap().type(box).shape != gc::HeapShape::Box || heap.type_id(box) != inner) {
            throw vm::ObjectFault{vm::FaultKind::InvalidCast};
        }
        const auto val_size = layouts.storage(inner).size_bytes();
        require(val_size != 0u && shape->value_offset <= elem_size &&
                val_size <= elem_size - shape->value_offset &&
                shape->has_value_offset < elem_size);
        dst_addr.slice(shape->has_value_offset, 1u).store_bits(1u);
        dst_addr.slice(shape->value_offset, val_size)
            .copy_from(values.view(vm::ManagedAccess::payload(heap.heap(), box)));
        if (wrote_heap) *wrote_heap = true;
        return;
    }

    if (q == Query::PrimitiveWiden) {
        const auto core = table.scope().core_library();
        require(core.has_value());
        const auto cor_def = table.scope().find_type(*core, "System.Reflection", "CorElementType");
        require(site.binding.parameters[0] == ValueType{Kind::ByRef, byte_type} &&
                site.binding.parameters[1] == ValueType{Kind::ByRef, byte_type} &&
                site.binding.parameters[2].kind == Kind::I32 &&
                site.binding.parameters[2].type != 0u &&
                table.type(site.binding.parameters[2].type).definition == cor_def &&
                site.binding.parameters[3] == site.binding.parameters[2] &&
                site.result == ValueType{});
        if (values.is_null(first) || values.is_null_byref(first) ||
            values.is_null(first + 1) || values.is_null_byref(first + 1)) {
            throw vm::ObjectFault{vm::FaultKind::NullReference};
        }
        const auto src_addr = values.address(first);
        const auto dst_addr = values.address(first + 1);
        const auto src_cor = static_cast<std::uint8_t>(values.load_bits(first + 2));
        const auto dst_cor = static_cast<std::uint8_t>(values.load_bits(first + 3));
        require(src_cor != dst_cor && can_primitive_widen(src_cor, dst_cor));
        const auto src_size = primitive_cor_size(src_cor);
        const auto dst_size = primitive_cor_size(dst_cor);
        require(src_size != 0u && dst_size != 0u);
        const auto src_owner = src_addr.owner();
        const auto dst_owner = dst_addr.owner();
        const bool src_is_box = heap.heap().type(src_owner).shape == gc::HeapShape::Box;
        const auto src_elem = src_is_box ? heap.type_id(src_owner) : any_array_element(heap, src_owner);
        const auto dst_elem = any_array_element(heap, dst_owner);
        require(primitive_cor_element_const(table, src_elem) == src_cor &&
                primitive_cor_element_const(table, dst_elem) == dst_cor &&
                (!src_is_box || is_true_primitive(table, dst_elem)) &&
                layouts.storage(src_elem).size_bytes() == src_size &&
                layouts.storage(dst_elem).size_bytes() == dst_size &&
                layouts.storage(src_elem).reference_offsets().empty() &&
                layouts.storage(dst_elem).reference_offsets().empty() &&
                !layouts.storage(src_elem).contains_functions() &&
                !layouts.storage(dst_elem).contains_functions());
        if (src_is_box) {
            const auto pay = values.view(vm::ManagedAccess::payload(heap.heap(), src_owner));
            require(src_addr.are_same(pay) && src_addr.size_bytes() == src_size);
        } else {
            const auto src_len = heap.heap().length(src_owner);
            require(src_len != 0u && src_addr.size_bytes() >= src_size);
            const auto src_base = values.view(vm::ManagedAccess::elements(heap.heap(), src_owner, 0, src_len));
            const auto src_dist = static_cast<std::int64_t>(src_base.byte_distance(src_addr));
            require(src_dist >= 0 &&
                    static_cast<std::uint64_t>(src_dist) < static_cast<std::uint64_t>(src_len) * src_size &&
                    (static_cast<std::uint64_t>(src_dist) % src_size) == 0u);
        }
        const auto dst_len = heap.heap().length(dst_owner);
        require(dst_len != 0u && dst_addr.size_bytes() >= dst_size);
        const auto dst_base = values.view(vm::ManagedAccess::elements(heap.heap(), dst_owner, 0, dst_len));
        const auto dst_dist = static_cast<std::int64_t>(dst_base.byte_distance(dst_addr));
        require(dst_dist >= 0 &&
                static_cast<std::uint64_t>(dst_dist) < static_cast<std::uint64_t>(dst_len) * dst_size &&
                (static_cast<std::uint64_t>(dst_dist) % dst_size) == 0u);
        const auto src_slice = src_addr.slice(0, src_size);
        const auto dst_slice = dst_addr.slice(0, dst_size);
        require(!src_slice.contains_reference() && !src_slice.contains_function() &&
                !dst_slice.contains_reference() && !dst_slice.contains_function());
        const auto raw_in = src_slice.load_bits();
        const auto raw_out = widen_primitive_bits(raw_in, src_cor, dst_cor);
        dst_slice.store_bits(raw_out);
        if (wrote_heap) *wrote_heap = true;
        return;
    }

    if (q == Query::View && site.result == ValueType{Kind::I32, u32_type}) {
        require(site.binding.parameters[0] == ValueType{Kind::Ref, obj_type});
        const auto box = values.reference(first);
        if (!box.address) {
            throw vm::ObjectFault{vm::FaultKind::NullReference};
        }
        values.set_bits(dst, heap.type_id(box));
        return;
    }

    if (q == Query::CastTarget && site.result == ValueType{Kind::I32, u32_type}) {
        require(site.binding.parameters[0] == ValueType{Kind::Ref, array_type});
        const auto elem = any_array_element(heap, values.reference(first));
        require(!table.type(elem).open_definition && table.is_value_type(elem) &&
                !types::is_byref_like(table, elem));
        values.set_bits(dst, elem);
        return;
    }

    const bool address = q == Query::CanCast || q == Query::TypeDesc || q == Query::TableView;
    const bool pair = q == Query::CanCast || q == Query::Same || q == Query::Check;
    require(site.binding.parameters[0] == ValueType{address ? Kind::ByRef : Kind::Ref, array_type} &&
            (!pair || site.binding.parameters[1] == ValueType{Kind::Ref,
                q == Query::Check ? obj_type : array_type}));
    const auto array = address ? values.address(first).load_reference() : values.reference(first);
    switch (q) {
    case Query::View: case Query::Element:
        require(site.result == ValueType{Kind::Ref, array_type});
        (void)any_sz_array_element(heap, array);
        values.set_reference(dst, array);
        return;
    case Query::CastTarget: case Query::TableView:
        require(site.result == ValueType{Kind::Ref, array_type});
        (void)any_array_element(heap, array);
        values.set_reference(dst, array);
        return;
    case Query::TypeDesc: {
        const auto elem = any_sz_array_element(heap, array);
        values.set_bits(dst, is_type_desc_element(table, elem) ? 1u : 0u);
        return;
    }
    case Query::Value: {
        const auto elem = any_array_element(heap, array);
        values.set_bits(dst, table.is_value_type(elem) ? 1u : 0u);
        return;
    }
    case Query::Primitive: {
        const auto elem = any_array_element(heap, array);
        values.set_bits(dst, is_primitive_element(table, elem) ? 1u : 0u);
        return;
    }
    case Query::ElementKind: {
        const auto elem = any_array_element(heap, array);
        const auto code = primitive_cor_element_const(table, elem);
        require(code != 0u);
        values.set_bits(dst, code);
        return;
    }
    case Query::Interface: {
        const auto elem = any_array_element(heap, array);
        values.set_bits(dst, is_interface(table, elem) ? 1u : 0u);
        return;
    }
    case Query::Same: case Query::CanCast: {
        const auto elem0 = any_sz_array_element(heap, array);
        const auto elem1 = any_sz_array_element(heap, values.reference(first + 1));
        values.set_bits(dst,
            (q == Query::Same ? (elem0 == elem1) : array_element_can_cast(table, elem0, elem1)) ? 1u : 0u);
        return;
    }
    case Query::Check: {
        require(site.result == ValueType{Kind::Ref, obj_type});
        const auto elem = array_element(heap, array);
        // ChkCastAny is precisely a single castclass check. stind.ref is
        // still a separate instruction in the original managed loop.
        const auto value = values.reference(first + 1);
        if (value.address && !types::can_cast(table, heap.type_id(value), elem)) {
            throw vm::ObjectFault{vm::FaultKind::InvalidCast};
        }
        values.set_reference(dst, value);
        return;
    }
    default:
        throw Failure{Error::Unsupported, "Unsupported array assignment query"};
    }
}

bool valid_assignment_consumers(const Table& table, Id caller, const ir::CheckedMethod& checked) {
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core) return false;
    const auto def = table.method(caller).definition;
    const bool is_cast = caller_role(scope, def, cast_each);
    const bool is_box = caller_role(scope, def, box_each);
    const bool is_unbox = caller_role(scope, def, unbox_each);
    const bool is_set_value = caller_role(scope, def, internal_set_value);
    if (!is_cast && !is_box && !is_unbox && !is_set_value) {
        return true;
    }
    const auto n = static_cast<Id>(checked.instructions.size());
    const auto is_branch_op = [](ir::Op op) noexcept {
        return (op >= ir::Op::Br && op <= ir::Op::BltUn) ||
               op == ir::Op::Bge64 || op == ir::Op::Bgt64 ||
               op == ir::Op::Ble64 || op == ir::Op::Blt64 ||
               (op >= ir::Op::BeqF32 && op <= ir::Op::BltUnF64);
    };
    const auto same_block = [&](Id start, Id len) {
        if (len == 0u || start >= n || len > n - start) return false;
        bool in_block = false;
        for (const auto& b : checked.blocks) {
            if (b.first <= start && len <= b.count && start - b.first <= b.count - len) {
                in_block = true;
                break;
            }
        }
        if (!in_block) return false;
        const Id end = start + len;
        for (Id k = start; k + 1u < end; ++k) {
            const auto op = checked.instructions[k].op;
            if (is_branch_op(op) || op == ir::Op::Ret || op == ir::Op::RetVoid) {
                return false;
            }
        }
        for (Id k = 0; k < n; ++k) {
            const auto& ins = checked.instructions[k];
            if (is_branch_op(ins.op) && ins.z > start && ins.z < end) {
                return false;
            }
        }
        return true;
    };
    const auto site_at = [&](Id idx) -> const ir::ManagedSite* {
        if (idx >= n) return nullptr;
        const auto& ins = checked.instructions[idx];
        if (ins.op != ir::Op::Managed || ins.y >= checked.sites.size()) return nullptr;
        const auto& s = checked.sites[ins.y];
        if (s.il_offset != ins.il_offset || s.source != ins.x || s.count != ins.z) return nullptr;
        return &s;
    };
    const auto writes_reg = [&](Id idx, Id reg) {
        const auto& ins = checked.instructions[idx];
        if (ins.op == ir::Op::Managed) {
            const auto* s = site_at(idx);
            if (!s) return true;
            return (s->op == ManagedOp::Copy || s->result.kind != Kind::Void) && s->destination == reg;
        }
        if (ins.op == ir::Op::Nop || ins.op == ir::Op::Ret || ins.op == ir::Op::RetVoid ||
            ins.op == ir::Op::StoreStatic || is_branch_op(ins.op)) {
            return false;
        }
        return ins.x == reg;
    };
    const auto copy_at = [&](Id idx, Id off, Id src_slot, Id dst_slot) {
        const auto* s = site_at(idx);
        return s && s->op == ManagedOp::Copy && !s->binding.service && s->il_offset == off &&
               s->count == 1u && s->source == src_slot && s->destination == dst_slot;
    };
    const auto is_obj_ref = [&](ValueType v) {
        return v.kind == Kind::Ref && !v.readonly_byref && v.type != 0u &&
               table.type(v.type).element == 0x1cu;
    };
    const auto is_service_call = [&](Id idx, Id off, Service svc) -> const ir::ManagedSite* {
        const auto* s = site_at(idx);
        if (!s || s->op != ManagedOp::Call || s->il_offset != off ||
            s->binding.service != static_cast<Id>(svc)) {
            return nullptr;
        }
        return s;
    };
    const auto is_query_call = [&](Id idx, Id off, Query expected_q) -> const ir::ManagedSite* {
        const auto* s = is_service_call(idx, off, Service::ArrayAssignmentQuery);
        if (!s || !clean_call_binding(*s) || !roots_cover_managed_params(*s)) return nullptr;
        const auto q = try_query(table, s->binding.symbol);
        return (q && *q == expected_q) ? s : nullptr;
    };

    if (is_set_value) {
        if (checked.argument_count != 3u || checked.local_count != 13u ||
            checked.returns_value || !checked.regions.empty()) {
            return false;
        }
        const auto target_is_il = [&](Id z, Id expected_il) {
            return z < n && checked.instructions[z].il_offset == expected_il;
        };
        const auto find_proof = [&](Id off) -> const ir::BranchProof* {
            const ir::BranchProof* found = nullptr;
            for (const auto& p : checked.proofs) {
                if (p.il_offset == off) {
                    if (found) return nullptr;
                    found = &p;
                }
            }
            return found;
        };
        const auto ref_truth = [](Fact value) -> int {
            switch (value.kind) {
            case FactKind::Null:
                return 0;
            case FactKind::Array:
            case FactKind::NonzeroWord:
            case FactKind::StringLiteral:
            case FactKind::NonEmptyString:
            case FactKind::NonNull:
            case FactKind::Type:
                return 1;
            default:
                return -1;
            }
        };
        const auto ref_branch_proof = [&](Id off, ir::Op expected_op, bool taken, Id target_il, Id fall_il) {
            const auto* p = find_proof(off);
            if (!p || p->op != expected_op || p->taken != taken ||
                p->target_il != target_il || p->fallthrough_il != fall_il) {
                return false;
            }
            const int truth_val = ref_truth(p->left);
            if (truth_val < 0) return false;
            return (truth_val != 0) == (taken == (expected_op == ir::Op::Brtrue));
        };
        const auto i32_branch_proof = [&](Id off, ir::Op expected_op, bool taken, Id target_il, Id fall_il) {
            const auto* p = find_proof(off);
            if (!p || p->op != expected_op || p->taken != taken ||
                p->target_il != target_il || p->fallthrough_il != fall_il) {
                return false;
            }
            if (expected_op == ir::Op::Brtrue || expected_op == ir::Op::Brfalse) {
                return p->left.kind == FactKind::I32 &&
                       ((p->left.bits != 0u) == (taken == (expected_op == ir::Op::Brtrue)));
            }
            if (expected_op == ir::Op::Beq) {
                return p->left.kind == FactKind::I32 && p->right.kind == FactKind::I32 &&
                       ((p->left.bits == p->right.bits) == taken);
            }
            if (expected_op == ir::Op::BneUn) {
                return p->left.kind == FactKind::I32 && p->right.kind == FactKind::I32 &&
                       ((p->left.bits != p->right.bits) == taken);
            }
            return false;
        };
        const auto check_sink_br = [&](Id idx, Id off) {
            if (idx >= n) return false;
            const auto& br = checked.instructions[idx];
            return br.op == ir::Op::Br && br.il_offset == off &&
                   br.x == 0u && br.y == 0u && target_is_il(br.z, 0x1c0u);
        };
        const auto safe_is_true_primitive = [&](Id tid) {
            if (!tid) return false;
            try {
                return is_true_primitive(table, tid);
            } catch (const Failure&) {
                return false;
            }
        };

        Id w[16] = {};
        Id iw[16] = {};
        for (Id k = 0; k < 16u; ++k) iw[k] = UINT32_MAX;
        Id n_td = 0, i_td = UINT32_MAX;
        Id n_val1 = 0, i_val1 = UINT32_MAX;
        Id n_cg1 = 0, i_cg1 = UINT32_MAX;
        Id n_val2 = 0, i_val2 = UINT32_MAX;
        Id n_nul = 0, i_nul = UINT32_MAX;
        Id n_cg2 = 0, i_cg2 = UINT32_MAX;
        Id n_zw = 0, i_zw = UINT32_MAX;
        Id n_cwr = 0, i_cwr = UINT32_MAX;
        Id n_cwor = 0, i_cwor = UINT32_MAX;
        Id n_rv1 = 0, i_rv1 = UINT32_MAX;
        Id n_st1 = 0, i_st1 = UINT32_MAX;
        Id n_rv2 = 0, i_rv2 = UINT32_MAX;
        Id n_st2 = 0, i_st2 = UINT32_MAX;
        Id n_un = 0, i_un = UINT32_MAX;
        Id n_b1 = 0, i_b1 = UINT32_MAX, n_m1 = 0, i_m1 = UINT32_MAX;
        Id n_b2 = 0, i_b2 = UINT32_MAX, n_m2 = 0, i_m2 = UINT32_MAX;
        Id n_b3 = 0, i_b3 = UINT32_MAX, n_m3 = 0, i_m3 = UINT32_MAX;
        Id n_b4 = 0, i_b4 = UINT32_MAX, n_pw = 0, i_pw = UINT32_MAX;
        Id n_iia1 = 0, i_iia1 = UINT32_MAX;
        Id n_iia2 = 0, i_iia2 = UINT32_MAX;
        Id n_tv2 = 0, i_tv2 = UINT32_MAX;
        Id n_prim = 0, i_prim = UINT32_MAX;
        Id n_tprim = 0, i_tprim = UINT32_MAX;
        Id n_cpw = 0, i_cpw = UINT32_MAX;
        Id n_197 = 0, i_197 = UINT32_MAX;
        Id n_thr1 = 0, n_thr2 = 0, n_thr3 = 0;
        bool has_null_body = false;
        bool has_null_vt = false;
        bool has_null_ref = false;
        bool has_nonnull_body = false;
        bool has_nonnull_ref = false;
        bool has_nonnull_vt = false;
        bool has_ref_throw = false;
        bool has_widen_cast_throw = false;
        bool has_widen_arg_throw = false;
        bool has_val_match_body = false;
        bool has_nonnull_struct = false;
        bool has_widen_body = false;
        bool has_widen_after_cast = false;
        bool has_widen_copy = false;

        for (Id i = 0; i < n; ++i) {
            const auto& ins = checked.instructions[i];
            if (ins.op == ir::Op::Call || ins.op == ir::Op::LoadStatic || ins.op == ir::Op::StoreStatic) {
                return false;
            }
            if (is_branch_op(ins.op)) {
                switch (ins.il_offset) {
                case 0x15u: case 0x2eu: case 0x36u: case 0x4fu: case 0x6fu: case 0x86u:
                case 0x99u: case 0xa4u: case 0xb5u: case 0xbeu: case 0xd9u: case 0xf6u:
                case 0xfeu: case 0x109u: case 0x114u: case 0x12eu: case 0x14bu: case 0x159u:
                case 0x161u: case 0x186u: case 0x197u: case 0x1adu:
                    break;
                default:
                    return false;
                }
            }
            if (ins.il_offset == 0x197u) {
                ++n_197;
                i_197 = i;
            }
            for (Id reg = 0; reg < 16u; ++reg) {
                if (writes_reg(i, reg)) {
                    ++w[reg];
                    iw[reg] = i;
                }
            }
            if (ins.il_offset >= 0x30u && ins.il_offset <= 0x99u) has_null_body = true;
            if (ins.il_offset >= 0x38u && ins.il_offset <= 0x86u) has_null_vt = true;
            if (ins.il_offset >= 0x8bu && ins.il_offset <= 0x99u) has_null_ref = true;
            if (ins.il_offset >= 0x9eu && ins.il_offset <= 0x1bbu) has_nonnull_body = true;
            if (ins.il_offset >= 0xa6u && ins.il_offset <= 0xd9u) has_nonnull_ref = true;
            if (ins.il_offset >= 0xdeu && ins.il_offset <= 0x1bbu) has_nonnull_vt = true;
            if (ins.il_offset >= 0xf8u && ins.il_offset <= 0x14bu) has_val_match_body = true;
            if (ins.il_offset >= 0x10eu && ins.il_offset <= 0x14bu) has_nonnull_struct = true;
            if (ins.il_offset >= 0x14du && ins.il_offset <= 0x1bbu) has_widen_body = true;
            if (ins.il_offset >= 0x16eu && ins.il_offset <= 0x1bbu) has_widen_after_cast = true;
            if (ins.il_offset >= 0x193u && ins.il_offset <= 0x1bbu) has_widen_copy = true;
            if (ins.op != ir::Op::Managed) continue;
            const auto* s = site_at(i);
            if (!s) return false;
            const Id off = s->il_offset;
            switch (s->op) {
            case ManagedOp::Copy:
                if (s->binding.service) return false;
                break;
            case ManagedOp::Address:
                if (s->binding.service || s->count != 1u) return false;
                if (!(((off == 0x0eu || off == 0x25u) && s->source == 4u) ||
                      (off == 0xaeu && s->source == 10u))) {
                    return false;
                }
                break;
            case ManagedOp::Null:
                if (s->binding.service || off != 0x97u || s->count != 0u) return false;
                break;
            case ManagedOp::Numeric:
                if (s->binding.service || off != 0x69u ||
                    s->binding.numeric != ir::Numeric::DivUn || s->count != 2u) {
                    return false;
                }
                break;
            case ManagedOp::StoreIndirect:
                if (s->binding.service || s->count != 2u || !is_obj_ref(s->binding.value)) return false;
                if (off == 0x98u) { ++n_st1; i_st1 = i; }
                else if (off == 0xd8u) { ++n_st2; i_st2 = i; }
                else return false;
                break;
            case ManagedOp::NewObject:
                if (s->binding.service) return false;
                if (off == 0xc5u) has_ref_throw = true;
                else if (off == 0x168u) has_widen_cast_throw = true;
                else if (off == 0x18du) has_widen_arg_throw = true;
                else return false;
                break;
            case ManagedOp::Throw:
                if (s->binding.service) return false;
                if (off == 0xcau) { ++n_thr1; has_ref_throw = true; }
                else if (off == 0x16du) { ++n_thr2; has_widen_cast_throw = true; }
                else if (off == 0x192u) { ++n_thr3; has_widen_arg_throw = true; }
                else return false;
                break;
            case ManagedOp::Call: {
                if (!s->binding.service) {
                    if (!s->binding.symbol) return false;
                    const auto td = table.method(s->binding.symbol).definition;
                    if (td.image != *core) return false;
                    if (off == 0x19u && td.token == 0x06002480u) break;
                    if (off == 0x6au && td.token == 0x06001eb7u) { ++n_cwr; i_cwr = i; break; }
                    if (off == 0x81u && td.token == 0x06001eacu) { ++n_cwor; i_cwor = i; break; }
                    if (off == 0xc0u && td.token == 0x0600222au) { has_ref_throw = true; break; }
                    if (off == 0x129u && td.token == 0x0600036cu) { ++n_m1; i_m1 = i; break; }
                    if (off == 0x146u && td.token == 0x06001eabu) { ++n_m2; i_m2 = i; break; }
                    if (off == 0x163u && td.token == 0x0600222au) { has_widen_cast_throw = true; break; }
                    if (off == 0x188u && td.token == 0x06002017u) { has_widen_arg_throw = true; break; }
                    if (off == 0x1a8u && td.token == 0x06001eabu) { ++n_m3; i_m3 = i; break; }
                    if (off == 0x1c1u && td.token == 0x060005e0u) break;
                    return false;
                }
                const auto svc = static_cast<Service>(s->binding.service);
                if (svc == Service::ArrayTypeView) {
                    if (off != 0x01u) return false;
                } else if (svc == Service::ArrayPayload) {
                    if (off != 0x1fu) return false;
                } else if (svc == Service::ArrayComponentSize) {
                    if (off != 0x3bu && off != 0xe1u && off != 0x1a2u) return false;
                } else if (svc == Service::AddNativeInt) {
                    if (off != 0x42u && off != 0xe8u) return false;
                } else if (svc == Service::AddNativeUInt) {
                    if (off != 0x92u && off != 0xd2u) return false;
                } else if (svc == Service::ArrayAssignmentQuery) {
                    if (!clean_call_binding(*s) || !roots_cover_managed_params(*s)) return false;
                    const auto q = try_query(table, s->binding.symbol);
                    if (!q) return false;
                    if (*q == Query::ZeroWindowView) {
                        if (off != 0x5cu) return false;
                        ++n_zw; i_zw = i;
                    } else if (*q == Query::ReferenceView) {
                        if (off == 0x8cu) { ++n_rv1; i_rv1 = i; }
                        else if (off == 0xccu) { ++n_rv2; i_rv2 = i; }
                        else return false;
                    } else if (*q == Query::UnboxNullable) {
                        if (off != 0x104u) return false;
                        ++n_un; i_un = i;
                    } else if (*q == Query::BoxedRawData) {
                        if (off == 0x122u) { ++n_b1; i_b1 = i; }
                        else if (off == 0x13fu) { ++n_b2; i_b2 = i; }
                        else if (off == 0x19cu) { ++n_b3; i_b3 = i; }
                        else if (off == 0x1b0u) { ++n_b4; i_b4 = i; }
                        else return false;
                    } else if (*q == Query::PrimitiveWiden) {
                        if (off != 0x1bbu) return false;
                        ++n_pw; i_pw = i;
                    } else if (*q == Query::IsInstanceOfAny) {
                        if (off == 0xb9u) { ++n_iia1; i_iia1 = i; }
                        else if (off == 0xf1u) { ++n_iia2; i_iia2 = i; }
                        else return false;
                    } else if (*q == Query::TypeDesc) {
                        if (off != 0x10u) return false;
                        ++n_td; i_td = i;
                    } else if (*q == Query::TableView) {
                        if (off == 0x27u) {
                            // Validated via iw[6].
                        } else if (off == 0xb0u) {
                            ++n_tv2; i_tv2 = i;
                        } else {
                            return false;
                        }
                    } else if (*q == Query::Value) {
                        if (off == 0x31u) { ++n_val1; i_val1 = i; }
                        else if (off == 0x9fu) { ++n_val2; i_val2 = i; }
                        else return false;
                    } else if (*q == Query::ContainsGc) {
                        if (off == 0x4au) { ++n_cg1; i_cg1 = i; }
                        else if (off == 0x10fu) { ++n_cg2; i_cg2 = i; }
                        else return false;
                    } else if (*q == Query::IsNullable) {
                        if (off != 0xf9u) return false;
                        ++n_nul; i_nul = i;
                    } else if (*q == Query::Primitive) {
                        if (off != 0x154u) return false;
                        ++n_prim; i_prim = i;
                    } else if (*q == Query::TruePrimitive) {
                        if (off != 0x15cu) return false;
                        ++n_tprim; i_tprim = i;
                    } else if (*q == Query::CanPrimitiveWiden) {
                        if (off != 0x181u) return false;
                        ++n_cpw; i_cpw = i;
                    } else if (*q == Query::Element) {
                        if (off != 0x08u) return false;
                    } else if (*q == Query::ObjectTypeHandle) {
                        if (off != 0xa7u) return false;
                    } else if (*q == Query::GcFieldBytes) {
                        if (off != 0x52u && off != 0x117u) return false;
                    } else if (*q == Query::FieldBytes) {
                        if (off != 0x75u && off != 0x134u) return false;
                    } else if (*q == Query::View) {
                        if (off != 0x14eu) return false;
                    } else if (*q == Query::ElementKind) {
                        if (off != 0x16eu && off != 0x176u) return false;
                    } else {
                        return false;
                    }
                } else {
                    return false;
                }
                break;
            }
            default:
                return false;
            }
        }

        // Immutable args 0, 1, 2; mandatory header locals 0..3 written once; optional locals at most once.
        if (w[0] || w[1] || w[2] || w[3] != 1u || w[4] != 1u || w[5] != 1u || w[6] != 1u) {
            return false;
        }
        for (Id reg = 7u; reg < 16u; ++reg) {
            if (w[reg] > 1u) return false;
        }
        if (n_td != 1u || n_val1 > 1u || n_cg1 > 1u || n_val2 > 1u || n_nul > 1u || n_cg2 > 1u ||
            n_197 > 1u) {
            return false;
        }

        // Header provenance: loc 0 (slot 3), loc 1 (slot 4), TypeDesc(0x10)->IL_0015, loc 2 (slot 5),
        // loc 3 (slot 6), and null-vs-nonnull dispatch IL_002e.
        if (iw[3] < 2u || !same_block(iw[3] - 2u, 3u)) return false;
        const auto* s_tv0 = is_service_call(iw[3] - 1u, 0x01u, Service::ArrayTypeView);
        if (!s_tv0 || s_tv0->count != 1u || !copy_at(iw[3] - 2u, 0x00u, 0u, s_tv0->source) ||
            !copy_at(iw[3], 0x06u, s_tv0->destination, 3u)) return false;

        if (iw[4] < 2u || !same_block(iw[4] - 2u, 3u)) return false;
        const auto* s_el = is_query_call(iw[4] - 1u, 0x08u, Query::Element);
        if (!s_el || s_el->count != 1u || !copy_at(iw[4] - 2u, 0x07u, 3u, s_el->source) ||
            !copy_at(iw[4], 0x0du, s_el->destination, 4u)) return false;

        if (i_td < 1u || i_td + 1u >= n || !same_block(i_td - 1u, 3u)) return false;
        const auto* s_addr0 = site_at(i_td - 1u);
        const auto* s_td = is_query_call(i_td, 0x10u, Query::TypeDesc);
        const auto& br15 = checked.instructions[i_td + 1u];
        if (!s_addr0 || s_addr0->op != ManagedOp::Address || s_addr0->il_offset != 0x0eu ||
            s_addr0->source != 4u || !s_td || s_td->count != 1u ||
            s_addr0->destination != s_td->source || br15.il_offset != 0x15u) {
            return false;
        }
        if (br15.op == ir::Op::Br) {
            if (br15.x != 0u || br15.y != 0u || !target_is_il(br15.z, 0x1eu) ||
                !i32_branch_proof(0x15u, ir::Op::Brfalse, true, 0x1eu, 0x17u)) {
                return false;
            }
        } else if (br15.op == ir::Op::Brfalse) {
            if (br15.x != s_td->destination || br15.y != 0u || !target_is_il(br15.z, 0x1eu)) {
                return false;
            }
        } else {
            return false;
        }

        if (iw[5] < 2u || !same_block(iw[5] - 2u, 3u)) return false;
        const auto* s_pay = is_service_call(iw[5] - 1u, 0x1fu, Service::ArrayPayload);
        if (!s_pay || s_pay->count != 1u || !copy_at(iw[5] - 2u, 0x1eu, 0u, s_pay->source) ||
            !copy_at(iw[5], 0x24u, s_pay->destination, 5u)) return false;

        if (iw[6] < 2u || iw[6] + 2u >= n || !same_block(iw[6] - 2u, 5u)) return false;
        const auto* s_addr1 = site_at(iw[6] - 2u);
        const auto* s_tv1 = is_query_call(iw[6] - 1u, 0x27u, Query::TableView);
        const auto& mv6 = checked.instructions[iw[6]];
        const auto* s_ld1 = site_at(iw[6] + 1u);
        const auto& br2e = checked.instructions[iw[6] + 2u];
        if (!s_addr1 || s_addr1->op != ManagedOp::Address || s_addr1->il_offset != 0x25u ||
            s_addr1->source != 4u || !s_tv1 || s_tv1->count != 1u ||
            s_addr1->destination != s_tv1->source || mv6.op != ir::Op::Move ||
            mv6.il_offset != 0x2cu || mv6.x != 6u || mv6.y != s_tv1->destination ||
            !s_ld1 || s_ld1->op != ManagedOp::Copy || s_ld1->binding.service ||
            s_ld1->il_offset != 0x2du || s_ld1->count != 1u || s_ld1->source != 1u ||
            br2e.il_offset != 0x2eu) {
            return false;
        }
        if (br2e.op == ir::Op::Brtrue) {
            if (br2e.x != s_ld1->destination || br2e.y != 0u || !target_is_il(br2e.z, 0x9eu) ||
                !has_null_body || !has_nonnull_body) {
                return false;
            }
        } else if (br2e.op == ir::Op::Br) {
            if (has_null_body || !has_nonnull_body || br2e.x != 0u || br2e.y != 0u ||
                !target_is_il(br2e.z, 0x9eu) ||
                !ref_branch_proof(0x2eu, ir::Op::Brtrue, true, 0x9eu, 0x30u)) {
                return false;
            }
        } else if (br2e.op == ir::Op::Nop) {
            if (!has_null_body || has_nonnull_body || br2e.x != 0u || br2e.y != 0u || br2e.z != 0u ||
                !ref_branch_proof(0x2eu, ir::Op::Brtrue, false, 0x9eu, 0x30u)) {
                return false;
            }
        } else {
            return false;
        }

        // Optional address locals loc 4 (slot 7) and loc 8 (slot 11): exact element-offset arithmetic.
        const auto check_elem_addr = [&](Id st_idx, Id off_base, Id dst_slot) {
            if (st_idx < 7u || !same_block(st_idx - 7u, 8u)) return false;
            const auto* s_cs = is_service_call(st_idx - 4u, off_base + 3u, Service::ArrayComponentSize);
            const auto& ins_cu = checked.instructions[st_idx - 3u];
            const auto& ins_mul = checked.instructions[st_idx - 2u];
            const auto* s_add = is_service_call(st_idx - 1u, off_base + 10u, Service::AddNativeInt);
            return s_cs && s_cs->count == 1u && s_add && s_add->count == 2u &&
                   copy_at(st_idx - 7u, off_base, 5u, s_add->source) &&
                   copy_at(st_idx - 6u, off_base + 1u, 2u, s_add->source + 1u) &&
                   copy_at(st_idx - 5u, off_base + 2u, 3u, s_cs->source) &&
                   ins_cu.op == ir::Op::ConvU && ins_cu.il_offset == off_base + 8u &&
                   ins_cu.y == s_cs->destination &&
                   (ins_mul.op == ir::Op::Mul64 || ins_mul.op == ir::Op::Mul) &&
                   ins_mul.il_offset == off_base + 9u &&
                   ins_mul.x == s_add->source + 1u && ins_mul.y == s_add->source + 1u &&
                   ins_mul.z == ins_cu.x &&
                   copy_at(st_idx, off_base + 15u, s_add->destination, dst_slot);
        };
        if (w[7] && !check_elem_addr(iw[7], 0x38u, 7u)) return false;
        if (w[11] && !check_elem_addr(iw[11], 0xdeu, 11u)) return false;

        // Optional byte-length locals loc 5/6/9/10 (slots 8/9/12/13).
        const auto check_len_local = [&](Id st_idx, Id off_ld, Id off_call, Query q, Id dst_slot) {
            if (st_idx < 3u || !same_block(st_idx - 3u, 4u)) return false;
            const auto& mv_l = checked.instructions[st_idx - 3u];
            const auto* s_q = is_query_call(st_idx - 2u, off_call, q);
            const auto& cu = checked.instructions[st_idx - 1u];
            return mv_l.op == ir::Op::Move && mv_l.il_offset == off_ld && mv_l.y == 6u &&
                   s_q && s_q->count == 1u && mv_l.x == s_q->source &&
                   cu.op == ir::Op::ConvU && cu.il_offset == off_call + 5u &&
                   cu.y == s_q->destination && copy_at(st_idx, off_call + 6u, cu.x, dst_slot);
        };
        if (w[8] && !check_len_local(iw[8], 0x51u, 0x52u, Query::GcFieldBytes, 8u)) return false;
        if (w[9] && !check_len_local(iw[9], 0x74u, 0x75u, Query::FieldBytes, 9u)) return false;
        if (w[12] && !check_len_local(iw[12], 0x116u, 0x117u, Query::GcFieldBytes, 12u)) return false;
        if (w[13] && !check_len_local(iw[13], 0x133u, 0x134u, Query::FieldBytes, 13u)) return false;

        // Optional loc 7 (slot 10): TypeHandleOf<object>.
        if (w[10]) {
            if (iw[10] < 1u || !same_block(iw[10] - 1u, 2u)) return false;
            const auto* s_oh = is_query_call(iw[10] - 1u, 0xa7u, Query::ObjectTypeHandle);
            const auto& mv10 = checked.instructions[iw[10]];
            if (!s_oh || s_oh->count != 0u || mv10.op != ir::Op::Move ||
                mv10.il_offset != 0xacu || mv10.x != 10u || mv10.y != s_oh->destination) {
                return false;
            }
        }
        // Optional loc 11/12 (slots 14/15): CorElementType locals.
        if (w[14]) {
            if (iw[14] < 1u || !same_block(iw[14] - 1u, 2u)) return false;
            const auto* s_ek1 = is_query_call(iw[14] - 1u, 0x16eu, Query::ElementKind);
            const auto& mv14 = checked.instructions[iw[14]];
            if (!s_ek1 || s_ek1->count != 1u || mv14.op != ir::Op::Move ||
                mv14.il_offset != 0x173u || mv14.x != 14u || mv14.y != s_ek1->destination) {
                return false;
            }
        }
        if (w[15]) {
            if (iw[15] < 2u || !same_block(iw[15] - 2u, 3u)) return false;
            const auto& mv_e = checked.instructions[iw[15] - 2u];
            const auto* s_ek2 = is_query_call(iw[15] - 1u, 0x176u, Query::ElementKind);
            const auto& mv15 = checked.instructions[iw[15]];
            if (mv_e.op != ir::Op::Move || mv_e.il_offset != 0x175u || mv_e.y != 6u ||
                !s_ek2 || s_ek2->count != 1u || mv_e.x != s_ek2->source ||
                mv15.op != ir::Op::Move || mv15.il_offset != 0x17bu ||
                mv15.x != 15u || mv15.y != s_ek2->destination) {
                return false;
            }
        }

        // Null-value dispatch guards: Value(0x31)->IL_0036 and ContainsGc(0x4a)->IL_004f.
        if (has_null_body) {
            if (n_val1 != 1u || i_val1 < 1u || i_val1 + 1u >= n || !same_block(i_val1 - 1u, 3u)) {
                return false;
            }
            const auto& mv30 = checked.instructions[i_val1 - 1u];
            const auto* s_val1 = is_query_call(i_val1, 0x31u, Query::Value);
            const auto& br36 = checked.instructions[i_val1 + 1u];
            if (mv30.op != ir::Op::Move || mv30.il_offset != 0x30u || mv30.y != 6u ||
                !s_val1 || s_val1->count != 1u || mv30.x != s_val1->source || br36.il_offset != 0x36u) {
                return false;
            }
            if (br36.op == ir::Op::Brfalse) {
                if (br36.x != s_val1->destination || br36.y != 0u || !target_is_il(br36.z, 0x8bu) ||
                    !has_null_vt || !has_null_ref) {
                    return false;
                }
            } else if (br36.op == ir::Op::Br) {
                if (has_null_vt || !has_null_ref || br36.x != 0u || br36.y != 0u ||
                    !target_is_il(br36.z, 0x8bu) ||
                    !i32_branch_proof(0x36u, ir::Op::Brfalse, true, 0x8bu, 0x38u)) {
                    return false;
                }
            } else if (br36.op == ir::Op::Nop) {
                if (!has_null_vt || has_null_ref || br36.x != 0u || br36.y != 0u || br36.z != 0u ||
                    !i32_branch_proof(0x36u, ir::Op::Brfalse, false, 0x8bu, 0x38u)) {
                    return false;
                }
            } else {
                return false;
            }
        } else if (n_val1 || has_null_vt || has_null_ref) {
            return false;
        }
        if (has_null_vt) {
            if (n_cg1 != 1u || !w[7] || i_cg1 < 9u || i_cg1 + 1u >= n ||
                iw[7] != i_cg1 - 2u || !same_block(iw[7] - 7u, 11u)) {
                return false;
            }
            const auto& mv49 = checked.instructions[i_cg1 - 1u];
            const auto* s_cg1 = is_query_call(i_cg1, 0x4au, Query::ContainsGc);
            const auto& br4f = checked.instructions[i_cg1 + 1u];
            if (mv49.op != ir::Op::Move || mv49.il_offset != 0x49u || mv49.y != 6u ||
                !s_cg1 || s_cg1->count != 1u || mv49.x != s_cg1->source || br4f.il_offset != 0x4fu) {
                return false;
            }
            if (br4f.op == ir::Op::Brfalse) {
                if (br4f.x != s_cg1->destination || br4f.y != 0u || !target_is_il(br4f.z, 0x74u) ||
                    !n_zw || !n_cwr || !n_cwor) {
                    return false;
                }
            } else if (br4f.op == ir::Op::Br) {
                if (n_zw || n_cwr || !n_cwor || br4f.x != 0u || br4f.y != 0u ||
                    !target_is_il(br4f.z, 0x74u) ||
                    !i32_branch_proof(0x4fu, ir::Op::Brfalse, true, 0x74u, 0x51u)) {
                    return false;
                }
            } else if (br4f.op == ir::Op::Nop) {
                if (!n_zw || !n_cwr || n_cwor || br4f.x != 0u || br4f.y != 0u || br4f.z != 0u ||
                    !i32_branch_proof(0x4fu, ir::Op::Brfalse, false, 0x74u, 0x51u)) {
                    return false;
                }
            } else {
                return false;
            }
        } else if (n_cg1 || w[7] || w[8] || w[9] || n_zw || n_cwr || n_cwor) {
            return false;
        }

        // Write sink 1: GcFieldBytes(0x52)->iw[8] + ZeroWindowView(0x5c) + ClearWithReferences(0x6a) + Br(0x6f).
        if (n_zw || n_cwr || w[8]) {
            if (n_zw != 1u || n_cwr != 1u || !w[7] || !w[8] ||
                iw[8] < 3u || iw[8] != i_zw - 2u || i_cwr != i_zw + 5u ||
                !same_block(iw[8] - 3u, 12u) || !check_sink_br(i_cwr + 1u, 0x6fu)) {
                return false;
            }
            const auto* s_zw = is_query_call(i_zw, 0x5cu, Query::ZeroWindowView);
            const auto& c8 = checked.instructions[i_zw + 2u];
            const auto& ci = checked.instructions[i_zw + 3u];
            const auto* s_div = site_at(i_zw + 4u);
            const auto* s_cwr = site_at(i_cwr);
            if (!s_zw || !s_div || !s_cwr || s_cwr->count != 2u ||
                !copy_at(i_zw - 1u, 0x5au, 7u, s_zw->source) ||
                s_zw->destination != s_cwr->source ||
                !copy_at(i_zw + 1u, 0x61u, 8u, s_cwr->source + 1u) ||
                c8.op != ir::Op::ConstI32 || c8.il_offset != 0x63u || c8.y != 8u ||
                ci.op != ir::Op::ConvI || ci.il_offset != 0x68u || ci.y != c8.x ||
                s_div->op != ManagedOp::Numeric || s_div->il_offset != 0x69u ||
                s_div->source != s_cwr->source + 1u || s_div->destination != s_cwr->source + 1u ||
                ci.x != s_div->source + 1u) {
                return false;
            }
        }

        // Write sink 2: FieldBytes(0x75)->iw[9] + ClearWithoutReferences(0x81) + Br(0x86).
        if (n_cwor || w[9]) {
            if (n_cwor != 1u || !w[7] || !w[9] ||
                iw[9] < 3u || iw[9] != i_cwor - 3u ||
                !same_block(iw[9] - 3u, 8u) || !check_sink_br(i_cwor + 1u, 0x86u)) {
                return false;
            }
            const auto* s_cwor = site_at(i_cwor);
            if (!s_cwor || s_cwor->count != 2u ||
                !copy_at(i_cwor - 2u, 0x7du, 7u, s_cwor->source) ||
                !copy_at(i_cwor - 1u, 0x7fu, 9u, s_cwor->source + 1u)) {
                return false;
            }
        }

        // Write sink 3: null -> ref array (0x8c ReferenceView -> 0x98 StoreIndirect(Null)) + Br(0x99).
        if (n_rv1 || n_st1 || has_null_ref) {
            if (n_rv1 != 1u || n_st1 != 1u || i_rv1 < 1u || i_st1 != i_rv1 + 4u ||
                !same_block(i_rv1 - 1u, 7u) || !check_sink_br(i_st1 + 1u, 0x99u)) {
                return false;
            }
            const auto* s_rv = is_query_call(i_rv1, 0x8cu, Query::ReferenceView);
            const auto* s_add = is_service_call(i_rv1 + 2u, 0x92u, Service::AddNativeUInt);
            const auto* s_null = site_at(i_rv1 + 3u);
            const auto* s_st = site_at(i_st1);
            if (!s_rv || !s_add || !s_null || !s_st || s_add->count != 2u ||
                !copy_at(i_rv1 - 1u, 0x8bu, 5u, s_rv->source) ||
                s_rv->destination != s_add->source ||
                !copy_at(i_rv1 + 1u, 0x91u, 2u, s_add->source + 1u) ||
                s_add->destination != s_st->source ||
                s_null->op != ManagedOp::Null || s_null->il_offset != 0x97u ||
                s_null->destination != s_st->source + 1u) {
                return false;
            }
        }

        // Non-null dispatch guard: Value(0x9f)->IL_00a4.
        if (has_nonnull_body) {
            if (n_val2 != 1u || i_val2 < 1u || i_val2 + 1u >= n || !same_block(i_val2 - 1u, 3u)) {
                return false;
            }
            const auto& mv9e = checked.instructions[i_val2 - 1u];
            const auto* s_val2 = is_query_call(i_val2, 0x9fu, Query::Value);
            const auto& br_a4 = checked.instructions[i_val2 + 1u];
            if (mv9e.op != ir::Op::Move || mv9e.il_offset != 0x9eu || mv9e.y != 6u ||
                !s_val2 || s_val2->count != 1u || mv9e.x != s_val2->source || br_a4.il_offset != 0xa4u) {
                return false;
            }
            if (br_a4.op == ir::Op::Brtrue) {
                if (br_a4.x != s_val2->destination || br_a4.y != 0u || !target_is_il(br_a4.z, 0xdeu) ||
                    !has_nonnull_ref || !has_nonnull_vt) {
                    return false;
                }
            } else if (br_a4.op == ir::Op::Br) {
                if (has_nonnull_ref || !has_nonnull_vt || br_a4.x != 0u || br_a4.y != 0u ||
                    !target_is_il(br_a4.z, 0xdeu) ||
                    !i32_branch_proof(0xa4u, ir::Op::Brtrue, true, 0xdeu, 0xa6u)) {
                    return false;
                }
            } else if (br_a4.op == ir::Op::Nop) {
                if (!has_nonnull_ref || has_nonnull_vt || br_a4.x != 0u || br_a4.y != 0u || br_a4.z != 0u ||
                    !i32_branch_proof(0xa4u, ir::Op::Brtrue, false, 0xdeu, 0xa6u)) {
                    return false;
                }
            } else {
                return false;
            }
        } else if (n_val2 || has_nonnull_ref || has_nonnull_vt) {
            return false;
        }

        // Write sink 4: non-null -> ref array (0xcc ReferenceView -> 0xd8 StoreIndirect(arg 1)) + Br(0xd9).
        if (n_rv2 || n_st2) {
            if (n_rv2 != 1u || n_st2 != 1u || i_rv2 < 1u || i_st2 != i_rv2 + 4u ||
                !same_block(i_rv2 - 1u, 7u) || !check_sink_br(i_st2 + 1u, 0xd9u)) {
                return false;
            }
            const auto* s_rv = is_query_call(i_rv2, 0xccu, Query::ReferenceView);
            const auto* s_add = is_service_call(i_rv2 + 2u, 0xd2u, Service::AddNativeUInt);
            const auto* s_st = site_at(i_st2);
            if (!s_rv || !s_add || !s_st || s_add->count != 2u ||
                !copy_at(i_rv2 - 1u, 0xcbu, 5u, s_rv->source) ||
                s_rv->destination != s_add->source ||
                !copy_at(i_rv2 + 1u, 0xd1u, 2u, s_add->source + 1u) ||
                s_add->destination != s_st->source ||
                !copy_at(i_rv2 + 3u, 0xd7u, 1u, s_st->source + 1u)) {
                return false;
            }
        }

        // Guard integrity on ref-array cast path (0xa6..0xca).
        if (n_iia1 > 1u || n_tv2 > 1u || n_thr1 > 1u) return false;
        if (has_nonnull_ref) {
            if (n_tv2 != 1u || !w[10] || i_tv2 < 4u || i_tv2 + 1u >= n ||
                iw[10] != i_tv2 - 2u || !same_block(i_tv2 - 4u, 6u)) {
                return false;
            }
            const auto& mv_a6 = checked.instructions[i_tv2 - 4u];
            const auto* s_addr7 = site_at(i_tv2 - 1u);
            const auto* s_tv = is_query_call(i_tv2, 0xb0u, Query::TableView);
            const auto& beq = checked.instructions[i_tv2 + 1u];
            if (mv_a6.op != ir::Op::Move || mv_a6.il_offset != 0xa6u || mv_a6.y != 6u ||
                !s_addr7 || s_addr7->op != ManagedOp::Address || s_addr7->il_offset != 0xaeu ||
                s_addr7->source != 10u || !s_tv || s_addr7->destination != s_tv->source ||
                mv_a6.x == s_tv->destination ||
                writes_reg(i_tv2 - 3u, mv_a6.x) || writes_reg(i_tv2 - 2u, mv_a6.x) ||
                writes_reg(i_tv2 - 1u, mv_a6.x) || writes_reg(i_tv2, mv_a6.x) ||
                beq.il_offset != 0xb5u) {
                return false;
            }
            if (beq.op == ir::Op::Beq) {
                if (beq.x != mv_a6.x || beq.y != s_tv->destination ||
                    !n_iia1 || !n_rv2 || beq.z != i_rv2 - 1u || !target_is_il(beq.z, 0xcbu)) {
                    return false;
                }
            } else if (beq.op == ir::Op::Nop) {
                if (beq.x != 0u || beq.y != 0u || beq.z != 0u || !n_iia1 ||
                    !i32_branch_proof(0xb5u, ir::Op::Beq, false, 0xcbu, 0xb7u)) {
                    return false;
                }
            } else if (beq.op == ir::Op::Br) {
                if (has_ref_throw || n_iia1 || !n_rv2 || beq.x != 0u || beq.y != 0u ||
                    beq.z != i_rv2 - 1u || !target_is_il(beq.z, 0xcbu) ||
                    !i32_branch_proof(0xb5u, ir::Op::Beq, true, 0xcbu, 0xb7u)) {
                    return false;
                }
            } else {
                return false;
            }
        } else if (n_tv2 || n_iia1 || has_ref_throw || n_rv2 || n_st2 || w[10]) {
            return false;
        }
        if (n_iia1) {
            if (i_iia1 < 2u || i_iia1 + 1u >= n || !same_block(i_iia1 - 2u, 4u)) return false;
            const auto& mv_l = checked.instructions[i_iia1 - 2u];
            const auto* s_iia = is_query_call(i_iia1, 0xb9u, Query::IsInstanceOfAny);
            const auto& br = checked.instructions[i_iia1 + 1u];
            if (mv_l.op != ir::Op::Move || mv_l.il_offset != 0xb7u || mv_l.y != 6u ||
                !s_iia || mv_l.x != s_iia->source ||
                !copy_at(i_iia1 - 1u, 0xb8u, 1u, s_iia->source + 1u) ||
                br.il_offset != 0xbeu) {
                return false;
            }
            if (br.op == ir::Op::Brtrue) {
                if (!has_ref_throw || n_thr1 != 1u || !n_rv2 ||
                    br.x != s_iia->destination || br.y != 0u ||
                    br.z != i_rv2 - 1u || !target_is_il(br.z, 0xcbu)) {
                    return false;
                }
            } else if (br.op == ir::Op::Br) {
                if (has_ref_throw || !n_rv2 || br.x != 0u || br.y != 0u ||
                    br.z != i_rv2 - 1u || !target_is_il(br.z, 0xcbu) ||
                    !ref_branch_proof(0xbeu, ir::Op::Brtrue, true, 0xcbu, 0xc0u)) {
                    return false;
                }
            } else if (br.op == ir::Op::Nop) {
                if (!has_ref_throw || n_thr1 != 1u || n_rv2 ||
                    br.x != 0u || br.y != 0u || br.z != 0u ||
                    !ref_branch_proof(0xbeu, ir::Op::Brtrue, false, 0xcbu, 0xc0u)) {
                    return false;
                }
            } else {
                return false;
            }
        } else if (has_ref_throw) {
            return false;
        }

        // Guard integrity on value-array IsInstanceOfAny(0xf1)->IL_00f6, IsNullable(0xf9)->IL_00fe,
        // and ContainsGc(0x10f)->IL_0114.
        if (n_iia2 > 1u) return false;
        if (has_nonnull_vt) {
            if (n_iia2 != 1u || !w[11] || i_iia2 < 10u || i_iia2 + 1u >= n ||
                iw[11] != i_iia2 - 3u || !same_block(iw[11] - 7u, 12u)) {
                return false;
            }
            const auto& mv_l = checked.instructions[i_iia2 - 2u];
            const auto* s_iia = is_query_call(i_iia2, 0xf1u, Query::IsInstanceOfAny);
            const auto& brf = checked.instructions[i_iia2 + 1u];
            if (mv_l.op != ir::Op::Move || mv_l.il_offset != 0xefu || mv_l.y != 6u ||
                !s_iia || mv_l.x != s_iia->source ||
                !copy_at(i_iia2 - 1u, 0xf0u, 1u, s_iia->source + 1u) ||
                brf.il_offset != 0xf6u) {
                return false;
            }
            if (brf.op == ir::Op::Brfalse) {
                if (brf.x != s_iia->destination || brf.y != 0u || !target_is_il(brf.z, 0x14du) ||
                    !has_val_match_body || !has_widen_body) {
                    return false;
                }
            } else if (brf.op == ir::Op::Br) {
                if (has_val_match_body || !has_widen_body || brf.x != 0u || brf.y != 0u ||
                    !target_is_il(brf.z, 0x14du) ||
                    !ref_branch_proof(0xf6u, ir::Op::Brfalse, true, 0x14du, 0xf8u)) {
                    return false;
                }
            } else if (brf.op == ir::Op::Nop) {
                if (!has_val_match_body || has_widen_body || brf.x != 0u || brf.y != 0u || brf.z != 0u ||
                    !ref_branch_proof(0xf6u, ir::Op::Brfalse, false, 0x14du, 0xf8u)) {
                    return false;
                }
            } else {
                return false;
            }
        } else if (n_iia2 || w[11] || has_val_match_body || has_widen_body) {
            return false;
        }
        if (has_val_match_body) {
            if (n_nul != 1u || i_nul < 1u || i_nul + 1u >= n || !same_block(i_nul - 1u, 3u)) {
                return false;
            }
            const auto& mvf8 = checked.instructions[i_nul - 1u];
            const auto* s_nul = is_query_call(i_nul, 0xf9u, Query::IsNullable);
            const auto& br_fe = checked.instructions[i_nul + 1u];
            if (mvf8.op != ir::Op::Move || mvf8.il_offset != 0xf8u || mvf8.y != 6u ||
                !s_nul || s_nul->count != 1u || mvf8.x != s_nul->source || br_fe.il_offset != 0xfeu) {
                return false;
            }
            if (br_fe.op == ir::Op::Brfalse) {
                if (br_fe.x != s_nul->destination || br_fe.y != 0u || !target_is_il(br_fe.z, 0x10eu) ||
                    !n_un || !has_nonnull_struct) {
                    return false;
                }
            } else if (br_fe.op == ir::Op::Br) {
                if (n_un || !has_nonnull_struct || br_fe.x != 0u || br_fe.y != 0u ||
                    !target_is_il(br_fe.z, 0x10eu) ||
                    !i32_branch_proof(0xfeu, ir::Op::Brfalse, true, 0x10eu, 0x100u)) {
                    return false;
                }
            } else if (br_fe.op == ir::Op::Nop) {
                if (!n_un || has_nonnull_struct || br_fe.x != 0u || br_fe.y != 0u || br_fe.z != 0u ||
                    !i32_branch_proof(0xfeu, ir::Op::Brfalse, false, 0x10eu, 0x100u)) {
                    return false;
                }
            } else {
                return false;
            }
        } else if (n_nul || n_un || has_nonnull_struct) {
            return false;
        }
        if (has_nonnull_struct) {
            if (n_cg2 != 1u || i_cg2 < 1u || i_cg2 + 1u >= n || !same_block(i_cg2 - 1u, 3u)) {
                return false;
            }
            const auto& mv10e = checked.instructions[i_cg2 - 1u];
            const auto* s_cg2 = is_query_call(i_cg2, 0x10fu, Query::ContainsGc);
            const auto& br114 = checked.instructions[i_cg2 + 1u];
            if (mv10e.op != ir::Op::Move || mv10e.il_offset != 0x10eu || mv10e.y != 6u ||
                !s_cg2 || s_cg2->count != 1u || mv10e.x != s_cg2->source || br114.il_offset != 0x114u) {
                return false;
            }
            if (br114.op == ir::Op::Brfalse) {
                if (br114.x != s_cg2->destination || br114.y != 0u || !target_is_il(br114.z, 0x133u) ||
                    !n_b1 || !n_m1 || !n_b2 || !n_m2) {
                    return false;
                }
            } else if (br114.op == ir::Op::Br) {
                if (n_b1 || n_m1 || !n_b2 || !n_m2 || br114.x != 0u || br114.y != 0u ||
                    !target_is_il(br114.z, 0x133u) ||
                    !i32_branch_proof(0x114u, ir::Op::Brfalse, true, 0x133u, 0x116u)) {
                    return false;
                }
            } else if (br114.op == ir::Op::Nop) {
                if (!n_b1 || !n_m1 || n_b2 || n_m2 || br114.x != 0u || br114.y != 0u || br114.z != 0u ||
                    !i32_branch_proof(0x114u, ir::Op::Brfalse, false, 0x133u, 0x116u)) {
                    return false;
                }
            } else {
                return false;
            }
        } else if (n_cg2 || w[12] || w[13] || n_b1 || n_m1 || n_b2 || n_m2) {
            return false;
        }

        // Write sink 5: UnboxNullable(0x104) + Br(0x109).
        if (n_un) {
            if (n_un != 1u || !w[11] || i_un < 3u || !same_block(i_un - 3u, 5u) ||
                !check_sink_br(i_un + 1u, 0x109u)) {
                return false;
            }
            const auto* s_un = is_query_call(i_un, 0x104u, Query::UnboxNullable);
            const auto& mv_l = checked.instructions[i_un - 2u];
            if (!s_un || !copy_at(i_un - 3u, 0x100u, 11u, s_un->source) ||
                mv_l.op != ir::Op::Move || mv_l.il_offset != 0x102u || mv_l.y != 6u ||
                mv_l.x != s_un->source + 1u ||
                !copy_at(i_un - 1u, 0x103u, 1u, s_un->source + 2u)) {
                return false;
            }
        }

        // Write sink 6: GcFieldBytes(0x117)->iw[12] + BoxedRawData(0x122) + BulkMoveWithWriteBarrier(0x129) + Br(0x12e).
        if (n_b1 || n_m1 || w[12]) {
            if (n_b1 != 1u || n_m1 != 1u || !w[11] || !w[12] ||
                iw[12] < 3u || iw[12] != i_b1 - 3u || i_m1 != i_b1 + 2u ||
                !same_block(iw[12] - 3u, 10u) || !check_sink_br(i_m1 + 1u, 0x12eu)) {
                return false;
            }
            const auto* s_b = is_query_call(i_b1, 0x122u, Query::BoxedRawData);
            const auto* s_m = site_at(i_m1);
            if (!s_b || !s_m || s_m->count != 3u ||
                !copy_at(i_b1 - 2u, 0x11fu, 11u, s_m->source) ||
                !copy_at(i_b1 - 1u, 0x121u, 1u, s_b->source) ||
                s_b->source != s_m->source + 1u || s_b->destination != s_m->source + 1u ||
                !copy_at(i_b1 + 1u, 0x127u, 12u, s_m->source + 2u)) {
                return false;
            }
        }

        // Write sink 7: FieldBytes(0x134)->iw[13] + BoxedRawData(0x13f) + Memmove(0x146) + Br(0x14b).
        if (n_b2 || n_m2 || w[13]) {
            if (n_b2 != 1u || n_m2 != 1u || !w[11] || !w[13] ||
                iw[13] < 3u || iw[13] != i_b2 - 3u || i_m2 != i_b2 + 2u ||
                !same_block(iw[13] - 3u, 10u) || !check_sink_br(i_m2 + 1u, 0x14bu)) {
                return false;
            }
            const auto* s_b = is_query_call(i_b2, 0x13fu, Query::BoxedRawData);
            const auto* s_m = site_at(i_m2);
            if (!s_b || !s_m || s_m->count != 3u ||
                !copy_at(i_b2 - 2u, 0x13cu, 11u, s_m->source) ||
                !copy_at(i_b2 - 1u, 0x13eu, 1u, s_b->source) ||
                s_b->source != s_m->source + 1u || s_b->destination != s_m->source + 1u ||
                !copy_at(i_b2 + 1u, 0x144u, 13u, s_m->source + 2u)) {
                return false;
            }
        }

        // Guard integrity on widening path (0x14d..0x197).
        if (n_prim > 1u || n_tprim > 1u || n_cpw > 1u || n_thr2 > 1u || n_thr3 > 1u) return false;
        if (has_widen_body) {
            if (n_prim != 1u || i_prim < 3u || i_prim + 1u >= n || !same_block(i_prim - 3u, 5u)) {
                return false;
            }
            const auto* s_v = is_query_call(i_prim - 2u, 0x14eu, Query::View);
            const auto& dup_v = checked.instructions[i_prim - 1u];
            const auto* s_prim = is_query_call(i_prim, 0x154u, Query::Primitive);
            const auto& br159 = checked.instructions[i_prim + 1u];
            if (!s_v || s_v->count != 1u || !copy_at(i_prim - 3u, 0x14du, 1u, s_v->source) ||
                dup_v.op != ir::Op::Move || dup_v.il_offset != 0x153u ||
                dup_v.y != s_v->destination || !s_prim || s_prim->count != 1u ||
                dup_v.x != s_prim->source || dup_v.x == s_v->destination ||
                br159.il_offset != 0x159u) {
                return false;
            }
            if (br159.op == ir::Op::Brfalse) {
                if (br159.x != s_prim->destination || br159.y != 0u || !target_is_il(br159.z, 0x163u) ||
                    !has_widen_cast_throw || n_thr2 != 1u || n_tprim != 1u) {
                    return false;
                }
            } else if (br159.op == ir::Op::Nop) {
                if (br159.x != 0u || br159.y != 0u || br159.z != 0u || n_tprim != 1u ||
                    !i32_branch_proof(0x159u, ir::Op::Brfalse, false, 0x163u, 0x15bu)) {
                    return false;
                }
            } else if (br159.op == ir::Op::Br) {
                if (br159.x != 0u || br159.y != 0u || !target_is_il(br159.z, 0x163u) ||
                    n_tprim || has_widen_after_cast || !has_widen_cast_throw || n_thr2 != 1u ||
                    !i32_branch_proof(0x159u, ir::Op::Brfalse, true, 0x163u, 0x15bu)) {
                    return false;
                }
            } else {
                return false;
            }
            if (n_tprim) {
                if (i_tprim != i_prim + 3u || i_tprim + 1u >= n || !same_block(i_tprim - 1u, 3u)) {
                    return false;
                }
                const auto& mv15b = checked.instructions[i_tprim - 1u];
                const auto* s_tprim = is_query_call(i_tprim, 0x15cu, Query::TruePrimitive);
                const auto& br161 = checked.instructions[i_tprim + 1u];
                if (mv15b.op != ir::Op::Move || mv15b.il_offset != 0x15bu || mv15b.y != 6u ||
                    !s_tprim || s_tprim->count != 1u || mv15b.x != s_tprim->source ||
                    writes_reg(i_tprim - 1u, s_v->destination) || writes_reg(i_tprim, s_v->destination) ||
                    br161.il_offset != 0x161u) {
                    return false;
                }
                if (br161.op == ir::Op::Brtrue) {
                    if (br161.x != s_tprim->destination || br161.y != 0u || !target_is_il(br161.z, 0x16eu) ||
                        !has_widen_cast_throw || n_thr2 != 1u || !has_widen_after_cast) {
                        return false;
                    }
                } else if (br161.op == ir::Op::Br) {
                    if (br161.x != 0u || br161.y != 0u || !target_is_il(br161.z, 0x16eu) ||
                        !has_widen_after_cast ||
                        (br159.op == ir::Op::Nop && has_widen_cast_throw) ||
                        !i32_branch_proof(0x161u, ir::Op::Brtrue, true, 0x16eu, 0x163u) ||
                        s_tprim->input_facts.size() != 1u ||
                        s_tprim->input_facts[0].kind != FactKind::I32 ||
                        !safe_is_true_primitive(s_tprim->input_facts[0].bits)) {
                        return false;
                    }
                } else if (br161.op == ir::Op::Nop) {
                    if (br161.x != 0u || br161.y != 0u || br161.z != 0u ||
                        has_widen_after_cast || !has_widen_cast_throw || n_thr2 != 1u ||
                        !i32_branch_proof(0x161u, ir::Op::Brtrue, false, 0x16eu, 0x163u)) {
                        return false;
                    }
                } else {
                    return false;
                }
            }
            if (has_widen_after_cast) {
                if (n_cpw != 1u || !w[14] || !w[15] || i_cpw < 7u || i_cpw + 1u >= n ||
                    iw[14] != i_cpw - 6u || iw[15] != i_cpw - 3u || !same_block(i_cpw - 7u, 9u)) {
                    return false;
                }
                const auto* s_ek1 = is_query_call(i_cpw - 7u, 0x16eu, Query::ElementKind);
                const auto& ld11 = checked.instructions[i_cpw - 2u];
                const auto& ld12 = checked.instructions[i_cpw - 1u];
                const auto* s_cpw = is_query_call(i_cpw, 0x181u, Query::CanPrimitiveWiden);
                const auto& br186 = checked.instructions[i_cpw + 1u];
                if (!s_ek1 || s_ek1->source != s_v->destination || !s_cpw || s_cpw->count != 2u ||
                    (ld11.op != ir::Op::ConvU1 && ld11.op != ir::Op::Move) ||
                    ld11.il_offset != 0x17du || ld11.y != 14u || ld11.x != s_cpw->source ||
                    (ld12.op != ir::Op::ConvU1 && ld12.op != ir::Op::Move) ||
                    ld12.il_offset != 0x17fu || ld12.y != 15u || ld12.x != s_cpw->source + 1u ||
                    br186.il_offset != 0x186u) {
                    return false;
                }
                if (br186.op == ir::Op::Brtrue) {
                    if (br186.x != s_cpw->destination || br186.y != 0u || !target_is_il(br186.z, 0x193u) ||
                        !has_widen_arg_throw || n_thr3 != 1u || !has_widen_copy) {
                        return false;
                    }
                } else if (br186.op == ir::Op::Br) {
                    if (br186.x != 0u || br186.y != 0u || !target_is_il(br186.z, 0x193u) ||
                        has_widen_arg_throw || !has_widen_copy ||
                        !i32_branch_proof(0x186u, ir::Op::Brtrue, true, 0x193u, 0x188u) ||
                        s_cpw->input_facts.size() != 2u ||
                        s_cpw->input_facts[0].kind != FactKind::I32 ||
                        s_cpw->input_facts[1].kind != FactKind::I32 ||
                        !can_primitive_widen(static_cast<std::uint8_t>(s_cpw->input_facts[0].bits),
                                             static_cast<std::uint8_t>(s_cpw->input_facts[1].bits))) {
                        return false;
                    }
                } else if (br186.op == ir::Op::Nop) {
                    if (br186.x != 0u || br186.y != 0u || br186.z != 0u ||
                        !has_widen_arg_throw || n_thr3 != 1u || has_widen_copy ||
                        !i32_branch_proof(0x186u, ir::Op::Brtrue, false, 0x193u, 0x188u)) {
                        return false;
                    }
                } else {
                    return false;
                }
            } else if (n_cpw || w[14] || w[15] || has_widen_arg_throw || has_widen_copy) {
                return false;
            }
            if (has_widen_copy) {
                if (n_197 != 1u || i_197 < 2u || !same_block(i_197 - 2u, 3u)) {
                    return false;
                }
                const auto& ld11 = checked.instructions[i_197 - 2u];
                const auto& ld12 = checked.instructions[i_197 - 1u];
                const auto& br197 = checked.instructions[i_197];
                if ((ld11.op != ir::Op::ConvU1 && ld11.op != ir::Op::Move) ||
                    ld11.il_offset != 0x193u || ld11.y != 14u ||
                    (ld12.op != ir::Op::ConvU1 && ld12.op != ir::Op::Move) ||
                    ld12.il_offset != 0x195u || ld12.y != 15u || ld12.x == ld11.x ||
                    br197.il_offset != 0x197u) {
                    return false;
                }
                if (br197.op == ir::Op::BneUn) {
                    if (br197.x != ld11.x || br197.y != ld12.x ||
                        !n_b3 || !n_m3 || !n_b4 || !n_pw || i_b4 < 1u ||
                        br197.z != i_b4 - 1u || !target_is_il(br197.z, 0x1afu)) {
                        return false;
                    }
                } else if (br197.op == ir::Op::Br) {
                    if (n_b3 || n_m3 || !n_b4 || !n_pw || i_b4 < 1u ||
                        br197.x != 0u || br197.y != 0u ||
                        br197.z != i_b4 - 1u || !target_is_il(br197.z, 0x1afu) ||
                        !i32_branch_proof(0x197u, ir::Op::BneUn, true, 0x1afu, 0x199u)) {
                        return false;
                    }
                } else if (br197.op == ir::Op::Nop) {
                    if (!n_b3 || !n_m3 || n_b4 || n_pw ||
                        br197.x != 0u || br197.y != 0u || br197.z != 0u ||
                        !i32_branch_proof(0x197u, ir::Op::BneUn, false, 0x1afu, 0x199u)) {
                        return false;
                    }
                } else {
                    return false;
                }
            } else if (n_197 || n_b3 || n_m3 || n_b4 || n_pw) {
                return false;
            }
        } else if (n_prim || n_tprim || n_cpw || n_197 || w[14] || w[15] ||
                   has_widen_cast_throw || has_widen_arg_throw || has_widen_after_cast || has_widen_copy ||
                   n_b3 || n_m3 || n_b4 || n_pw) {
            return false;
        }

        // Write sink 8: same-CorElementType BoxedRawData(0x19c) + Memmove(0x1a8) + Br(0x1ad).
        if (n_b3 || n_m3) {
            if (n_b3 != 1u || n_m3 != 1u || !w[11] ||
                i_b3 < 2u || i_m3 != i_b3 + 4u || !same_block(i_b3 - 2u, 8u) ||
                !check_sink_br(i_m3 + 1u, 0x1adu)) {
                return false;
            }
            const auto* s_b = is_query_call(i_b3, 0x19cu, Query::BoxedRawData);
            const auto* s_cs = is_service_call(i_b3 + 2u, 0x1a2u, Service::ArrayComponentSize);
            const auto& cu = checked.instructions[i_b3 + 3u];
            const auto* s_m = site_at(i_m3);
            if (!s_b || !s_cs || !s_m || s_cs->count != 1u || s_m->count != 3u ||
                !copy_at(i_b3 - 2u, 0x199u, 11u, s_m->source) ||
                !copy_at(i_b3 - 1u, 0x19bu, 1u, s_b->source) ||
                s_b->source != s_m->source + 1u || s_b->destination != s_m->source + 1u ||
                !copy_at(i_b3 + 1u, 0x1a1u, 3u, s_cs->source) ||
                cu.op != ir::Op::ConvU || cu.il_offset != 0x1a7u ||
                cu.y != s_cs->destination || cu.x != s_m->source + 2u) {
                return false;
            }
        }

        // Write sink 9: BoxedRawData(0x1b0) + PrimitiveWiden(0x1bb).
        if (n_b4 || n_pw) {
            if (n_b4 != 1u || n_pw != 1u || !w[11] || !w[14] || !w[15] ||
                i_b4 < 1u || i_pw != i_b4 + 4u || !same_block(i_b4 - 1u, 6u)) {
                return false;
            }
            const auto* s_b = is_query_call(i_b4, 0x1b0u, Query::BoxedRawData);
            const auto& ld11 = checked.instructions[i_b4 + 2u];
            const auto& ld12 = checked.instructions[i_b4 + 3u];
            const auto* s_pw = is_query_call(i_pw, 0x1bbu, Query::PrimitiveWiden);
            if (!s_b || !s_pw || !copy_at(i_b4 - 1u, 0x1afu, 1u, s_b->source) ||
                s_b->destination != s_pw->source ||
                !copy_at(i_b4 + 1u, 0x1b5u, 11u, s_pw->source + 1u) ||
                (ld11.op != ir::Op::ConvU1 && ld11.op != ir::Op::Move) ||
                ld11.il_offset != 0x1b7u || ld11.y != 14u || ld11.x != s_pw->source + 2u ||
                (ld12.op != ir::Op::ConvU1 && ld12.op != ir::Op::Move) ||
                ld12.il_offset != 0x1b9u || ld12.y != 15u || ld12.x != s_pw->source + 3u) {
                return false;
            }
        }
        return true;
    }

    if (checked.argument_count != 5u || checked.returns_value || !checked.regions.empty()) {
        return false;
    }

    if (is_cast) {
        if (checked.local_count != 5u) return false;
        Id w5 = 0, i_st5 = UINT32_MAX;
        Id w7 = 0, i_st7 = UINT32_MAX;
        Id n_st = 0, i_st = UINT32_MAX;
        Id n_rv = 0, i_rv = UINT32_MAX;
        for (Id i = 0; i < n; ++i) {
            const auto& ins = checked.instructions[i];
            if (ins.op == ir::Op::Call || ins.op == ir::Op::LoadStatic || ins.op == ir::Op::StoreStatic) {
                return false;
            }
            if (writes_reg(i, 2u)) return false;
            if (writes_reg(i, 5u)) { ++w5; i_st5 = i; }
            if (writes_reg(i, 7u)) { ++w7; i_st7 = i; }
            if (ins.op != ir::Op::Managed) continue;
            const auto* s = site_at(i);
            if (!s) return false;
            switch (s->op) {
            case ManagedOp::Copy:
            case ManagedOp::LoadIndirect:
                if (s->binding.service) return false;
                break;
            case ManagedOp::StoreIndirect:
                if (s->binding.service || s->il_offset != 0x48u || s->count != 2u ||
                    !is_obj_ref(s->binding.value)) return false;
                ++n_st;
                i_st = i;
                break;
            case ManagedOp::Call: {
                const auto svc = static_cast<Service>(s->binding.service);
                if (svc != Service::ArrayAssignmentQuery && svc != Service::ArrayPayload &&
                    svc != Service::AddInt32) return false;
                if (svc == Service::ArrayAssignmentQuery && s->il_offset == 0x1fu &&
                    try_query(table, s->binding.symbol) == Query::ReferenceView) {
                    ++n_rv;
                    i_rv = i;
                }
                break;
            }
            default:
                return false;
            }
        }
        if (w5 != 1u || w7 != 1u || n_st != 1u || n_rv != 1u) return false;
        // loc 0 (slot 5) MUST come from arg 2 -> Query::CastTarget at IL_0001 -> Copy at IL_0006.
        if (i_st5 < 2u || !same_block(i_st5 - 2u, 3u)) return false;
        const auto* s_ct = is_query_call(i_st5 - 1u, 0x01u, Query::CastTarget);
        if (!s_ct || s_ct->count != 1u ||
            !copy_at(i_st5 - 2u, 0x00u, 2u, s_ct->source) ||
            !copy_at(i_st5, 0x06u, s_ct->destination, 5u)) return false;
        // loc 2 (slot 7) MUST come from arg 2 -> ArrayPayload -> ReferenceView(0x1f) -> AddInt32 -> Copy.
        if (i_rv < 2u || i_rv + 3u >= n || i_st7 != i_rv + 3u || !same_block(i_rv - 2u, 6u)) return false;
        const auto* s_pay = is_service_call(i_rv - 1u, 0x1au, Service::ArrayPayload);
        const auto* s_rv = is_query_call(i_rv, 0x1fu, Query::ReferenceView);
        const auto& ins_mv = checked.instructions[i_rv + 1u];
        const auto* s_add = is_service_call(i_rv + 2u, 0x25u, Service::AddInt32);
        if (!s_pay || !s_rv || !s_add || s_pay->count != 1u || s_rv->count != 1u || s_add->count != 2u ||
            !copy_at(i_rv - 2u, 0x19u, 2u, s_pay->source) ||
            s_pay->destination != s_rv->source || s_rv->destination != s_add->source ||
            ins_mv.op != ir::Op::Move || ins_mv.il_offset != 0x24u || ins_mv.y != 3u ||
            ins_mv.x != s_add->source + 1u || !copy_at(i_st7, 0x2au, s_add->destination, 7u)) {
            return false;
        }
        // Unique StoreIndirect at IL_0048 MUST be immediately guarded by loc 2 AddInt32 + loc 0 ChkCastAny.
        if (i_st < 6u || !same_block(i_st - 6u, 7u)) return false;
        const auto* s_st = site_at(i_st);
        const auto* s_chk = is_query_call(i_st - 1u, 0x43u, Query::Check);
        const auto* s_add2 = is_service_call(i_st - 4u, 0x3bu, Service::AddInt32);
        if (!s_st || !s_chk || !s_add2 || s_chk->count != 2u || s_add2->count != 2u ||
            !is_obj_ref(s_chk->result) || s_add2->destination != s_st->source ||
            s_chk->source != s_st->source + 1u || s_chk->destination != s_st->source + 1u ||
            !copy_at(i_st - 6u, 0x39u, 7u, s_add2->source) ||
            !copy_at(i_st - 3u, 0x40u, 5u, s_chk->source)) {
            return false;
        }
        return true;
    }

    if (is_box) {
        if (checked.local_count != 6u) return false;
        Id w5 = 0, i_st5 = UINT32_MAX;
        Id w8 = 0, i_st8 = UINT32_MAX;
        Id w10 = 0, i_st10 = UINT32_MAX;
        Id n_st = 0, i_st = UINT32_MAX;
        Id n_rv = 0, i_rv = UINT32_MAX;
        for (Id i = 0; i < n; ++i) {
            const auto& ins = checked.instructions[i];
            if (ins.op == ir::Op::Call || ins.op == ir::Op::LoadStatic || ins.op == ir::Op::StoreStatic) {
                return false;
            }
            if (writes_reg(i, 0u) || writes_reg(i, 2u)) return false;
            if (writes_reg(i, 5u)) { ++w5; i_st5 = i; }
            if (writes_reg(i, 8u)) { ++w8; i_st8 = i; }
            if (writes_reg(i, 10u)) { ++w10; i_st10 = i; }
            if (ins.op != ir::Op::Managed) continue;
            const auto* s = site_at(i);
            if (!s) return false;
            switch (s->op) {
            case ManagedOp::Copy:
                if (s->binding.service) return false;
                break;
            case ManagedOp::StoreIndirect:
                if (s->binding.service || s->il_offset != 0x4eu || s->count != 2u ||
                    !is_obj_ref(s->binding.value)) return false;
                ++n_st;
                i_st = i;
                break;
            case ManagedOp::Call: {
                const auto svc = static_cast<Service>(s->binding.service);
                if (svc != Service::ArrayTypeView && svc != Service::ArrayAssignmentQuery &&
                    svc != Service::ArrayComponentSize && svc != Service::ArrayPayload &&
                    svc != Service::AddBytesNativeUInt && svc != Service::AddInt32 &&
                    svc != Service::BoxArrayElement) return false;
                if (svc == Service::ArrayAssignmentQuery &&
                    try_query(table, s->binding.symbol) == Query::ReferenceView) {
                    if (s->il_offset != 0x2au) return false;
                    ++n_rv;
                    i_rv = i;
                }
                break;
            }
            default:
                return false;
            }
        }
        if (w5 != 1u || w8 != 1u || w10 != 1u || n_st != 1u || n_rv != 1u) return false;
        // loc 0 (slot 5) MUST come from arg 0 -> Query::CastTarget at IL_0007 -> Copy at IL_000c.
        if (i_st5 < 2u || !same_block(i_st5 - 2u, 3u)) return false;
        const auto* s_ct = is_query_call(i_st5 - 1u, 0x07u, Query::CastTarget);
        if (!s_ct || s_ct->count != 1u ||
            !copy_at(i_st5 - 2u, 0x06u, 0u, s_ct->source) ||
            !copy_at(i_st5, 0x0cu, s_ct->destination, 5u)) return false;
        // loc 3 (slot 8) MUST come from arg 2 -> ArrayPayload(0x25) -> ReferenceView(0x2a) -> AddInt32 -> Copy.
        if (i_rv < 2u || i_rv + 3u >= n || i_st8 != i_rv + 3u || !same_block(i_rv - 2u, 6u)) return false;
        const auto* s_pay = is_service_call(i_rv - 1u, 0x25u, Service::ArrayPayload);
        const auto* s_rv = is_query_call(i_rv, 0x2au, Query::ReferenceView);
        const auto& ins_mv = checked.instructions[i_rv + 1u];
        const auto* s_add = is_service_call(i_rv + 2u, 0x30u, Service::AddInt32);
        if (!s_pay || !s_rv || !s_add || s_pay->count != 1u || s_rv->count != 1u || s_add->count != 2u ||
            !copy_at(i_rv - 2u, 0x24u, 2u, s_pay->source) ||
            s_pay->destination != s_rv->source || s_rv->destination != s_add->source ||
            ins_mv.op != ir::Op::Move || ins_mv.il_offset != 0x2fu || ins_mv.y != 3u ||
            ins_mv.x != s_add->source + 1u || !copy_at(i_st8, 0x35u, s_add->destination, 8u)) {
            return false;
        }
        // Unique StoreIndirect at IL_004e MUST receive slot 10 directly from BoxArrayElement at IL_003d.
        if (i_st < 8u || i_st10 != i_st - 5u || !same_block(i_st - 8u, 9u)) return false;
        const auto* s_st = site_at(i_st);
        const auto* s_box = is_service_call(i_st - 6u, 0x3du, Service::BoxArrayElement);
        const auto* s_add2 = is_service_call(i_st - 2u, 0x47u, Service::AddInt32);
        if (!s_st || !s_box || !s_add2 || s_box->count != 2u || s_add2->count != 2u ||
            !clean_call_binding(*s_box) || !roots_cover_managed_params(*s_box) ||
            try_query(table, s_box->binding.symbol) != Query::Box || !is_obj_ref(s_box->result) ||
            !copy_at(i_st - 8u, 0x3bu, 5u, s_box->source) ||
            !copy_at(i_st10, 0x42u, s_box->destination, 10u) ||
            !copy_at(i_st - 4u, 0x44u, 8u, s_add2->source) ||
            s_add2->destination != s_st->source ||
            !copy_at(i_st - 1u, 0x4cu, 10u, s_st->source + 1u)) {
            return false;
        }
        return true;
    }

    // 0x06000282 (CopyImplUnBoxEachElement)
    if (checked.local_count != 6u) return false;
    Id w5 = 0, i_st5 = UINT32_MAX;
    Id w10 = 0, i_st10 = UINT32_MAX;
    Id n_rv = 0;
    Id n_pay2 = 0, i_pay2 = UINT32_MAX;
    Id n_un = 0, i_un = UINT32_MAX;
    Id n_view = 0, i_view = UINT32_MAX;
    Id n_gc = 0, i_gc = UINT32_MAX;
    Id n_b1 = 0, i_b1 = UINT32_MAX;
    Id n_b2 = 0, i_b2 = UINT32_MAX;
    bool has_non_nullable_copy = false;
    for (Id i = 0; i < n; ++i) {
        const auto& ins = checked.instructions[i];
        if (ins.op == ir::Op::Call || ins.op == ir::Op::LoadStatic || ins.op == ir::Op::StoreStatic) {
            return false;
        }
        if (writes_reg(i, 0u) || writes_reg(i, 2u)) return false;
        if (writes_reg(i, 5u)) { ++w5; i_st5 = i; }
        if (writes_reg(i, 10u)) { ++w10; i_st10 = i; }
        if (ins.op != ir::Op::Managed) continue;
        const auto* s = site_at(i);
        if (!s) return false;
        switch (s->op) {
        case ManagedOp::Copy:
        case ManagedOp::LoadIndirect:
            if (s->binding.service) return false;
            break;
        case ManagedOp::NewObject:
            if (s->binding.service || s->il_offset != 0x6cu) return false;
            break;
        case ManagedOp::Throw:
            if (s->binding.service || s->il_offset != 0x71u) return false;
            break;
        case ManagedOp::Call: {
            if (!s->binding.service) {
                if (!s->binding.symbol) return false;
                const auto td = table.method(s->binding.symbol).definition;
                if (td.image != *core) return false;
                const bool ok_call = (s->il_offset == 0x67u && td.token == 0x06002224u) ||
                                     (s->il_offset == 0x83u && td.token == 0x0600036cu) ||
                                     (s->il_offset == 0x93u && td.token == 0x06001eabu);
                if (!ok_call) return false;
                if (s->il_offset == 0x83u || s->il_offset == 0x93u) has_non_nullable_copy = true;
                break;
            }
            const auto svc = static_cast<Service>(s->binding.service);
            if (svc != Service::ArrayTypeView && svc != Service::ArrayAssignmentQuery &&
                svc != Service::ArrayComponentSize && svc != Service::ArrayPayload &&
                svc != Service::AddInt32 && svc != Service::AddBytesNativeUInt) return false;
            if (svc == Service::ArrayPayload && s->il_offset == 0x27u) {
                ++n_pay2;
                i_pay2 = i;
            }
            if (svc == Service::ArrayAssignmentQuery) {
                const auto q = try_query(table, s->binding.symbol);
                if (!q) return false;
                if (*q == Query::ReferenceView) {
                    if (s->il_offset != 0x1au) return false;
                    ++n_rv;
                } else if (*q == Query::UnboxNullable) {
                    if (s->il_offset != 0x52u) return false;
                    ++n_un;
                    i_un = i;
                } else if (*q == Query::View) {
                    if (s->il_offset != 0x5fu) return false;
                    ++n_view;
                    i_view = i;
                } else if (*q == Query::ContainsGc) {
                    if (s->il_offset != 0x73u) return false;
                    ++n_gc;
                    i_gc = i;
                } else if (*q == Query::BoxedRawData) {
                    has_non_nullable_copy = true;
                    if (s->il_offset == 0x7du) { ++n_b1; i_b1 = i; }
                    else if (s->il_offset == 0x8du) { ++n_b2; i_b2 = i; }
                    else return false;
                }
            }
            break;
        }
        default:
            return false;
        }
    }
    if (w5 != 1u || w10 != 1u || n_rv != 1u || n_pay2 != 1u) return false;
    // loc 0 (slot 5) MUST come from arg 2 -> Query::CastTarget(0x07) -> Op::Move(0x0c).
    if (i_st5 < 2u || !same_block(i_st5 - 2u, 3u)) return false;
    const auto* s_ct = is_query_call(i_st5 - 1u, 0x07u, Query::CastTarget);
    const auto& mv5 = checked.instructions[i_st5];
    if (!s_ct || s_ct->count != 1u || !copy_at(i_st5 - 2u, 0x06u, 2u, s_ct->source) ||
        mv5.op != ir::Op::Move || mv5.il_offset != 0x0cu || mv5.x != 5u || mv5.y != s_ct->destination) {
        return false;
    }
    // dst ArrayPayload(0x27) MUST read arg 2.
    if (i_pay2 < 1u || !same_block(i_pay2 - 1u, 2u)) return false;
    const auto* s_pay2 = site_at(i_pay2);
    if (!s_pay2 || !copy_at(i_pay2 - 1u, 0x26u, 2u, s_pay2->source)) return false;
    // loc 5 (slot 10) MUST come directly from LoadIndirect at IL_0043.
    if (i_st10 < 1u || !same_block(i_st10 - 1u, 2u)) return false;
    const auto* s_ld = site_at(i_st10 - 1u);
    if (!s_ld || s_ld->op != ManagedOp::LoadIndirect || s_ld->il_offset != 0x43u ||
        !copy_at(i_st10, 0x44u, s_ld->destination, 10u)) return false;
    if (n_un) {
        if (n_un != 1u || i_un < 3u || !same_block(i_un - 3u, 4u)) return false;
        const auto* s_un = is_query_call(i_un, 0x52u, Query::UnboxNullable);
        const auto& mv_un = checked.instructions[i_un - 2u];
        if (!s_un || s_un->count != 3u ||
            !copy_at(i_un - 3u, 0x4eu, 8u, s_un->source) ||
            mv_un.op != ir::Op::Move || mv_un.il_offset != 0x4fu || mv_un.y != 5u ||
            mv_un.x != s_un->source + 1u ||
            !copy_at(i_un - 1u, 0x50u, 10u, s_un->source + 2u)) return false;
    }
    if (has_non_nullable_copy) {
        if (n_view != 1u || n_gc != 1u || n_b1 != 1u || n_b2 != 1u) return false;
        if (i_view < 1u || i_view + 2u >= n || !same_block(i_view - 1u, 4u)) return false;
        const auto* s_v = is_query_call(i_view, 0x5fu, Query::View);
        const auto& mv_v = checked.instructions[i_view + 1u];
        const auto& beq = checked.instructions[i_view + 2u];
        if (!s_v || s_v->count != 1u || !copy_at(i_view - 1u, 0x5du, 10u, s_v->source) ||
            mv_v.op != ir::Op::Move || mv_v.il_offset != 0x64u || mv_v.y != 5u ||
            beq.op != ir::Op::Beq || beq.il_offset != 0x65u || i_gc < 2u || beq.z != i_gc - 1u ||
            !((beq.x == s_v->destination && beq.y == mv_v.x) ||
              (beq.y == s_v->destination && beq.x == mv_v.x))) {
            return false;
        }
        // The fallthrough block between Beq (0x65) and ContainsGc (0x72) MUST end with Throw (0x71).
        const auto* s_thr = site_at(i_gc - 2u);
        if (i_view + 3u > i_gc - 2u || !same_block(i_view + 3u, (i_gc - 1u) - (i_view + 3u)) ||
            !s_thr || s_thr->op != ManagedOp::Throw || s_thr->il_offset != 0x71u) {
            return false;
        }
        // ContainsGc guard (0x72..0x78) -> fallthrough BulkMove (0x7a..0x88) | branch Memmove (0x8a..0x93).
        if (i_gc + 7u >= n || !same_block(i_gc - 1u, 3u) || i_b1 != i_gc + 4u ||
            !same_block(i_gc + 2u, 6u) || i_b2 < 2u || i_b2 + 2u >= n || !same_block(i_b2 - 2u, 5u)) {
            return false;
        }
        const auto& mv_gc = checked.instructions[i_gc - 1u];
        const auto* s_gc = is_query_call(i_gc, 0x73u, Query::ContainsGc);
        const auto& brf = checked.instructions[i_gc + 1u];
        if (mv_gc.op != ir::Op::Move || mv_gc.il_offset != 0x72u || mv_gc.y != 5u ||
            !s_gc || s_gc->count != 1u || mv_gc.x != s_gc->source ||
            brf.op != ir::Op::Brfalse || brf.il_offset != 0x78u ||
            brf.x != s_gc->destination || brf.z != i_b2 - 2u) {
            return false;
        }
        const auto* s_b1 = is_query_call(i_b1, 0x7du, Query::BoxedRawData);
        const auto* s_m1 = site_at(i_b1 + 2u);
        const auto& br_skip = checked.instructions[i_b1 + 3u];
        if (!s_b1 || !s_m1 || s_m1->op != ManagedOp::Call || s_m1->il_offset != 0x83u ||
            s_m1->count != 3u || !copy_at(i_b1 - 2u, 0x7au, 8u, s_m1->source) ||
            !copy_at(i_b1 - 1u, 0x7bu, 10u, s_b1->source) ||
            s_b1->source != s_m1->source + 1u || s_b1->destination != s_m1->source + 1u ||
            !copy_at(i_b1 + 1u, 0x82u, 6u, s_m1->source + 2u) ||
            br_skip.op != ir::Op::Br || br_skip.il_offset != 0x88u || br_skip.z <= i_b2 + 2u) {
            return false;
        }
        const auto* s_b2 = is_query_call(i_b2, 0x8du, Query::BoxedRawData);
        const auto* s_m2 = site_at(i_b2 + 2u);
        if (!s_b2 || !s_m2 || s_m2->op != ManagedOp::Call || s_m2->il_offset != 0x93u ||
            s_m2->count != 3u || !copy_at(i_b2 - 2u, 0x8au, 8u, s_m2->source) ||
            !copy_at(i_b2 - 1u, 0x8bu, 10u, s_b2->source) ||
            s_b2->source != s_m2->source + 1u || s_b2->destination != s_m2->source + 1u ||
            !copy_at(i_b2 + 1u, 0x92u, 6u, s_m2->source + 2u)) {
            return false;
        }
        // Only IL_0065 Beq (-> 0x72) and IL_0078 Brfalse (-> 0x8a) may branch into [0x72..0x93].
        for (Id k = 0; k < n; ++k) {
            const auto& ins = checked.instructions[k];
            if (!is_branch_op(ins.op)) continue;
            if (ins.z >= i_gc - 1u && ins.z <= i_b2 + 2u) {
                const bool ok_edge = (k == i_view + 2u && ins.z == i_gc - 1u) ||
                                     (k == i_gc + 1u && ins.z == i_b2 - 2u);
                if (!ok_edge) return false;
            }
        }
    }
    return true;
}

bool valid_assignment_site(const types::InstantiationTable& table, std::uint32_t caller,
                           const ir::ManagedSite& site, const ir::CheckedMethod* checked) {
    const auto& scope = table.scope();
    const auto& b = site.binding;
    if (b.service != assignment || !clean_call_binding(site) || !roots_cover_managed_params(site)) {
        return false;
    }
    const auto q = try_query(table, b.symbol);
    if (!q) return false;
    const auto core = scope.core_library();
    if (!core) return false;
    const auto def = table.method(caller).definition;
    const auto array_def = scope.find_type(*core, "System", "Array");
    const auto cor_def = scope.find_type(*core, "System.Reflection", "CorElementType");
    const auto is_array = [&](ValueType v, Kind k) {
        return v.kind == k && !v.readonly_byref && v.type != 0u &&
               table.type(v.type).definition == array_def;
    };
    const auto is_prim = [&](ValueType v, Kind k, std::uint8_t el) {
        return v.kind == k && !v.readonly_byref && v.type != 0u &&
               table.type(v.type).element == el;
    };
    const auto is_cor = [&](ValueType v) {
        return v.kind == Kind::I32 && !v.readonly_byref && v.type != 0u &&
               table.type(v.type).definition == cor_def;
    };
    const Id off = site.il_offset;
    bool ok = false;
    if (caller_role(scope, def, classify)) {
        if ((off == 0x01u || off == 0x0du) && *q == Query::View && site.count == 1u) {
            ok = is_array(b.parameters[0], Kind::Ref) && is_array(b.value, Kind::Ref);
        } else if ((off == 0x06u || off == 0x12u) && *q == Query::Element && site.count == 1u) {
            ok = is_array(b.parameters[0], Kind::Ref) && is_array(b.value, Kind::Ref);
        } else if (off == 0x1au && *q == Query::Same && site.count == 2u) {
            ok = is_array(b.parameters[0], Kind::Ref) && is_array(b.parameters[1], Kind::Ref) &&
                 is_prim(b.value, Kind::I32, 0x02u);
        } else if ((off == 0x25u || off == 0x2eu) && *q == Query::TypeDesc && site.count == 1u) {
            ok = is_array(b.parameters[0], Kind::ByRef) && is_prim(b.value, Kind::I32, 0x02u);
        } else if ((off == 0x38u || off == 0x66u || off == 0x84u || off == 0x90u ||
                    off == 0xdfu || off == 0xebu) && *q == Query::CanCast && site.count == 2u) {
            ok = is_array(b.parameters[0], Kind::ByRef) && is_array(b.parameters[1], Kind::Ref) &&
                 is_prim(b.value, Kind::I32, 0x02u);
        } else if ((off == 0x45u || off == 0x4du) && *q == Query::TableView && site.count == 1u) {
            ok = is_array(b.parameters[0], Kind::ByRef) && is_array(b.value, Kind::Ref);
        } else if ((off == 0x54u || off == 0x5cu || off == 0x72u || off == 0x7au) &&
                   *q == Query::Value && site.count == 1u) {
            ok = is_array(b.parameters[0], Kind::Ref) && is_prim(b.value, Kind::I32, 0x02u);
        } else if ((off == 0x9cu || off == 0xa4u) && *q == Query::Primitive && site.count == 1u) {
            ok = is_array(b.parameters[0], Kind::Ref) && is_prim(b.value, Kind::I32, 0x02u);
        } else if ((off == 0xacu || off == 0xb4u) && *q == Query::ElementKind && site.count == 1u) {
            ok = is_array(b.parameters[0], Kind::Ref) && is_cor(b.value);
        } else if ((off == 0xf5u || off == 0xffu) && *q == Query::Interface && site.count == 1u) {
            ok = is_array(b.parameters[0], Kind::Ref) && is_prim(b.value, Kind::I32, 0x02u);
        }
    } else if (caller_role(scope, def, cast_each)) {
        if (off == 0x01u && *q == Query::CastTarget && site.count == 1u) {
            ok = is_array(b.parameters[0], Kind::Ref) && is_array(b.value, Kind::Ref);
        } else if ((off == 0x0du || off == 0x1fu) && *q == Query::ReferenceView && site.count == 1u) {
            ok = is_prim(b.parameters[0], Kind::ByRef, 0x05u) && is_prim(b.value, Kind::ByRef, 0x1cu);
        } else if (off == 0x43u && *q == Query::Check && site.count == 2u) {
            ok = is_array(b.parameters[0], Kind::Ref) && is_prim(b.parameters[1], Kind::Ref, 0x1cu) &&
                 is_prim(b.value, Kind::Ref, 0x1cu);
        }
    } else if (caller_role(scope, def, box_each)) {
        if (off == 0x07u && *q == Query::CastTarget && site.count == 1u) {
            ok = is_array(b.parameters[0], Kind::Ref) && is_array(b.value, Kind::Ref);
        } else if (off == 0x2au && *q == Query::ReferenceView && site.count == 1u) {
            ok = is_prim(b.parameters[0], Kind::ByRef, 0x05u) && is_prim(b.value, Kind::ByRef, 0x1cu);
        }
    } else if (caller_role(scope, def, unbox_each)) {
        if (off == 0x07u && *q == Query::CastTarget && site.count == 1u) {
            ok = is_array(b.parameters[0], Kind::Ref) && is_prim(b.value, Kind::I32, 0x09u);
        } else if (off == 0x1au && *q == Query::ReferenceView && site.count == 1u) {
            ok = is_prim(b.parameters[0], Kind::ByRef, 0x05u) && is_prim(b.value, Kind::ByRef, 0x1cu);
        } else if (off == 0x47u && *q == Query::IsNullable && site.count == 1u) {
            ok = is_prim(b.parameters[0], Kind::I32, 0x09u) && is_prim(b.value, Kind::I32, 0x02u);
        } else if (off == 0x52u && *q == Query::UnboxNullable && site.count == 3u) {
            ok = is_prim(b.parameters[0], Kind::ByRef, 0x05u) &&
                 is_prim(b.parameters[1], Kind::I32, 0x09u) &&
                 is_prim(b.parameters[2], Kind::Ref, 0x1cu) && b.value == ValueType{};
        } else if (off == 0x5fu && *q == Query::View && site.count == 1u) {
            ok = is_prim(b.parameters[0], Kind::Ref, 0x1cu) && is_prim(b.value, Kind::I32, 0x09u);
        } else if (off == 0x73u && *q == Query::ContainsGc && site.count == 1u) {
            ok = is_prim(b.parameters[0], Kind::I32, 0x09u) && is_prim(b.value, Kind::I32, 0x02u);
        } else if ((off == 0x7du || off == 0x8du) && *q == Query::BoxedRawData && site.count == 1u) {
            ok = is_prim(b.parameters[0], Kind::Ref, 0x1cu) && is_prim(b.value, Kind::ByRef, 0x05u);
        }
    } else if (caller_role(scope, def, widen_each)) {
        if (off == 0x55u && *q == Query::PrimitiveWiden && site.count == 4u) {
            ok = is_prim(b.parameters[0], Kind::ByRef, 0x05u) &&
                 is_prim(b.parameters[1], Kind::ByRef, 0x05u) &&
                 is_cor(b.parameters[2]) && b.parameters[3] == b.parameters[2] &&
                 b.value == ValueType{};
        }
    } else if (caller_role(scope, def, internal_set_value)) {
        if (off == 0x08u && *q == Query::Element && site.count == 1u) {
            ok = is_array(b.parameters[0], Kind::Ref) && is_array(b.value, Kind::Ref);
        } else if (off == 0x10u && *q == Query::TypeDesc && site.count == 1u) {
            ok = is_array(b.parameters[0], Kind::ByRef) && is_prim(b.value, Kind::I32, 0x02u);
        } else if (off == 0x27u && *q == Query::TableView && site.count == 1u) {
            ok = is_array(b.parameters[0], Kind::ByRef) && is_prim(b.value, Kind::I32, 0x09u);
        } else if ((off == 0x31u || off == 0x9fu) && *q == Query::Value && site.count == 1u) {
            ok = is_prim(b.parameters[0], Kind::I32, 0x09u) && is_prim(b.value, Kind::I32, 0x02u);
        } else if ((off == 0x4au || off == 0x10fu) && *q == Query::ContainsGc && site.count == 1u) {
            ok = is_prim(b.parameters[0], Kind::I32, 0x09u) && is_prim(b.value, Kind::I32, 0x02u);
        } else if ((off == 0x52u || off == 0x117u) && *q == Query::GcFieldBytes && site.count == 1u) {
            ok = is_prim(b.parameters[0], Kind::I32, 0x09u) && is_prim(b.value, Kind::I32, 0x09u);
        } else if (off == 0x5cu && *q == Query::ZeroWindowView && site.count == 1u) {
            ok = is_prim(b.parameters[0], Kind::ByRef, 0x05u) && is_prim(b.value, Kind::ByRef, 0x18u);
        } else if ((off == 0x75u || off == 0x134u) && *q == Query::FieldBytes && site.count == 1u) {
            ok = is_prim(b.parameters[0], Kind::I32, 0x09u) && is_prim(b.value, Kind::I32, 0x09u);
        } else if ((off == 0x8cu || off == 0xccu) && *q == Query::ReferenceView && site.count == 1u) {
            ok = is_prim(b.parameters[0], Kind::ByRef, 0x05u) && is_prim(b.value, Kind::ByRef, 0x1cu);
        } else if (off == 0xa7u && *q == Query::ObjectTypeHandle && site.count == 0u) {
            ok = is_prim(b.value, Kind::I32, 0x09u);
        } else if (off == 0xb0u && *q == Query::TableView && site.count == 1u) {
            ok = is_prim(b.parameters[0], Kind::ByRef, 0x09u) && is_prim(b.value, Kind::I32, 0x09u);
        } else if ((off == 0xb9u || off == 0xf1u) && *q == Query::IsInstanceOfAny && site.count == 2u) {
            ok = is_prim(b.parameters[0], Kind::I32, 0x09u) &&
                 is_prim(b.parameters[1], Kind::Ref, 0x1cu) &&
                 is_prim(b.value, Kind::Ref, 0x1cu);
        } else if (off == 0xf9u && *q == Query::IsNullable && site.count == 1u) {
            ok = is_prim(b.parameters[0], Kind::I32, 0x09u) && is_prim(b.value, Kind::I32, 0x02u);
        } else if (off == 0x104u && *q == Query::UnboxNullable && site.count == 3u) {
            ok = is_prim(b.parameters[0], Kind::ByRef, 0x05u) &&
                 is_prim(b.parameters[1], Kind::I32, 0x09u) &&
                 is_prim(b.parameters[2], Kind::Ref, 0x1cu) && b.value == ValueType{};
        } else if ((off == 0x122u || off == 0x13fu || off == 0x19cu || off == 0x1b0u) &&
                   *q == Query::BoxedRawData && site.count == 1u) {
            ok = is_prim(b.parameters[0], Kind::Ref, 0x1cu) && is_prim(b.value, Kind::ByRef, 0x05u);
        } else if (off == 0x14eu && *q == Query::View && site.count == 1u) {
            ok = is_prim(b.parameters[0], Kind::Ref, 0x1cu) && is_prim(b.value, Kind::I32, 0x09u);
        } else if (off == 0x154u && *q == Query::Primitive && site.count == 1u) {
            ok = is_prim(b.parameters[0], Kind::I32, 0x09u) && is_prim(b.value, Kind::I32, 0x02u);
        } else if (off == 0x15cu && *q == Query::TruePrimitive && site.count == 1u) {
            ok = is_prim(b.parameters[0], Kind::I32, 0x09u) && is_prim(b.value, Kind::I32, 0x02u);
        } else if ((off == 0x16eu || off == 0x176u) && *q == Query::ElementKind && site.count == 1u) {
            ok = is_prim(b.parameters[0], Kind::I32, 0x09u) && is_cor(b.value);
        } else if (off == 0x181u && *q == Query::CanPrimitiveWiden && site.count == 2u) {
            ok = is_cor(b.parameters[0]) && b.parameters[1] == b.parameters[0] &&
                 is_prim(b.value, Kind::I32, 0x02u);
        } else if (off == 0x1bbu && *q == Query::PrimitiveWiden && site.count == 4u) {
            ok = is_prim(b.parameters[0], Kind::ByRef, 0x05u) &&
                 is_prim(b.parameters[1], Kind::ByRef, 0x05u) &&
                 is_cor(b.parameters[2]) && b.parameters[3] == b.parameters[2] &&
                 b.value == ValueType{};
        }
    }
    if (!ok) return false;
    return !checked || (matches_checked_site(*checked, site) &&
                        valid_assignment_consumers(table, caller, *checked));
}

bool valid_primitive_assignment_site(const types::InstantiationTable& table, std::uint32_t caller,
                                     const ir::ManagedSite& site) {
    const auto& scope = table.scope();
    const auto& b = site.binding;
    if (!caller_role(scope, table.method(caller).definition, classify) ||
        b.service != primitive_assignment || !clean_call_binding(site)) {
        return false;
    }
    const auto q = try_query(table, b.symbol);
    if (!q) return false;
    switch (*q) {
    case Query::View: case Query::Element: case Query::Same: case Query::TypeDesc:
    case Query::TableView: case Query::Value: case Query::Primitive:
    case Query::ElementKind: case Query::Interface:
        break;
    default:
        return false;
    }
    const auto core = scope.core_library();
    if (!core) return false;
    const auto array_def = scope.find_type(*core, "System", "Array");
    const auto is_array_param = [&](const ValueType& p, Kind expected_kind) {
        return p.kind == expected_kind && !p.readonly_byref && p.type != 0u &&
               table.type(p.type).definition == array_def;
    };
    const bool pair = *q == Query::Same;
    const bool addr = *q == Query::TypeDesc || *q == Query::TableView;
    if (site.count != (pair ? 2u : 1u)) return false;
    if (!is_array_param(b.parameters[0], addr ? Kind::ByRef : Kind::Ref)) return false;
    if (pair && !is_array_param(b.parameters[1], Kind::Ref)) return false;
    if (*q == Query::View || *q == Query::Element || *q == Query::TableView) {
        return is_array_param(b.value, Kind::Ref);
    }
    return b.value.kind == Kind::I32;
}

bool valid_array_get_value_site(const types::InstantiationTable& table, std::uint32_t caller,
                                const ir::ManagedSite& site, const ir::CheckedMethod* checked) {
    const auto& scope = table.scope();
    const auto& b = site.binding;
    const bool is_query = b.service == get_value_query;
    const bool is_box = b.service == box_array_element;
    const auto def = table.method(caller).definition;
    const bool is_get_val = caller_role(scope, def, internal_get_value);
    const bool is_box_copy = is_box && caller_role(scope, def, box_each);
    if ((!is_query && !is_box) || (!is_get_val && !is_box_copy) ||
        !clean_call_binding(site) || !roots_cover_managed_params(site)) {
        return false;
    }
    const auto q = try_query(table, b.symbol);
    if (!q) return false;
    const auto core = scope.core_library();
    if (!core) return false;
    const auto array_def = scope.find_type(*core, "System", "Array");
    const auto is_array = [&](ValueType v, Kind k) {
        return v.kind == k && !v.readonly_byref && v.type != 0u &&
               table.type(v.type).definition == array_def;
    };
    const auto is_prim = [&](ValueType v, Kind k, std::uint8_t el) {
        return v.kind == k && !v.readonly_byref && v.type != 0u &&
               table.type(v.type).element == el;
    };
    if (is_box) {
        const Id expected_off = is_box_copy ? 0x3du : 0x4cu;
        if (site.il_offset != expected_off || *q != Query::Box || site.count != 2u ||
            site.source != site.destination ||
            !is_array(b.parameters[0], Kind::Ref) ||
            !is_prim(b.parameters[1], Kind::ByRef, 0x05u) ||
            !is_prim(b.value, Kind::Ref, 0x1cu)) {
            return false;
        }
    } else {
        if (!is_get_val || site.count != 1u) return false;
        bool ok = false;
        if (site.il_offset == 0x08u && *q == Query::Element) {
            ok = is_array(b.parameters[0], Kind::Ref) && is_array(b.value, Kind::Ref);
        } else if (site.il_offset == 0x10u && *q == Query::TypeDesc) {
            ok = is_array(b.parameters[0], Kind::ByRef) && is_prim(b.value, Kind::I32, 0x02u);
        } else if (site.il_offset == 0x27u && *q == Query::TableView) {
            ok = is_array(b.parameters[0], Kind::ByRef) && is_array(b.value, Kind::Ref);
        } else if (site.il_offset == 0x30u && *q == Query::Value) {
            ok = is_array(b.parameters[0], Kind::Ref) && is_prim(b.value, Kind::I32, 0x02u);
        } else if (site.il_offset == 0x55u && *q == Query::ReferenceView) {
            ok = is_prim(b.parameters[0], Kind::ByRef, 0x05u) && is_prim(b.value, Kind::ByRef, 0x1cu);
        }
        if (!ok) return false;
    }
    return !checked || (matches_checked_site(*checked, site) &&
                        (!is_box_copy || valid_assignment_consumers(table, caller, *checked)));
}

}  // namespace novaclr::bcl::net10
