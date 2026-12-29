#ifndef NOVACLR_METADATA_METHOD_IDENTITY_H
#define NOVACLR_METADATA_METHOD_IDENTITY_H

#include "metadata/assembly_refs.h"
#include "metadata/type_spec.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace novaclr::metadata {

struct ReferencePath {
    uint32_t assembly_ref;  // AssemblyRef RID in the source, zero for Module.
    std::string type;       // Namespace-qualified outer type and nested names.
};

ReferencePath read_reference_path(const Tables& tables, uint32_t token);

// Named nodes in the open projection, counted in zero-based preorder across
// all of declaring_arguments. A token belongs to the module which encoded it.
struct MethodProjectionOrigin {
    uint32_t node_index;
    uint32_t type_token;
    size_t module;
};

struct MethodBinding {
    uint32_t member_token;   // Source MemberRef, including when reached via MethodSpec.
    uint32_t declaring_type; // Actual TypeDef in declaring_module.
    uint32_t method_token;   // MethodDef in declaring_module.
    std::array<uint8_t, 16> target_mvid;
    uint32_t referenced_type = 0; // MemberRef parent TypeDef in referenced_module.
    // The actual owner's arguments expressed in terms of referenced_type's
    // VARs. For a dual-view lookup all named nodes belong to the target.
    // A non-generic base (or a direct declaration) has no projection here.
    std::vector<TypeNode> declaring_arguments{};
    // Keys are local to this lookup's directory or load generation. target_mvid
    // always describes the actual declaring module, not the lookup start.
    size_t referenced_module = 0;
    size_t declaring_module = 0;
    // Only the explicit hierarchy APIs return a path. Includes both endpoints
    // so that an execution policy can check visibility after read-only lookup.
    std::vector<ResolvedType> hierarchy{};
    // Explicit hierarchy APIs retain the raw arguments of every base edge.
    // Entry i is written in hierarchy[i]'s module and VAR scope and projects
    // to hierarchy[i+1]. A non-generic base has an empty entry. These allow
    // the caller to close and check constraints even for discarded arguments.
    std::vector<std::vector<TypeNode>> base_arguments{};
    // Explicit hierarchy APIs also retain the scope of each token-bearing
    // node in the final projection, including modifiers and generic heads.
    std::vector<MethodProjectionOrigin> declaring_origins{};
};

// The caller owns both immutable modules and their load context. Resolve a
// MemberRef or its MethodSpec to an open declaration, without running IL.
// An explicit catalog must cover the exact target and forwarders. By default
// it also covers all types in the signature. symbolic_unloaded permits
// comparison only of exact AssemblyRef + TypeRef pairs whose simple names
// are absent. This never grants execution or resolves a declaring type.
// Without a catalog, direct linkage always compares external pairs this way.
// The caller scope applies to TypeSpec and MethodSpec operands. Closure,
// constraints, visibility and executable-body checks remain caller duties.
// Inherited declarations are searched only within the selected target module.
// Throws ParseError for malformed metadata (3), missing/ambiguous identity
// (4), unsupported metadata (5), or traversal budget exhaustion (7).
MethodBinding resolve_method_identity(const PeView& source, const Tables& from, uint32_t token,
                                      const PeView& target, const Tables& to,
                                      const AssemblyCatalog* catalog = nullptr, GenericScope caller = {},
                                      bool symbolic_unloaded = false);

// Reuse the GenericParam indexes of a fixed, already checked closure.
MethodBinding resolve_method_identity(const MethodSignatureReader& source, uint32_t token,
                                      const MethodSignatureReader& target,
                                      const AssemblyCatalog& catalog, GenericScope caller = {});

// A context which already binds versioned or shared dependencies supplies
// a pure lookup into that exact closure. Module keys distinguish live loads,
// even when assembly identity and MVID agree. The lookup receives a scoped
// AssemblyRef RID (zero for Module) and follows checked type forwarders.
struct MethodTypeResolver {
    void* user;
    size_t source_module;
    size_t target_module;
    ResolvedType (*resolve)(void* user, bool target_scope, uint32_t assembly_ref,
                            std::string_view type);
};

MethodBinding resolve_method_identity(const PeView& source, const Tables& from, uint32_t token,
                                      const PeView& target, const Tables& to,
                                      const MethodTypeResolver& resolver, GenericScope caller = {});

// Reuse only the immutable signature indexes. Every lookup still resolves all
// referenced types through this call's load-context adapter.
MethodBinding resolve_method_identity(const MethodSignatureReader& source, uint32_t token,
                                      const MethodSignatureReader& target,
                                      const MethodTypeResolver& resolver, GenericScope caller = {});

// Opt in to following class bases across already registered PEs, including
// constructed bases and generic methods. This only finds open declarations.
// The reader references and immutable images must outlive this lookup. Each
// AssemblyRef belongs to the module that supplied it. Zero denotes Module.
// A platform leaf with no readable image returns nullopt. Missing or ambiguous
// dependencies throw ParseError. These callbacks must not load new images.
struct MethodHierarchyResolver {
    void* user;
    size_t source_module;
    size_t target_module;
    const MethodSignatureReader& (*reader)(void* user, size_t module);
    std::optional<ResolvedType> (*resolve)(void* user, size_t module, uint32_t assembly_ref,
                                           std::string_view type);
};

MethodBinding resolve_method_hierarchy(uint32_t token, const MethodHierarchyResolver& resolver,
                                       GenericScope caller = {});

// The caller and referenced type are identified in this exact catalog.
// Additional declaring modules must have retained views via add_view().
MethodBinding resolve_method_hierarchy(const MethodSignatureReader& source, uint32_t token,
                                       const MethodSignatureReader& target,
                                       const AssemblyCatalog& catalog, GenericScope caller = {});

}  // namespace novaclr::metadata

#endif
