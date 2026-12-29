#ifndef NOVACLR_VM_TYPED_CERTIFICATE_BIND_H
#define NOVACLR_VM_TYPED_CERTIFICATE_BIND_H

#include "vm/typed/bind_extension.h"
#include <utility>

namespace novaclr::vm::typed::cert_data {

inline constexpr std::string_view identity =
    "System.Security.Cryptography, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view general = "System.Security.Cryptography";
inline constexpr std::string_view certificates = "System.Security.Cryptography.X509Certificates";

enum class Role : uint32_t {
    None, Id, Data, Name, Builder, Extension, Basic, Usage, Enhanced,
    Subject, Ids, Items, Extensions, IdIter, DataIter, ExtIter
};

struct Class {
    Role role;
    char code;
    std::string_view name;
    std::string_view space;
};

inline constexpr Class classes[] = {
    {Role::Id, 'O', "Oid", general},
    {Role::Data, 'D', "AsnEncodedData", general},
    {Role::Name, 'N', "X500DistinguishedName", certificates},
    {Role::Builder, 'R', "X500DistinguishedNameBuilder", certificates},
    {Role::Extension, 'X', "X509Extension", certificates},
    {Role::Basic, 'C', "X509BasicConstraintsExtension", certificates},
    {Role::Usage, 'K', "X509KeyUsageExtension", certificates},
    {Role::Enhanced, 'E', "X509EnhancedKeyUsageExtension", certificates},
    {Role::Subject, 'H', "X509SubjectKeyIdentifierExtension", certificates},
    {Role::Ids, 'L', "OidCollection", general},
    {Role::Items, 'M', "AsnEncodedDataCollection", general},
    {Role::Extensions, 'P', "X509ExtensionCollection", certificates},
    {Role::IdIter, 'Q', "OidEnumerator", general},
    {Role::DataIter, 'J', "AsnEncodedDataEnumerator", general},
    {Role::ExtIter, 'Z', "X509ExtensionEnumerator", certificates},
};

inline Type type(Role role) { return {Kind::CertificateData, static_cast<uint32_t>(role)}; }
inline bool can_array(Type value) {
    return value == type(Role::Id) || value == type(Role::Data) || value == type(Role::Extension);
}

inline bool valid(Type value) {
    if (value.kind == Kind::CertificateArray) return can_array({Kind::CertificateData, value.token});
    return value.kind == Kind::CertificateData && value.token && value.token <= type(Role::ExtIter).token;
}

inline bool extension(Role role) { return role >= Role::Extension && role <= Role::Subject; }
inline bool base(Type expected, Type actual) {
    if (actual.kind != Kind::CertificateData) return false;
    const auto role = static_cast<Role>(actual.token);
    return (expected == type(Role::Data) && (role == Role::Name || extension(role))) ||
           (expected == type(Role::Extension) && extension(role));
}

inline const Class* identify(const Module& module, uint32_t row) {
    if (!row || row > module.tables.count(1)) return nullptr;
    const auto name = module.tables.string(module.tables.get(1, row, 1));
    for (const auto& item : classes)
        if (item.name == name && assembly_type_ref(module, row, item.name, item.space, identity)) return &item;
    return nullptr;
}

inline Type local(const Module& module, uint32_t row) {
    const auto* item = identify(module, row);
    return item ? type(item->role) : Type{};
}

inline bool flag_type(const Module& module, uint32_t row) {
    return assembly_type_ref(module, row, "OidGroup", general, identity) ||
           assembly_type_ref(module, row, "X500DistinguishedNameFlags", certificates, identity) ||
           assembly_type_ref(module, row, "X509KeyUsageFlags", certificates, identity);
}

enum class Op : uint32_t {
    Create, FromName, FromValue, Friendly, SetFriendly, Value, SetValue,
    Copy, Format, GetId, SetId, GetRaw, SetRaw, Decode, GetName, Common,
    Country, Domain, Email, Locality, Organization, Unit, State, Build, Critical,
    SetCritical, EndEntity, Authority, HasPath, Path, Usages, EnhancedUsages,
    SubjectId, Add, CopyTo, Enumerate, Count, Synchronized, Item, Lookup,
    Move, Reset, Current, Remove
};

struct Spec {
    Role role;
    std::string_view name;
    Op op;
    char returns;
    std::string_view args;
};

inline constexpr Spec members[] = {
    {Role::Id, ".ctor", Op::Create, 'V', ""},
    {Role::Id, ".ctor", Op::Create, 'V', "S"},
    {Role::Id, ".ctor", Op::Create, 'V', "O"},
    {Role::Id, ".ctor", Op::Create, 'V', "SS"},
    {Role::Id, "FromFriendlyName", Op::FromName, 'O', "SG"},
    {Role::Id, "FromOidValue", Op::FromValue, 'O', "SG"},
    {Role::Id, "get_FriendlyName", Op::Friendly, 'S', ""},
    {Role::Id, "set_FriendlyName", Op::SetFriendly, 'V', "S"},
    {Role::Id, "get_Value", Op::Value, 'S', ""},
    {Role::Id, "set_Value", Op::SetValue, 'V', "S"},
    {Role::Data, ".ctor", Op::Create, 'V', "Y"},
    {Role::Data, ".ctor", Op::Create, 'V', "W"},
    {Role::Data, ".ctor", Op::Create, 'V', "D"},
    {Role::Data, ".ctor", Op::Create, 'V', "SY"},
    {Role::Data, ".ctor", Op::Create, 'V', "SW"},
    {Role::Data, ".ctor", Op::Create, 'V', "OY"},
    {Role::Data, ".ctor", Op::Create, 'V', "OW"},
    {Role::Data, "CopyFrom", Op::Copy, 'V', "D"},
    {Role::Data, "Format", Op::Format, 'S', "B"},
    {Role::Data, "get_Oid", Op::GetId, 'O', ""},
    {Role::Data, "set_Oid", Op::SetId, 'V', "O"},
    {Role::Data, "get_RawData", Op::GetRaw, 'Y', ""},
    {Role::Data, "set_RawData", Op::SetRaw, 'V', "Y"},
    {Role::Name, ".ctor", Op::Create, 'V', "Y"},
    {Role::Name, ".ctor", Op::Create, 'V', "W"},
    {Role::Name, ".ctor", Op::Create, 'V', "S"},
    {Role::Name, ".ctor", Op::Create, 'V', "SF"},
    {Role::Name, ".ctor", Op::Create, 'V', "D"},
    {Role::Name, ".ctor", Op::Create, 'V', "N"},
    {Role::Name, "Decode", Op::Decode, 'S', "F"},
    {Role::Name, "Format", Op::Format, 'S', "B"},
    {Role::Name, "get_Name", Op::GetName, 'S', ""},
    {Role::Builder, ".ctor", Op::Create, 'V', ""},
    {Role::Builder, "AddCommonName", Op::Common, 'V', "S"},
    {Role::Builder, "AddCountryOrRegion", Op::Country, 'V', "S"},
    {Role::Builder, "AddDomainComponent", Op::Domain, 'V', "S"},
    {Role::Builder, "AddEmailAddress", Op::Email, 'V', "S"},
    {Role::Builder, "AddLocalityName", Op::Locality, 'V', "S"},
    {Role::Builder, "AddOrganizationName", Op::Organization, 'V', "S"},
    {Role::Builder, "AddOrganizationalUnitName", Op::Unit, 'V', "S"},
    {Role::Builder, "AddStateOrProvinceName", Op::State, 'V', "S"},
    {Role::Builder, "Build", Op::Build, 'N', ""},
    {Role::Extension, ".ctor", Op::Create, 'V', "DB"},
    {Role::Extension, ".ctor", Op::Create, 'V', "SYB"},
    {Role::Extension, ".ctor", Op::Create, 'V', "SWB"},
    {Role::Extension, ".ctor", Op::Create, 'V', "OYB"},
    {Role::Extension, ".ctor", Op::Create, 'V', "OWB"},
    {Role::Extension, "CopyFrom", Op::Copy, 'V', "D"},
    {Role::Extension, "get_Critical", Op::Critical, 'B', ""},
    {Role::Extension, "set_Critical", Op::SetCritical, 'V', "B"},
    {Role::Basic, ".ctor", Op::Create, 'V', ""},
    {Role::Basic, ".ctor", Op::Create, 'V', "DB"},
    {Role::Basic, ".ctor", Op::Create, 'V', "BBIB"},
    {Role::Basic, "CopyFrom", Op::Copy, 'V', "D"},
    {Role::Basic, "CreateForEndEntity", Op::EndEntity, 'C', "B"},
    {Role::Basic, "get_CertificateAuthority", Op::Authority, 'B', ""},
    {Role::Basic, "get_HasPathLengthConstraint", Op::HasPath, 'B', ""},
    {Role::Basic, "get_PathLengthConstraint", Op::Path, 'I', ""},
    {Role::Usage, ".ctor", Op::Create, 'V', ""},
    {Role::Usage, ".ctor", Op::Create, 'V', "DB"},
    {Role::Usage, ".ctor", Op::Create, 'V', "UB"},
    {Role::Usage, "CopyFrom", Op::Copy, 'V', "D"},
    {Role::Usage, "get_KeyUsages", Op::Usages, 'U', ""},
    {Role::Enhanced, ".ctor", Op::Create, 'V', ""},
    {Role::Enhanced, ".ctor", Op::Create, 'V', "DB"},
    {Role::Enhanced, ".ctor", Op::Create, 'V', "LB"},
    {Role::Enhanced, "CopyFrom", Op::Copy, 'V', "D"},
    {Role::Enhanced, "get_EnhancedKeyUsages", Op::EnhancedUsages, 'L', ""},
    {Role::Subject, ".ctor", Op::Create, 'V', ""},
    {Role::Subject, ".ctor", Op::Create, 'V', "DB"},
    {Role::Subject, ".ctor", Op::Create, 'V', "YB"},
    {Role::Subject, ".ctor", Op::Create, 'V', "WB"},
    {Role::Subject, ".ctor", Op::Create, 'V', "SB"},
    {Role::Subject, "CopyFrom", Op::Copy, 'V', "D"},
    {Role::Subject, "get_SubjectKeyIdentifier", Op::SubjectId, 'S', ""},
    {Role::Ids, ".ctor", Op::Create, 'V', ""},
    {Role::Ids, "Add", Op::Add, 'I', "O"},
    {Role::Ids, "CopyTo", Op::CopyTo, 'V', "oI"},
    {Role::Ids, "GetEnumerator", Op::Enumerate, 'Q', ""},
    {Role::Ids, "get_Count", Op::Count, 'I', ""},
    {Role::Ids, "get_IsSynchronized", Op::Synchronized, 'B', ""},
    {Role::Ids, "get_Item", Op::Item, 'O', "I"},
    {Role::Ids, "get_Item", Op::Lookup, 'O', "S"},
    {Role::IdIter, "MoveNext", Op::Move, 'B', ""},
    {Role::IdIter, "Reset", Op::Reset, 'V', ""},
    {Role::IdIter, "get_Current", Op::Current, 'O', ""},
    {Role::Items, ".ctor", Op::Create, 'V', ""},
    {Role::Items, ".ctor", Op::Create, 'V', "D"},
    {Role::Items, "Add", Op::Add, 'I', "D"},
    {Role::Items, "CopyTo", Op::CopyTo, 'V', "dI"},
    {Role::Items, "GetEnumerator", Op::Enumerate, 'J', ""},
    {Role::Items, "get_Count", Op::Count, 'I', ""},
    {Role::Items, "get_IsSynchronized", Op::Synchronized, 'B', ""},
    {Role::Items, "get_Item", Op::Item, 'D', "I"},
    {Role::Items, "Remove", Op::Remove, 'V', "D"},
    {Role::DataIter, "MoveNext", Op::Move, 'B', ""},
    {Role::DataIter, "Reset", Op::Reset, 'V', ""},
    {Role::DataIter, "get_Current", Op::Current, 'D', ""},
    {Role::Extensions, ".ctor", Op::Create, 'V', ""},
    {Role::Extensions, "Add", Op::Add, 'I', "X"},
    {Role::Extensions, "CopyTo", Op::CopyTo, 'V', "xI"},
    {Role::Extensions, "GetEnumerator", Op::Enumerate, 'Z', ""},
    {Role::Extensions, "get_Count", Op::Count, 'I', ""},
    {Role::Extensions, "get_IsSynchronized", Op::Synchronized, 'B', ""},
    {Role::Extensions, "get_Item", Op::Item, 'X', "I"},
    {Role::Extensions, "get_Item", Op::Lookup, 'X', "S"},
    {Role::ExtIter, "MoveNext", Op::Move, 'B', ""},
    {Role::ExtIter, "Reset", Op::Reset, 'V', ""},
    {Role::ExtIter, "get_Current", Op::Current, 'X', ""},
};

inline bool read(Shape& shape, char code, Type& value) {
    value = {Kind::I32};
    uint32_t token = 0;
    switch (code) {
    case 'V': value = {}; return shape.take({1});
    case 'B': return shape.take({2});
    case 'I': return shape.take({8});
    case 'Y': value = {Kind::ByteArray}; return shape.take({29, 5});
    case 'W':
        value = {Kind::ReadOnlyByteSpan};
        return shape.take({0x15, 0x11}) && shape.runtime("ReadOnlySpan`1") && shape.take({1, 5});
    case 'S': value = {Kind::String}; return shape.take({14});
    case 'G': case 'F': case 'U':
        return shape.take({17}) && shape.type_ref(token) &&
               assembly_type_ref(shape.module(), token & 0xffffff,
                   code == 'G' ? "OidGroup" : code == 'F' ? "X500DistinguishedNameFlags" : "X509KeyUsageFlags",
                   code == 'G' ? general : certificates, identity);
    default: break;
    }
    const bool array = code >= 'a' && code <= 'z';
    if (array && !shape.take({29})) return false;
    if (!shape.take({18}) || !shape.type_ref(token)) return false;
    const auto* item = identify(shape.module(), token & 0xffffff);
    if (!item || item->code != (array ? code - 'a' + 'A' : code)) return false;
    value = type(item->role);
    if (array) value.kind = Kind::CertificateArray;
    return valid(value);
}

inline bool bind(const BindingRequest& request, Call& call) {
    if ((request.parent & 7) != 1 || request.instantiated || request.method_arity ||
        request.int_comparer || request.forwarding_exception) return false;
    const auto* owner = identify(request.module, request.parent >> 3);
    if (!owner) return false;
    for (const auto& member : members) {
        if (member.name != request.name || owner->role != member.role) continue;
        auto shape = request.shape;
        const auto count = static_cast<uint8_t>(member.args.size());
        const bool instance = member.op != Op::FromName && member.op != Op::FromValue && member.op != Op::EndEntity;
        if (!shape.take({static_cast<uint8_t>(instance ? 32 : 0), count})) continue;
        Signature signature{{}, {}, instance};
        if (!read(shape, member.returns, signature.result)) continue;
        for (const auto code : member.args) {
            Type value{};
            if (!read(shape, code, value)) break;
            signature.parameters.push_back(value);
        }
        if (signature.parameters.size() != count || !shape.end()) continue;
        call = {std::move(signature), instance ? type(owner->role) : Type{}, request.token,
                Builtin::CertificateData, static_cast<uint32_t>(member.op)};
        return true;
    }
    return false;
}

}  // namespace novaclr::vm::typed::cert_data
#endif
