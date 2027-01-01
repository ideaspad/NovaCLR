#ifndef NOVACLR_TYPES_INSTANTIATION_H
#define NOVACLR_TYPES_INSTANTIATION_H

#include "binding.h"
#include "metadata/cli_signature.h"

#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <tuple>
#include <utility>
#include <string_view>
#include <vector>

namespace novaclr::types {

class RelationIndex;

// IDs start at one. They never escape the scope of their owning table.
using TypeId = std::uint32_t;
using MethodId = std::uint32_t;
using FieldId = std::uint32_t;

struct TypeInstance {
    Definition definition;  // token zero for structural types and unbound primitive leaves
    std::uint8_t element;  // CLI element, zero for nominal types (no layout implied)
    std::vector<TypeId> arguments;
    std::uint32_t depth;
    // An ldtoken definition identity is never a closed storage or method owner.
    bool open_definition = false;
};

// Closed managed default convention only, without an implicit receiver.
struct IndirectSignature {
    TypeId result;
    std::vector<TypeId> parameters;
};

struct MethodInstance {
    Definition definition;
    TypeId owner;
    std::vector<TypeId> arguments;
    TypeId result;
    std::vector<TypeId> parameters;
    std::uint32_t flags;
    // The existing manifest bit records a BYREF return with modreq(InAttribute).
    // It constrains consumers but supplies no evidence of the owner's lifetime.
    bool read_only_index = false;
    bool vararg = false;
};

struct FieldInstance {
    Definition definition;
    TypeId owner;
    TypeId value;
    std::uint32_t flags;
};

// Target declaration plus substitution expressions in the caller's scope.
// VAR and MVAR retain zero-based positions in their respective argument lists.
// No construction or execution eligibility is implied by this scan.
struct SymbolicCall {
    Definition definition;
    std::vector<metadata::TypeSignature> owner_arguments;
    std::vector<metadata::TypeSignature> method_arguments;
};

// Borrows one sealed scope. Returned references are stable for the lifetime
// of this table. Binding never publishes code, initializes statics or grants
// access, layout or execution privileges. In framework mode the consumer
// validates constraints after closing the potentially recursive identities.
class InstantiationTable {
public:
    explicit InstantiationTable(const BindingScope& scope, std::uint32_t limit = 65536,
                                std::uint32_t max_depth = 64);
    ~InstantiationTable();
    InstantiationTable(const InstantiationTable&) = delete;
    InstantiationTable& operator=(const InstantiationTable&) = delete;

    MethodId entry(Definition method);
    MethodId entry_values(Definition method);
    SymbolicCall symbolic_call(Definition caller, std::uint32_t token);
    MethodId bind_method(MethodId caller, std::uint32_t token);
    // Optional arguments belong to the use site, never the MethodDef.
    std::uint32_t vararg_count(MethodId caller, std::uint32_t token, MethodId target) const;
    FieldId bind_field(MethodId caller, std::uint32_t token);
    TypeId bind_type(MethodId caller, std::uint32_t token);
    TypeId bind_type_token(MethodId caller, std::uint32_t token);
    // Intern a closed nominal TypeDef (arity 0) or open generic definition (arity > 0)
    // directly from an authenticated Definition, matching bind_type_token identity.
    TypeId bind_type_definition(Definition definition);
    // Reuse a nominal definition with one closed argument. As with bind_type,
    // the consumer must validate constraints before using this identity.
    TypeId construct_unary(TypeId prototype, TypeId argument);
    TypeId bind_type_in(TypeId owner, std::uint32_t token);
    MethodId bind_method_in(TypeId owner, std::uint32_t token);
    // A MethodImpl row has no MethodSpec. Its parent is resolved in the
    // implementing type, then the selected slot supplies the method arguments.
    MethodId bind_method_impl(TypeId owner, std::uint32_t token, MethodId declaration);
    MethodId declared_method(TypeId owner, std::uint32_t method_def);
    // Instantiate a declared method on a closed nominal owner with explicit
    // closed generic method arguments. The consumer must still validate constraints.
    MethodId instantiate_method(TypeId owner, std::uint32_t method_def,
                                const std::vector<TypeId>& arguments);
    TypeId module_type(std::uint32_t image);
    std::vector<FieldId> static_fields(TypeId owner);
    std::vector<FieldId> instance_fields(TypeId owner);  // declared, in metadata order
    std::vector<TypeId> locals(MethodId method);
    // Only for sizing the write analysis. This never publishes local
    // identities or grants permission to use a pinned value.
    std::uint32_t write_local_count(MethodId method);
    // Only the indirect-call planner accepts legacy function locals. A zero entry
    // has its declared signature in functions, never a native-int TypeId.
    std::vector<TypeId> locals(MethodId method, std::map<std::uint32_t, IndirectSignature>& functions);
    // Closes all locals for execution, returning interned 0x1b TypeIds for
    // unmodified default static managed function-pointer locals directly.
    std::vector<TypeId> executable_locals(MethodId method);
    IndirectSignature indirect_signature(MethodId caller, std::uint32_t signature_token);
    // Intern an unmodified default static managed function pointer (0x1b).
    // Arguments hold {result, param_0, ...}; rejects unmanaged pointers (0x0f) and typedrefs (0x16).
    TypeId function_pointer(TypeId result, const std::vector<TypeId>& parameters);
    TypeId indirect_signature_type(MethodId caller, std::uint32_t signature_token);
    TypeId primitive(std::uint8_t element);
    TypeId core_type(std::string_view name);  // System.<name> in authenticated CoreLib
    TypeId byref(TypeId element);
    TypeId szarray(TypeId element);
    TypeId base_type(TypeId owner);  // zero for roots and interfaces
    bool is_value_type(TypeId id) const;
    // Evaluate on the selected closed body. Static calls and BeforeFieldInit
    // policy remain the responsibility of the ordinary initializer protocol.
    bool requires_instance_init(MethodId method) const;

    // A callvirt with a class receiver cannot select another declaration
    // for a non-virtual or final slot. Recheck the emitted target set too.
    bool fixed_reference_method(MethodId id) const {
        const auto& target = method(id);
        const auto owner = type(target.owner).definition;
        constexpr std::uint32_t is_static = 0x10, is_final = 0x20, is_virtual = 0x40, is_abstract = 0x400;
        if (!owner.token || (target.flags & (is_static | is_abstract))) return false;
        if ((target.flags & is_virtual) && !(target.flags & is_final)) return false;
        return !is_value_type(target.owner) &&
               !(scope().image(owner.image).tables().column(owner.token, 0) & 0x20);
    }
    bool unmanaged_constraint(std::uint32_t image, std::uint32_t flags,
                              const metadata::TypeSignature& type) const;
    TypeId this_type(TypeId owner);
    MethodId initializer(TypeId owner);  // zero if absent
    // Validate a prepared obligation without binding new types or methods.
    // Unscanned declarations, including missing zero-initializer proofs, fail.
    bool valid_initializer(TypeId owner, TypeId module, MethodId method, bool before_field_init) const;

    const TypeInstance& type(TypeId id) const;
    const MethodInstance& method(MethodId id) const;
    const FieldInstance& field(FieldId id) const;
    const RelationIndex& relations(std::uint32_t image);
    const RelationIndex* relations_if_present(std::uint32_t image) const;
    const BindingScope& scope() const;

private:
    struct State;
    std::unique_ptr<State> state_;
    enum class LocalUse { Execution, WriteAnalysis };
    std::vector<TypeId> close_locals(MethodId method, LocalUse use,
                                     std::map<std::uint32_t, IndirectSignature>* functions);

    // An open proof must never publish a MethodId or allocate runtime
    // storage. Only the bounded metadata lookup can enter this scope.
    friend void verify_static_witness(InstantiationTable&, TypeId, std::uint32_t,
                                      TypeId, std::uint32_t&);
    friend class InstanceSlotProof;
    struct FormalSlot {
        FormalSlot(InstantiationTable&, TypeId owner, std::uint32_t token);
        ~FormalSlot();
        FormalSlot(const FormalSlot&) = delete;
        FormalSlot& operator=(const FormalSlot&) = delete;
        State& state;
        std::uint32_t remaining;
        std::size_t type_count, method_count, field_count;
        MethodId declaration;
    };
};

// One proof per constraint group. Vertices denote definition formals, never
// closed storage. Only parent and interface expressions participate here.
class GenericDependencies {
public:
    void record(InstantiationTable& table, TypeId type);

private:
    using Formal = std::tuple<std::uint32_t, std::uint32_t, std::uint32_t>;
    using Edge = std::pair<Formal, bool>;
    void inspect(const BindingScope& scope, Definition source,
                 const metadata::TypeSignature& type, std::vector<Formal>& slots, bool direct);
    void connect(Formal source, Formal target, bool grows);
    void charge();

    std::set<std::pair<std::uint32_t, std::uint32_t>> checked_;
    std::map<Formal, std::set<Edge>> graph_;
    std::uint32_t remaining_ = 65536;
};

}  // namespace novaclr::types

#endif
