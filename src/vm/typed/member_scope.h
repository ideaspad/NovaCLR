#ifndef NOVACLR_VM_TYPED_MEMBER_SCOPE_H
#define NOVACLR_VM_TYPED_MEMBER_SCOPE_H

#include "metadata/type_spec.h"
#include "vm/typed/array_identity.h"
#include "vm/typed/initializer_handle.h"
#include "vm/typed/member_base.h"
#include "vm/typed/storage.h"

namespace novaclr::vm::typed::member_query {

// Use the runtime's existing type handles. A definition token alone does not
// distinguish two substitutions of !0, and a plan-local key is not a TypeDef.
inline uint32_t member_scalar(uint32_t code) {
    constexpr Kind kinds[] = {Kind::Void, Kind::VoidType, Kind::Boolean, Kind::Character, Kind::I8, Kind::U8,
        Kind::I16, Kind::U16, Kind::I32, Kind::U32, Kind::I64, Kind::U64, Kind::F32, Kind::F64, Kind::String};
    if (code && code < std::size(kinds)) return static_cast<uint32_t>(kinds[code]);
    if (code == 28) return static_cast<uint32_t>(Kind::Object);
    throw StorageError{5, "unsupported reflected signature type"};
}

inline bool constructed(uint32_t id) {
    return (id & 0xff000000u) == closed_handle_tag || (closed_identity(id) && !closed_rank(id));
}

// A vector in the member signature (T[]) and a vector in the base
// substitution (Base<T[]>) must yield the same runtime type identity.
inline uint32_t member_vector(const Plan& plan, uint32_t element) {
    for (const auto& item : array_identities) {
        if (static_cast<uint32_t>(item.element_kind) == element) return array_vector_id(item);
    }
    if ((element >> 24) == 2) {
        const auto handle = struct_array_handle({Kind::StructArray, element});
        if (struct_array_element(plan, handle) == element) return handle;
    }
    throw StorageError{5, "unsupported reflected vector element"};
}

inline const std::vector<uint64_t>& owner_key(const Plan& plan, uint32_t id) {
    const auto found = plan.types.find(id);
    if (found == plan.types.end() || found->second.kind != Kind::TypeHandle)
        throw StorageError{5, "unprepared reflected owner"};
    const auto owner = plan.closed_owners.find(found->second.token);
    if (owner == plan.closed_owners.end() || owner->second.identity.size() < 2)
        throw StorageError{3, "invalid reflected owner"};
    return owner->second.identity;
}

inline uint32_t definition(const Plan& plan, uint32_t id) {
    if ((id & 0xff000000u) == closed_handle_tag) return static_cast<uint32_t>(owner_key(plan, id).front());
    if (closed_identity(id) && !closed_rank(id)) return closed_definition(id);
    return id;
}

inline uint32_t member_argument(const Plan& plan, uint32_t id, uint32_t parameter) {
    if (!constructed(id)) throw StorageError{5, "unbound reflected declaring variable"};
    if (closed_identity(id)) {
        if (parameter) throw StorageError{3, "invalid reflected declaring variable"};
        return member_scalar((id >> 19) & 31u);
    }
    const auto& key = owner_key(plan, id);
    if (parameter >= key.size() - 1) throw StorageError{3, "invalid reflected declaring variable"};
    const auto argument = key[parameter + 1];
    const auto kind = static_cast<Kind>(argument >> 32);
    const auto token = static_cast<uint32_t>(argument);
    if (kind == Kind::StructArray) {
        const auto handle = struct_array_handle({kind, token});
        if (handle && struct_array_element(plan, handle)) return handle;
        throw StorageError{5, "unsupported reflected array argument"};
    }
    if (!token && array_identity(static_cast<uint32_t>(kind))) return static_cast<uint32_t>(kind);
    if ((token >> 24) == 2 && plan.classes.count(token)) return token;
    if (token && (kind == Kind::I32 || kind == Kind::I64)) return member_scalar(token);
    if (!token && (kind == Kind::I32 || kind == Kind::I64 || kind == Kind::F32 || kind == Kind::F64 ||
                   kind == Kind::String || kind == Kind::Object)) return static_cast<uint32_t>(kind);
    throw StorageError{5, "unsupported reflected declaring argument"};
}

// The planner has validated the base TypeSpec and interned its instantiated
// owner. Match its full argument list in the derived scope, not just its RID.
inline uint32_t constructed_base(const Plan& plan, const metadata::TypeSpec& spec, uint32_t source) {
    using E = metadata::ElementType;
    const auto& nodes = spec.type.children;
    if (spec.type.kind != E::GenericInst || nodes.size() < 2 || nodes.front().kind != E::Class ||
        (nodes.front().type_token >> 24) != 2) throw StorageError{5, "external reflected base"};
    const auto argument = [&](const metadata::TypeNode& node) {
        if (node.kind == E::Var) return member_argument(plan, source, node.variable);
        if (node.kind == E::Class || node.kind == E::ValueType) return node.type_token;
        return member_scalar(static_cast<uint32_t>(node.kind));
    };
    std::vector<uint32_t> args;
    for (size_t i = 1; i < nodes.size(); ++i) {
        const auto& node = nodes[i];
        if (node.kind == E::SzArray && node.children.size() == 1)
            args.push_back(member_vector(plan, argument(node.children.front())));
        else args.push_back(argument(node));
    }
    for (const auto& owner : plan.closed_owners) {
        const auto& key = owner.second.identity;
        if (key.size() != nodes.size() || key.front() != nodes.front().type_token) continue;
        // A base class is not sealed and therefore never uses the compact
        // identity reserved for sealed one-argument types and their arrays.
        const auto handle = closed_handle_tag | owner.first;
        if (!plan.types.count(handle)) continue;
        size_t i = 0;
        while (i < args.size() && member_argument(plan, handle, static_cast<uint32_t>(i)) == args[i]) ++i;
        if (i == args.size()) return handle;
    }
    throw StorageError{5, "unprepared reflected base"};
}

}  // namespace novaclr::vm::typed::member_query
#endif
