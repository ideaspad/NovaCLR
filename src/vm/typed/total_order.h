#ifndef NOVACLR_VM_TYPED_TOTAL_ORDER_H
#define NOVACLR_VM_TYPED_TOTAL_ORDER_H

#include "vm/typed/bind_extension.h"

namespace novaclr::vm::typed::total_order {

enum class Op : uint32_t { Compare, Equals, Hash, SameType, ObjectEquals, TypeHash };

inline bool valid(Type type) {
    return type.kind == Kind::TotalOrder && (type.token == 12 || type.token == 13 || type.token == 0x101);
}

inline bool signature(Shape& shape, Type& result) {
    if (!shape.take({0x15, 0x11}) || !shape.runtime("TotalOrderIeee754Comparer`1", "System.Numerics") ||
        !shape.take({1})) return false;
    if (shape.take({12})) result = {Kind::TotalOrder, 12};
    else if (shape.take({13})) result = {Kind::TotalOrder, 13};
    else if (shape.take({0x11}) && shape.runtime("Half")) result = {Kind::TotalOrder, 0x101};
    else return false;
    return true;
}

inline bool owner(const Module& module, uint32_t row, Type& result) {
    const auto& tables = module.tables;
    if (!row || row > tables.count(27)) return false;
    Shape shape(module, tables.blob(tables.get(27, row, 0)));
    return signature(shape, result) && shape.end();
}

inline bool method(Type type, uint32_t token, std::string_view name, Shape shape, bool object, Call& result) {
    const Type value{type.token == 12 ? Kind::F32 : type.token == 13 ? Kind::F64 : Kind::HalfBits};
    const auto set = [&](Op op, std::initializer_list<Type> params) {
        result = {{{Kind::I32}, params, true}, type, token, Builtin::TotalOrder, static_cast<uint32_t>(op)};
        return true;
    };
    if (name == "Equals" && shape.end({0x20, 1, 2, 0x1c})) return set(Op::ObjectEquals, {{Kind::Object}});
    if (name == "GetHashCode" && shape.end({0x20, 0, 8})) return set(Op::TypeHash, {});
    if (object) return false;
    if (name == "Compare" && shape.end({0x20, 2, 8, 0x13, 0, 0x13, 0})) return set(Op::Compare, {value, value});
    if (name == "Equals" && shape.end({0x20, 2, 2, 0x13, 0, 0x13, 0})) return set(Op::Equals, {value, value});
    if (name == "Equals" && shape.take({0x20, 1, 2, 0x15, 0x11}) &&
        shape.runtime("TotalOrderIeee754Comparer`1", "System.Numerics") && shape.end({1, 0x13, 0}))
        return set(Op::SameType, {type});
    if (name == "GetHashCode" && shape.end({0x20, 1, 8, 0x13, 0})) return set(Op::Hash, {value});
    return false;
}

inline bool bind(const BindingRequest& request, Call& result) {
    Type type;
    return !request.instantiated && (request.parent & 7u) == 4u &&
           owner(request.module, request.parent >> 3, type) &&
           method(type, request.token, request.name, request.shape, false, result);
}

inline bool constrained(const Module& module, uint32_t token, uint32_t constraint, Call& result) {
    Type type;
    const auto rid = token & 0xffffffu;
    const auto& t = module.tables;
    if ((token >> 24) != 10 || !rid || rid > t.count(10) || (constraint >> 24) != 27 ||
        !owner(module, constraint & 0xffffffu, type)) return false;
    const uint32_t parent = t.get(10, rid, 0);
    return (parent & 7u) == 1 && runtime_type(module, parent >> 3, "Object") &&
           method(type, token, t.string(t.get(10, rid, 1)), Shape(module, t.blob(t.get(10, rid, 2))), true, result);
}

// IEEE totalOrder compares distinct zeros and distinct NaN payloads. Invert
// all bits on the negative side, flip the sign bit on the positive side.
inline uint64_t key(uint64_t bits, uint32_t type) {
    const uint64_t sign = uint64_t{1} << (type == 12 ? 31 : type == 13 ? 63 : 15);
    return bits ^ (bits & sign ? sign | (sign - 1) : sign);
}

}  // namespace novaclr::vm::typed::total_order

#endif
