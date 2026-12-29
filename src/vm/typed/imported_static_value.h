#ifndef NOVACLR_VM_TYPED_IMPORTED_STATIC_VALUE_H
#define NOVACLR_VM_TYPED_IMPORTED_STATIC_VALUE_H

#include "vm/typed/plan.h"
#include "vm/typed/value_layout.h"

#include <cstdint>
#include <map>
#include <set>
#include <utility>

namespace novaclr::vm::typed::imported_static_value {

// The field table has a separate namespace for value members. A projected
// FieldDef always belongs to its AssemblyRef, never to the caller's heap.
inline constexpr uint32_t field_tag = 0xe8000000u;
inline constexpr uint32_t nested_tag = 0xea000000u;
inline bool member(uint32_t key) { return key >> 24 == field_tag >> 24; }
inline bool synthetic_nested(uint32_t key) { return key >> 24 == nested_tag >> 24; }
inline bool projected(Type type) {
    return type.kind == Kind::Struct && (type.token >> 24 == 1 || synthetic_nested(type.token));
}
inline bool imported_value_type(const Plan& plan, uint32_t token) {
    if ((token >> 24) != 1 && (token >> 24) != 0xe1) return false;
    const auto found = plan.classes.find(token);
    return found != plan.classes.end() && found->second.value_type && !found->second.instance_supported &&
           !found->second.generic && !found->second.is_interface && found->second.sealed;
}

struct Identity {
    const Module* source;
    uint32_t definition;
    uint32_t prefix;
};

Identity identify(const Module& caller, uint32_t reference, ManagedCalls& images);
Identity resolve_imported(const Module& caller, const Plan& plan, uint32_t token);
ValueLayout imported_layout(const Module& caller, const Plan& plan, uint32_t token);
uint32_t storage_type(const Module& storage, const Module& source, uint32_t definition, ManagedCalls& images);
uint32_t slot_type(const Module& caller, const Module& storage, const Field& field,
                   const ClosedOwner& closed, ManagedCalls& images);
Field declared_member(const Module& source, uint32_t token, ManagedCalls* images);
ValueLayout local_layout(const Image& image, const Plan& plan, uint32_t token);
void materialize(const Module& caller, Plan& plan, Type type,
                 std::set<uint32_t>& imported);
std::pair<uint32_t, Field> bind(const Module& caller, uint32_t member_ref, ManagedCalls& images);
ValueLayout layout(const Module& caller, const Plan& plan, uint32_t reference);
std::map<uint32_t, Type> roots(const Module& caller, const Plan& plan, uint32_t reference);

}  // namespace novaclr::vm::typed::imported_static_value

#endif
