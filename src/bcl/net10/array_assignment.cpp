#include "array_assignment.h"

#include "service_catalog.h"
#include "il/decode.h"
#include "types/assignability.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"
#include "vm/object_ops.h"

#include <algorithm>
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
constexpr Id classify = 0x06000265;
constexpr Id internal_get_value = 0x06000266;
constexpr Id cast_each = 0x06000284;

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
    if (m.flags != 0x91u) {
        return false;
    }
    if (role == classify) {
        return m.name == "CanAssignArrayType" &&
               signature({0, 2, 0x11, 0x81, 0xd8, 0x12, 0x81, 0xd0, 0x12, 0x81, 0xd0});
    }
    return role == cast_each && m.name == "CopyImplCastCheckEachElement" &&
           signature({0, 5, 1, 0x12, 0x81, 0xd0, 8, 0x12, 0x81, 0xd0, 8, 8});
}

Id exact(Fact fact) {
    // Both consumers read an element descriptor before returning. A
    // possible null can only fault and cannot invalidate a return fact.
    return fact.kind == FactKind::Array || fact.kind == FactKind::NonNull ||
           fact.kind == FactKind::MaybeArray ? fact.element_type : 0;
}

bool reference(Table& table, Id id) {
    if (!id) {
        return false;
    }
    const auto& t = table.type(id);
    return t.element == 0x1d || (t.definition.token && !table.is_value_type(id));
}

bool is_interface(const Table& table, Id id) {
    const auto def = table.type(id).definition;
    return def.token && (table.scope().image(def.image).tables().column(def.token, 0) & 0x20);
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
    ElementKind, Interface, CastTarget, Check, ReferenceView, Box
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
    const auto check = [&](Query kind, std::string_view type, std::string_view name, Id flags, Id impl,
                           std::initializer_list<std::uint8_t> bytes) -> std::optional<Query> {
        const auto ns = type == "Array" ? "System" : "System.Runtime.CompilerServices";
        if (m.owner == scope.find_type(def.image, ns, type).token && m.name == name &&
            m.flags == flags && m.impl_flags == impl && m.signature.size == bytes.size() &&
            std::equal(bytes.begin(), bytes.end(), m.signature.data)) {
            return kind;
        }
        return std::nullopt;
    };
    switch (def.token) {
    case 0x0600811b:
        if (!matches_array_projection(scope, def, Service::ArrayTypeView)) return std::nullopt;
        return Query::View;
    case 0x06008157:
        return check(Query::Element, "MethodTable", "GetArrayElementTypeHandle", 0x86, 0x100,
                     {0x20, 0, 0x11, 0x9c, 0x4c});
    case 0x06008171:
        return check(Query::Same, "TypeHandle", "AreSameType", 0x96, 0, {0, 2, 2, 0x11, 0x9c, 0x4c, 0x11, 0x9c, 0x4c});
    case 0x0600816d:
        return check(Query::TypeDesc, "TypeHandle", "get_IsTypeDesc", 0x886, 0x100, {0x20, 0, 2});
    case 0x06008173:
        return check(Query::CanCast, "TypeHandle", "CanCastTo", 0x86, 0x100, {0x20, 1, 2, 0x11, 0x9c, 0x4c});
    case 0x0600816e:
        return check(Query::TableView, "TypeHandle", "AsMethodTable", 0x86, 0x100, {0x20, 0, 0x0f, 0x11, 0x9c, 0x34});
    case 0x0600814c:
        return check(Query::Value, "MethodTable", "get_IsValueType", 0x886, 0, {0x20, 0, 2});
    case 0x0600814f:
        return check(Query::Primitive, "MethodTable", "get_IsPrimitive", 0x886, 0, {0x20, 0, 2});
    case 0x06008159:
        return check(Query::ElementKind, "MethodTable", "GetPrimitiveCorElementType", 0x86, 0x1000,
                     {0x20, 0, 0x11, 0xa0, 0x80});
    case 0x0600814b:
        return check(Query::Interface, "MethodTable", "get_IsInterface", 0x886, 0, {0x20, 0, 2});
    case 0x0600026d:
        return check(Query::CastTarget, "Array", "get_ElementMethodTable", 0x881, 0, {0x20, 0, 0xf, 0x11, 0x9c, 0x34});
    case 0x06008096:
        return check(Query::Check, "CastHelpers", "ChkCastAny", 0x93, 0, {0, 2, 0x1c, 0xf, 1, 0x1c});
    case 0x0600811a:
        return check(Query::Box, "RuntimeHelpers", "Box", 0x93, 0,
                     {0x00, 0x02, 0x1c, 0x0f, 0x11, 0x9c, 0x34, 0x10, 0x05});
    default:
        if (target.arguments.size() == 2 &&
            table.type(target.arguments[0]).element == 5 &&
            table.type(target.arguments[1]).element == 0x1c &&
            classify_service(scope, def, {Service::ReinterpretByRef}) == Service::ReinterpretByRef) {
            return Query::ReferenceView;
        }
        return std::nullopt;
    }
}

Query query(const Table& table, Id id) {
    const auto q = try_query(table, id);
    require(q.has_value());
    return *q;
}

Id array_element(vm::ManagedHeap& heap, gc::ObjectRef array) {
    if (!array.address) {
        throw vm::ObjectFault{vm::FaultKind::NullReference};
    }
    auto& table = heap.instances();
    const auto& type = table.type(heap.type_id(array));
    require(type.element == 0x1d && type.arguments.size() == 1 && reference(table, type.arguments.front()));
    return type.arguments.front();
}

Id any_array_element(vm::ManagedHeap& heap, gc::ObjectRef array) {
    if (!array.address) {
        throw vm::ObjectFault{vm::FaultKind::NullReference};
    }
    auto& table = heap.instances();
    const auto& type = table.type(heap.type_id(array));
    require(heap.heap().type(array).shape == gc::HeapShape::Array &&
            type.element == 0x1du && type.arguments.size() == 1 && !type.open_definition);
    return type.arguments.front();
}

Id primitive_array_element(vm::ManagedHeap& heap, gc::ObjectRef array) {
    if (!array.address) {
        throw vm::ObjectFault{vm::FaultKind::NullReference};
    }
    auto& table = heap.instances();
    const auto& type = table.type(heap.type_id(array));
    require(heap.heap().type(array).shape == gc::HeapShape::Array &&
            type.element == 0x1d && type.arguments.size() == 1 && !type.open_definition &&
            reduced_integral_element(table, type.arguments.front()) != 0 &&
            heap.heap().layout(array).reference_offsets().empty());
    return type.arguments.front();
}

bool is_normalized_integral_helper(const Table& table, types::MethodId symbol) {
    if (!symbol) return false;
    const auto& target = table.method(symbol);
    if (target.parameters.size() != 1 || !target.arguments.empty()) return false;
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
    bool ok = code.size() == 13 &&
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

std::optional<ValueType> ArrayAssignmentProof::local(Id index) const {
    if (index < 32u && (view_mask_ & (1u << index)) != 0u) {
        return array_;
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
    if (binding.service == get_value_query && count == 1 && !binding.constrained_type &&
        binding.owner.kind == Kind::Void && binding.value.kind == Kind::I32 &&
        value_element_.has_value() && try_query(table, binding.symbol) == Query::Value) {
        return Fact{FactKind::I32, *value_element_ ? 1u : 0u};
    }
    if (!reduced_ || !norm_ || !args || count != 1 || binding.service || binding.constrained_type ||
        binding.owner.kind != Kind::Void || binding.symbol != norm_ ||
        binding.value.kind != Kind::I32 || binding.parameters.size() != 1 ||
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
            require(site.count == 1 && site.binding.owner == array_, site.il_offset);
            site.op = ManagedOp::Call;
            site.binding.owner = {};
            site.binding.receiver_type = 0;
            site.binding.parameters = {array_};
        } else if (site.op == ManagedOp::LoadField) {
            require(site.count == 1 && site.binding.owner == array_ &&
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
    if (caller_role(scope, source, internal_get_value)) {
        const auto body = scope.image(source.image).body(source.token);
        require(!body.has_eh && body.il.size == 106u && locals.size() == 6u &&
                locals == table.locals(caller) && inputs.size() == 2u);
        const auto array = ValueType{Kind::Ref, table.core_type("Array")};
        const auto object = ValueType{Kind::Ref, table.primitive(0x1cu)};
        const auto bytes = ValueType{Kind::ByRef, table.primitive(0x05u)};
        const auto boolean = ValueType{Kind::I32, table.primitive(0x02u)};
        const auto uint16_val = ValueType{Kind::I32, table.primitive(0x07u)};
        const auto mt_def = scope.find_type(source.image, "System.Runtime.CompilerServices", "MethodTable");
        const auto th_def = scope.find_type(source.image, "System.Runtime.CompilerServices", "TypeHandle");
        const auto is_mt_ptr = [&](types::TypeId id) {
            const auto& t = table.type(id);
            return t.element == 0x0fu && t.arguments.size() == 1 &&
                   table.type(t.arguments.front()).definition == mt_def;
        };
        const auto is_byte_byref = [&](types::TypeId id) {
            const auto& t = table.type(id);
            return t.element == 0x10u && t.arguments.size() == 1 &&
                   table.type(t.arguments.front()).element == 0x05u;
        };
        require(is_mt_ptr(locals[0]) && table.type(locals[1]).definition == th_def &&
                is_byte_byref(locals[2]) && table.type(locals[3]).element == 0x1cu &&
                is_mt_ptr(locals[4]) && is_byte_byref(locals[5]));
        proof.array_ = array;
        proof.view_mask_ = (1u << 0) | (1u << 1) | (1u << 4);
        if (const auto elem = exact(inputs[0])) {
            proof.value_element_ = table.is_value_type(elem);
        } else if (inputs[0].kind == FactKind::MaybeReducedArray && reduced_class(table, inputs[0]) != 0) {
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
    const bool classifier = caller_role(scope, source, classify);
    if (!classifier && !caller_role(scope, source, cast_each)) {
        return proof;
    }
    const auto body = scope.image(source.image).body(source.token);
    require(!body.has_eh && body.il.size == (classifier ? 266u : 83u) &&
            locals.size() == (classifier ? 6u : 5u) && locals == table.locals(caller));
    // Require allocation facts or a non-covariant vector identity. In
    // particular, System.Array and object[] signatures alone do not suffice.
    const bool ref_pair = inputs.size() == (classifier ? 2u : 5u) &&
                          reference(table, exact(inputs[0])) &&
                          reference(table, exact(inputs[classifier ? 1 : 2]));
    const std::uint8_t r0 = classifier && inputs.size() == 2u ? reduced_class(table, inputs[0]) : 0u;
    const bool prim_pair = !ref_pair && classifier && inputs.size() == 2u &&
                           r0 != 0 && r0 == reduced_class(table, inputs[1]);
    if (!ref_pair && !prim_pair) {
        throw Failure{Error::Unsupported, "Array assignment requires two proven reference element identities"};
    }
    const Id query_service = prim_pair ? primitive_assignment : assignment;
    const auto array = ValueType{Kind::Ref, table.core_type("Array")};
    const auto object = ValueType{Kind::Ref, table.primitive(0x1c)};
    const auto bytes = ValueType{Kind::ByRef, table.primitive(5)};
    proof.array_ = array;
    const Id view_count = classifier ? 4u : 1u;
    proof.view_mask_ = (1u << view_count) - 1u;
    for (Id i = 0; i < view_count; ++i) {
        const auto& t = table.type(locals[i]);
        const bool handle = classifier && i < 2;
        const auto def = scope.find_type(source.image, "System.Runtime.CompilerServices",
                                         handle ? "TypeHandle" : "MethodTable");
        require(handle ? t.definition == def : t.element == 0x0f && t.arguments.size() == 1 &&
                table.type(t.arguments.front()).definition == def);
    }
    const auto decoded = il::decode(body.il);
    for (const auto& ins : decoded) {
        require(ins.prefixes.empty(), ins.il_offset);
        const bool receiver = ins.code == il::Code::Callvirt;
        if (!receiver && ins.code != il::Code::Call) {
            continue;
        }
        const Id offset = ins.il_offset;
        if (classifier ? (offset == 0xbd || offset == 0xc4 || offset == 0xd1)
                       : (offset == 0x13 || offset == 0x25 || offset == 0x31 || offset == 0x3b)) {
            continue; // Normal arithmetic helpers and Unsafe.Add<object>.
        }
        ir::ManagedBinding b;
        b.symbol = table.bind_method(caller, ins.operand);
        types::validate_method_constraints(table, b.symbol);
        b.parameters = {array};
        if (!classifier && (offset == 8 || offset == 0x1a)) {
            require(matches_array_projection(scope, table.method(b.symbol).definition, Service::ArrayPayload), offset);
            b.service = static_cast<Id>(Service::ArrayPayload);
            b.value = bytes;
        } else {
            const auto q = query(table, b.symbol);
            require(receiver == (q == Query::CastTarget), offset);
            b.service = query_service;
            b.value = {Kind::I32, table.primitive(2)};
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
            case Query::ReferenceView:
                b.parameters = {bytes};
                b.value = {Kind::ByRef, object.type};
                break;
            default:
                break;
            }
        }
        const auto op = receiver ? ManagedOp::CallVirt : ManagedOp::Call;
        require(proof.uses_.emplace(offset, ArrayAssignmentProof::Use{op, ins.operand, b}).second);
    }
    require(proof.uses_.size() == (classifier ? 25u : 6u));
    if (prim_pair) {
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
        const auto norm0 = table.bind_method(caller, decoded[by_off.at(0xbdu)].operand);
        const auto norm1 = table.bind_method(caller, decoded[by_off.at(0xc4u)].operand);
        const auto norm_val = [](std::uint32_t v) {
            return (v - ((0x02000aa0u >> (v & 31u)) & 1u)) & 0xffu;
        };
        require(norm0 == norm1 && is_normalized_integral_helper(table, norm0) &&
                norm_val(r0) == r0 && norm_val(r0 + 1u) == r0);
        for (const auto& ins : decoded) {
            if ((ins.code == Code::Call || ins.code == Code::Callvirt) &&
                ins.il_offset != 0xbdu && ins.il_offset != 0xc4u) {
                require(table.bind_method(caller, ins.operand) != norm0, ins.il_offset);
            }
        }
        proof.reduced_ = r0;
        proof.norm_ = norm0;
    }
    return proof;
}

std::optional<Fact> fold_assignment(Table& table, const ir::ManagedBinding& binding,
                                     const Fact* args, Id count) {
    if (!args || !binding.symbol || count != binding.parameters.size() || binding.owner.kind != Kind::Void) {
        return std::nullopt;
    }
    if (binding.service == get_value_query && count == 1) {
        const auto q = query(table, binding.symbol);
        if (q == Query::TypeDesc) {
            return Fact{FactKind::I32, 0};
        }
    }
    if (binding.service == assignment && count == 1) {
        const auto q = query(table, binding.symbol);
        // Reference element guards are applied at both preparation and use.
        if (q == Query::Value || q == Query::Primitive || q == Query::TypeDesc) {
            return Fact{FactKind::I32, 0};
        }
    }
    if (binding.service == primitive_assignment && count == 1) {
        const auto q = query(table, binding.symbol);
        if (q == Query::TypeDesc || q == Query::Interface) {
            return Fact{FactKind::I32, 0};
        }
        if (q == Query::Value || q == Query::Primitive) {
            return Fact{FactKind::I32, 1};
        }
        if (q == Query::ElementKind) {
            if (const auto elem = exact(args[0])) {
                const auto& et = table.type(elem);
                const std::uint8_t code = et.element ? et.element
                    : types::enum_underlying_element(table, elem);
                if (code) {
                    return Fact{FactKind::I32, code};
                }
            }
            return Fact{FactKind::BelowUnsigned, 26};
        }
    }
    if (!binding.service && count == 1 && !binding.constrained_type && binding.value.kind == Kind::I32 &&
        args[0].kind == FactKind::I32 && binding.parameters.size() == 1 &&
        binding.parameters[0].kind == Kind::I32 && is_normalized_integral_helper(table, binding.symbol)) {
        const std::uint32_t bit = (0x02000aa0u >> (args[0].bits & 31u)) & 1u;
        return Fact{FactKind::I32, (args[0].bits - bit) & 0xffu};
    }
    if (binding.service || count != 2 || binding.constrained_type || binding.value.kind != Kind::I32 ||
        !caller_role(table.scope(), table.method(binding.symbol).definition, classify) ||
        table.method(binding.symbol).result != binding.value.type ||
        !(binding.parameters[0] == ValueType{Kind::Ref, table.core_type("Array")}) ||
        !(binding.parameters[1] == binding.parameters[0])) {
        return std::nullopt;
    }
    const auto r0 = reduced_class(table, args[0]);
    if (r0 != 0 && r0 == reduced_class(table, args[1])) {
        return Fact{FactKind::I32, 0};
    }
    const auto from = exact(args[0]), to = exact(args[1]);
    if (!reference(table, from) || !reference(table, to)) {
        return std::nullopt;
    }
    // Normal-return fact for the reference-only branch at IL_00dc.
    // The ordinary CanAssignArrayType call and all its checked branches
    // still execute. In particular no fact can bypass the element cast.
    const auto simple = types::can_cast(table, from, to);
    const auto check = !simple && (types::can_cast(table, to, from) ||
                                    is_interface(table, to) || is_interface(table, from));
    return Fact{FactKind::I32, simple ? 0u : check ? 2u : 1u};
}

void execute_assignment_query(const ir::ManagedSite& site, vm::ManagedValues& values,
                              vm::ManagedHeap& heap, types::LayoutTable& layouts) {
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
    const bool pair = q == Query::CanCast || q == Query::Same || q == Query::Check;
    require(site.count == (pair ? 2u : 1u) && site.count == site.binding.parameters.size() &&
            first <= UINT32_MAX - site.count);
    if (get_val) {
        require(!pair);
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
            values.set_bits(dst, 0);
            return;
        case Query::Value:
            values.set_bits(dst, table.is_value_type(element) ? 1u : 0u);
            return;
        default:
            throw Failure{Error::Unsupported, "Unexpected array get-value query"};
        }
    }
    if (prim) {
        if (q == Query::ReferenceView || q == Query::CastTarget || q == Query::Check || q == Query::CanCast) {
            throw Failure{Error::Unsupported, "Reference assignment query is forbidden on primitive arrays"};
        }
        const bool address = q == Query::TypeDesc || q == Query::TableView;
        const auto array_type = table.core_type("Array");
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
            values.set_bits(dst, 0);
            return;
        case Query::Value: case Query::Primitive:
            values.set_bits(dst, 1);
            return;
        case Query::Same: {
            const auto other = primitive_array_element(heap, values.reference(first + 1));
            values.set_bits(dst, element == other ? 1u : 0u);
            return;
        }
        case Query::ElementKind: {
            const auto& et = table.type(element);
            const std::uint8_t code = et.element ? et.element : layouts.integer_element(element);
            require(code != 0);
            values.set_bits(dst, code);
            return;
        }
        default:
            throw Failure{Error::Unsupported, "Unexpected primitive array assignment query"};
        }
    }
    if (q == Query::ReferenceView) {
        require(site.binding.parameters[0] == ValueType{Kind::ByRef, table.primitive(5)} &&
                site.result == ValueType{Kind::ByRef, table.primitive(0x1c)});
        array_element(heap, values.address(first).owner());
        values.copy(dst, first);
        return;
    }
    const bool address = q == Query::CanCast || q == Query::TypeDesc || q == Query::TableView;
    const auto array_type = table.core_type("Array");
    require(site.binding.parameters[0] == ValueType{address ? Kind::ByRef : Kind::Ref, array_type} &&
            (!pair || site.binding.parameters[1] == ValueType{Kind::Ref,
                q == Query::Check ? table.primitive(0x1c) : array_type}));
    const auto array = address ? values.address(first).load_reference() : values.reference(first);
    const auto element = array_element(heap, array);
    switch (q) {
    case Query::CastTarget: case Query::View: case Query::Element: case Query::TableView:
        require(site.result == ValueType{Kind::Ref, array_type});
        values.set_reference(dst, array);
        return;
    case Query::Value: case Query::Primitive: case Query::TypeDesc:
        values.set_bits(dst, 0);
        return;
    case Query::Interface:
        values.set_bits(dst, is_interface(table, element));
        return;
    case Query::Same: case Query::CanCast: {
        const auto other = array_element(heap, values.reference(first + 1));
        values.set_bits(dst, q == Query::Same ? element == other : types::can_cast(table, element, other));
        return;
    }
    case Query::Check: {
        require(site.result == ValueType{Kind::Ref, table.primitive(0x1c)});
        // ChkCastAny is precisely a single castclass check. stind.ref is
        // still a separate instruction in the original managed loop.
        const auto value = values.reference(first + 1);
        if (value.address && !types::can_cast(table, heap.type_id(value), element)) {
            throw vm::ObjectFault{vm::FaultKind::InvalidCast};
        }
        values.set_reference(dst, value);
        return;
    }
    default:
        throw Failure{Error::Unsupported, "Primitive array assignment is not enabled"};
    }
}

bool valid_primitive_assignment_site(const types::InstantiationTable& table, std::uint32_t caller,
                                     const ir::ManagedSite& site) {
    const auto& scope = table.scope();
    const auto& b = site.binding;
    if (!caller_role(scope, table.method(caller).definition, classify) ||
        site.op != ManagedOp::Call || b.service != primitive_assignment ||
        !(b.owner == ValueType{}) || b.constrained_type || b.receiver_type ||
        b.constructor || b.delegate || b.function || b.string_length != UINT32_MAX ||
        b.writes_last_argument || b.writes_receiver || b.numeric != ir::Numeric::None ||
        b.unaligned || b.readonly_element || b.transfer != ir::CallTransfer::Normal ||
        b.vararg_start != UINT32_MAX || b.returns_typed_reference || b.argument_frame ||
        b.nonzero_result || b.host_callback || b.readonly_field || b.readonly_receiver ||
        !(site.result == b.value) || site.count != b.parameters.size()) {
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
        return p.kind == expected_kind && !p.readonly_byref && p.type != 0 &&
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
    if ((!is_query && !is_box) ||
        !caller_role(scope, table.method(caller).definition, internal_get_value) ||
        site.op != ManagedOp::Call || !(b.owner == ValueType{}) ||
        b.constrained_type || b.receiver_type || b.constructor || b.delegate || b.function ||
        b.string_length != UINT32_MAX || b.writes_last_argument || b.writes_receiver ||
        b.numeric != ir::Numeric::None || b.unaligned || b.readonly_element ||
        b.transfer != ir::CallTransfer::Normal || b.vararg_start != UINT32_MAX ||
        b.returns_typed_reference || b.argument_frame || b.nonzero_result ||
        b.host_callback || b.readonly_field || b.readonly_receiver ||
        !(site.result == b.value) || site.count != b.parameters.size() ||
        site.source > UINT32_MAX - site.count) {
        return false;
    }
    for (Id i = 0; i < site.count; ++i) {
        const auto p = b.parameters[i];
        if (p.kind == Kind::Ref || p.kind == Kind::ByRef) {
            const bool rooted = std::any_of(site.roots.begin(), site.roots.end(), [&](const ir::Root& r) {
                return r.slot == site.source + i && r.value == p;
            });
            if (!rooted) return false;
        }
    }
    const auto q = try_query(table, b.symbol);
    if (!q) return false;
    const auto core = scope.core_library();
    if (!core) return false;
    const auto array_def = scope.find_type(*core, "System", "Array");
    const auto is_array = [&](ValueType v, Kind k) {
        return v.kind == k && !v.readonly_byref && v.type != 0 &&
               table.type(v.type).definition == array_def;
    };
    const auto is_prim = [&](ValueType v, Kind k, std::uint8_t el) {
        return v.kind == k && !v.readonly_byref && v.type != 0 &&
               table.type(v.type).element == el;
    };
    if (is_box) {
        if (site.il_offset != 0x4cu || *q != Query::Box || site.count != 2u ||
            site.source != site.destination ||
            !is_array(b.parameters[0], Kind::Ref) ||
            !is_prim(b.parameters[1], Kind::ByRef, 0x05u) ||
            !is_prim(b.value, Kind::Ref, 0x1cu)) {
            return false;
        }
    } else {
        if (site.count != 1u) return false;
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
    if (checked) {
        Id matches = 0;
        for (const auto& ins : checked->instructions) {
            if (ins.op != ir::Op::Managed || ins.il_offset != site.il_offset) continue;
            if (ins.y >= checked->sites.size()) return false;
            const auto& s = checked->sites[ins.y];
            if (s.il_offset == ins.il_offset && s.source == ins.x && s.count == ins.z &&
                s.op == site.op && s.binding == site.binding && s.source == site.source &&
                s.destination == site.destination && s.count == site.count && s.result == site.result) {
                ++matches;
            } else {
                return false;
            }
        }
        if (matches != 1u) return false;
    }
    return true;
}

}  // namespace novaclr::bcl::net10
