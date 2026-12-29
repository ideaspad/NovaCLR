#ifndef NOVACLR_VM_TYPED_GROUPING_H
#define NOVACLR_VM_TYPED_GROUPING_H

#include "vm/typed/bind_extension.h"

namespace novaclr::vm::typed {
namespace grouping {

inline constexpr Type sequence{Kind::IntEnumerable, 201};
inline constexpr Type lookup{Kind::IntEnumerable, 202};
inline constexpr Type group{Kind::IntEnumerable, 203};

inline bool type(Type t) { return t == sequence || t == lookup || t == group; }
inline bool accepts(Type expected, Type actual) {
    return (expected == sequence && actual == lookup) ||
           (expected == Type{Kind::IntEnumerable} && actual == group);
}

enum Op : uint32_t {
    Create = 0x08000000u, CreateProjected, Deferred, DeferredProjected,
    Count, Contains, Item, Key, First, Last, Single, FirstOrDefault, LastOrDefault,
    SingleOrDefault, ElementAt, ElementAtOrDefault, Any, GroupCount
};
inline bool operation(uint32_t id) { return id >= Create && id <= GroupCount; }

inline constexpr std::string_view assembly =
    "System.Linq, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";

inline bool owner(const Module& m, Shape& s, std::string_view name) {
    uint32_t token = 0;
    return s.take({0x15, 0x12}) && s.type_ref(token) &&
           assembly_type_ref(m, token & 0xffffffu, name, "System.Linq", assembly);
}

inline Type shape(const Module& m, Shape& s) {
    uint32_t token = 0;
    if (!s.take({0x15, 0x12}) || !s.type_ref(token)) return {};
    const auto rid = token & 0xffffffu;
    if (runtime_type(m, rid, "IEnumerable`1", "System.Collections.Generic") &&
        s.take({1}) && owner(m, s, "IGrouping`2") && s.take({2, 8, 8})) return sequence;
    if (!s.take({2, 8, 8})) return {};
    if (assembly_type_ref(m, rid, "ILookup`2", "System.Linq", assembly)) return lookup;
    if (assembly_type_ref(m, rid, "IGrouping`2", "System.Linq", assembly)) return group;
    return {};
}

}  // namespace grouping

bool bind_grouping(const BindingRequest& request, Call& result);

}  // namespace novaclr::vm::typed
#endif
