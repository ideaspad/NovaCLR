#ifndef NOVACLR_METADATA_GENERIC_CONSTRAINTS_H
#define NOVACLR_METADATA_GENERIC_CONSTRAINTS_H

#include "metadata/assembly_refs.h"
#include "metadata/type_spec.h"
#include "metadata/record_shape.h"

#include <functional>
#include <string>
#include <string_view>

namespace novaclr::metadata {

// Arguments must be decoded in this module. The owner is a local TypeDef or
// MethodDef, not a MemberRef. Checks the positions of variant type parameters
// on reached local interface and delegate declarations. Does not instantiate
// a type or run managed code.
// Throws ParseError for malformed metadata (3), unsatisfied or unsupported
// constraints (5), or an exhausted traversal budget (7).
void validate_generic_constraints(const PeView& pe, const Tables& tables, uint32_t owner,
                                  const std::vector<TypeNode>& arguments);

// A local MethodDef on a generic TypeDef needs both contexts. The declaring
// type is derived from the method list, never from the caller's type name.
void validate_generic_method_constraints(const PeView& pe, const Tables& tables, uint32_t method,
                                         const std::vector<TypeNode>& declaring_arguments,
                                         const std::vector<TypeNode>& method_arguments);

enum class ArgumentModule : uint8_t { Source, Target, Hierarchy };

// A projected base may combine target constants with caller arguments.
// Count every node across the declaring trees in zero-based preorder.
// Class/ValueType nodes (including GenericInst heads) and modifier tokens
// each have a separate entry, even when wrapped inside a pointer signature.
struct NamedArgumentOrigin {
    uint32_t node_index;
    uint32_t type_token;
    ArgumentModule module;
    // Only a Hierarchy entry uses this index. Its token belongs to the
    // module that supplied the indicated derived-to-base edge.
    size_t step = 0;
};

struct ClosedMethodSpec {
    SpecOrigin origin; // source MethodSpec or constructed MemberRef and MVID
    uint32_t method_token; // normalized target MethodDef
    uint32_t declaring_type; // target TypeDef
    std::vector<TypeNode> declaring_arguments;
    std::vector<TypeNode> arguments;
    // Linked calls also retain the target identity for subsequent projection.
    std::array<uint8_t, 16> target_mvid{};
    std::string target_assembly;
    // Caller-local and third-party types need not have a target token.
    // In that case both trees default to origin's scope, including TypeRefs.
    // The declaring type and method are always target definitions.
    bool arguments_from_source = false;
    // MemberRef lookup start in the target, before projecting to a base.
    // Direct declarations have referenced_type == declaring_type.
    uint32_t referenced_type = 0;
    // Check every named declaring node against this table when present.
    // Method arguments stay in the source. Such a result must not enter
    // a single-scope execution path.
    std::vector<NamedArgumentOrigin> declaring_origins{};
    // The hierarchy closure APIs populate this path, including endpoints.
    // Module keys are valid only in the supplying directory/load generation.
    size_t referenced_module = 0;
    size_t declaring_module = 0;
    std::vector<ResolvedType> hierarchy{};
    // Includes erased arguments from any constructed base or derived type.
    bool hierarchy_has_non_scalar = false;
};

// Caller arguments are from a previously checked closure of this module.
// Resolve a local target, substitute both sources of variables, and validate
// the resulting constraints. A missing or ambiguous local member reports 4.
// Binding a call still requires checking visibility, invocation kind and IL.
// A MemberRef on a constructed local TypeSpec is also permitted for a
// non-generic method. In that case .arguments is empty.
ClosedMethodSpec close_method_spec(const PeView& pe, const Tables& tables, uint32_t method_spec_token,
                                   const std::vector<TypeNode>& caller_type_arguments = {},
                                   const std::vector<TypeNode>& caller_method_arguments = {});

namespace generic_detail {
// Input is the complete, token-normalized AssemblyRef identity.
bool standard_library(std::string_view identity) noexcept;

// Internal stages shared by same-module and linked resolution. Before
// binding, the method and owner tokens still belong to the source.
struct PendingCall {
    ClosedMethodSpec call;
    TypeNode head;
};

// Borrowed for one validation. A TypeDef RID is meaningful only in the
// immutable module selected by this call's explicit dependency closure.
struct GenericDefinition {
    const PeView& pe;
    const Tables& tables;
    uint32_t rid;
};

struct LinkedModules {
    const PeView& pe;
    const Tables& tables;
    std::function<GenericDefinition(const PeView&, const Tables&, uint32_t, size_t)> resolve;
    std::function<bool(const PeView&, const Tables&, uint32_t)> check_standard;
    // Only an offline lookup may fall back to known interface metadata
    // when no framework view was registered. Context bindings stay explicit.
    bool allow_unbound_interfaces = false;
};

// Validate the whole tree before assigning it one forwarding scope.
// The named head is checked in that scope when the constraint is bound.
inline bool forwarded_record(const TypeNode& node) {
    if (!record_shape::record_head(node)) return false;
    const auto tuple = static_cast<uint8_t>(record_shape::int_pair + node.children.size() - 1);
    return record_shape::closed(node, tuple) || record_shape::closed(node, record_shape::int_pair);
}

// A forwarding frame may have no TypeRef for an actual enum, pair or tuple.
// Catalog indices identify the original TypeDef or TypeRef scope.
// SIZE_MAX denotes the ordinary scope of the operand.
struct Forwarding {
    const AssemblyCatalog& catalog;
    uint32_t caller_method;
    std::vector<size_t> caller;
    std::vector<TypeNode> open_declaring{};
    std::vector<TypeNode> open_method{};
    std::vector<size_t> declaring{};
    std::vector<size_t> method{};
};

// Implemented is decoded in the first module and requested in linked.
// Keep the owner of every argument while resolving both heads, checking
// constraints and distinguishing exact implementations from conversions.
// Inherited permits a reference conversion only. The child declaration
// cannot identify a dispatch slot or supply the parent's type arguments.
enum class InterfaceMatch { None, Variant, Exact, Inherited };
InterfaceMatch match_interface(const PeView& pe, const Tables& tables, const TypeNode& implemented,
                               const LinkedModules& linked, const TypeNode& requested);

PendingCall prepare_forwarded(const PeView& pe, const Tables& tables, uint32_t token,
                              const std::vector<TypeNode>& caller_types,
                              const std::vector<TypeNode>& caller_methods, bool linked, Forwarding* forwarding);
ClosedMethodSpec close_local(const PeView& pe, const Tables& tables, PendingCall pending,
                             const Forwarding* forwarding);
// A MemberRef on a local generic definition can still carry caller TypeRefs.
ClosedMethodSpec close_local_with_imports(const PeView& pe, const Tables& tables,
                                          PendingCall pending, const LinkedModules& imports);
void validate_forwarded(const PeView& pe, const Tables& tables, const PendingCall& pending,
                        const LinkedModules* linked, const Forwarding& forwarding);

PendingCall prepare(const PeView& pe, const Tables& tables, uint32_t token,
                    const std::vector<TypeNode>& caller_types,
                    const std::vector<TypeNode>& caller_methods, bool linked = false);
TypeNode slots(const PeView& pe, FileRange signature, SignatureContext context, bool is_static);
void validate_reference(const PeView& pe, const Tables& tables, const PendingCall& pending,
                        const LinkedModules& linked);
std::vector<TypeNode> substitute_declaring(const std::vector<TypeNode>& arguments,
                                          const std::vector<TypeNode>& expressions,
                                          std::vector<NamedArgumentOrigin>* origins);
void validate_target(const PeView& pe, const Tables& tables, const PendingCall& pending,
                     const LinkedModules* linked = nullptr);
void project_hierarchy(PendingCall& pending, const LinkedModules& linked,
                       const std::vector<GenericDefinition>& path,
                       const std::vector<std::vector<TypeNode>>& expressions, Forwarding* forwarding = nullptr);
}  // namespace generic_detail

}  // namespace novaclr::metadata

#endif
