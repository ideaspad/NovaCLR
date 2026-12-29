#ifndef NOVACLR_VM_TYPED_LEGACY_MAP_H
#define NOVACLR_VM_TYPED_LEGACY_MAP_H

#include "vm/typed/bind_extension.h"

namespace novaclr::vm::typed {

constexpr uint32_t legacy_hash = 1;
constexpr uint32_t legacy_sorted = 2;
constexpr uint32_t legacy_hybrid = 3;
constexpr uint32_t legacy_linked = 4;
constexpr uint32_t legacy_ordered = 5;
constexpr uint32_t legacy_strings_map = 6;
constexpr uint32_t legacy_strings_list = 7;
constexpr uint32_t legacy_strings_cursor = 8;
constexpr uint32_t legacy_ordered_interface = 9;
constexpr uint32_t legacy_util = 10;

enum class LegacyMapOp : uint32_t {
    Construct, Clone, Sync, ReadOnly, Count, Capacity, Reserve, Trim, ReadFlag, FixedFlag, SyncFlag, Root,
    Add, Assign, Lookup, Remove, Contains, ContainsValue, Clear, Keys, Values, Cursor, Copy, Insert, RemoveAt,
    KeyAt, At, AssignAt, IndexKey, IndexValue, Key, Value, Entry, SetKey, SetValue, Deconstruct, HybridCase,
    AddRange, Next, Reset, Current, CreateInsensitive
};

inline Type legacy_map_type(const Module& module, uint32_t token) {
    if (token >> 24 != 1) return {};
    const auto row = token & 0xffffffu;
    if (!row || row > module.tables.count(1)) return {};
    constexpr auto ns = "System.Collections";
    if (runtime_type(module, row, "Hashtable", ns)) return {Kind::LegacyMap, legacy_hash};
    if (runtime_type(module, row, "DictionaryEntry", ns)) return {Kind::LegacyEntry};
    if (runtime_type(module, row, "IDictionaryEnumerator", ns)) return {Kind::LegacyMapCursor};
    if (assembly_type_ref(module, row, "SortedList", ns,
        "System.Collections.NonGeneric, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0"))
        return {Kind::LegacyMap, legacy_sorted};
    constexpr auto specialized =
        "System.Collections.Specialized, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    constexpr auto space = "System.Collections.Specialized";
    if (assembly_type_ref(module, row, "IOrderedDictionary", space, specialized)) return {Kind::LegacyMap, legacy_ordered_interface};
    if (assembly_type_ref(module, row, "CollectionsUtil", space,
        "System.Collections.NonGeneric, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0"))
        return {Kind::LegacyMap, legacy_util};
    if (assembly_type_ref(module, row, "StringDictionary", space, specialized)) return {Kind::LegacyMap, legacy_strings_map};
    if (assembly_type_ref(module, row, "StringCollection", space, specialized)) return {Kind::LegacyMap, legacy_strings_list};
    if (assembly_type_ref(module, row, "StringEnumerator", space, specialized)) return {Kind::LegacyMap, legacy_strings_cursor};
    if (assembly_type_ref(module, row, "HybridDictionary", space, specialized)) return {Kind::LegacyMap, legacy_hybrid};
    if (assembly_type_ref(module, row, "ListDictionary", space, specialized)) return {Kind::LegacyMap, legacy_linked};
    if (assembly_type_ref(module, row, "OrderedDictionary", space, specialized)) return {Kind::LegacyMap, legacy_ordered};
    return {};
}

inline bool bind_legacy_map(const BindingRequest& request, Call& result) {
    if (request.instantiated || request.method_arity || (request.parent & 7u) != 1) return false;
    constexpr auto ns = "System.Collections";
    auto owner = legacy_map_type(request.module, 0x01000000u | (request.parent >> 3));
    if (request.runtime_owner("IDictionary", ns)) owner = {Kind::ExceptionData};
    if (owner.kind == Kind::Void) return false;
    const char group = owner.kind == Kind::LegacyMapCursor ? 'C' : owner.kind == Kind::LegacyEntry ? 'E' :
        owner.kind == Kind::ExceptionData ? 'D' : "HSMLOXYZWU"[owner.token - 1];
    using Op = LegacyMapOp;
    struct Rule {
        std::string_view groups;
        std::string_view name;
        Op op;
        char result;
        std::string_view args;
    };
    constexpr Rule rules[] = {
        {"U", ".ctor", Op::Construct, 'V', ""},
        {"U", "CreateCaseInsensitiveHashtable", Op::CreateInsensitive, 'H', ""},
        {"U", "CreateCaseInsensitiveHashtable", Op::CreateInsensitive, 'H', "i"},
        {"U", "CreateCaseInsensitiveHashtable", Op::CreateInsensitive, 'H', "d"},
        {"U", "CreateCaseInsensitiveSortedList", Op::CreateInsensitive, 'T', ""},
        {"XY", ".ctor", Op::Construct, 'V', ""}, {"XY", "get_Count", Op::Count, 'i', ""},
        {"XY", "get_IsSynchronized", Op::SyncFlag, 'b', ""}, {"XY", "get_SyncRoot", Op::Root, 'o', ""},
        {"XY", "Clear", Op::Clear, 'V', ""}, {"XY", "Remove", Op::Remove, 'V', "s"},
        {"X", "Add", Op::Add, 'V', "ss"}, {"X", "get_Item", Op::Lookup, 's', "s"},
        {"X", "set_Item", Op::Assign, 'V', "ss"}, {"X", "ContainsKey", Op::Contains, 'b', "s"},
        {"X", "ContainsValue", Op::ContainsValue, 'b', "s"}, {"X", "CopyTo", Op::Copy, 'V', "Ai"},
        {"X", "get_Keys", Op::Keys, 'a', ""}, {"X", "get_Values", Op::Values, 'a', ""},
        {"X", "GetEnumerator", Op::Cursor, 'I', ""},
        {"Y", "get_IsReadOnly", Op::ReadFlag, 'b', ""}, {"Y", "Add", Op::Add, 'i', "s"},
        {"Y", "AddRange", Op::AddRange, 'V', "S"}, {"Y", "Contains", Op::Contains, 'b', "s"},
        {"Y", "CopyTo", Op::Copy, 'V', "Si"}, {"Y", "IndexOf", Op::IndexValue, 'i', "s"},
        {"Y", "Insert", Op::Insert, 'V', "is"}, {"Y", "RemoveAt", Op::RemoveAt, 'V', "i"},
        {"Y", "get_Item", Op::At, 's', "i"}, {"Y", "set_Item", Op::AssignAt, 'V', "is"},
        {"Y", "GetEnumerator", Op::Cursor, 'z', ""}, {"Z", "get_Current", Op::Current, 's', ""},
        {"Z", "MoveNext", Op::Next, 'b', ""}, {"Z", "Reset", Op::Reset, 'V', ""},
        {"HSMLO", ".ctor", Op::Construct, 'V', ""}, {"HSMO", ".ctor", Op::Construct, 'V', "i"},
        {"HS", ".ctor", Op::Construct, 'V', "d"}, {"SL", ".ctor", Op::Construct, 'V', "c"},
        {"S", ".ctor", Op::Construct, 'V', "ci"}, {"S", ".ctor", Op::Construct, 'V', "dc"},
        {"M", ".ctor", Op::HybridCase, 'V', "b"}, {"M", ".ctor", Op::HybridCase, 'V', "ib"},
        {"HO", ".ctor", Op::Construct, 'V', "q"}, {"HO", ".ctor", Op::Construct, 'V', "iq"},
        {"H", ".ctor", Op::Construct, 'V', "dq"}, {"H", ".ctor", Op::Construct, 'V', "if"},
        {"H", ".ctor", Op::Construct, 'V', "df"}, {"H", ".ctor", Op::Construct, 'V', "ifq"},
        {"H", ".ctor", Op::Construct, 'V', "dfq"},
        {"H", ".ctor", Op::Construct, 'V', "hc"}, {"H", ".ctor", Op::Construct, 'V', "ihc"},
        {"H", ".ctor", Op::Construct, 'V', "dhc"}, {"H", ".ctor", Op::Construct, 'V', "ifhc"},
        {"H", ".ctor", Op::Construct, 'V', "dfhc"},
        {"HS", "Clone", Op::Clone, 'o', ""}, {"HS", "Synchronized", Op::Sync, 't', "t"},
        {"O", "AsReadOnly", Op::ReadOnly, 't', ""}, {"HSMLO", "get_Count", Op::Count, 'i', ""},
        {"HSMLOD", "get_IsReadOnly", Op::ReadFlag, 'b', ""}, {"HSMLD", "get_IsFixedSize", Op::FixedFlag, 'b', ""},
        {"HSML", "get_IsSynchronized", Op::SyncFlag, 'b', ""}, {"HSML", "get_SyncRoot", Op::Root, 'o', ""},
        {"HSMLO", "Add", Op::Add, 'V', "oo"}, {"HSMLO", "Remove", Op::Remove, 'V', "o"},
        {"HSMLO", "get_Item", Op::Lookup, 'o', "o"}, {"HSMLO", "set_Item", Op::Assign, 'V', "oo"},
        {"HSMLO", "Clear", Op::Clear, 'V', ""}, {"HSMLO", "Contains", Op::Contains, 'b', "o"},
        {"HS", "ContainsKey", Op::Contains, 'b', "o"}, {"HS", "ContainsValue", Op::ContainsValue, 'b', "o"},
        {"HSMLOD", "get_Keys", Op::Keys, 'a', ""}, {"HSMLOD", "get_Values", Op::Values, 'a', ""},
        {"HSMLODW", "GetEnumerator", Op::Cursor, 'r', ""}, {"HSMLO", "CopyTo", Op::Copy, 'V', "Ai"},
        {"OW", "Insert", Op::Insert, 'V', "ioo"}, {"SOW", "RemoveAt", Op::RemoveAt, 'V', "i"},
        {"OW", "get_Item", Op::At, 'o', "i"}, {"OW", "set_Item", Op::AssignAt, 'V', "io"},
        {"S", "get_Capacity", Op::Capacity, 'i', ""}, {"S", "set_Capacity", Op::Reserve, 'V', "i"},
        {"S", "TrimToSize", Op::Trim, 'V', ""}, {"S", "GetByIndex", Op::At, 'o', "i"},
        {"S", "SetByIndex", Op::AssignAt, 'V', "io"}, {"S", "GetKey", Op::KeyAt, 'o', "i"},
        {"S", "IndexOfKey", Op::IndexKey, 'i', "o"}, {"S", "IndexOfValue", Op::IndexValue, 'i', "o"},
        {"S", "GetKeyList", Op::Keys, 'l', ""}, {"S", "GetValueList", Op::Values, 'l', ""},
        {"CE", "get_Key", Op::Key, 'o', ""}, {"CE", "get_Value", Op::Value, 'o', ""},
        {"C", "get_Entry", Op::Entry, 'e', ""}, {"E", ".ctor", Op::Construct, 'V', "oo"},
        {"E", "set_Key", Op::SetKey, 'V', "o"}, {"E", "set_Value", Op::SetValue, 'V', "o"},
        {"E", "Deconstruct", Op::Deconstruct, 'V', "&&"}
    };
    const auto part = [&](Shape& s, char tag, Type& type) {
        uint32_t token = 0;
        switch (tag) {
        case 'V': type = {}; return s.take({1});
        case 'i': type = {Kind::I32}; return s.take({8});
        case 'b': type = {Kind::I32}; return s.take({2});
        case 'f': type = {Kind::F32}; return s.take({12});
        case 'o': type = {Kind::Object}; return s.take({0x1c});
        case 's': type = {Kind::String}; return s.take({14});
        case 'H': case 'T':
            type = {Kind::LegacyMap, tag == 'H' ? legacy_hash : legacy_sorted};
            return s.take({0x12}) && s.type_ref(token) && legacy_map_type(request.module, token) == type;
        case 'S': type = {Kind::StringArray}; return s.take({0x1d, 14});
        case 'I': type = {Kind::ArrayEnumerator}; return s.take({0x12}) && s.runtime("IEnumerator", ns);
        case 'z':
            type = {Kind::LegacyMap, legacy_strings_cursor};
            return s.take({0x12}) && s.type_ref(token) && legacy_map_type(request.module, token) == type;
        case '&':
            type = {Kind::ReferenceAddress, static_cast<uint32_t>(Kind::Object)};
            return s.take({0x10, 0x1c});
        case 'A': type = {Kind::ObjectArray}; return s.take({0x12}) && s.runtime("Array");
        case 'a': type = {Kind::LegacyCollection}; return s.take({0x12}) && s.runtime("ICollection", ns);
        case 'l': type = {Kind::LegacyView}; return s.take({0x12}) && s.runtime("IList", ns);
        case 'd': type = {Kind::ExceptionData}; return s.take({0x12}) && s.runtime("IDictionary", ns);
        case 'c': type = {Kind::Null}; return s.take({0x12}) && s.runtime("IComparer", ns);
        case 'q': type = {Kind::Null}; return s.take({0x12}) && s.runtime("IEqualityComparer", ns);
        case 'h': type = {Kind::Null}; return s.take({0x12}) && s.runtime("IHashCodeProvider", ns);
        case 'r': type = {Kind::LegacyMapCursor}; return s.take({0x12}) && s.runtime("IDictionaryEnumerator", ns);
        case 'e': type = {Kind::LegacyEntry}; return s.take({0x11}) && s.runtime("DictionaryEntry", ns);
        case 't':
            type = owner;
            return s.take({0x12}) && s.type_ref(token) && legacy_map_type(request.module, token) == owner;
        default: return false;
        }
    };
    for (const auto& rule : rules) {
        if (rule.name != request.name || rule.groups.find(group) == std::string_view::npos) continue;
        auto s = request.shape;
        Signature sig{{}, {}, rule.op != Op::Sync && rule.op != Op::CreateInsensitive};
        if (!s.take({static_cast<uint8_t>(sig.instance ? 0x20 : 0), static_cast<uint8_t>(rule.args.size())}) ||
            !part(s, rule.result, sig.result)) continue;
        for (const auto c : rule.args) {
            Type type;
            if (!part(s, c, type)) break;
            sig.parameters.push_back(type);
        }
        if (sig.parameters.size() != rule.args.size() || !s.end()) continue;
        result = {std::move(sig), owner, request.token, Builtin::LegacyMap, static_cast<uint32_t>(rule.op)};
        return true;
    }
    return false;
}

}  // namespace novaclr::vm::typed
#endif
