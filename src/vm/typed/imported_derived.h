#ifndef NOVACLR_VM_TYPED_IMPORTED_DERIVED_H
#define NOVACLR_VM_TYPED_IMPORTED_DERIVED_H

#include "vm/typed/array_identity.h"
#include "vm/typed/imported_instance.h"
#include "vm/typed/instance_method_key.h"

namespace novaclr::vm::typed {

// Codes 1/2 and 4..7 identify a local TypeDef with one or two scalar
// arguments. Its parent is resolved in the same declaration environment.
inline uint32_t derived_key(uint32_t owner, const std::vector<Type>& types) {
    const auto rid = owner & 0xffffffu;
    if ((owner >> 24) != 2 || !rid || rid > imported_member_mask) return 0;
    uint32_t code = 0;
    if (types.size() == 1) {
        code = types.front() == Type{Kind::I32} ? 1u : types.front() == Type{Kind::String} ? 2u : 0u;
    } else if (const auto pair = imported_pair_code(types)) {
        code = pair - 12;
    }
    return code ? imported_instance_tag | (rid << 12) | code : 0;
}

inline uint32_t derived_definition(uint32_t key) {
    const auto code = key & imported_member_mask;
    if ((key & 0xff000000u) != imported_instance_tag ||
        (code != 1 && code != 2 && (code < 4 || code > 7))) return 0;
    return 0x02000000u | ((key >> 12) & imported_member_mask);
}

inline Type derived_type(const Module& module, uint32_t definition, const std::vector<Type>& types) {
    const auto key = derived_key(definition, types);
    return key && module.classes.count(key) ? Type{Kind::Object, key} : Type{};
}

inline Type derived_projection(const Module& module, uint32_t definition,
                               const std::vector<metadata::TypeNode>& arguments) {
    if (arguments.empty() || arguments.size() > 2) return {};
    std::vector<Type> types;
    for (const auto& node : arguments) {
        if (node.kind == metadata::ElementType::I4) types.push_back({Kind::I32});
        else if (node.kind == metadata::ElementType::String) types.push_back({Kind::String});
        else return {};
    }
    return derived_type(module, definition, types);
}

inline bool matches_closed_owner(const std::vector<uint64_t>& identity, uint32_t owner,
                                 const std::vector<Type>& arguments) {
    if (arguments.empty() || arguments.size() > 2 || identity.size() != 1 + arguments.size() ||
        identity.front() != owner) return false;
    for (size_t i = 0; i < arguments.size(); ++i) {
        const auto type = arguments[i];
        if (identity[i + 1] != ((static_cast<uint64_t>(type.kind) << 32) | type.token)) return false;
    }
    return true;
}

// FieldDef fixes its declaring TypeDef. Spare primitive field tags 16..19
// retain both arguments across plans without using a plan-local owner ID.
inline uint32_t pair_field_key(uint32_t field, const std::vector<Type>& types) {
    const auto code = imported_pair_code(types);
    if (!code || (field >> 24) != 4 || !(field & 0xffffffu))
        throw metadata::ParseError{3, 0, "invalid projected field identity"};
    return 0x40000000u | ((field & 0xffffffu) << 5) | code;
}

inline uint32_t imported_field_key(uint32_t receiver, const std::vector<Type>& types, uint32_t field) {
    // An externally closed argument uses the caller's projection. The
    // private source plan covers exactly one construction, so the physical
    // FieldDef identifies its slot there. Publication still uses TypeSpec + FieldDef.
    if ((receiver & 0xff000000u) == imported_instance_tag && types.size() == 1 &&
        (types.front().token & 0xff000000u) == imported_instance_tag) return field;
    return types.size() == 2 ? pair_field_key(field, types) : closed_instance_field(receiver, field);
}

inline uint32_t derived_field_key(const Module& module, uint32_t owner, const std::vector<Type>& types,
                                  uint32_t field) {
    if (!derived_type(module, owner, types).token)
        throw metadata::ParseError{3, 0, "invalid derived field owner"};
    if (types.size() == 2) return pair_field_key(field, types);
    const auto payload = closed_leaf(module, owner, generic_argument_node(module, types.front()));
    if (!payload) throw metadata::ParseError{3, 0, "invalid derived field owner"};
    return closed_instance_field(closed_tag | payload, field);
}

inline uint32_t method_argument_code(const std::vector<Type>& arguments) {
    if (arguments.empty() || arguments.size() > imported_method_arity_limit) return 0;
    uint32_t code = 1;
    for (auto type : arguments) {
        if (type != Type{Kind::I32} && type != Type{Kind::String}) return 0;
        code = (code << 1) | (type.kind == Kind::String ? 1u : 0u);
    }
    return code;
}

inline std::vector<Type> unpack_method_arguments(uint32_t code) {
    std::vector<Type> arguments;
    for (auto bit = code; bit > 1; bit >>= 1) {
        arguments.push_back({bit & 1u ? Kind::String : Kind::I32});
    }
    return {arguments.rbegin(), arguments.rend()};
}

inline bool single_imported_method_argument(Type type) {
    return type == Type{Kind::I32} || type == Type{Kind::String} || type == Type{Kind::Object};
}

inline Type single_method_argument(uint32_t key) {
    switch (key & 0xff000000u) {
    case imported_i4_method: case constructed_i4_method: case override_i4_method: case derived_i4_method:
        return {Kind::I32};
    case imported_string_method: case constructed_string_method: case override_string_method: case derived_string_method:
        return {Kind::String};
    case imported_object_method: case constructed_object_method: case override_object_method: case derived_object_method:
        return {Kind::Object};
    default: return {};
    }
}

inline uint32_t constructed_override_key(uint32_t token, const std::vector<Type>& arguments) {
    const auto rid = token & 0xffffffu;
    if ((token >> 24) != 6 || !rid) return 0;
    if (arguments.size() == 1 && arguments.front() == Type{Kind::Object}) return override_object_method | rid;
    const auto code = method_argument_code(arguments);
    if (!code) return 0;
    if (code < 4) return (code == 2 ? override_i4_method : override_string_method) | rid;
    return rid <= multi_override_mask ? multi_override_tag | (code << 15) | rid : 0;
}

inline uint32_t derived_method_key(uint32_t token, const std::vector<Type>& types,
                                   const std::vector<Type>& arguments) {
    const auto rid = token & 0xffffffu;
    if ((token >> 24) != 6 || !rid) return 0;
    if (arguments.size() == 1 && arguments.front() == Type{Kind::Object}) {
        if (types.size() != 1 || rid > derived_method_mask) return 0;
        const auto owner = types.front();
        if (owner != Type{Kind::I32} && owner != Type{Kind::String}) return 0;
        return derived_object_method | (owner.kind == Kind::String ? derived_string_owner : 0u) | rid;
    }
    const auto code = method_argument_code(arguments);
    if (!code) return 0;
    if (const auto pair = imported_pair_code(types)) {
        if (rid > pair_derived_mask) return 0;
        return pair_derived_tag | (code << 15) | ((pair - 16u) << 13) | rid;
    }
    if (types.size() != 1) return 0;
    const auto owner = types.front();
    if (owner != Type{Kind::I32} && owner != Type{Kind::String}) return 0;
    if (code >= 4) {
        if (rid > multi_derived_mask) return 0;
        return multi_derived_tag | (code << 15) | (owner.kind == Kind::String ? multi_derived_owner : 0u) | rid;
    }
    if (rid > derived_method_mask) return 0;
    const auto prefix = code == 2 ? derived_i4_method : derived_string_method;
    return prefix | (owner.kind == Kind::String ? derived_string_owner : 0u) | rid;
}

inline Type derived_receiver(const Module& module, const Function& fn) {
    return fn.owner_instance ? derived_type(module, fn.owner, fn.declaring_arguments) : Type{};
}

// Base calls in a generic method reference the original G<!0> TypeSpec.
// A MemberRef from a different closure must not borrow this projection.
inline uint32_t derived_base(const Module& module, const Function& frame, uint32_t member) {
    if ((member >> 24) != 10) return 0;
    const auto receiver = derived_receiver(module, frame);
    if (!receiver.token) return 0;
    const auto parent = module.tables.get(10, member & 0xffffffu, 0);
    if ((parent & 7u) != 4 || module.classes.at(frame.owner).base != (0x1b000000u | (parent >> 3))) return 0;
    return module.classes.at(receiver.token).base;
}

}  // namespace novaclr::vm::typed

#endif
