#ifndef NOVACLR_VM_TYPED_DESIGN_SERVICES_H
#define NOVACLR_VM_TYPED_DESIGN_SERVICES_H

#include "vm/typed/bind_extension.h"
#include <utility>

namespace novaclr::vm::typed::component_model {

inline constexpr std::string_view converter =
    "System.ComponentModel.TypeConverter, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view model =
    "System.ComponentModel, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view object_model =
    "System.ObjectModel, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view component = "System.ComponentModel";
inline constexpr std::string_view designer = "System.ComponentModel.Design";
inline constexpr std::string_view serialization = "System.ComponentModel.Design.Serialization";

enum class Role : uint32_t {
    None, Property, Event, Member, Properties, Events, ListChanged, PropertyChanged, PropertyChanging,
    Errors, Cancel, Adding, CollectionChanged, Transaction, Changed, Changing, Renamed, Resolve, Factory,
    AttributeArray, PropertyArray, EventArray, Comparer
};

struct Reference {
    Role role;
    std::string_view name;
    std::string_view space = component;
    std::string_view assembly = converter;
};

inline constexpr Reference references[] = {
    {Role::Property, "PropertyDescriptor"},
    {Role::Event, "EventDescriptor"},
    {Role::Member, "MemberDescriptor"},
    {Role::Properties, "PropertyDescriptorCollection"},
    {Role::Events, "EventDescriptorCollection"},
    {Role::ListChanged, "ListChangedEventArgs"},
    {Role::PropertyChanged, "PropertyChangedEventArgs", component, object_model},
    {Role::PropertyChanging, "PropertyChangingEventArgs", component, object_model},
    {Role::Errors, "DataErrorsChangedEventArgs", component, object_model},
    {Role::Cancel, "CancelEventArgs", component, model},
    {Role::Adding, "AddingNewEventArgs"},
    {Role::CollectionChanged, "CollectionChangeEventArgs"},
    {Role::Transaction, "DesignerTransactionCloseEventArgs", designer},
    {Role::Changed, "ComponentChangedEventArgs", designer},
    {Role::Changing, "ComponentChangingEventArgs", designer},
    {Role::Renamed, "ComponentRenameEventArgs", designer},
    {Role::Resolve, "ResolveNameEventArgs", serialization},
    {Role::Factory, "TypeDescriptor"},
};

inline Role identify(const Module& module, uint32_t row) {
    const auto& tables = module.tables;
    if (!row || row > tables.count(1)) return Role::None;
    const auto name = tables.string(tables.get(1, row, 1));
    for (const auto& ref : references) {
        if (name == ref.name && assembly_type_ref(module, row, name, ref.space, ref.assembly)) return ref.role;
    }
    return Role::None;
}

inline bool enumeration(const Module& module, uint32_t row) {
    return assembly_type_ref(module, row, "ListChangedType", component, converter) ||
           assembly_type_ref(module, row, "CollectionChangeAction", component, converter);
}

constexpr Type type(Role role) { return {Kind::DesignService, static_cast<uint32_t>(role)}; }

inline bool valid(Type value) {
    return value.kind == Kind::DesignService && value.token && value.token <= type(Role::Comparer).token &&
           value != type(Role::Factory);
}

inline bool is_local(Type value) { return valid(value) && value.token < type(Role::Factory).token; }

inline Type local(const Module& module, uint32_t row) {
    const auto value = type(identify(module, row));
    return is_local(value) ? value : Type{};
}

inline bool member_base(Type expected, Type actual) {
    return expected == type(Role::Member) && (actual == type(Role::Property) || actual == type(Role::Event));
}

enum class Op : uint32_t {
    New, Property, Event, Name, Owner, ValueType, First, Second, Third, Fourth, SetFirst, SetSecond,
    Count, Add, Clear, Contains, Index, Find, At, Named, Insert, Remove, RemoveAt, Sort
};

struct Member {
    Role role;
    std::string_view name;
    Op op;
    char result;
    std::string_view arguments;
};

inline constexpr Member members[] = {
    {Role::Factory, "CreateProperty", Op::Property, 'P', "TSTA"},
    {Role::Factory, "CreateProperty", Op::Property, 'P', "TPA"},
    {Role::Factory, "CreateEvent", Op::Event, 'E', "TSTA"},
    {Role::Member, "get_Name", Op::Name, 'S', ""},
    {Role::Member, "get_DisplayName", Op::Name, 'S', ""},
    {Role::Property, "get_ComponentType", Op::Owner, 'T', ""},
    {Role::Property, "get_PropertyType", Op::ValueType, 'T', ""},
    {Role::Event, "get_ComponentType", Op::Owner, 'T', ""},
    {Role::ListChanged, ".ctor", Op::New, 'V', "LI"},
    {Role::ListChanged, ".ctor", Op::New, 'V', "LII"},
    {Role::ListChanged, ".ctor", Op::New, 'V', "LP"},
    {Role::ListChanged, ".ctor", Op::New, 'V', "LIP"},
    {Role::ListChanged, "get_ListChangedType", Op::First, 'L', ""},
    {Role::ListChanged, "get_NewIndex", Op::Second, 'I', ""},
    {Role::ListChanged, "get_OldIndex", Op::Third, 'I', ""},
    {Role::ListChanged, "get_PropertyDescriptor", Op::Fourth, 'P', ""},
    {Role::PropertyChanged, ".ctor", Op::New, 'V', "S"},
    {Role::PropertyChanged, "get_PropertyName", Op::First, 'S', ""},
    {Role::PropertyChanging, ".ctor", Op::New, 'V', "S"},
    {Role::PropertyChanging, "get_PropertyName", Op::First, 'S', ""},
    {Role::Errors, ".ctor", Op::New, 'V', "S"},
    {Role::Errors, "get_PropertyName", Op::First, 'S', ""},
    {Role::Cancel, ".ctor", Op::New, 'V', ""},
    {Role::Cancel, ".ctor", Op::New, 'V', "B"},
    {Role::Cancel, "get_Cancel", Op::First, 'B', ""},
    {Role::Cancel, "set_Cancel", Op::SetFirst, 'V', "B"},
    {Role::Adding, ".ctor", Op::New, 'V', ""},
    {Role::Adding, ".ctor", Op::New, 'V', "O"},
    {Role::Adding, "get_NewObject", Op::First, 'O', ""},
    {Role::Adding, "set_NewObject", Op::SetFirst, 'V', "O"},
    {Role::CollectionChanged, ".ctor", Op::New, 'V', "CO"},
    {Role::CollectionChanged, "get_Action", Op::First, 'C', ""},
    {Role::CollectionChanged, "get_Element", Op::Second, 'O', ""},
    {Role::Transaction, ".ctor", Op::New, 'V', "B"},
    {Role::Transaction, ".ctor", Op::New, 'V', "BB"},
    {Role::Transaction, "get_TransactionCommitted", Op::First, 'B', ""},
    {Role::Transaction, "get_LastTransaction", Op::Second, 'B', ""},
    {Role::Changed, ".ctor", Op::New, 'V', "OMOO"},
    {Role::Changed, "get_Component", Op::First, 'O', ""},
    {Role::Changed, "get_Member", Op::Second, 'M', ""},
    {Role::Changed, "get_OldValue", Op::Third, 'O', ""},
    {Role::Changed, "get_NewValue", Op::Fourth, 'O', ""},
    {Role::Changing, ".ctor", Op::New, 'V', "OM"},
    {Role::Changing, "get_Component", Op::First, 'O', ""},
    {Role::Changing, "get_Member", Op::Second, 'M', ""},
    {Role::Renamed, ".ctor", Op::New, 'V', "OSS"},
    {Role::Renamed, "get_Component", Op::First, 'O', ""},
    {Role::Renamed, "get_OldName", Op::Second, 'S', ""},
    {Role::Renamed, "get_NewName", Op::Third, 'S', ""},
    {Role::Resolve, ".ctor", Op::New, 'V', "S"},
    {Role::Resolve, "get_Name", Op::First, 'S', ""},
    {Role::Resolve, "get_Value", Op::Second, 'O', ""},
    {Role::Resolve, "set_Value", Op::SetSecond, 'V', "O"},
    {Role::Properties, ".ctor", Op::New, 'V', "p"},
    {Role::Properties, ".ctor", Op::New, 'V', "pB"},
    {Role::Properties, "get_Count", Op::Count, 'I', ""},
    {Role::Properties, "Add", Op::Add, 'I', "P"},
    {Role::Properties, "Clear", Op::Clear, 'V', ""},
    {Role::Properties, "Contains", Op::Contains, 'B', "P"},
    {Role::Properties, "Find", Op::Find, 'P', "SB"},
    {Role::Properties, "IndexOf", Op::Index, 'I', "P"},
    {Role::Properties, "Insert", Op::Insert, 'V', "IP"},
    {Role::Properties, "Remove", Op::Remove, 'V', "P"},
    {Role::Properties, "RemoveAt", Op::RemoveAt, 'V', "I"},
    {Role::Properties, "Sort", Op::Sort, 'U', ""},
    {Role::Properties, "Sort", Op::Sort, 'U', "N"},
    {Role::Properties, "Sort", Op::Sort, 'U', "Q"},
    {Role::Properties, "Sort", Op::Sort, 'U', "NQ"},
    {Role::Properties, "get_Item", Op::At, 'P', "I"},
    {Role::Properties, "get_Item", Op::Named, 'P', "S"},
    {Role::Events, ".ctor", Op::New, 'V', "e"},
    {Role::Events, ".ctor", Op::New, 'V', "eB"},
    {Role::Events, "get_Count", Op::Count, 'I', ""},
    {Role::Events, "Add", Op::Add, 'I', "E"},
    {Role::Events, "Clear", Op::Clear, 'V', ""},
    {Role::Events, "Contains", Op::Contains, 'B', "E"},
    {Role::Events, "Find", Op::Find, 'E', "SB"},
    {Role::Events, "IndexOf", Op::Index, 'I', "E"},
    {Role::Events, "Insert", Op::Insert, 'V', "IE"},
    {Role::Events, "Remove", Op::Remove, 'V', "E"},
    {Role::Events, "RemoveAt", Op::RemoveAt, 'V', "I"},
    {Role::Events, "Sort", Op::Sort, 'W', ""},
    {Role::Events, "Sort", Op::Sort, 'W', "N"},
    {Role::Events, "Sort", Op::Sort, 'W', "Q"},
    {Role::Events, "Sort", Op::Sort, 'W', "NQ"},
    {Role::Events, "get_Item", Op::At, 'E', "I"},
    {Role::Events, "get_Item", Op::Named, 'E', "S"},
};

inline bool read(Shape& shape, char code, Type& result) {
    result = {Kind::I32};
    uint32_t token = 0;
    switch (code) {
    case 'V': result = {}; return shape.take({1});
    case 'B': return shape.take({2});
    case 'I': return shape.take({8});
    case 'S': result = {Kind::String}; return shape.take({14});
    case 'O': result = {Kind::Object}; return shape.take({28});
    case 'N': result = {Kind::StringArray}; return shape.take({29, 14});
    case 'T': result = {Kind::RuntimeType}; return shape.take({18}) && shape.runtime("Type");
    case 'L': case 'C':
        return shape.take({17}) && shape.type_ref(token) &&
               assembly_type_ref(shape.module(), token & 0xffffff,
                   code == 'L' ? "ListChangedType" : "CollectionChangeAction", component, converter);
    // The array and comparer parameters have exact signature types but no
    // producers in this projection. Only null is assignable to them.
    case 'A':
        result = type(Role::AttributeArray);
        return shape.take({29, 18}) && shape.runtime("Attribute");
    case 'Q':
        result = type(Role::Comparer);
        return shape.take({18}) && shape.runtime("IComparer", "System.Collections");
    case 'p': case 'e':
        result = type(code == 'p' ? Role::PropertyArray : Role::EventArray);
        return shape.take({29, 18}) && shape.type_ref(token) &&
               identify(shape.module(), token & 0xffffff) == (code == 'p' ? Role::Property : Role::Event);
    case 'P': result = type(Role::Property); break;
    case 'E': result = type(Role::Event); break;
    case 'M': result = type(Role::Member); break;
    case 'U': result = type(Role::Properties); break;
    case 'W': result = type(Role::Events); break;
    default: return false;
    }
    return shape.take({18}) && shape.type_ref(token) &&
           type(identify(shape.module(), token & 0xffffff)) == result;
}

inline bool bind(const BindingRequest& request, Call& call) {
    if ((request.parent & 7) != 1 || request.instantiated || request.method_arity ||
        request.int_comparer || request.forwarding_exception) return false;
    const auto role = identify(request.module, request.parent >> 3);
    if (role == Role::None) return false;
    const bool instance = role != Role::Factory;
    for (const auto& member : members) {
        if (role != member.role || request.name != member.name) continue;
        auto shape = request.shape;
        const auto count = static_cast<uint8_t>(member.arguments.size());
        if (!shape.take({static_cast<uint8_t>(instance ? 32 : 0), count})) continue;
        Signature signature{{}, {}, instance};
        if (!read(shape, member.result, signature.result)) continue;
        for (const auto code : member.arguments) {
            Type arg{};
            if (!read(shape, code, arg)) break;
            signature.parameters.push_back(arg);
        }
        if (signature.parameters.size() != count || !shape.end()) continue;
        call = {std::move(signature), instance ? type(role) : Type{}, request.token, Builtin::DesignService,
                static_cast<uint32_t>(member.op)};
        return true;
    }
    return false;
}

}  // namespace novaclr::vm::typed::component_model
#endif
