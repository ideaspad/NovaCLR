#ifndef NOVACLR_VM_TYPED_ANNOTATION_BIND_H
#define NOVACLR_VM_TYPED_ANNOTATION_BIND_H

#include "vm/typed/attribute_bind.h"
#include "vm/typed/dynamic_bind.h"
#include <utility>

namespace novaclr::vm::typed::annotations {

inline constexpr Type context{Kind::Validation, 1};
inline constexpr Type result{Kind::Validation, 2};
inline constexpr Type names{Kind::Validation, 3};
inline constexpr Type items{Kind::Validation, 4};
inline constexpr Type provider{Kind::Validation, 5};
inline constexpr Type failures{Kind::Validation, 6};

inline bool reference(const Module& module, uint32_t row, std::string_view name) {
    return assembly_type_ref(module, row, name, "System.ComponentModel.DataAnnotations",
                             attribute_detail::assemblyAnnotations);
}

enum class Rule : uint32_t {
    Unknown, Context, Result, Validator, Rule, Base, Required, MinLength, MaxLength, Length,
    StringLength, Email, Url, Base64, Extensions, Range, DataType, Allowed, Denied
};

inline Rule rule(const Module& module, Type owner) {
    if (owner.kind != Kind::Attribute || (owner.token >> 24) != 1) return Rule::Unknown;
    const auto* info = attribute_detail::lookup(module, owner.token);
    if (!info || info->assembly != attribute_detail::assemblyAnnotations ||
        info->space != "System.ComponentModel.DataAnnotations") return Rule::Unknown;
    const auto name = info->name;
    if (name == "ValidationAttribute") return Rule::Base;
    if (name == "RequiredAttribute") return Rule::Required;
    if (name == "MinLengthAttribute") return Rule::MinLength;
    if (name == "MaxLengthAttribute") return Rule::MaxLength;
    if (name == "LengthAttribute") return Rule::Length;
    if (name == "StringLengthAttribute") return Rule::StringLength;
    if (name == "EmailAddressAttribute") return Rule::Email;
    if (name == "UrlAttribute") return Rule::Url;
    if (name == "Base64StringAttribute") return Rule::Base64;
    if (name == "FileExtensionsAttribute") return Rule::Extensions;
    if (name == "RangeAttribute") return Rule::Range;
    if (name == "DataTypeAttribute") return Rule::DataType;
    if (name == "AllowedValuesAttribute") return Rule::Allowed;
    if (name == "DeniedValuesAttribute") return Rule::Denied;
    return Rule::Unknown;
}

inline bool compatible(const Module& module, Type expected, Type actual) {
    if (expected == names && actual == Type{Kind::StringArray}) return true;
    if (rule(module, expected) == Rule::DataType) {
        const auto other = rule(module, actual);
        return other == Rule::Email || other == Rule::Url || other == Rule::Extensions;
    }
    return expected.kind == Kind::Attribute && actual.kind == Kind::Attribute &&
           rule(module, expected) == Rule::Base && rule(module, actual) != Rule::Unknown;
}

inline bool field(const Module& module, uint32_t token, Call& call) {
    const auto row = token & 0xffffff;
    const auto& t = module.tables;
    if (token >> 24 != 10 || !row || row > t.count(10) || t.string(t.get(10, row, 1)) != "Success")
        return false;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7) != 1 || !reference(module, parent >> 3, "ValidationResult")) return false;
    Shape shape(module, t.blob(t.get(10, row, 2)));
    uint32_t declared = 0;
    if (!shape.take({6, 18}) || !shape.type_ref(declared) || !shape.end() ||
        !reference(module, declared & 0xffffff, "ValidationResult")) return false;
    call = {{result, {}, false}, {}, token, Builtin::ValidationSuccess};
    return true;
}

enum class Op : uint32_t {
    Create, Instance, ObjectType, Display, SetDisplay, Member,
    SetMember, Service, Message, SetMessage, Names, Describe,
    ValidateObject, ValidateProperty, ValidateValue, IsValid, Format, GetResult,
    Validate, Resource, SetResource, ResourceType, SetResourceType, Extensions,
    SetExtensions, Minimum, Maximum, Operand, Convert, SetConvert,
    Parse, SetParse, ExcludeMin, SetExcludeMin, ExcludeMax, SetExcludeMax,
    NameAny, NameFirst, NameLast, NameFirstDefault, NameLastDefault,
    Items, ItemCount, ReadOnly, ItemGet, ItemSet, ItemAdd, ItemContains, ItemRemove, Clear,
    DataType, CustomDataType, DataTypeName, DisplayFormat, Values,
};

struct Member {
    Rule owner;
    std::string_view name;
    Op operation;
    char returns;
    std::string_view arguments;
};

inline constexpr Member members[] = {
    {Rule::DataType, ".ctor", Op::Create, 'V', "S"},
    {Rule::DataType, ".ctor", Op::Create, 'V', "Y"},
    {Rule::DataType, "get_DataType", Op::DataType, 'Y', ""},
    {Rule::DataType, "get_CustomDataType", Op::CustomDataType, 'S', ""},
    {Rule::DataType, "get_DisplayFormat", Op::DisplayFormat, 'H', ""},
    {Rule::DataType, "GetDataTypeName", Op::DataTypeName, 'S', ""},
    {Rule::Allowed, ".ctor", Op::Create, 'V', "X"},
    {Rule::Denied, ".ctor", Op::Create, 'V', "X"},
    {Rule::Allowed, "get_Values", Op::Values, 'X', ""},
    {Rule::Denied, "get_Values", Op::Values, 'X', ""},
    {Rule::Context, ".ctor", Op::Create, 'V', "O"},
    {Rule::Context, ".ctor", Op::Create, 'V', "OD"},
    {Rule::Context, ".ctor", Op::Create, 'V', "OPD"},
    {Rule::Context, ".ctor", Op::Create, 'V', "OSPD"},
    {Rule::Context, "get_ObjectInstance", Op::Instance, 'O', ""},
    {Rule::Context, "get_Items", Op::Items, 'D', ""},
    {Rule::Context, "get_ObjectType", Op::ObjectType, 'T', ""},
    {Rule::Context, "get_DisplayName", Op::Display, 'S', ""},
    {Rule::Context, "set_DisplayName", Op::SetDisplay, 'V', "S"},
    {Rule::Context, "get_MemberName", Op::Member, 'S', ""},
    {Rule::Context, "set_MemberName", Op::SetMember, 'V', "S"},
    {Rule::Context, "GetService", Op::Service, 'O', "T"},
    {Rule::Result, ".ctor", Op::Create, 'V', "S"},
    {Rule::Result, ".ctor", Op::Create, 'V', "SN"},
    {Rule::Result, "get_ErrorMessage", Op::Message, 'S', ""},
    {Rule::Result, "set_ErrorMessage", Op::SetMessage, 'V', "S"},
    {Rule::Result, "get_MemberNames", Op::Names, 'N', ""},
    {Rule::Result, "ToString", Op::Describe, 'S', ""},
    {Rule::Validator, "ValidateObject", Op::ValidateObject, 'V', "OC"},
    {Rule::Validator, "ValidateObject", Op::ValidateObject, 'V', "OCB"},
    {Rule::Validator, "TryValidateObject", Op::ValidateObject, 'B', "OCF"},
    {Rule::Validator, "TryValidateObject", Op::ValidateObject, 'B', "OCFB"},
    {Rule::Validator, "ValidateProperty", Op::ValidateProperty, 'V', "OC"},
    {Rule::Validator, "TryValidateProperty", Op::ValidateProperty, 'B', "OCF"},
    {Rule::Validator, "ValidateValue", Op::ValidateValue, 'V', "OCA"},
    {Rule::Validator, "TryValidateValue", Op::ValidateValue, 'B', "OCFA"},
    {Rule::Rule, "IsValid", Op::IsValid, 'B', "O"},
    {Rule::Rule, "FormatErrorMessage", Op::Format, 'S', "S"},
    {Rule::Base, "GetValidationResult", Op::GetResult, 'R', "OC"},
    {Rule::Base, "Validate", Op::Validate, 'V', "OS"},
    {Rule::Base, "Validate", Op::Validate, 'V', "OC"},
    {Rule::Base, "get_ErrorMessage", Op::Message, 'S', ""},
    {Rule::Base, "set_ErrorMessage", Op::SetMessage, 'V', "S"},
    {Rule::Base, "get_ErrorMessageResourceName", Op::Resource, 'S', ""},
    {Rule::Base, "set_ErrorMessageResourceName", Op::SetResource, 'V', "S"},
    {Rule::Base, "get_ErrorMessageResourceType", Op::ResourceType, 'T', ""},
    {Rule::Base, "set_ErrorMessageResourceType", Op::SetResourceType, 'V', "T"},
    {Rule::Extensions, ".ctor", Op::Create, 'V', ""},
    {Rule::Extensions, "get_Extensions", Op::Extensions, 'S', ""},
    {Rule::Extensions, "set_Extensions", Op::SetExtensions, 'V', "S"},
    {Rule::Range, ".ctor", Op::Create, 'V', "II"},
    {Rule::Range, ".ctor", Op::Create, 'V', "TSS"},
    {Rule::Range, "get_Minimum", Op::Minimum, 'O', ""},
    {Rule::Range, "get_Maximum", Op::Maximum, 'O', ""},
    {Rule::Range, "get_OperandType", Op::Operand, 'T', ""},
    {Rule::Range, "get_ConvertValueInInvariantCulture", Op::Convert, 'B', ""},
    {Rule::Range, "set_ConvertValueInInvariantCulture", Op::SetConvert, 'V', "B"},
    {Rule::Range, "get_ParseLimitsInInvariantCulture", Op::Parse, 'B', ""},
    {Rule::Range, "set_ParseLimitsInInvariantCulture", Op::SetParse, 'V', "B"},
    {Rule::Range, "get_MinimumIsExclusive", Op::ExcludeMin, 'B', ""},
    {Rule::Range, "set_MinimumIsExclusive", Op::SetExcludeMin, 'V', "B"},
    {Rule::Range, "get_MaximumIsExclusive", Op::ExcludeMax, 'B', ""},
    {Rule::Range, "set_MaximumIsExclusive", Op::SetExcludeMax, 'V', "B"},
};

inline bool read(Shape& shape, char code, Type& type) {
    type = {Kind::I32};
    uint32_t token = 0;
    switch (code) {
    case 'V': type = {}; return shape.take({1});
    case 'B': return shape.take({2});
    case 'I': return shape.take({8});
    case 'O': type = {Kind::Object}; return shape.take({28});
    case 'S': type = {Kind::String}; return shape.take({14});
    case 'Y':
        return shape.take({17}) && shape.type_ref(token) &&
               reference(shape.module(), token & 0xffffff, "DataType");
    case 'H':
        if (!shape.take({18}) || !shape.type_ref(token) ||
            !reference(shape.module(), token & 0xffffff, "DisplayFormatAttribute")) return false;
        type = {Kind::Attribute, token};
        return true;
    case 'X': type = {Kind::ObjectArray}; return shape.take({29, 28});
    case 'T': type = {Kind::RuntimeType}; return shape.take({18}) && shape.runtime("Type");
    case 'C': case 'R':
        type = code == 'C' ? context : result;
        return shape.take({18}) && shape.type_ref(token) &&
               reference(shape.module(), token & 0xffffff, code == 'C' ? "ValidationContext" : "ValidationResult");
    case 'P':
        type = provider;
        return shape.take({18}) && shape.type_ref(token) &&
            assembly_type_ref(shape.module(), token & 0xffffff, "IServiceProvider", "System",
                "System.ComponentModel, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0");
    case 'D':
        type = items;
        return shape.take({21, 18}) && shape.runtime("IDictionary`2", "System.Collections.Generic") &&
               shape.take({2, 28, 28});
    case 'N': case 'A': case 'F':
        if (!shape.take({21, 18}) ||
            !shape.runtime(code == 'F' ? "ICollection`1" : "IEnumerable`1", "System.Collections.Generic") ||
            !shape.take({1})) return false;
        if (code == 'N') { type = names; return shape.take({14}); }
        if (!shape.take({18}) || !shape.type_ref(token)) return false;
        type = code == 'A' ? Type{Kind::ValidationRules, token} : failures;
        return reference(shape.module(), token & 0xffffff,
                         code == 'A' ? "ValidationAttribute" : "ValidationResult");
    default: return false;
    }
}

// Enumerable.Count<string> already has a checked dynamic-member binding.
// Keep its call identity and admit the validation view at its argument site.
inline bool name_count(const Call& call) {
    const auto& sig = call.signature;
    return call.builtin == Builtin::Dynamic && !sig.instance && sig.result == Type{Kind::I32} &&
           sig.parameters.size() == 1 && sig.parameters[0] == dynamic_detail::member_names;
}

inline bool bind_names(const BindingRequest& request, Call& call) {
    if ((request.parent & 7) != 1 || !request.instantiated || request.method_arity != 1 ||
        request.method_argument_tag != 14 || request.int_comparer || request.forwarding_exception ||
        !assembly_type_ref(request.module, request.parent >> 3, "Enumerable", "System.Linq",
            "System.Linq, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0"))
        return false;
    auto shape = request.shape;
    if (!shape.take({16, 1, 1})) return false;
    Type returns{Kind::I32};
    Op op;
    if (request.name == "Any" && shape.take({2})) op = Op::NameAny;
    else {
        if (!shape.take({30, 0})) return false;
        returns = {Kind::String};
        if (request.name == "First") op = Op::NameFirst;
        else if (request.name == "Last") op = Op::NameLast;
        else if (request.name == "FirstOrDefault") op = Op::NameFirstDefault;
        else if (request.name == "LastOrDefault") op = Op::NameLastDefault;
        else return false;
    }
    if (!shape.take({21, 18}) || !shape.runtime("IEnumerable`1", "System.Collections.Generic") ||
        !shape.end({1, 30, 0})) return false;
    call = {{returns, {names}, false}, {}, request.token, Builtin::Validation, static_cast<uint32_t>(op)};
    return true;
}

inline bool bind_items(const BindingRequest& request, Call& call) {
    const auto& tables = request.module.tables;
    const auto row = request.parent >> 3;
    if (!row || row > tables.count(27)) return false;
    Shape owner(request.module, tables.blob(tables.get(27, row, 0)));
    if (!owner.take({21, 18})) return false;
    const auto method = [&](Op op, Type returns, std::initializer_list<Type> args) {
        call = {{returns, args, true}, items, request.token, Builtin::Validation, static_cast<uint32_t>(op)};
        return true;
    };
    constexpr Type object{Kind::Object}, integer{Kind::I32};
    const auto& shape = request.shape;
    const auto name = request.name;
    if (owner.runtime("IDictionary`2", "System.Collections.Generic") && owner.end({2, 28, 28})) {
        if (name == "get_Item" && shape.end({32, 1, 19, 1, 19, 0})) return method(Op::ItemGet, object, {object});
        if (name == "ContainsKey" && shape.end({32, 1, 2, 19, 0})) return method(Op::ItemContains, integer, {object});
        if (name == "Remove" && shape.end({32, 1, 2, 19, 0})) return method(Op::ItemRemove, integer, {object});
        if ((name == "set_Item" || name == "Add") && shape.end({32, 2, 1, 19, 0, 19, 1}))
            return method(name == "Add" ? Op::ItemAdd : Op::ItemSet, {}, {object, object});
    } else if (owner.runtime("ICollection`1", "System.Collections.Generic") && owner.take({1, 21, 17}) &&
               owner.runtime("KeyValuePair`2", "System.Collections.Generic") && owner.end({2, 28, 28})) {
        if (name == "get_Count" && shape.end({32, 0, 8})) return method(Op::ItemCount, integer, {});
        if (name == "get_IsReadOnly" && shape.end({32, 0, 2})) return method(Op::ReadOnly, integer, {});
        if (name == "Clear" && shape.end({32, 0, 1})) return method(Op::Clear, {}, {});
    }
    return false;
}

inline bool bind(const BindingRequest& request, Call& call) {
    if ((request.parent & 7) == 4 && !request.instantiated && !request.method_arity &&
        !request.int_comparer && !request.forwarding_exception) return bind_items(request, call);
    if ((request.parent & 7) != 1 || request.instantiated || request.method_arity ||
        request.int_comparer || request.forwarding_exception) return false;
    const auto row = request.parent >> 3;
    Type owner{Kind::Attribute, 0x01000000 | row};
    auto role = rule(request.module, owner);
    if (role == Rule::Unknown) {
        if (reference(request.module, row, "ValidationContext")) { role = Rule::Context; owner = context; }
        else if (reference(request.module, row, "ValidationResult")) { role = Rule::Result; owner = result; }
        else if (reference(request.module, row, "Validator")) { role = Rule::Validator; owner = {}; }
        else return false;
    }
    const bool instance = role != Rule::Validator;
    for (const auto& member : members) {
        if (member.owner != role && !(member.owner == Rule::Rule && role >= Rule::Base)) continue;
        if (request.name != member.name) continue;
        auto shape = request.shape;
        const auto count = static_cast<uint8_t>(member.arguments.size());
        if (!shape.take({static_cast<uint8_t>(instance ? 32 : 0), count})) continue;
        Signature signature{{}, {}, instance};
        if (!read(shape, member.returns, signature.result)) continue;
        for (const auto code : member.arguments) {
            Type arg{};
            if (!read(shape, code, arg)) break;
            signature.parameters.push_back(arg);
        }
        if (signature.parameters.size() != count || !shape.end()) continue;
        call = {std::move(signature), owner, request.token, Builtin::Validation,
                static_cast<uint32_t>(member.operation)};
        return true;
    }
    return false;
}

}  // namespace novaclr::vm::typed::annotations
#endif
