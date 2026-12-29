#ifndef NOVACLR_METADATA_LINKED_GENERIC_H
#define NOVACLR_METADATA_LINKED_GENERIC_H

#include "metadata/generic_constraints.h"
#include "metadata/image.h"
#include "metadata/method_identity.h"

#include <string>

namespace novaclr::metadata {

using LinkedGenericRef = ReferencePath;

// Identify the requested module; no filesystem access or probing.
LinkedGenericRef read_linked_generic_ref(const PeView& source, const Tables& tables, uint32_t token);

// Source tokens are MethodSpec, MemberRef on a constructed generic type,
// or a MemberRef reaching a constructed base through a non-generic child.
// .origin describes the source. Use .arguments_from_source for both trees
// unless .declaring_origins supplies per-name scopes for a mixed base.
// The referenced and actual declaring TypeDefs both belong to the target.
// Resolves public static declarations. The optional exact-identity catalog
// provides the selected immutable target and any type forwarders. An
// unloaded scope shared by two signature slots may match symbolically.
// This does not authorize execution or create a closed argument identity.
// A definition reached in another dependency requires an owned catalog
// view registered with add_view(). Plain add() covers forwarding only.
ClosedMethodSpec close_linked_method_spec(const PeView& source, const Tables& source_tables,
                                         uint32_t token, const PeView& target, const Tables& target_tables,
                                         const std::vector<TypeNode>& caller_type_arguments = {},
                                         const std::vector<TypeNode>& caller_method_arguments = {},
                                         const AssemblyCatalog* catalog = nullptr);

// A load context may instead supply its already bound closure, including
// its decisions about versions and shared dependency generations.
ClosedMethodSpec close_linked_method_spec(const PeView& source, const Tables& source_tables,
                                         uint32_t token, const PeView& target, const Tables& target_tables,
                                         const std::vector<TypeNode>& caller_type_arguments,
                                         const std::vector<TypeNode>& caller_method_arguments,
                                         const MethodTypeResolver& resolver);

// Restricted execution projection: a public static method on a non-generic
// type, with 1..8 Int32 method arguments and only I4 or !!n slots. The target
// must be the same immutable module supplied to close_linked_method_spec.
uint32_t generic_i32_parameter_count(const PeView& target, const Tables& tables,
                                     const ClosedMethodSpec& closed);
// Also validates locals (I4, U4 or !!n closed to I4). Returns the original
// Method by reference and commits both outputs on success only. This does
// not mark its open definition or open locals as ABI-supported.
int32_t validate_linked_i32(const Image& target, const ClosedMethodSpec& closed,
                            const Method*& method, uint32_t& arity) noexcept;

// Explicit traversal may cross module boundaries. The target is the
// referenced module. The actual method, declaring type, target MVID and
// assembly name belong to the returned declaring_module. Additional modules
// require readable views or a resolver for this exact load generation.
ClosedMethodSpec close_method_hierarchy(const PeView& source, const Tables& source_tables,
                                       uint32_t token, const PeView& target, const Tables& target_tables,
                                       const std::vector<TypeNode>& caller_type_arguments,
                                       const std::vector<TypeNode>& caller_method_arguments,
                                       const AssemblyCatalog& catalog);
ClosedMethodSpec close_method_hierarchy(uint32_t token,
                                       const std::vector<TypeNode>& caller_type_arguments,
                                       const std::vector<TypeNode>& caller_method_arguments,
                                       const MethodHierarchyResolver& resolver);

// Like close_method_hierarchy, with the original scope of each forwarded
// value supplied by a verified caller. Inherited declarations return the
// slots of the resolved base, after applying each declaring substitution.
// The result is meaningful only together with the output forwarding slots.
ClosedMethodSpec close_forwarded_method(const PeView& source, const Tables& source_tables,
                                        uint32_t token, const PeView& target, const Tables& target_tables,
                                        const std::vector<TypeNode>& caller_type_arguments,
                                        const std::vector<TypeNode>& caller_method_arguments,
                                        generic_detail::Forwarding& forwarding);

// Resolve a public instance declaration on a constructed TypeSpec. The
// target is the referenced module after forwarding. This checks both
// generic scopes and visibility, but does not prove the runtime receiver's
// identity, select a virtual override or authorize an execution backend.
ClosedMethodSpec close_instance_hierarchy(const PeView& source, const Tables& source_tables,
                                         uint32_t token, const PeView& target, const Tables& target_tables,
                                         const std::vector<TypeNode>& caller_type_arguments,
                                         const std::vector<TypeNode>& caller_method_arguments,
                                         const AssemblyCatalog& catalog);
ClosedMethodSpec close_instance_hierarchy(uint32_t token,
                                         const std::vector<TypeNode>& caller_type_arguments,
                                         const std::vector<TypeNode>& caller_method_arguments,
                                         const MethodHierarchyResolver& resolver);

}  // namespace novaclr::metadata

#endif
