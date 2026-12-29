#include "vm/typed/value_base.h"

#include "vm/typed/enum_bind.h"

namespace novaclr::vm::typed {

bool bind_value_base(const BindingRequest& request, Call& result) {
    if (request.instantiated || request.method_arity || request.name != ".ctor" ||
        !request.shape.end({0x20, 0, 1})) return false;
    const bool is_enum = request.runtime_owner("Enum");
    if (!is_enum && !request.runtime_owner("ValueType")) return false;
    result = {{{}, {}, true}, {Kind::Object}, request.token, Builtin::ValueBaseConstructor, is_enum ? 1u : 0u};
    return true;
}

bool value_base_access(const Module& module, uint32_t caller_method, uint32_t boxed_typedef, bool enum_owner) {
    if ((caller_method >> 24) != 6) return false;
    const auto caller = module.owners.find(caller_method);
    if (caller == module.owners.end()) return false;
    const auto& t = module.tables;
    uint32_t type = caller->second;
    // A nested type can access its enclosing type's family members. Limit
    // traversal even when metadata contains a cycle or ambiguous parentage.
    for (unsigned depth = 0; depth < 32; ++depth) {
        const auto cls = module.classes.find(type);
        if (cls == module.classes.end() || cls->second.generic) return false;
        const uint32_t rid = type & 0xffffffu;
        if (!boxed_typedef || boxed_typedef == type) {
            if (!enum_owner && cls->second.value_type) return true;
            if (enum_owner && enum_type(module, type)) {
                // An enum declares no methods. Only a nested type can be a caller.
                const auto end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
                return depth != 0 && t.get(2, rid, 5) == end;
            }
        }
        if ((t.get(2, rid, 0) & 7u) < 2) return false;
        uint32_t parent = 0;
        for (uint32_t i = 1; i <= t.count(41); ++i) {
            if (t.get(41, i, 0) != rid) continue;
            if (parent) return false;
            parent = t.get(41, i, 1);
            if (!parent || parent > t.count(2) || parent == rid) return false;
        }
        if (!parent) return false;
        type = 0x02000000u | parent;
    }
    return false;
}

}  // namespace novaclr::vm::typed
