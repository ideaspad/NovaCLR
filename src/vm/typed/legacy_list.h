#ifndef NOVACLR_VM_TYPED_LEGACY_LIST_H
#define NOVACLR_VM_TYPED_LEGACY_LIST_H

#include "vm/typed/bind_extension.h"

namespace novaclr::vm::typed {

enum class LegacyOp : uint32_t {
    Construct, Adapter, Fixed, ReadOnly, Synchronized, Repeat, Count, Capacity, Reserve, Trim,
    FixedFlag, ReadOnlyFlag, SyncFlag, Root, Add, AddRange, Insert, InsertRange, SetRange, Range,
    Item, Assign, Contains, IndexOf, LastIndexOf, BinarySearch, Sort, Reverse, Remove, RemoveAt,
    RemoveRange, Clear, Clone, CopyTo, ToArray, Enumerate
};

inline bool bind_legacy_list(const BindingRequest& request, Call& result) {
    if (request.instantiated || request.method_arity) return false;
    constexpr auto ns = "System.Collections";
    const bool list = request.runtime_owner("ArrayList", ns);
    const bool view = request.runtime_owner("IList", ns);
    const bool collection = request.runtime_owner("ICollection", ns);
    if (request.runtime_owner("IEnumerable", ns) && request.name == "GetEnumerator") {
        auto shape = request.shape;
        if (!shape.take({0x20, 0, 0x12}) || !shape.runtime("IEnumerator", ns) || !shape.end()) return false;
        result = {{{Kind::ArrayEnumerator}, {}, true}, {Kind::LegacyCollection}, request.token,
                  Builtin::LegacyList, static_cast<uint32_t>(LegacyOp::Enumerate)};
        return true;
    }
    if (!list && !view && !collection) return false;
    // ICollection.Count already dispatches Exception.Data via DataCount.
    if (collection && request.name == "get_Count") return false;
    using L = LegacyOp;
    struct Entry {
        std::string_view name;
        L op;
        char returned;
        std::string_view args;
        char owner = 'A';
    };
    // A: ArrayList only, I: also declared on IList, C: also declared on
    // ICollection. Each reference must match the exact facade and shape.
    constexpr Entry entries[] = {
        {".ctor", L::Construct, 'V', ""}, {".ctor", L::Construct, 'V', "I"},
        {".ctor", L::Construct, 'V', "C"},
        {"Adapter", L::Adapter, 'L', "W"}, {"FixedSize", L::Fixed, 'L', "L"},
        {"FixedSize", L::Fixed, 'W', "W"}, {"ReadOnly", L::ReadOnly, 'L', "L"},
        {"ReadOnly", L::ReadOnly, 'W', "W"}, {"Synchronized", L::Synchronized, 'L', "L"},
        {"Synchronized", L::Synchronized, 'W', "W"}, {"Repeat", L::Repeat, 'L', "OI"},
        {"get_Count", L::Count, 'I', "", 'C'}, {"get_Capacity", L::Capacity, 'I', ""},
        {"set_Capacity", L::Reserve, 'V', "I"}, {"TrimToSize", L::Trim, 'V', ""},
        {"get_IsFixedSize", L::FixedFlag, 'B', "", 'I'}, {"get_IsReadOnly", L::ReadOnlyFlag, 'B', "", 'I'},
        {"get_IsSynchronized", L::SyncFlag, 'B', "", 'C'}, {"get_SyncRoot", L::Root, 'O', "", 'C'},
        {"get_Item", L::Item, 'O', "I", 'I'}, {"set_Item", L::Assign, 'V', "IO", 'I'},
        {"Add", L::Add, 'I', "O", 'I'}, {"AddRange", L::AddRange, 'V', "C"},
        {"Insert", L::Insert, 'V', "IO", 'I'}, {"InsertRange", L::InsertRange, 'V', "IC"},
        {"SetRange", L::SetRange, 'V', "IC"}, {"GetRange", L::Range, 'L', "II"},
        {"Contains", L::Contains, 'B', "O", 'I'}, {"IndexOf", L::IndexOf, 'I', "O", 'I'},
        {"IndexOf", L::IndexOf, 'I', "OI"}, {"IndexOf", L::IndexOf, 'I', "OII"},
        {"LastIndexOf", L::LastIndexOf, 'I', "O"}, {"LastIndexOf", L::LastIndexOf, 'I', "OI"},
        {"LastIndexOf", L::LastIndexOf, 'I', "OII"},
        {"Remove", L::Remove, 'V', "O", 'I'}, {"RemoveAt", L::RemoveAt, 'V', "I", 'I'},
        {"RemoveRange", L::RemoveRange, 'V', "II"}, {"Clear", L::Clear, 'V', "", 'I'},
        {"BinarySearch", L::BinarySearch, 'I', "O"}, {"BinarySearch", L::BinarySearch, 'I', "OD"},
        {"BinarySearch", L::BinarySearch, 'I', "IIOD"}, {"Sort", L::Sort, 'V', ""},
        {"Sort", L::Sort, 'V', "D"}, {"Sort", L::Sort, 'V', "IID"},
        {"Reverse", L::Reverse, 'V', ""}, {"Reverse", L::Reverse, 'V', "II"},
        {"CopyTo", L::CopyTo, 'V', "A"}, {"CopyTo", L::CopyTo, 'V', "AI", 'C'},
        {"CopyTo", L::CopyTo, 'V', "IAII"}, {"ToArray", L::ToArray, 'J', ""},
        {"ToArray", L::ToArray, 'U', "T"},
        {"Clone", L::Clone, 'O', ""}, {"GetEnumerator", L::Enumerate, 'E', ""},
        {"GetEnumerator", L::Enumerate, 'E', "II"}
    };
    const auto type_part = [&](Shape& s, char tag, Type& type) {
        switch (tag) {
        case 'V': type = {}; return s.take({1});
        case 'B': type = {Kind::I32}; return s.take({2});
        case 'I': type = {Kind::I32}; return s.take({8});
        case 'O': type = {Kind::Object}; return s.take({0x1c});
        case 'J': type = {Kind::ObjectArray}; return s.take({0x1d, 0x1c});
        case 'A': type = {Kind::ObjectArray}; return s.take({0x12}) && s.runtime("Array");
        case 'U': type = {Kind::SystemArray}; return s.take({0x12}) && s.runtime("Array");
        case 'T': type = {Kind::RuntimeType}; return s.take({0x12}) && s.runtime("Type");
        case 'L': type = {Kind::LegacyList}; return s.take({0x12}) && s.runtime("ArrayList", ns);
        case 'W': type = {Kind::LegacyView}; return s.take({0x12}) && s.runtime("IList", ns);
        case 'C': type = {Kind::LegacyCollection}; return s.take({0x12}) && s.runtime("ICollection", ns);
        case 'D': type = {Kind::Null}; return s.take({0x12}) && s.runtime("IComparer", ns);
        case 'E': type = {Kind::ArrayEnumerator}; return s.take({0x12}) && s.runtime("IEnumerator", ns);
        default: return false;
        }
    };
    const Type owner{list ? Kind::LegacyList : view ? Kind::LegacyView : Kind::LegacyCollection};
    for (const auto& entry : entries) {
        if (entry.name != request.name || (view && entry.owner != 'I') || (collection && entry.owner != 'C'))
            continue;
        auto s = request.shape;
        const bool instance = !(entry.op >= L::Adapter && entry.op <= L::Repeat);
        Signature sig{{}, {}, instance};
        if (!s.take({static_cast<uint8_t>(instance ? 0x20 : 0), static_cast<uint8_t>(entry.args.size())}) ||
            !type_part(s, entry.returned, sig.result)) continue;
        for (const auto tag : entry.args) {
            Type type;
            if (!type_part(s, tag, type)) break;
            sig.parameters.push_back(type);
        }
        if (sig.parameters.size() != entry.args.size() || !s.end()) continue;
        result = {std::move(sig), owner, request.token, Builtin::LegacyList, static_cast<uint32_t>(entry.op)};
        return true;
    }
    return false;
}

}  // namespace novaclr::vm::typed
#endif
