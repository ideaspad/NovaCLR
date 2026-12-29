#ifndef NOVACLR_VM_TYPED_INT_MAP_H
#define NOVACLR_VM_TYPED_INT_MAP_H

#include "vm/typed/bind_extension.h"
#include "metadata/record_shape.h"

namespace novaclr::vm::typed {

// Tokens 1..3 identify dictionaries, 4..6 their keys, 7..9 their values.
// A value-type cursor uses its collection's token, never its native address.
enum class MapOp : uint32_t {
    Construct, Add, Assign, Lookup, TryAdd, TryGet, ContainsKey, ContainsValue, Remove, Clear, Count,
    Capacity, Ensure, Trim, Comparer, Keys, Values, Copy, Cursor, Advance, Current, Dispose,
    At, SetAt, Insert, RemoveAt, Index, Pair, Key, Value, Deconstruct, Text,
    Empty, IsEmpty, TryUpdate, RemovePair, GetOrAdd, AddOrUpdate, Snapshot, Readonly, Unsupported, BoxCursor,
    Freeze, FreezeSelect, ItemRef, ProperSubset, ProperSuperset, Subset, Superset, Overlaps, SetEqual,
    CreateBuilder, CreateRange, ToBuilder, ToImmutable, ContainsPair, TryGetKey, GetDefault, WithComparers,
    ValueComparer, SetComparer, AddRange, SetItems, RemoveRange, Reset
};
constexpr uint32_t map_hash = 1;
constexpr uint32_t map_sorted = 2;
constexpr uint32_t map_ordered = 3;
constexpr uint32_t map_interface = 10;
constexpr uint32_t map_readonly = 11;
constexpr uint32_t map_sequence = 12;
constexpr uint32_t map_wrapper = 13;
constexpr uint32_t map_wrapped_keys = 14;
constexpr uint32_t map_wrapped_values = 15;
constexpr uint32_t map_concurrent = 16;
constexpr uint32_t map_collection = 17;
constexpr uint32_t map_element_iterator = 18;
constexpr uint32_t map_pair_iterator = 19;
constexpr uint32_t map_generic_sequence = 20;
inline bool map_iterator_type(Type type) {
    return type.kind == Kind::IntMap && (type.token == map_element_iterator || type.token == map_pair_iterator);
}
constexpr auto map_namespace = "System.Collections.Generic";

uint32_t map_capacity(uint32_t minimum);
Type map_delegate_type(const Module& module, bool binary);

// Only exact closed Int32 substitutions in System.Collections.Immutable.
constexpr uint32_t map_frozen_set = 21;
constexpr uint32_t map_frozen_dict = 22;
constexpr auto frozen_namespace = "System.Collections.Frozen";
constexpr auto frozen_identity =
    "System.Collections.Immutable, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";

inline Type frozen_named(const Module& module, uint32_t token) {
    const auto& t = module.tables;
    auto row = token & 0xffffffu;
    if (token >> 24 != 1 || !row || row > t.count(1)) return {};
    Kind kind = Kind::IntMap;
    if (t.string(t.get(1, row, 1)) == "Enumerator" && t.string(t.get(1, row, 2)).empty()) {
        const auto scope = t.get(1, row, 0);
        if ((scope & 3) != 3) return {};
        row = scope >> 2;
        kind = Kind::MapCursor;
    }
    if (assembly_type_ref(module, row, "FrozenSet`1", frozen_namespace, frozen_identity))
        return {kind, map_frozen_set};
    if (assembly_type_ref(module, row, "FrozenDictionary`2", frozen_namespace, frozen_identity))
        return {kind, map_frozen_dict};
    return {};
}

constexpr auto persistent_namespace = "System.Collections.Immutable";
constexpr uint32_t map_immutable = 23;
constexpr uint32_t map_immutable_sorted = 24;
constexpr uint32_t map_immutable_builder = 25;
constexpr uint32_t map_sorted_builder = 26;
constexpr uint32_t map_immutable_interface = 27;

inline Type persistent_named(const Module& module, uint32_t token) {
    const auto& t = module.tables;
    auto row = token & 0xffffffu;
    if (token >> 24 != 1 || !row || row > t.count(1)) return {};
    if (assembly_type_ref(module, row, "IImmutableDictionary`2", persistent_namespace, frozen_identity))
        return {Kind::IntMap, map_immutable_interface};
    Kind kind = Kind::IntMap;
    uint32_t delta = 0;
    if (t.string(t.get(1, row, 2)).empty()) {
        const auto scope = t.get(1, row, 0);
        const auto name = t.string(t.get(1, row, 1));
        if (name == "Enumerator") kind = Kind::MapCursor;
        else if (name == "Builder") delta = 2;
        else return {};
        if ((scope & 3) != 3 || !(scope >> 2) || (scope >> 2) > t.count(1)) return {};
        row = scope >> 2;
    }
    if (assembly_type_ref(module, row, "ImmutableDictionary`2", persistent_namespace, frozen_identity))
        return {kind, map_immutable + delta};
    if (assembly_type_ref(module, row, "ImmutableSortedDictionary`2", persistent_namespace, frozen_identity))
        return {kind, map_immutable_sorted + delta};
    return {};
}

inline Type int_map_named(const Module& module, uint32_t token) {
    const auto& t = module.tables;
    auto row = token & 0xffffffu;
    if (token >> 24 != 1 || !row || row > t.count(1)) return {};
    if (runtime_type(module, row, "KeyValuePair`2", map_namespace)) return {Kind::IntPair};
    if (const auto frozen = frozen_named(module, token); frozen.kind != Kind::Void) return frozen;
    if (const auto persistent = persistent_named(module, token); persistent.kind != Kind::Void) return persistent;
    if (runtime_type(module, row, "IDictionary`2", map_namespace)) return {Kind::IntMap, map_interface};
    if (runtime_type(module, row, "IReadOnlyDictionary`2", map_namespace)) return {Kind::IntMap, map_readonly};
    if (assembly_type_ref(module, row, "ConcurrentDictionary`2", "System.Collections.Concurrent",
        "System.Collections.Concurrent, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0"))
        return {Kind::IntMap, map_concurrent};
    Kind kind = Kind::IntMap;
    uint32_t projection = 0;
    for (int depth = 0; depth < 2 && t.string(t.get(1, row, 2)).empty(); ++depth) {
        const auto name = t.string(t.get(1, row, 1));
        if (!depth && name == "Enumerator") kind = Kind::MapCursor;
        else if (!projection && name == "KeyCollection") projection = 3;
        else if (!projection && name == "ValueCollection") projection = 6;
        else return {};
        const auto scope = t.get(1, row, 0);
        if ((scope & 3) != 3 || !(scope >> 2) || (scope >> 2) > t.count(1)) return {};
        row = scope >> 2;
    }
    if (kind == Kind::IntMap && runtime_type(module, row, "ReadOnlyDictionary`2", "System.Collections.ObjectModel"))
        return {kind, projection == 0 ? map_wrapper : projection == 3 ? map_wrapped_keys : map_wrapped_values};
    constexpr auto assembly = "System.Collections, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    if (assembly_type_ref(module, row, "Dictionary`2", map_namespace, assembly)) return {kind, projection + map_hash};
    if (assembly_type_ref(module, row, "SortedDictionary`2", map_namespace, assembly)) return {kind, projection + map_sorted};
    if (assembly_type_ref(module, row, "OrderedDictionary`2", map_namespace, assembly)) return {kind, projection + map_ordered};
    return {};
}

inline bool int_pair_shape(const Module& module, Shape& s, uint8_t variable) {
    uint32_t token = 0;
    if (!s.take({0x15, 0x11}) || !s.type_ref(token) ||
        int_map_named(module, token) != Type{Kind::IntPair}) return false;
    return variable ? s.take({2, variable, 0, variable, 1}) : s.take({2, 8, 8});
}

// The legacy Int32 pair has token zero. Other pairs keep ordered
// element tags, even when both fields occupy one word on the IL stack.
inline Type integer_pair_type(uint8_t key, uint8_t value) {
    const auto tag = metadata::record_shape::pair_tag(key, value);
    if (!tag) return {};
    return {Kind::IntPair, tag == metadata::record_shape::int_pair ? 0u : tag};
}

inline bool integer_pair(Type type) {
    return type.kind == Kind::IntPair && (!type.token || (type.token != metadata::record_shape::int_pair &&
                                                        metadata::record_shape::is_pair(type.token)));
}

inline Type integer_pair_part(Type owner, size_t index) {
    if (!integer_pair(owner) || index >= 2) return {};
    const auto tag = owner.token ? static_cast<uint8_t>(owner.token) : metadata::record_shape::int_pair;
    return {metadata::record_shape::pair_element(tag, index) == metadata::record_shape::i8 ? Kind::I64 : Kind::I32};
}

inline Type int_map_spec(const Module& module, uint32_t row) {
    const auto& t = module.tables;
    if (!row || row > t.count(27)) return {};
    Shape s(module, t.blob(t.get(27, row, 0)));
    uint32_t token = 0;
    const bool value = s.take({0x15, 0x11});
    if ((!value && !s.take({0x15, 0x12})) || !s.type_ref(token)) return {};
    if (s.end({1, 8})) {
        const auto frozen = frozen_named(module, token);
        if (frozen.token == map_frozen_set && value == (frozen.kind == Kind::MapCursor)) return frozen;
    }
    if (!value && (token >> 24) == 1 && s.take({1})) {
        const auto rid = token & 0xffffffu;
        if (runtime_type(module, rid, "IEnumerator`1", map_namespace)) {
            if (s.end({8})) return {Kind::IntMap, map_element_iterator};
            if (int_pair_shape(module, s, 0) && s.end()) return {Kind::IntMap, map_pair_iterator};
        } else if (s.end({8})) {
            if (runtime_type(module, rid, "ICollection`1", map_namespace)) return {Kind::IntMap, map_collection};
            if (runtime_type(module, rid, "IEnumerable`1", map_namespace)) return {Kind::IntMap, map_generic_sequence};
        }
        return {};
    }
    const auto type = int_map_named(module, token);
    if (value && type.kind == Kind::IntPair) {
        if (!s.take({2})) return {};
        const auto element = [&]() -> uint8_t {
            using namespace metadata::record_shape;
            return s.take({i4}) ? i4 : s.take({i8}) ? i8 : 0;
        };
        const auto key = element();
        const auto item = element();
        return s.end() ? integer_pair_type(key, item) : Type{};
    }
    if (!s.end({2, 8, 8})) return {};
    if (type.token == map_frozen_set) return {};
    if (type.kind == Kind::Void || value == (type.kind == Kind::IntMap)) return {};
    return type;
}

inline bool bind_constrained_map(const Module& module, uint32_t token, uint32_t constraint, Call& result) {
    const auto row = token & 0xffffffu;
    const auto& t = module.tables;
    if (constraint >> 24 != 0x1b || token >> 24 != 10 || !row || row > t.count(10)) return false;
    const auto type = int_map_spec(module, constraint & 0xffffffu);
    const auto parent = t.get(10, row, 0);
    if ((parent & 7) != 1) return false;
    const auto name = t.string(t.get(10, row, 1));
    Shape sig(module, t.blob(t.get(10, row, 2)));
    if (type.kind == Kind::MapCursor && name == "Dispose" && runtime_type(module, parent >> 3, "IDisposable") &&
        sig.end({0x20, 0, 1})) {
        result = {{{}, {}, true}, type, token, Builtin::IntMap, static_cast<uint32_t>(MapOp::Dispose)};
        return true;
    }
    if (type == Type{Kind::IntPair} && name == "ToString" && runtime_type(module, parent >> 3, "Object") &&
        sig.end({0x20, 0, 14})) {
        result = {{{Kind::String}, {}, true}, type, token, Builtin::IntMap, static_cast<uint32_t>(MapOp::Text)};
        return true;
    }
    return false;
}

#include "vm/typed/frozen_map_bind.inc"
#include "vm/typed/immutable_map_bind.inc"

inline bool bind_int_map(const BindingRequest& request, Call& result) {
    if (bind_frozen(request, result)) return true;
    if (bind_persistent_map(request, result)) return true;
    using Op = MapOp;
    const auto& module = request.module;
    if (request.instantiated && request.method_arity != 1) {
        if (request.method_arity != 2 || request.method_argument_tag != 8 || request.int_comparer ||
            !request.runtime_owner("KeyValuePair", map_namespace) || request.name != "Create") return false;
        auto s = request.shape;
        if (!s.take({0x10, 2, 2}) || !int_pair_shape(module, s, 0x1e) || !s.end({0x1e, 0, 0x1e, 1})) return false;
        result = {{{Kind::IntPair}, {{Kind::I32}, {Kind::I32}}, false}, {}, request.token, Builtin::IntMap,
                  static_cast<uint32_t>(Op::Pair)};
        return true;
    }
    if ((request.parent & 7u) != 4) return false;
    const auto owner = int_map_spec(module, request.parent >> 3);
    if (owner.kind == Kind::Void) return false;
    const bool wide_pair = owner.kind == Kind::IntPair && owner.token;
    const auto code = owner.kind == Kind::IntPair ? 0u : owner.token;
    if (code >= map_frozen_set) return false;
    if (request.instantiated && (code != map_concurrent || request.method_argument_tag != 8 ||
        request.name != "GetOrAdd")) return false;
    const auto family = code ? (code - 1) % 3 + 1 : 0;
    const auto group = owner.kind == Kind::IntPair ? 'P' : owner.kind == Kind::MapCursor ?
        (code <= 3 ? 'E' : code <= 6 ? 'F' : 'G') : code == map_interface ? 'D' :
        code == map_wrapper ? 'W' : code == map_wrapped_keys ? 'X' : code == map_wrapped_values ? 'Y' :
        code == map_concurrent ? 'C' : code == map_collection ? 'I' :
        code == map_generic_sequence ? 'B' :
        code == map_element_iterator ? 'J' : code == map_pair_iterator ? 'T' :
        code == map_readonly ? 'R' : code == map_hash ? 'H' : code == map_sorted ? 'S' :
        code == map_ordered ? 'O' : code <= 6 ? 'K' : 'V';
    struct Entry {
        std::string_view groups;
        std::string_view name;
        Op op;
        char returned;
        std::string_view args;
    };
    constexpr Entry table[] = {
        {"W", "get_Empty", Op::Empty, 'W', ""}, {"WC", "ContainsKey", Op::ContainsKey, 'b', "k"},
        {"W", ".ctor", Op::Construct, 'v', "d"}, {"W", "get_Keys", Op::Keys, 'X', ""},
        {"W", "get_Values", Op::Values, 'Y', ""}, {"WXYCI", "get_Count", Op::Count, 'i', ""},
        {"WC", "get_Item", Op::Lookup, 'l', "k"}, {"WC", "TryGetValue", Op::TryGet, 'b', "kL"},
        {"WC", "GetEnumerator", Op::BoxCursor, 'P', ""}, {"X", "Contains", Op::ContainsKey, 'b', "k"},
        {"X", "CopyTo", Op::Copy, 'v', "xi"}, {"Y", "CopyTo", Op::Copy, 'v', "yi"},
        {"XB", "GetEnumerator", Op::BoxCursor, 'j', ""}, {"Y", "GetEnumerator", Op::BoxCursor, 'r', ""},
        {"J", "get_Current", Op::Current, 'k', ""}, {"T", "get_Current", Op::Current, 'u', ""},
        {"DC", "get_Keys", Op::Keys, 'Q', ""}, {"DC", "get_Values", Op::Values, 'V', ""},
        {"R", "get_Keys", Op::Keys, 'N', ""}, {"R", "get_Values", Op::Values, 'M', ""},
        {"I", "get_IsReadOnly", Op::Readonly, 'b', ""}, {"I", "Contains", Op::ContainsKey, 'b', "k"},
        {"I", "CopyTo", Op::Copy, 'v', "xi"}, {"I", "Add", Op::Unsupported, 'v', "k"},
        {"I", "Clear", Op::Unsupported, 'v', ""}, {"I", "Remove", Op::Unsupported, 'b', "k"},
        {"C", ".ctor", Op::Construct, 'v', ""}, {"C", ".ctor", Op::Construct, 'v', "c"},
        {"C", ".ctor", Op::Construct, 'v', "e"}, {"C", ".ctor", Op::Construct, 'v', "ec"},
        {"C", ".ctor", Op::Construct, 'v', "ii"}, {"C", ".ctor", Op::Construct, 'v', "iic"},
        {"C", ".ctor", Op::Construct, 'v', "iec"}, {"C", "get_Comparer", Op::Comparer, 'c', ""},
        {"C", "get_IsEmpty", Op::IsEmpty, 'b', ""}, {"C", "set_Item", Op::Assign, 'v', "kl"},
        {"C", "TryAdd", Op::TryAdd, 'b', "kl"}, {"C", "TryUpdate", Op::TryUpdate, 'b', "kll"},
        {"C", "TryRemove", Op::Remove, 'b', "kL"}, {"C", "TryRemove", Op::RemovePair, 'b', "p"},
        {"C", "Clear", Op::Clear, 'v', ""}, {"C", "ToArray", Op::Snapshot, 'a', ""},
        {"C", "GetOrAdd", Op::GetOrAdd, 'l', "kl"}, {"C", "GetOrAdd", Op::GetOrAdd, 'l', "kf"},
        {"C", "GetOrAdd", Op::GetOrAdd, 'l', "kzg"}, {"C", "AddOrUpdate", Op::AddOrUpdate, 'l', "klh"},
        {"C", "AddOrUpdate", Op::AddOrUpdate, 'l', "kfh"},
        {"P", ".ctor", Op::Construct, 'v', "kl"}, {"P", "get_Key", Op::Key, 'k', ""},
        {"P", "get_Value", Op::Value, 'l', ""}, {"P", "Deconstruct", Op::Deconstruct, 'v', "KL"},
        {"P", "ToString", Op::Text, 's', ""},
        {"HSO", ".ctor", Op::Construct, 'v', ""}, {"HSO", ".ctor", Op::Construct, 'v', "c"},
        {"HSO", ".ctor", Op::Construct, 'v', "d"}, {"HSO", ".ctor", Op::Construct, 'v', "dc"},
        {"HO", ".ctor", Op::Construct, 'v', "i"}, {"HO", ".ctor", Op::Construct, 'v', "ic"},
        {"HO", ".ctor", Op::Construct, 'v', "e"}, {"HO", ".ctor", Op::Construct, 'v', "ec"},
        {"HSOD", "Add", Op::Add, 'v', "kl"}, {"HSOD", "set_Item", Op::Assign, 'v', "kl"},
        {"HSODR", "get_Item", Op::Lookup, 'l', "k"}, {"HSODR", "ContainsKey", Op::ContainsKey, 'b', "k"},
        {"HSODR", "TryGetValue", Op::TryGet, 'b', "kL"}, {"HSO", "ContainsValue", Op::ContainsValue, 'b', "l"},
        {"HSOD", "Remove", Op::Remove, 'b', "k"}, {"HO", "Remove", Op::Remove, 'b', "kL"},
        {"HSO", "Clear", Op::Clear, 'v', ""}, {"HSO", "get_Comparer", Op::Comparer, 'c', ""},
        {"HSO", "get_Keys", Op::Keys, 'q', ""}, {"HSO", "get_Values", Op::Values, 'w', ""},
        {"HO", "TryAdd", Op::TryAdd, 'b', "kl"}, {"HO", "get_Capacity", Op::Capacity, 'i', ""},
        {"HO", "EnsureCapacity", Op::Ensure, 'i', "i"}, {"HO", "TrimExcess", Op::Trim, 'v', ""},
        {"HO", "TrimExcess", Op::Trim, 'v', "i"}, {"O", "GetAt", Op::At, 'p', "i"},
        {"O", "IndexOf", Op::Index, 'i', "k"}, {"O", "Insert", Op::Insert, 'v', "ikl"},
        {"O", "SetAt", Op::SetAt, 'v', "il"}, {"O", "SetAt", Op::SetAt, 'v', "ikl"},
        {"O", "RemoveAt", Op::RemoveAt, 'v', "i"}, {"O", "TryAdd", Op::TryAdd, 'b', "klI"},
        {"O", "TryGetValue", Op::TryGet, 'b', "kLI"}, {"S", "CopyTo", Op::Copy, 'v', "ai"},
        {"KV", ".ctor", Op::Construct, 'v', "m"}, {"K", "Contains", Op::ContainsKey, 'b', "k"},
        {"HSOKV", "get_Count", Op::Count, 'i', ""}, {"K", "CopyTo", Op::Copy, 'v', "xi"},
        {"V", "CopyTo", Op::Copy, 'v', "yi"}, {"HSOKV", "GetEnumerator", Op::Cursor, 't', ""},
        {"EFG", "MoveNext", Op::Advance, 'b', ""}, {"EFG", "Dispose", Op::Dispose, 'v', ""},
        {"E", "get_Current", Op::Current, 'p', ""}, {"F", "get_Current", Op::Current, 'k', ""},
        {"G", "get_Current", Op::Current, 'l', ""}
    };
    const auto part = [&](Shape& s, char tag, Type& type) {
        type = {Kind::I32};
        switch (tag) {
        case 'u': type = {Kind::IntPair}; return s.take({0x13, 0});
        case 'W': case 'X': case 'Y': {
            uint32_t ref = 0;
            type = {Kind::IntMap, tag == 'W' ? map_wrapper : tag == 'X' ? map_wrapped_keys : map_wrapped_values};
            return s.take({0x15, 0x12}) && s.type_ref(ref) && int_map_named(module, ref) == type &&
                s.take({2, 0x13, 0, 0x13, 1});
        }
        case 'P': case 'j': case 'r':
            type = {Kind::IntMap, tag == 'P' ? map_pair_iterator : map_element_iterator};
            if (!s.take({0x15, 0x12}) || !s.runtime("IEnumerator`1", map_namespace) || !s.take({1})) return false;
            return tag == 'P' ? int_pair_shape(module, s, 0x13) : s.take({0x13, static_cast<uint8_t>(tag == 'r')});
        case 'Q': case 'V': case 'N': case 'M':
            type = {Kind::IntMap, map_collection};
            return s.take({0x15, 0x12}) &&
                s.runtime(tag == 'N' || tag == 'M' ? "IEnumerable`1" : "ICollection`1", map_namespace) &&
                s.take({1, 0x13, static_cast<uint8_t>(tag == 'V' || tag == 'M')});
        case 'g': return s.take({0x1e, 0});
        case 'f': case 'h': case 'z':
            type = map_delegate_type(module, tag != 'f');
            if (!s.take({0x15, 0x12}) || !s.runtime(tag == 'f' ? "Func`2" : "Func`3")) return false;
            if (tag == 'f') return s.take({2, 0x13, 0, 0x13, 1});
            return tag == 'h' ? s.take({3, 0x13, 0, 0x13, 1, 0x13, 1}) :
                                s.take({3, 0x13, 0, 0x1e, 0, 0x13, 1});
        case 'v': type = {}; return s.take({1});
        case 'b': return s.take({2});
        case 'i': return s.take({8});
        case 's': type = {Kind::String}; return s.take({14});
        case 'k': case 'l':
            if (owner.kind == Kind::IntPair) type = integer_pair_part(owner, tag == 'l');
            return s.take({0x13, static_cast<uint8_t>(tag == 'l')});
        case 'K': case 'L': type = {Kind::ByRef}; return s.take({0x10, 0x13, static_cast<uint8_t>(tag == 'L')});
        case 'I': type = {Kind::ByRef}; return s.take({0x10, 8});
        case 'p': type = {Kind::IntPair}; return int_pair_shape(module, s, 0x13);
        case 'a': type = {Kind::IntPairArray}; return s.take({0x1d}) && int_pair_shape(module, s, 0x13);
        case 'x': case 'y': type = {Kind::Array}; return s.take({0x1d, 0x13, static_cast<uint8_t>(tag == 'y')});
        case 'c':
            type = {Kind::IntComparer, family == map_sorted ? 0u : 1u};
            return s.take({0x15, 0x12}) &&
                   s.runtime(family == map_sorted ? "IComparer`1" : "IEqualityComparer`1", map_namespace) &&
                   s.take({1, 0x13, 0});
        case 'e':
            type = {Kind::IntMap, map_sequence};
            return s.take({0x15, 0x12}) && s.runtime("IEnumerable`1", map_namespace) &&
                   s.take({1}) && int_pair_shape(module, s, 0x13);
        case 'q': case 'w': case 't': case 'd': case 'm': {
            uint32_t token = 0;
            type = tag == 't' ? Type{Kind::MapCursor, code} :
                Type{Kind::IntMap, tag == 'd' ? map_interface : tag == 'm' ? family : family + (tag == 'q' ? 3u : 6u)};
            return s.take({0x15, static_cast<uint8_t>(tag == 't' ? 0x11 : 0x12)}) && s.type_ref(token) &&
                   int_map_named(module, token) == type && s.take({2, 0x13, 0, 0x13, 1});
        }
        default: return false;
        }
    };
    for (const auto& e : table) {
        if (e.name != request.name || e.groups.find(group) == std::string_view::npos) continue;
        if (wide_pair && e.op != Op::Construct && e.op != Op::Key && e.op != Op::Value) continue;
        if (code <= 9 && family == map_ordered && (e.op == Op::Dispose || (e.op == Op::Construct && code > 3))) continue;
        if (request.instantiated != (e.args == "kzg")) continue;
        auto s = request.shape;
        Signature sig{{}, {}, e.op != Op::Empty};
        if (request.instantiated ? !s.take({0x30, 1}) : !s.take({static_cast<uint8_t>(sig.instance ? 0x20 : 0)}))
            continue;
        if (!s.take({static_cast<uint8_t>(e.args.size())}) || !part(s, e.returned, sig.result)) continue;
        for (const auto arg : e.args) {
            Type type;
            if (!part(s, arg, type)) break;
            sig.parameters.push_back(type);
        }
        if (sig.parameters.size() != e.args.size() || !s.end()) continue;
        result = {std::move(sig), owner, request.token, Builtin::IntMap, static_cast<uint32_t>(e.op)};
        return true;
    }
    return false;
}
}  // namespace novaclr::vm::typed
#endif
