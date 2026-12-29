#ifndef NOVACLR_VM_TYPED_IMMUTABLE_ARRAY_H
#define NOVACLR_VM_TYPED_IMMUTABLE_ARRAY_H

#include "vm/typed/bind_extension.h"

namespace novaclr::vm::typed {

inline constexpr auto ia_assembly =
    "System.Collections.Immutable, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";

inline Kind immutable_array_kind(const Module& module, uint32_t token) {
    const auto& tables = module.tables;
    const auto row = token & 0xffffffu;
    if ((token >> 24) != 1 || !row || row > tables.count(1)) return Kind::Void;
    constexpr auto ns = "System.Collections.Immutable";
    if (assembly_type_ref(module, row, "ImmutableArray`1", ns, ia_assembly)) return Kind::IntImmutableArray;
    const auto scope = tables.get(1, row, 0);
    if ((scope & 3u) != 3 || !tables.string(tables.get(1, row, 2)).empty() ||
        !assembly_type_ref(module, scope >> 2, "ImmutableArray`1", ns, ia_assembly)) return Kind::Void;
    const auto name = tables.string(tables.get(1, row, 1));
    if (name == "Builder") return Kind::IntArrayBuilder;
    if (name == "Enumerator") return Kind::IntArrayIterator;
    return Kind::Void;
}

enum class IAOp : uint32_t {
    Create, CreateSource, CreateBuilder, Search, Project, Equal, NotEqual, IsDefault, DefaultOrEmpty,
    IsEmpty, Count, Resize, Capacity, Reserve, Item, SetItem, ToBuilder, Snapshot, Move, Drain, ToArray,
    Add, Insert, AddRange, InsertRange, Clear, Contains, IndexOf, LastIndexOf, CopyTo, GetEnumerator,
    MoveNext, Current, Remove, RemoveAt, RemoveRange, RemoveSequence, RemoveAll, Replace, Reverse,
    Slice, Sort, CompareSort, AsSpan, AsMemory, ItemRef, GetArray, WrapArray, Empty
};

inline bool bind_immutable_empty(const Module& module, uint32_t token, Call& result) {
    const auto& t = module.tables;
    const auto row = token & 0xffffffu;
    if (token >> 24 != 10 || !row || row > t.count(10) || t.string(t.get(10, row, 1)) != "Empty")
        return false;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7u) != 4 || !(parent >> 3) || (parent >> 3) > t.count(27)) return false;
    Shape owner(module, t.blob(t.get(27, parent >> 3, 0)));
    Shape sig(module, t.blob(t.get(10, row, 2)));
    uint32_t open = 0;
    uint32_t field = 0;
    if (!owner.take({0x15, 0x11}) || !owner.type_ref(open) || !owner.end({1, 8}) ||
        immutable_array_kind(module, open) != Kind::IntImmutableArray ||
        !sig.take({6, 0x15, 0x11}) || !sig.type_ref(field) || field != open || !sig.end({1, 0x13, 0}))
        return false;
    result = {{{Kind::IntImmutableArray}, {}, false}, {}, token, Builtin::IntImmutableArray,
              static_cast<uint32_t>(IAOp::Empty)};
    return true;
}

}  // namespace novaclr::vm::typed
#endif
