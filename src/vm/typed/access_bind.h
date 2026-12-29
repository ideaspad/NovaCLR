#ifndef NOVACLR_VM_TYPED_ACCESS_BIND_H
#define NOVACLR_VM_TYPED_ACCESS_BIND_H

#include "vm/typed/bind_extension.h"
#include <utility>

namespace novaclr::vm::typed::access_model {

inline constexpr std::string_view principal_space = "System.Security.Principal";
inline constexpr std::string_view access_space = "System.Security.AccessControl";
inline constexpr std::string_view principals =
    "System.Security.Principal.Windows, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view access =
    "System.Security.AccessControl, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view files =
    "System.IO.FileSystem.AccessControl, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view registry =
    "Microsoft.Win32.Registry, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view threading =
    "System.Threading.AccessControl, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";

enum class Role : uint32_t {
    None, Identity, Account, Sid, Collection, Authorization, Access, Audit,
    FileAccess, FileAudit, RegistryAccess, RegistryAudit, MutexAccess, MutexAudit,
    SemaphoreAccess, SemaphoreAudit, EventAccess, EventAudit,
    Entry, Known, Qualified, Common, Compound, Custom
};

struct Class {
    Role role;
    std::string_view name;
    std::string_view assembly;
    std::string_view rights = {};
};

inline constexpr Class classes[] = {
    {Role::Entry, "GenericAce", access},
    {Role::Known, "KnownAce", access},
    {Role::Qualified, "QualifiedAce", access},
    {Role::Common, "CommonAce", access},
    {Role::Compound, "CompoundAce", access},
    {Role::Custom, "CustomAce", access},
    {Role::Identity, "IdentityReference", principals},
    {Role::Account, "NTAccount", principals},
    {Role::Sid, "SecurityIdentifier", principals},
    {Role::Collection, "IdentityReferenceCollection", principals},
    {Role::Authorization, "AuthorizationRule", access},
    {Role::Access, "AccessRule", access},
    {Role::Audit, "AuditRule", access},
    {Role::FileAccess, "FileSystemAccessRule", files, "FileSystemRights"},
    {Role::FileAudit, "FileSystemAuditRule", files, "FileSystemRights"},
    {Role::RegistryAccess, "RegistryAccessRule", registry, "RegistryRights"},
    {Role::RegistryAudit, "RegistryAuditRule", registry, "RegistryRights"},
    {Role::MutexAccess, "MutexAccessRule", threading, "MutexRights"},
    {Role::MutexAudit, "MutexAuditRule", threading, "MutexRights"},
    {Role::SemaphoreAccess, "SemaphoreAccessRule", threading, "SemaphoreRights"},
    {Role::SemaphoreAudit, "SemaphoreAuditRule", threading, "SemaphoreRights"},
    {Role::EventAccess, "EventWaitHandleAccessRule", threading, "EventWaitHandleRights"},
    {Role::EventAudit, "EventWaitHandleAuditRule", threading, "EventWaitHandleRights"},
};

constexpr Type type(Role role) { return {Kind::RuleData, static_cast<uint32_t>(role)}; }
inline constexpr Type identity = type(Role::Identity);
inline bool target(Type value) { return value == type(Role::Account) || value == type(Role::Sid); }
inline bool identity_type(Type value) { return target(value) || value == identity; }

inline bool valid(Type value) {
    return value == Type{Kind::IdentityArray} || (value.kind == Kind::RuleData && value.token &&
           value.token <= type(Role::Custom).token);
}

inline bool entry_type(Type value) {
    return value.kind == Kind::RuleData && value.token >= type(Role::Entry).token && valid(value);
}

inline bool value_type(Type value) { return identity_type(value) || entry_type(value); }

inline Type common(Type a, Type b) {
    if (identity_type(a) && identity_type(b)) return identity;
    if (!entry_type(a) || !entry_type(b)) return {};
    if (a == type(Role::Entry) || b == type(Role::Entry) ||
        a == type(Role::Custom) || b == type(Role::Custom)) return type(Role::Entry);
    if (a == type(Role::Known) || b == type(Role::Known) ||
        a == type(Role::Compound) || b == type(Role::Compound)) return type(Role::Known);
    return type(Role::Qualified);
}

inline bool audit(Role role) {
    return role == Role::FileAudit || role == Role::RegistryAudit || role == Role::MutexAudit ||
           role == Role::SemaphoreAudit || role == Role::EventAudit;
}

inline bool base(Type expected, Type actual) {
    if (expected.kind != Kind::RuleData || actual.kind != Kind::RuleData) return false;
    if (expected == identity) return target(actual);
    const auto role = static_cast<Role>(actual.token);
    if (entry_type(actual)) return entry_type(expected) &&
        (expected == actual || common(expected, actual) == expected);
    if (expected == type(Role::Authorization)) return role >= Role::Access && valid(actual);
    return role >= Role::FileAccess && valid(actual) && expected == type(audit(role) ? Role::Audit : Role::Access);
}

inline const Class* identify(const Module& module, uint32_t row) {
    const auto& t = module.tables;
    if (!row || row > t.count(1)) return nullptr;
    const auto name = t.string(t.get(1, row, 1));
    for (const auto& item : classes) {
        const auto space = item.assembly == principals ? principal_space : access_space;
        if (item.name == name && assembly_type_ref(module, row, name, space, item.assembly)) return &item;
    }
    return nullptr;
}

inline Type local(const Module& module, uint32_t row) {
    const auto* item = identify(module, row);
    return item ? type(item->role) : Type{};
}

inline bool flag_type(const Module& module, uint32_t row) {
    for (const auto name : {"AccessControlType", "InheritanceFlags", "PropagationFlags", "AuditFlags",
                            "AceType", "AceFlags", "AceQualifier", "CompoundAceType"})
        if (assembly_type_ref(module, row, name, access_space, access)) return true;
    for (const auto& item : classes)
        if (!item.rights.empty() && assembly_type_ref(module, row, item.rights, access_space, item.assembly)) return true;
    return false;
}

inline bool field(const Module& module, uint32_t token, Call& result) {
    const auto row = token & 0xffffffu;
    const auto& t = module.tables;
    if (token >> 24 != 10 || !row || row > t.count(10)) return false;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7) != 1) return false;
    const auto name = t.string(t.get(10, row, 1));
    if (local(module, parent >> 3) == type(Role::Custom) && name == "MaxOpaqueLength" &&
        Shape(module, t.blob(t.get(10, row, 2))).end({6, 8})) {
        result = {{{Kind::I32}, {}, false}, {}, token, Builtin::SidLength, 65531};
        return true;
    }
    if (local(module, parent >> 3) != type(Role::Sid)) return false;
    if ((name != "MinBinaryLength" && name != "MaxBinaryLength") ||
        !Shape(module, t.blob(t.get(10, row, 2))).end({6, 8})) return false;
    result = {{{Kind::I32}, {}, false}, {}, token, Builtin::SidLength, name == "MinBinaryLength" ? 8u : 68u};
    return true;
}

enum class Op : uint32_t {
    Create, Same, Different, Value, Target, Hash, Compare, SameSid, Write, Size,
    Item, Set, Add, Remove, Contains, Copy, Clear, Subject, Inherited, Inheritance, Propagation, Mode, Rights,
    Clone, FromBytes, Flags, SetFlags, Tag, AceAudit, Mask, SetMask, Identifier, SetIdentifier, Qualifier,
    Callback, DataLength, Data, SetData, MaxData, CompoundType, SetCompoundType
};

struct Member {
    Role role;
    std::string_view name;
    Op op;
    char returns;
    std::string_view args;
};

inline constexpr Member members[] = {
    {Role::Entry, "op_Equality", Op::Same, 'B', "ee"},
    {Role::Entry, "op_Inequality", Op::Different, 'B', "ee"},
    {Role::Entry, "Copy", Op::Clone, 'e', ""},
    {Role::Entry, "CreateFromBinaryForm", Op::FromBytes, 'e', "YI"},
    {Role::Entry, "GetBinaryForm", Op::Write, 'V', "YI"},
    {Role::Entry, "get_AceFlags", Op::Flags, 'g', ""},
    {Role::Entry, "set_AceFlags", Op::SetFlags, 'V', "g"},
    {Role::Entry, "get_AceType", Op::Tag, 'a', ""},
    {Role::Entry, "get_IsInherited", Op::Inherited, 'B', ""},
    {Role::Entry, "get_AuditFlags", Op::AceAudit, 'F', ""},
    {Role::Entry, "get_InheritanceFlags", Op::Inheritance, 'H', ""},
    {Role::Entry, "get_PropagationFlags", Op::Propagation, 'P', ""},
    {Role::Entry, "get_BinaryLength", Op::Size, 'I', ""},
    {Role::Known, "get_AccessMask", Op::Mask, 'I', ""},
    {Role::Known, "set_AccessMask", Op::SetMask, 'V', "I"},
    {Role::Known, "get_SecurityIdentifier", Op::Identifier, 'k', ""},
    {Role::Known, "set_SecurityIdentifier", Op::SetIdentifier, 'V', "k"},
    {Role::Qualified, "get_AceQualifier", Op::Qualifier, 'q', ""},
    {Role::Qualified, "get_IsCallback", Op::Callback, 'B', ""},
    {Role::Qualified, "get_OpaqueLength", Op::DataLength, 'I', ""},
    {Role::Qualified, "GetOpaque", Op::Data, 'Y', ""},
    {Role::Qualified, "SetOpaque", Op::SetData, 'V', "Y"},
    {Role::Common, ".ctor", Op::Create, 'V', "gqIkBY"},
    {Role::Common, "MaxOpaqueLength", Op::MaxData, 'I', "B"},
    {Role::Common, "GetBinaryForm", Op::Write, 'V', "YI"},
    {Role::Common, "get_BinaryLength", Op::Size, 'I', ""},
    {Role::Compound, ".ctor", Op::Create, 'V', "gIzk"},
    {Role::Compound, "get_CompoundAceType", Op::CompoundType, 'z', ""},
    {Role::Compound, "set_CompoundAceType", Op::SetCompoundType, 'V', "z"},
    {Role::Compound, "GetBinaryForm", Op::Write, 'V', "YI"},
    {Role::Compound, "get_BinaryLength", Op::Size, 'I', ""},
    {Role::Custom, ".ctor", Op::Create, 'V', "agY"},
    {Role::Custom, "get_OpaqueLength", Op::DataLength, 'I', ""},
    {Role::Custom, "GetOpaque", Op::Data, 'Y', ""},
    {Role::Custom, "SetOpaque", Op::SetData, 'V', "Y"},
    {Role::Custom, "GetBinaryForm", Op::Write, 'V', "YI"},
    {Role::Custom, "get_BinaryLength", Op::Size, 'I', ""},
    {Role::Identity, "op_Equality", Op::Same, 'B', "OO"},
    {Role::Identity, "op_Inequality", Op::Different, 'B', "OO"},
    {Role::Identity, "get_Value", Op::Value, 'S', ""},
    {Role::Identity, "IsValidTargetType", Op::Target, 'B', "T"},
    {Role::Identity, "ToString", Op::Value, 'S', ""},
    {Role::Identity, "GetHashCode", Op::Hash, 'I', ""},
    {Role::Account, "op_Equality", Op::Same, 'B', "OO"},
    {Role::Account, "op_Inequality", Op::Different, 'B', "OO"},
    {Role::Account, "get_Value", Op::Value, 'S', ""},
    {Role::Account, "IsValidTargetType", Op::Target, 'B', "T"},
    {Role::Account, "ToString", Op::Value, 'S', ""},
    {Role::Account, "GetHashCode", Op::Hash, 'I', ""},
    {Role::Sid, "op_Equality", Op::Same, 'B', "OO"},
    {Role::Sid, "op_Inequality", Op::Different, 'B', "OO"},
    {Role::Sid, "get_Value", Op::Value, 'S', ""},
    {Role::Sid, "IsValidTargetType", Op::Target, 'B', "T"},
    {Role::Sid, "ToString", Op::Value, 'S', ""},
    {Role::Sid, "GetHashCode", Op::Hash, 'I', ""},
    {Role::Account, ".ctor", Op::Create, 'V', "S"},
    {Role::Account, ".ctor", Op::Create, 'V', "SS"},
    {Role::Sid, ".ctor", Op::Create, 'V', "S"},
    {Role::Sid, ".ctor", Op::Create, 'V', "YI"},
    {Role::Sid, "CompareTo", Op::Compare, 'I', "O"},
    {Role::Sid, "Equals", Op::SameSid, 'B', "O"},
    {Role::Sid, "GetBinaryForm", Op::Write, 'V', "YI"},
    {Role::Sid, "get_BinaryLength", Op::Size, 'I', ""},
    {Role::Collection, ".ctor", Op::Create, 'V', ""},
    {Role::Collection, ".ctor", Op::Create, 'V', "I"},
    {Role::Collection, "get_Count", Op::Size, 'I', ""},
    {Role::Collection, "get_Item", Op::Item, 'N', "I"},
    {Role::Collection, "set_Item", Op::Set, 'V', "IN"},
    {Role::Collection, "Add", Op::Add, 'V', "N"},
    {Role::Collection, "Remove", Op::Remove, 'B', "N"},
    {Role::Collection, "Contains", Op::Contains, 'B', "N"},
    {Role::Collection, "CopyTo", Op::Copy, 'V', "AI"},
    {Role::Collection, "Clear", Op::Clear, 'V', ""},
    {Role::Authorization, "get_IdentityReference", Op::Subject, 'N', ""},
    {Role::Authorization, "get_IsInherited", Op::Inherited, 'B', ""},
    {Role::Authorization, "get_InheritanceFlags", Op::Inheritance, 'H', ""},
    {Role::Authorization, "get_PropagationFlags", Op::Propagation, 'P', ""},
    {Role::Access, "get_AccessControlType", Op::Mode, 'L', ""},
    {Role::Audit, "get_AuditFlags", Op::Mode, 'F', ""},
    {Role::FileAccess, ".ctor", Op::Create, 'V', "SRL"},
    {Role::FileAccess, ".ctor", Op::Create, 'V', "SRHPL"},
    {Role::FileAccess, ".ctor", Op::Create, 'V', "NRL"},
    {Role::FileAccess, ".ctor", Op::Create, 'V', "NRHPL"},
    {Role::FileAccess, "get_FileSystemRights", Op::Rights, 'R', ""},
    {Role::FileAudit, ".ctor", Op::Create, 'V', "SRF"},
    {Role::FileAudit, ".ctor", Op::Create, 'V', "SRHPF"},
    {Role::FileAudit, ".ctor", Op::Create, 'V', "NRF"},
    {Role::FileAudit, ".ctor", Op::Create, 'V', "NRHPF"},
    {Role::FileAudit, "get_FileSystemRights", Op::Rights, 'R', ""},
    {Role::RegistryAccess, ".ctor", Op::Create, 'V', "SRL"},
    {Role::RegistryAccess, ".ctor", Op::Create, 'V', "SRHPL"},
    {Role::RegistryAccess, ".ctor", Op::Create, 'V', "NRL"},
    {Role::RegistryAccess, ".ctor", Op::Create, 'V', "NRHPL"},
    {Role::RegistryAccess, "get_RegistryRights", Op::Rights, 'R', ""},
    {Role::RegistryAudit, ".ctor", Op::Create, 'V', "SRHPF"},
    {Role::RegistryAudit, ".ctor", Op::Create, 'V', "NRHPF"},
    {Role::RegistryAudit, "get_RegistryRights", Op::Rights, 'R', ""},
    {Role::MutexAccess, ".ctor", Op::Create, 'V', "SRL"},
    {Role::MutexAccess, ".ctor", Op::Create, 'V', "NRL"},
    {Role::MutexAccess, "get_MutexRights", Op::Rights, 'R', ""},
    {Role::MutexAudit, ".ctor", Op::Create, 'V', "NRF"},
    {Role::MutexAudit, "get_MutexRights", Op::Rights, 'R', ""},
    {Role::SemaphoreAccess, ".ctor", Op::Create, 'V', "SRL"},
    {Role::SemaphoreAccess, ".ctor", Op::Create, 'V', "NRL"},
    {Role::SemaphoreAccess, "get_SemaphoreRights", Op::Rights, 'R', ""},
    {Role::SemaphoreAudit, ".ctor", Op::Create, 'V', "NRF"},
    {Role::SemaphoreAudit, "get_SemaphoreRights", Op::Rights, 'R', ""},
    {Role::EventAccess, ".ctor", Op::Create, 'V', "SRL"},
    {Role::EventAccess, ".ctor", Op::Create, 'V', "NRL"},
    {Role::EventAccess, "get_EventWaitHandleRights", Op::Rights, 'R', ""},
    {Role::EventAudit, ".ctor", Op::Create, 'V', "NRF"},
    {Role::EventAudit, "get_EventWaitHandleRights", Op::Rights, 'R', ""},
};

inline bool read(Shape& shape, const Class& owner, char code, Type& value) {
    value = {Kind::I32};
    uint32_t token = 0;
    std::string_view name;
    switch (code) {
    case 'V': value = {}; return shape.take({1});
    case 'B': return shape.take({2});
    case 'I': return shape.take({8});
    case 'Y': value = {Kind::ByteArray}; return shape.take({29, 5});
    case 'S': value = {Kind::String}; return shape.take({14});
    case 'T': value = {Kind::RuntimeType}; return shape.take({18}) && shape.runtime("Type");
    case 'e': case 'k':
        value = type(code == 'e' ? Role::Entry : Role::Sid);
        return shape.take({18}) && shape.type_ref(token) && local(shape.module(), token & 0xffffff) == value;
    case 'a': name = "AceType"; break;
    case 'g': name = "AceFlags"; break;
    case 'q': name = "AceQualifier"; break;
    case 'z': name = "CompoundAceType"; break;
    case 'O': case 'N': case 'A': {
        const auto content = code == 'O' ? type(owner.role) : identity;
        if (code == 'A' && !shape.take({29})) return false;
        value = code == 'A' ? Type{Kind::IdentityArray} : content;
        return shape.take({18}) && shape.type_ref(token) && local(shape.module(), token & 0xffffff) == content;
    }
    case 'H': name = "InheritanceFlags"; break;
    case 'P': name = "PropagationFlags"; break;
    case 'F': name = "AuditFlags"; break;
    case 'L': name = "AccessControlType"; break;
    case 'R': name = owner.rights; break;
    default: return false;
    }
    return !name.empty() && shape.take({17}) && shape.type_ref(token) &&
           assembly_type_ref(shape.module(), token & 0xffffff, name, access_space,
                             code == 'R' ? owner.assembly : access);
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
        const bool instance = member.op != Op::Same && member.op != Op::Different &&
                              member.op != Op::MaxData && member.op != Op::FromBytes;
        if (!shape.take({static_cast<uint8_t>(instance ? 32 : 0), count})) continue;
        Signature signature{{}, {}, instance};
        if (!read(shape, *owner, member.returns, signature.result)) continue;
        for (const auto code : member.args) {
            Type value{};
            if (!read(shape, *owner, code, value)) break;
            signature.parameters.push_back(value);
        }
        if (signature.parameters.size() != count || !shape.end()) continue;
        call = {std::move(signature), instance ? type(owner->role) : Type{}, request.token,
                Builtin::RuleData, static_cast<uint32_t>(member.op)};
        return true;
    }
    return false;
}

}  // namespace novaclr::vm::typed::access_model
#endif
