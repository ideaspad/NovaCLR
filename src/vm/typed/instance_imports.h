#ifndef NOVACLR_VM_TYPED_INSTANCE_IMPORTS_H
#define NOVACLR_VM_TYPED_INSTANCE_IMPORTS_H

#include "vm/typed/plan.h"
#include "vm/typed/dynamic_variance.h"
#include "vm/typed/instance_method_key.h"
#include "vm/typed/imported_closure.h"
#include "vm/typed/imported_instance.h"

#include <set>
#include <string_view>

namespace novaclr::vm::typed {

// The caller can name a referenced class directly. An ancestor that has
// no TypeRef in the caller uses a reserved, non-metadata plan key.
inline constexpr bool instance_projection(uint32_t key) {
    return key >> 24 == 1 || key >> 24 == 0xe1 || (key & 0xff000000u) == imported_instance_tag;
}

// Source-frame identity for a projected construction. This does not make
// an extensible class eligible for local generic arrays or constructors.
Type imported_instance_receiver(const Module& module, uint32_t owner, const std::vector<Type>& types);

// Re-read the original MethodDef when checking the projected source frame.
bool imported_instance_signature(const Module& module, const Method& method, const std::vector<Type>& types,
                                 Signature& result, const std::vector<Type>& method_arguments = {});

// A generic class slot in another image may take a caller !n or !!n.
// Keep the caller TypeRef until the signature and the projection agree.
Type imported_virtual_argument(const Module& module, const Function& caller, uint32_t token, uint32_t owner);
std::vector<Type> imported_virtual_arguments(const Module& module, const Function& caller,
                                             uint32_t token, uint32_t parent);

inline bool imported_reference_body(const Function& fn) {
    return fn.method && fn.method->calling_convention == 0x10 && !fn.signature.instance &&
           fn.method_arguments.size() == 1 &&
           fn.method_arguments.front().kind == Kind::Object && fn.declaring_arguments.empty();
}

bool valid_imported_reference(const Module& module, const Function& caller, const Call& site,
                              const Function& body, ManagedCalls& dependencies);

struct ImportedHelper {
    const Method* method = nullptr;
    std::vector<Type> arguments;
};
ImportedHelper imported_helper(const Module& source, const Function& caller, uint32_t operand);

// Only by-value slots on a concrete receiver or an exact Int32
// construction. A caller MemberRef must name its projected receiver.
bool imported_list_instance(const Module& module, uint32_t token, Type argument, Signature& signature,
                            uint32_t projected = 0);

// Parse each side against its own TypeRefs. Only by-value List<Int32>
// and ordinary scalar slots are candidates for this static import.
bool imported_list_signature(const Module& module, uint32_t token, Signature& signature,
                             bool generic_definition = false, uint32_t projected_list_owner = 0);

// Only the image resolver can supply the original definitions. Never interpret
// a foreign FieldDef or MethodDef RID in the caller's metadata tables.
struct ClosedMethod;

class InstanceBindings {
public:
    const Method* method(uint32_t key) const {
        const auto found = methods_.find(key);
        return found == methods_.end() ? nullptr : found->second.method;
    }
    const Image& image(uint32_t key) const {
        return *methods_.at(key).image;
    }
    uint32_t project(const Image& source, uint32_t definition) const {
        const auto image = projections_.find(&source);
        if (image == projections_.end()) return 0;
        const auto found = image->second.find(definition);
        return found == image->second.end() ? 0 : found->second;
    }
    const Call* exception_constructor(const Image& caller, uint32_t token) const {
        const auto image = constructors_.find(&caller);
        if (image == constructors_.end()) return nullptr;
        const auto found = image->second.find(token);
        return found == image->second.end() ? nullptr : &found->second;
    }
    const Call* abstract_declaration(uint32_t key) const {
        const auto found = abstract_.find(key);
        return found == abstract_.end() ? nullptr : &found->second;
    }
    const Call* specification(uint32_t token) const {
        const auto found = specifications_.find(token);
        return found == specifications_.end() ? nullptr : &found->second;
    }
    bool range_source(const Plan& plan, uint32_t owner) const;
    bool cursor_result(const Plan& plan, uint32_t owner, bool sequence = false) const;
    ClosedMethod cursor_constructor(const Module& source, const Function& caller,
                                    uint32_t projection, uint32_t member, ManagedCalls* images) const;
    bool cursor_open(const Module& source, const Plan& plan, const Function& caller,
                     const Call& site, uint32_t member) const;
    bool cursor_forward(const Module& source, const Function& caller, const Function& callee,
                        const Call& site) const;
    bool cursor_signature(const Module& source, const Plan& plan, const Function& fn,
                          uint32_t owner, Signature& result) const;
    bool family_field(uint32_t key) const { return family_fields_.count(key) != 0; }
    const Field* field(uint32_t key) const {
        const auto found = fields_.find(key);
        return found == fields_.end() ? nullptr : &found->second;
    }

private:
    friend class InstanceImports;
    InstanceBindings() = default;
    struct Definition {
        const Method* method;
        const Image* image;
    };
    struct Cursor {
        const Module* module;
        uint32_t definition;
        uint32_t iterator;
        uint32_t projection;
        uint32_t factory = 0;
        uint32_t open = 0;
    };
    bool verified_iterator(const Plan& plan, uint32_t owner, const Cursor& record) const;
    std::map<uint32_t, Cursor> cursors_;
    std::map<const Image*, std::map<uint32_t, uint32_t>> projections_;
    std::map<uint32_t, Definition> methods_;
    std::map<uint32_t, Call> abstract_;
    std::map<uint32_t, Field> fields_;
    std::set<uint32_t> family_fields_;
    std::map<uint32_t, Call> specifications_;
    std::map<const Image*, std::map<uint32_t, Call>> constructors_;
};

std::shared_ptr<const FrameMap> verify_instance_frame(const Module& module, const Plan& plan,
                                                      const Function& function,
                                                      const InstanceBindings& bindings,
                                                      uint32_t projected_owner);

// Carry both the closest matching slot (possibly hidden by newslot) and
// the implementation of the requested declaration through an image boundary.
// All Method pointers refer to original, immutable image definitions.
struct InstanceSlot {
    const Method* nearest = nullptr;
    const Method* target = nullptr;
};

void advance_instance_slot(const Module& module, uint32_t type, const Image& image,
                           const Method& declaration, InstanceSlot& current);

// Reuse the class dispatch verifier for a covariant MethodImpl across images.
Type imported_covariant_result(const Module& module, uint32_t body, uint32_t previous,
                               Type inherited, const std::vector<uint8_t>& expected);

// Lives only during planning. The unmodified registry module remains reusable
// by plans with a different set of explicitly loaded images.
class InstanceImports {
public:
    InstanceImports(const Module& caller, ManagedCalls& dependencies);
    const Module& module() const { return module_; }
    bool empty() const {
        return owners_.empty() && value_owners_.empty() && list_owners_.empty() && !contracts_ && elements_.empty();
    }
    const ImportedClosure::Elements& elements() const { return elements_; }
    ImportedClosure::Elements delegate_types() const;
    metadata::generic_detail::LinkedModules constraints() const;
    const InstanceBindings& bindings() const { return bindings_; }
    bool call(Plan& plan, const Function& caller, Instruction& ins, const Image* fallback = nullptr);
    void reflected_delegate(uint32_t owner, std::u16string_view name);
    void retain(Plan& plan, uint32_t key);
    void accessors(Plan& plan, bool write);
    void reflected_fields(Plan& plan);
    void constructors(Plan& plan);
    struct GenericOverride {
        uint32_t operand;
        uint32_t receiver;
        uint32_t token;
        std::vector<Type> arguments;
        Signature signature{};
        std::vector<Type> declaring{};
    };
    std::vector<GenericOverride> take_generic_overrides();
    bool local_virtual(Plan& plan, uint32_t method);
    bool field(Plan& plan, const Function& caller, Instruction& ins);
    bool materialize_value(Plan& plan, uint32_t key);
    bool value_field(Plan& plan, Instruction& ins);
    std::vector<uint32_t> expand(Plan& plan, size_t& remaining_il, size_t& remaining_data, bool rebind, size_t& sites);
    void finish(Plan& plan, size_t& remaining_maps, const std::set<uint32_t>& static_values);
    void check_contract_fault(uint32_t spec) const;

private:
    // TypeRef -> defining module and TypeDef. Not an instance layout.
    ImportedClosure::Elements elements_;
    struct Foreign {
        const Module* module = nullptr;
        uint32_t scope_id = 0; // caller AssemblyRef RID, or canonical TypeSpec RID for a closed class
        uint32_t closed_owner = 0; // original generic TypeDef, zero for ordinary imports
        uint32_t list_owner = 0; // generic TypeDef of a static list helper, never a constructor scope
        uint32_t closed_type = 0; // exact image-local receiver in the defining module
        uint32_t constructor = 0;
        std::vector<Type> declaring;
        // Foreign references can occur only in a single-argument projection.
        Type single_argument() const { return declaring.size() == 1 ? declaring.front() : Type{}; }
        Type projected_argument{};
        Plan scope;
        std::unique_ptr<Module> exception_view;
        std::map<uint32_t, uint32_t> types;
        std::map<uint32_t, uint32_t> methods;
        std::map<uint32_t, uint32_t> fields;
        std::map<uint32_t, uint32_t> calls;
        std::map<uint32_t, uint32_t> delegates;
        std::set<uint32_t> cleanup_helpers;
        std::map<uint32_t, uint32_t> iterator_types;
        std::map<uint32_t, uint32_t> iterator_factories;
        std::map<uint32_t, uint32_t> iterator_forwards;
    };
    struct Owner {
        Foreign* foreign;
        uint32_t definition;
    };
    struct Contracts;
    std::shared_ptr<Contracts> contracts_;
    void index_contracts(ManagedCalls& dependencies);
    void index_exceptions(Foreign& foreign, ManagedCalls& dependencies,
                          const std::map<std::string_view, uint32_t>& entry_roots, uint32_t& scope);
    bool derived_exception(const Module& source, uint32_t token, uint32_t caller, Call& result);
    Call exception_constructor(const Module& caller, uint32_t member, uint32_t type,
                               const Owner& owner, Plan& plan);
    void project_class(Foreign& foreign, uint32_t owner, std::vector<uint32_t>* added = nullptr);
    uint32_t project_value(Foreign& foreign, uint32_t definition, Plan* plan = nullptr);
    void materialize_value_owner(Plan& plan, Foreign& foreign, uint32_t definition);
    uint32_t bind_value_field(Foreign& foreign, uint32_t token, Plan& plan);
    bool value_member_signature(const Module& module, uint32_t token, Signature& out,
                                const Foreign* project_from = nullptr) const;
    bool value_method(const Module& source, const Method& method) const;
    bool interface_call(Plan& plan, const Instruction& ins, uint32_t member,
                        const std::vector<Type>& arguments = {}, uint32_t original_spec = 0);
    bool generic_call(Plan& plan, Instruction& ins, const Function* caller = nullptr);
    bool reference_call(Plan& plan, const Function& caller, Instruction& ins, const Owner& owner);
    const Module& reference_view(const Foreign& foreign, uint32_t key, std::unique_ptr<Module>& view) const;
    uint32_t bind_iterator(Plan& plan, const Owner& type, uint32_t token, bool allow_forward);
    bool iterator_call(Plan& plan, const Instruction& ins, uint32_t member, const Owner& type);
    void iterator_method(Foreign& foreign, Function& fn, const Instruction& ins);
    void bind_iterator_field(Foreign& foreign, uint32_t token, uint32_t ctor, Plan& plan);
    bool closed_generic_call(Plan& plan, const Instruction& ins, Foreign& foreign,
                             const Method& method, const std::vector<Type>& arguments, uint32_t original_spec = 0);
    uint32_t constructed_target(Foreign& foreign, const Method& method, const std::vector<Type>& arguments,
                                const std::vector<uint32_t>& chain, Signature& signature);
    void project_derived();
    struct DerivedTarget {
        uint32_t token = 0;
        std::vector<Type> declaring;
    };
    DerivedTarget derived_target(Foreign& foreign, const Method& method, const std::vector<Type>& arguments,
                                 uint32_t receiver);
    void retain_derived(uint32_t key);
    bool derived_call(Plan& plan, const Function& caller, Instruction& ins);
    void retain_constructed(uint32_t key);
    void closed_overrides(Plan& plan, uint32_t operand, Foreign& foreign, uint32_t implementation,
                          const Method& method, const std::vector<Type>& arguments);
    uint32_t bind_closed_generic(Foreign& foreign, const Method& method, const std::vector<Type>& arguments);
    uint32_t bind_generic(Foreign& foreign, uint32_t token, Type argument);
    uint32_t profile(const Module& source, uint32_t method);
    std::map<const Method*, uint32_t> profiles_;
    struct ListOwner {
        const Module* module;
        uint32_t definition;
        uint32_t spec;
        // A List<!0> MemberRef can occur inside both M and M<U>. Sealed
        // callees keep the exact method context even for the same TypeSpec.
        std::map<bool, Foreign> scopes;
    };
    std::map<uint32_t, ListOwner> list_owners_;
    void index_list_owners(const std::map<uint32_t, Owner>& templates);
    bool generic_list_call(Plan& plan, const Instruction& ins);
    void project_instances();
    void project_instance(const ImportedInstance& spec, uint32_t row, bool inferred);
    Foreign& instance_scope(uint32_t row);
    uint32_t bind_closed_field(Foreign& foreign, uint32_t token, Plan& plan);
    const Owner* owner(uint32_t member) const;
    uint32_t bind_method(Foreign& foreign, uint32_t token, bool address = false, bool callback = false,
                         const Signature* contract = nullptr);
    bool ctor_method_supported(const Foreign& foreign, const Method& method) const;
    uint32_t bind_ctor(Foreign& foreign, uint32_t token);
    void virtual_address(Plan& plan, Foreign& foreign, uint32_t token, uint32_t member);
    uint32_t bind_field(Foreign& foreign, uint32_t token, Plan& plan);
    void virtual_call(Plan& plan, Foreign& foreign, uint32_t token, uint32_t member,
                      bool local = false, Type argument = {});
    void bind_cursors(Plan& plan);
    void register_cursors(Plan& plan, const std::set<uint32_t>& constructed);
    uint32_t register_method(Foreign& foreign, uint32_t token, Signature signature);
    void prepare(Foreign& foreign, Function& fn, Plan& plan, size_t& remaining_il,
                 size_t& remaining_data, size_t& sites);
    void project(Foreign& foreign, Function& fn, Plan& plan, uint32_t key);
    Module module_;
    uint32_t caller_exception_ = 0;
    InstanceBindings bindings_;
    std::map<const Module*, Foreign> images_;
    std::map<uint32_t, Owner> owners_;
    std::map<uint32_t, Owner> value_owners_;
    std::set<uint32_t> materialized_values_;
    std::map<uint32_t, Owner> templates_;
    std::map<uint32_t, Foreign> instances_;
    std::map<uint32_t, uint32_t> specs_;
    std::vector<std::pair<Foreign*, uint32_t>> queue_;
    size_t prepared_ = 0;
    std::vector<uint32_t> local_targets_;
    std::vector<GenericOverride> generic_overrides_;
    uint32_t next_call_ = 0xe4000000u;
    size_t member_budget_ = 1u << 20;
    uint32_t pending_accessors_ = 3;
    bool reflected_fields_ = false;
    bool ctor_imported_ = false;
    size_t discovery_budget_ = 1u << 20;
};

}  // namespace novaclr::vm::typed

#endif
