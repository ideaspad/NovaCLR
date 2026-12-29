#ifndef NOVACLR_VM_TYPED_LINKED_TYPE_QUERY_H
#define NOVACLR_VM_TYPED_LINKED_TYPE_QUERY_H

#include "vm/typed/linked_type_test.h"
#include "vm/managed_calls.h"

#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace novaclr::vm::typed {

// Open System.Nullable<>. It is neither a concrete storage Kind nor an
// ELEMENT_TYPE_ARRAY projection. Closed nullable handles keep their TypeSpec.
inline constexpr uint32_t nullable_definition_id = 0x7000u;

class LinkedTypeQuery final {
public:
    enum class Entry { Underlying, IsGeneric, IsDefinition, Definition, Arguments, ArgumentProperty,
                       Parameter, Position, Contains, Declaring, MemberDeclaring, MetadataToken, Constraints, Namespace,
                       Method, BoundMethod, GenericMethod, BoundGenericMethod, MethodArguments, InfoArguments,
                       DeclaringMethod, MethodParameter, TypeParameter, Construct,
                       FindMethod, FindMethodFlags, FindConstructor, FindConstructorFlags,
                       ConstructMethod, MethodDefinition, MethodGeneric, MethodGenericDefinition, MethodConstructed,
                       ValueDisplay, ValueEquals, FindProperty, FindTypedProperty,
                       FindMethodCount, FindMethodCountModifiers, FindMethodCountFlags,
                       FindMethodCountBinder, FindMethodCountConvention, ValueHash, TypeGetType,
                       FindField, FindFieldFlags, FindFields, FindFieldsFlags };
    struct Comparison {
        uint32_t type = 0, other = 0, size = 0;
        bool checked = false;
        // Separate rooted boxes. Reads use offsets, never host pointers.
        std::function<uint8_t(uint32_t, uint32_t)> read;
    };
    struct Candidate {
        uint32_t token, flags, count, generic_arity = 0;
    };
    struct Search {
        uint32_t owner = 0, name = 0, flags = 0, generic_count = 0, calling_convention = 0;
        bool interface_owner = false;
        std::u16string key;
        const std::vector<uint32_t>* arguments = nullptr;
        // Descriptors are borrowed for the duration of the managed lookup.
        // Neither the linked graph nor the binder retains a loader handle.
        std::function<std::vector<Candidate>(bool, bool, std::u16string_view)> members;
        std::function<std::vector<uint32_t>(uint32_t)> parameters;
        std::function<uint32_t(uint32_t)> return_type;
        std::function<std::string_view(uint32_t)> method_name;
        std::function<std::u16string(uint32_t)> method_instantiation;
        std::function<uint32_t(uint32_t)> enclosing, component;
        std::function<std::u16string(uint32_t, bool)> type_name;
        std::function<uint32_t(uint32_t)> element;
        std::function<bool(uint32_t, uint32_t)> can_cast;
        std::function<uint32_t(uint32_t)> publish;
        std::function<uint32_t(uint32_t)> declaring_type;
        std::function<uint32_t(uint32_t)> parent_type;
        uint32_t property_type = 0; // Optional return type requested by Type.GetProperty.
    };
    // Caller-owned MethodInfo and first argument remain in the current execution.
    // The QCall can only bind this pair and cannot retain stack handle addresses.
    struct Factory {
        uint32_t method = 0;
        uint32_t declaring_type = 0;
        uint32_t first = 0;
        std::function<uint32_t(bool)> bind;
    };
    struct Runtime {
        // Invocation-local handles and fields for RuntimeTypeCache objects.
        struct Cache {
            uint32_t gc_handle = 0;
            uint32_t target = 0;
            uint32_t owner = 0;
            uint32_t definition = 0;
            uint32_t enclosing = 0;
            uint32_t type_code = 0;
            uint32_t global = 0;
            bool has_namespace = false;
            std::u16string namespace_text;
        };
        struct Parameter {
            uint32_t owner, position, token, module;
            uint32_t declaring_type = 0;  // Nonzero for an owner in the MethodDef token space.
        };
        std::map<uint32_t, std::vector<uint32_t>> parameter_lists;
        std::vector<Parameter> parameters;
        // Constraints can reference VARs and MVARs of the declaring type and method. These
        // handles are invocation-local, never entries in the shared catalog.
        std::map<uint32_t, ManagedCalls::ReflectedGeneric> open_constraints;
        // Runtime construction can have no corresponding TypeSpec in the caller.
        // Keep dynamic handles local to this invocation, just like VAR/MVAR.
        std::map<uint32_t, ManagedCalls::ReflectedGeneric> instances;
        // Loader-owned closed types and arrays use real argument handles.
        // A projection alone does not imply ContainsGenericParameters.
        std::map<uint32_t, ManagedCalls::ReflectedGeneric> projections;
        std::map<uint32_t, Cache> types;
        std::map<uint32_t, uint32_t> module_types;
        std::set<uint32_t> exposed_types;
    };
    // Closed MethodInfo identities are scoped to this execution. MethodDef
    // rows alone cannot distinguish two different method instantiations.
    struct MethodInstance {
        uint32_t definition;
        std::vector<uint32_t> arguments;
    };
    // A foreign MethodDef stays relative to its physical image. The plan key
    // is optional and only identifies a verified closed imported MethodSpec.
    struct MethodSource {
        const Image* image = nullptr;
        uint32_t key = 0;
    };
    struct MethodStore {
        static constexpr uint32_t tag = 0xf7700000u;
        static bool local(uint32_t id) { return (id & 0xfff00000u) == tag; }
        struct Table {
            std::vector<uint32_t> keys, values;
            uint32_t count = 0;
        };
        std::vector<MethodInstance> handles;
        Table table;
        uint32_t seed = 0;
        bool initialized = false;
        bool has_lock = false;
    };
    struct Result {
        interp::Result execution;
        uint32_t value = 0;
        uint32_t actual = 0;  // Boxed Int32 payload stored by ArgumentOutOfRangeException::.ctor.
        std::vector<uint32_t> arguments;
        std::u16string message;
        std::u16string parameter;
        // Set by System.Exception::.ctor(string, Exception) via the actual
        // _innerException store on a caught VM load failure.
        std::u16string load_message;
    };
    using Trace = LinkedTypeTest::Trace;

    LinkedTypeQuery(const Module& core, uint32_t declaration, Entry entry);
    Entry entry() const;
    const Image& image() const;
    const Method& target() const;
    size_t bytes() const;
    [[nodiscard]] Result boxed(const Plan& plan, Runtime& runtime, uint32_t type, Comparison* comparison,
                               const std::u16string* cached, const interp::Options& options, Trace* trace) const;
    Type result_type() const;
    bool method_receiver() const {
        return entry() == Entry::MethodArguments || entry() == Entry::InfoArguments ||
               constructs_method() || entry() == Entry::MethodDefinition || method_flag();
    }
    bool method_flag() const {
        return entry() == Entry::MethodGeneric || entry() == Entry::MethodGenericDefinition ||
               entry() == Entry::MethodConstructed;
    }
    bool constructs_method() const { return entry() == Entry::ConstructMethod; }
    bool takes_types() const { return constructs_type() || constructs_method(); }
    Type operand_type() const {
        if (entry() == Entry::ValueDisplay || entry() == Entry::ValueEquals || entry() == Entry::ValueHash)
            return {Kind::BoxedStruct};
        // The common MethodBase slot and MethodInfo's override retain their
        // own verification contracts, even when they dispatch to the same IL.
        return {entry() == Entry::MethodArguments || method_flag() ? Kind::ExceptionMethod :
                method_receiver() ? Kind::MethodInfo : Kind::RuntimeType};
    }
    bool accepts_receiver(Kind kind) const {
        return operand_type().kind == kind ||
               (operand_type().kind == Kind::ExceptionMethod && kind == Kind::MethodInfo);
    }
    bool array() const {
        return entry() == Entry::Arguments || entry() == Entry::ArgumentProperty ||
               entry() == Entry::Constraints || entry() == Entry::MethodArguments || entry() == Entry::InfoArguments;
    }
    bool instance() const { return entry() != Entry::Underlying; }
    bool constructs_type() const { return entry() == Entry::Construct; }
    static bool search_count(Entry kind) {
        return kind >= Entry::FindMethodCount && kind <= Entry::FindMethodCountConvention;
    }
    bool field_single() const {
        return entry() == Entry::FindField || entry() == Entry::FindFieldFlags;
    }
    bool field_list() const {
        return entry() == Entry::FindFields || entry() == Entry::FindFieldsFlags;
    }
    bool field_search() const {
        return field_single() || field_list();
    }
    bool allows_direct_call() const {
        return field_search() || property_search() || entry() == Entry::TypeGetType;
    }
    static bool property_search(Entry kind) {
        return kind == Entry::FindProperty || kind == Entry::FindTypedProperty;
    }
    bool property_search() const { return property_search(entry()); }
    static bool searches(Entry kind) {
        return (kind >= Entry::FindMethod && kind <= Entry::FindConstructorFlags) ||
               property_search(kind) || search_count(kind) ||
               (kind >= Entry::FindField && kind <= Entry::FindFieldsFlags);
    }
    bool searches() const { return searches(entry()); }
    bool constructor() const { return entry() == Entry::FindConstructor || entry() == Entry::FindConstructorFlags; }
    static bool search_flags(Entry kind) {
        return kind == Entry::FindMethodFlags || kind == Entry::FindConstructorFlags ||
               kind == Entry::FindMethodCountFlags || kind == Entry::FindMethodCountBinder ||
               kind == Entry::FindMethodCountConvention || kind == Entry::FindFieldFlags ||
               kind == Entry::FindFieldsFlags;
    }
    bool search_flags() const { return search_flags(entry()); }
    static bool search_binder(Entry kind) {
        return kind == Entry::FindMethodCountBinder || kind == Entry::FindMethodCountConvention;
    }
    bool search_binder() const { return search_binder(entry()); }
    static bool search_convention(Entry kind) { return kind == Entry::FindMethodCountConvention; }
    bool search_convention() const { return search_convention(entry()); }
    static bool search_modifiers(Entry kind) {
        return kind == Entry::FindMethodCountModifiers || search_binder(kind);
    }
    bool search_modifiers() const { return search_modifiers(entry()); }
    std::vector<Type> search_parameters() const {
        std::vector<Type> parameters;
        if (field_search()) {
            if (field_single()) parameters.push_back({Kind::String});
            if (search_flags()) parameters.push_back({Kind::I32});
            return parameters;
        }
        if (!constructor()) parameters.push_back({Kind::String});
        if (search_count(entry())) parameters.push_back({Kind::I32});
        if (search_flags()) parameters.push_back({Kind::I32});
        if (search_binder()) parameters.push_back({Kind::Null});
        if (search_convention()) parameters.push_back({Kind::I32});
        if (entry() == Entry::FindTypedProperty) parameters.push_back({Kind::RuntimeType});
        parameters.push_back(type_array());
        if (search_modifiers()) parameters.push_back({Kind::Null});
        return parameters;
    }
    [[nodiscard]] Result search(const Plan& plan, Runtime& runtime, const Search& request,
                                const interp::Options& options, Trace* trace) const;
    static constexpr Type type_array() {
        return {Kind::MemberArray, static_cast<uint32_t>(Kind::RuntimeType)};
    }
    bool boolean() const {
        if (entry() == Entry::ValueEquals) return true;
        return method_flag() || entry() == Entry::IsGeneric || entry() == Entry::IsDefinition ||
               entry() == Entry::Parameter || entry() == Entry::Contains ||
               entry() == Entry::MethodParameter || entry() == Entry::TypeParameter;
    }
    bool number() const {
        return boolean() || entry() == Entry::Position || entry() == Entry::MetadataToken || entry() == Entry::ValueHash;
    }
    bool member() const { return entry() == Entry::MemberDeclaring || entry() == Entry::MetadataToken; }
    bool factory() const { return entry() >= Entry::Method && entry() <= Entry::BoundGenericMethod; }
    bool generic_factory() const { return entry() == Entry::GenericMethod || entry() == Entry::BoundGenericMethod; }
    bool takes_target() const { return entry() == Entry::BoundMethod || entry() == Entry::BoundGenericMethod; }
    static uint32_t delegate_argument(const Module& module, uint32_t spec);
    [[nodiscard]] Result execute(const Plan& plan, Runtime& runtime, uint32_t argument,
                                 const interp::Options& options, Trace* trace = nullptr,
                                 const Factory* factory = nullptr,
                                 const std::vector<uint32_t>* type_arguments = nullptr) const;

    [[nodiscard]] Result execute(const Plan& plan, Runtime& state, MethodStore& methods,
                                 uint32_t argument, const interp::Options& options, Trace* trace,
                                 const Factory* factory, const std::vector<uint32_t>* type_arguments,
                                 const MethodSource* source = nullptr) const;

private:
    struct Graph;
    std::shared_ptr<const Graph> graph_;
};

}  // namespace novaclr::vm::typed

#endif
