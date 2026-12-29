#ifndef NOVACLR_VM_TYPED_CONSTRAINED_VALUES_H
#define NOVACLR_VM_TYPED_CONSTRAINED_VALUES_H

#include "vm/typed/bind_extension.h"
#include "vm/typed/math_scalar.h"

#include <utility>

namespace novaclr::vm::typed {

// Resolve !n and !!n independently. The closed declaration identity contains
// the owner token followed by encoded type arguments, whereas method arguments
// are stored directly on the specialization.
inline bool bind_constrained_value(const Module& module, uint32_t token, uint32_t constraint,
                                   const Plan& plan, const Function& function, Call& result) {
    const auto& tables = module.tables;
    const auto rid = token & 0xffffffu;
    const auto row = constraint & 0xffffffu;
    if ((token >> 24) != 10 || !rid || rid > tables.count(10) ||
        (constraint >> 24) != 27 || !row || row > tables.count(27)) return false;
    Shape constrained(module, tables.blob(tables.get(27, row, 0)));
    const uint8_t variable = constrained.take({0x1e}) ? 0x1e : constrained.take({0x13}) ? 0x13 : 0;
    if (!variable) return false;
    uint8_t index = 0;
    while (index < 64 && !constrained.end({index})) ++index;
    if (index == 64) return false;
    Type owner;
    if (variable == 0x1e) {
        if (index >= function.method_arguments.size()) return false;
        owner = function.method_arguments[index];
    } else {
        const auto found = plan.closed_owners.find(function.owner_instance);
        if (found == plan.closed_owners.end()) return false;
        const auto& identity = found->second.identity;
        if (identity.size() <= index + 1u || identity.front() != function.owner) return false;
        const auto raw = identity[index + 1u];
        if ((raw >> 32) > UINT16_MAX) return false;
        owner = {static_cast<Kind>(raw >> 32), static_cast<uint32_t>(raw)};
    }
    const uint8_t tag = owner == Type{Kind::I32} ? 8 : owner == Type{Kind::I64} ? 10 :
                        owner == Type{Kind::F32} ? 12 : owner == Type{Kind::F64} ? 13 : 0;
    if (!tag) return false;

    const auto parent = tables.get(10, rid, 0);
    const auto name = tables.string(tables.get(10, rid, 1));
    Shape sig(module, tables.blob(tables.get(10, rid, 2)));
    using Op = ScalarMember;
    const Type integer{Kind::I32}, text{Kind::String};
    const auto set = [&](Op op, Type ret, std::vector<Type> args) {
        result = {{ret, std::move(args), true}, owner, token, Builtin::MathScalar,
                  (uint32_t{tag} << 16) | (static_cast<uint32_t>(op) << 8) | 0x87u};
        return true;
    };
    if ((parent & 7u) == 1) {
        if (runtime_type(module, parent >> 3, "Object")) {
            if (name == "ToString" && sig.end({0x20, 0, 14})) return set(Op::Text, text, {});
            if (name == "GetHashCode" && sig.end({0x20, 0, 8})) return set(Op::Hash, integer, {});
            if (name == "Equals" && sig.end({0x20, 1, 2, 0x1c})) return set(Op::EqualsObject, integer, {{Kind::Object}});
        }
        if (name == "CompareTo" && runtime_type(module, parent >> 3, "IComparable") &&
            sig.end({0x20, 1, 8, 0x1c}))
            return set(Op::CompareObject, integer, {{Kind::Object}});
        if (name == "GetTypeCode" && runtime_type(module, parent >> 3, "IConvertible") &&
            sig.take({0x20, 0, 0x11}) && sig.runtime("TypeCode") && sig.end())
            return set(Op::Code, integer, {});
        if (name == "ToString" && runtime_type(module, parent >> 3, "IFormattable") &&
            sig.take({0x20, 2, 14, 14, 0x12}) && sig.runtime("IFormatProvider") && sig.end())
            return set(Op::Text, text, {text, {Kind::InvariantCulture}});
        return false;
    }
    const auto iface = parent >> 3;
    if ((parent & 7u) != 4 || !iface || iface > tables.count(27)) return false;
    Shape spec(module, tables.blob(tables.get(27, iface, 0)));
    if (!spec.take({0x15, 0x12})) return false;
    const bool compare = name == "CompareTo";
    if ((!compare && name != "Equals") || !spec.runtime(compare ? "IComparable`1" : "IEquatable`1") ||
        !spec.end({1, variable, index}) ||
        !sig.end({0x20, 1, static_cast<uint8_t>(compare ? 8 : 2), 0x13, 0})) return false;
    return set(compare ? Op::Compare : Op::Equals, integer, {owner});
}

}  // namespace novaclr::vm::typed

#endif
