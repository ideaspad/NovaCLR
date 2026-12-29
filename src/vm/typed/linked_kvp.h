#ifndef NOVACLR_VM_TYPED_LINKED_KVP_H
#define NOVACLR_VM_TYPED_LINKED_KVP_H

#include "metadata/record_shape.h"
#include "metadata/type_spec.h"
#include "vm/typed/array_bind.h"
#include "vm/typed/bind_extension.h"
#include "vm/typed/enum_bind.h"
#include "vm/typed/int_map.h"
#include "vm/typed/plan.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace novaclr::vm::typed {

// Canonical 16-bit element codes for closed KeyValuePair<TKey, TValue> slots.
// Every admitted closed pair keeps a deterministic 32-bit identity
// (key_code << 16 | value_code) without mutating Module or interning tables.
// The four legacy Int32/Int64 combinations continue to project to Kind::IntPair
// so existing dictionary, pair collection and linked frame paths keep their
// exact representation while sharing the same CoreLib IL execution engine.
namespace kvp_slot {

inline constexpr uint16_t array_base = 0x0020u;
inline constexpr uint16_t int_pair_base = 0x0030u;
inline constexpr uint16_t decimal_code = 0x0034u;
inline constexpr uint16_t date_time_code = 0x0035u;
inline constexpr uint16_t time_span_code = 0x0036u;
inline constexpr uint16_t guid_code = 0x0037u;
inline constexpr uint16_t date_only_code = 0x0038u;
inline constexpr uint16_t time_only_code = 0x0039u;
inline constexpr uint16_t date_offset_code = 0x003Au;
inline constexpr uint16_t local_def_tag = 0x4000u;
inline constexpr uint16_t local_arr_tag = 0x8000u;
inline constexpr uint16_t nested_pair_tag = 0xE000u;
inline constexpr uint16_t rid_mask = 0x3FFFu;
inline constexpr uint32_t local_array_ref_tag = 0x40000000u;

struct BuiltinArraySlot {
    uint8_t element;
    Kind kind;
};

inline constexpr BuiltinArraySlot builtin_arrays[] = {
    {0x02, Kind::BooleanArray}, {0x03, Kind::CharArray}, {0x04, Kind::I8Array},
    {0x05, Kind::ByteArray},    {0x06, Kind::I16Array},  {0x07, Kind::U16Array},
    {0x08, Kind::Array},        {0x09, Kind::U32Array},  {0x0A, Kind::LongArray},
    {0x0B, Kind::ULongArray},   {0x0C, Kind::SingleArray}, {0x0D, Kind::DoubleArray},
    {0x0E, Kind::StringArray},  {0x1C, Kind::ObjectArray},
};

inline bool is_primitive_code(uint16_t code) {
    return (code >= 0x02u && code <= 0x0Eu) || code == 0x18u || code == 0x19u || code == 0x1Cu;
}

inline bool is_int_pair_elements(uint16_t key, uint16_t val) {
    return (key == 0x08u || key == 0x0Au) && (val == 0x08u || val == 0x0Au);
}

inline uint16_t int_pair_to_code(Type pair) {
    if (pair.kind != Kind::IntPair) return 0;
    if (!pair.token) return int_pair_base;
    if (pair.token == metadata::record_shape::pair_tag(10, 8)) return int_pair_base + 1u;
    if (pair.token == metadata::record_shape::pair_tag(8, 10)) return int_pair_base + 2u;
    if (pair.token == metadata::record_shape::pair_tag(10, 10)) return int_pair_base + 3u;
    return 0;
}

inline Type code_to_int_pair(uint16_t code) {
    switch (code) {
    case int_pair_base:      return {Kind::IntPair, 0u};
    case int_pair_base + 1u: return {Kind::IntPair, metadata::record_shape::pair_tag(10, 8)};
    case int_pair_base + 2u: return {Kind::IntPair, metadata::record_shape::pair_tag(8, 10)};
    case int_pair_base + 3u: return {Kind::IntPair, metadata::record_shape::pair_tag(10, 10)};
    default: return {};
    }
}

inline Type pair_type(uint16_t key, uint16_t val) {
    if (!key || !val) return {};
    if (is_int_pair_elements(key, val))
        return integer_pair_type(static_cast<uint8_t>(key), static_cast<uint8_t>(val));
    return {Kind::ClosedPair, (uint32_t{key} << 16) | uint32_t{val}};
}

inline std::pair<uint16_t, uint16_t> split_pair(Type pair) {
    if (pair.kind == Kind::IntPair) {
        if (!integer_pair(pair)) return {uint16_t{0}, uint16_t{0}};
        const auto tag = pair.token ? static_cast<uint8_t>(pair.token) : metadata::record_shape::int_pair;
        return {static_cast<uint16_t>(metadata::record_shape::pair_element(tag, 0)),
                static_cast<uint16_t>(metadata::record_shape::pair_element(tag, 1))};
    }
    if (pair.kind == Kind::ClosedPair) {
        const auto k = static_cast<uint16_t>(pair.token >> 16);
        const auto v = static_cast<uint16_t>(pair.token & 0xFFFFu);
        if (!k || !v || is_int_pair_elements(k, v)) return {uint16_t{0}, uint16_t{0}};
        return {k, v};
    }
    return {uint16_t{0}, uint16_t{0}};
}

inline bool is_pair_type(Type type) {
    return (type.kind == Kind::IntPair && integer_pair(type)) ||
           (type.kind == Kind::ClosedPair && split_pair(type).first != 0);
}

inline Type address_type(Type pair) {
    if (pair.kind == Kind::IntPair) return {Kind::IntPairAddress, pair.token};
    if (pair.kind == Kind::ClosedPair) return {Kind::ClosedPairAddress, pair.token};
    return {};
}

inline bool is_local_def_supported(const Module& module, uint32_t def) {
    const uint32_t rid = def & 0x00FFFFFFu;
    if ((def >> 24) != 2u || !rid || rid > rid_mask) return false;
    const auto it = module.classes.find(def);
    if (it == module.classes.end() || it->second.generic) return false;
    if (enum_storage_tag(module, def)) return true;
    const auto& cls = it->second;
    if (cls.delegate) return true;
    if (cls.value_type) return module.type(def) == Type{Kind::Struct, def};
    if (cls.is_interface || cls.instance_supported) return true;
    return false;
}

inline uint16_t encode_type(const Module& module, Type type) {
    if (type.kind == Kind::I32) {
        if (!type.token) return 0x08u;
        if (type.token >= 0x02u && type.token <= 0x09u) return static_cast<uint16_t>(type.token);
        if (type.token == 0x18u || type.token == 0x19u) return static_cast<uint16_t>(type.token);
        if ((type.token >> 24) == 2u && enum_slot_storage(module, type) && (type.token & 0xFFFFFFu) <= rid_mask)
            return static_cast<uint16_t>(local_def_tag | (type.token & rid_mask));
        return 0;
    }
    if (type.kind == Kind::I64) {
        if (!type.token) return 0x0Au;
        if (type.token == 0x0Au || type.token == 0x0Bu || type.token == 0x18u || type.token == 0x19u)
            return static_cast<uint16_t>(type.token);
        if ((type.token >> 24) == 2u && enum_slot_storage(module, type) && (type.token & 0xFFFFFFu) <= rid_mask)
            return static_cast<uint16_t>(local_def_tag | (type.token & rid_mask));
        return 0;
    }
    if (type == Type{Kind::F32}) return 0x0Cu;
    if (type == Type{Kind::F64}) return 0x0Du;
    if (type == Type{Kind::String}) return 0x0Eu;
    if (type == Type{Kind::Object}) return 0x1Cu;
    if (type == Type{Kind::Decimal}) return decimal_code;
    if (type == Type{Kind::DateTime}) return date_time_code;
    if (type == Type{Kind::TimeSpan}) return time_span_code;
    if (type == Type{Kind::GuidValue}) return guid_code;
    if (type == Type{Kind::DateOnly}) return date_only_code;
    if (type == Type{Kind::TimeOnly}) return time_only_code;
    if (type == Type{Kind::DateTimeOffset}) return date_offset_code;
    if (type.kind == Kind::IntPair) return int_pair_to_code(type);
    if (type.kind == Kind::ClosedPair) {
        const auto [k, v] = split_pair(type);
        if (k >= 2u && k < 64u && v >= 2u && v < 64u)
            return static_cast<uint16_t>(nested_pair_tag | (k << 6) | v);
        return 0;
    }
    for (size_t i = 0; i < std::size(builtin_arrays); ++i) {
        if (type == Type{builtin_arrays[i].kind}) return static_cast<uint16_t>(array_base + i);
    }
    if ((type.token >> 24) == 2u && (type.token & 0xFFFFFFu) <= rid_mask) {
        const uint32_t rid = type.token & rid_mask;
        if ((type.kind == Kind::Object || type.kind == Kind::Struct ||
             type.kind == Kind::Delegate || type.kind == Kind::Exception) &&
            is_local_def_supported(module, type.token)) {
            return static_cast<uint16_t>(local_def_tag | rid);
        }
        if ((type.kind == Kind::ObjectArray && local_reference_vector(module.classes, type.token) == type) ||
            (type.kind == Kind::StructArray && module.type(type.token) == Type{Kind::Struct, type.token})) {
            return static_cast<uint16_t>(local_arr_tag | rid);
        }
    }
    return 0;
}

inline uint16_t encode_node(const Module& module, const metadata::TypeNode& node,
                            const std::vector<Type>* methods = nullptr,
                            const std::vector<Type>* types = nullptr, int depth = 0) {
    using E = metadata::ElementType;
    if (depth > 3) return 0;
    if (node.kind == E::Var || node.kind == E::MethodVar) {
        const auto* args = node.kind == E::Var ? types : methods;
        if (!args || node.variable >= args->size()) return 0;
        return encode_type(module, (*args)[node.variable]);
    }
    const auto raw = static_cast<uint16_t>(node.kind);
    if (is_primitive_code(raw) && node.children.empty() && !node.type_token) return raw;
    if (node.kind == E::SzArray && node.children.size() == 1) {
        const auto& elem = node.children.front();
        if (elem.children.empty() && !elem.type_token) {
            for (size_t i = 0; i < std::size(builtin_arrays); ++i) {
                if (static_cast<uint8_t>(elem.kind) == builtin_arrays[i].element)
                    return static_cast<uint16_t>(array_base + i);
            }
        }
        if ((elem.kind == E::Class || elem.kind == E::ValueType) &&
            (elem.type_token >> 24) == 2u && (elem.type_token & 0xFFFFFFu) <= rid_mask) {
            const uint32_t def = elem.type_token;
            const auto it = module.classes.find(def);
            if (it == module.classes.end() || it->second.generic) return 0;
            if (elem.kind == E::Class && local_reference_vector(module.classes, def) != Type{})
                return static_cast<uint16_t>(local_arr_tag | (def & rid_mask));
            if (elem.kind == E::ValueType && it->second.value_type &&
                module.type(def) == Type{Kind::Struct, def})
                return static_cast<uint16_t>(local_arr_tag | (def & rid_mask));
        }
        return 0;
    }
    if ((node.kind == E::ValueType || node.kind == E::Class) && node.children.empty()) {
        if ((node.type_token >> 24) == 1u && node.kind == E::ValueType) {
            const uint32_t rid = node.type_token & 0xFFFFFFu;
            if (runtime_type(module, rid, "Decimal")) return decimal_code;
            if (runtime_type(module, rid, "DateTime")) return date_time_code;
            if (runtime_type(module, rid, "TimeSpan")) return time_span_code;
            if (runtime_type(module, rid, "Guid")) return guid_code;
            if (runtime_type(module, rid, "DateOnly")) return date_only_code;
            if (runtime_type(module, rid, "TimeOnly")) return time_only_code;
            if (runtime_type(module, rid, "DateTimeOffset")) return date_offset_code;
            return 0;
        }
        if ((node.type_token >> 24) == 2u && is_local_def_supported(module, node.type_token)) {
            const auto& cls = module.classes.at(node.type_token);
            const bool is_val = cls.value_type || enum_storage_tag(module, node.type_token) != 0;
            if ((node.kind == E::ValueType) != is_val) return 0;
            return static_cast<uint16_t>(local_def_tag | (node.type_token & rid_mask));
        }
        return 0;
    }
    if (node.kind == E::GenericInst && node.children.size() == 3) {
        const auto& head = node.children[0];
        if (head.kind == E::ValueType && (head.type_token >> 24) == 1u &&
            runtime_type(module, head.type_token & 0xFFFFFFu, "KeyValuePair`2", map_namespace)) {
            const auto k = encode_node(module, node.children[1], methods, types, depth + 1);
            const auto v = encode_node(module, node.children[2], methods, types, depth + 1);
            if (!k || !v) return 0;
            if (is_int_pair_elements(k, v)) return int_pair_to_code(pair_type(k, v));
            if (k >= 2u && k < 64u && v >= 2u && v < 64u)
                return static_cast<uint16_t>(nested_pair_tag | (k << 6) | v);
        }
    }
    return 0;
}

inline Type value_type(const Module& module, uint16_t code) {
    if (is_primitive_code(code)) {
        switch (code) {
        case 0x02u: case 0x03u: case 0x04u: case 0x05u:
        case 0x06u: case 0x07u: case 0x08u: case 0x09u: return {Kind::I32};
        case 0x0Au: case 0x0Bu: return {Kind::I64};
        case 0x0Cu: return {Kind::F32};
        case 0x0Du: return {Kind::F64};
        case 0x0Eu: return {Kind::String};
        case 0x18u: case 0x19u: return {sizeof(void*) == 4 ? Kind::I32 : Kind::I64};
        case 0x1Cu: return {Kind::Object};
        default: return {};
        }
    }
    if (code >= array_base && code < array_base + std::size(builtin_arrays))
        return {builtin_arrays[code - array_base].kind};
    if (code >= int_pair_base && code < int_pair_base + 4u) return code_to_int_pair(code);
    switch (code) {
    case decimal_code:     return {Kind::Decimal};
    case date_time_code:   return {Kind::DateTime};
    case time_span_code:   return {Kind::TimeSpan};
    case guid_code:        return {Kind::GuidValue};
    case date_only_code:   return {Kind::DateOnly};
    case time_only_code:   return {Kind::TimeOnly};
    case date_offset_code: return {Kind::DateTimeOffset};
    default: break;
    }
    if ((code & 0xC000u) == local_def_tag) {
        const uint32_t def = 0x02000000u | (code & rid_mask);
        if (!is_local_def_supported(module, def)) return {};
        if (const auto tag = enum_storage_tag(module, def))
            return {tag >= 10u ? Kind::I64 : Kind::I32};
        return module.type(def);
    }
    if ((code & 0xC000u) == local_arr_tag) {
        const uint32_t def = 0x02000000u | (code & rid_mask);
        const auto it = module.classes.find(def);
        if (it == module.classes.end() || it->second.generic) return {};
        if (it->second.value_type) {
            return module.type(def) == Type{Kind::Struct, def} ? Type{Kind::StructArray, def} : Type{};
        }
        return local_reference_vector(module.classes, def);
    }
    if ((code & 0xF000u) == nested_pair_tag) {
        const uint16_t k = static_cast<uint16_t>((code >> 6) & 0x3Fu);
        const uint16_t v = static_cast<uint16_t>(code & 0x3Fu);
        if (value_type(module, k).kind == Kind::Void || value_type(module, v).kind == Kind::Void) return {};
        return pair_type(k, v);
    }
    return {};
}

// Storage tag for narrowing / sign-extension on field writes and out writes.
inline uint8_t narrow_tag(const Module& module, uint16_t code) {
    if (code >= 0x02u && code <= 0x07u) return static_cast<uint8_t>(code);
    if ((code & 0xC000u) == local_def_tag) {
        const uint32_t def = 0x02000000u | (code & rid_mask);
        const auto tag = enum_storage_tag(module, def);
        if (tag >= 4u && tag <= 7u) return tag;
    }
    return 0;
}

inline uint32_t reference_address_token(Type type) {
    if (type == Type{Kind::String}) return 0;
    if (type == Type{Kind::Object} || type == Type{Kind::Array} || type == Type{Kind::ByteArray} ||
        type == Type{Kind::BooleanArray} || type == Type{Kind::CharArray} || type == Type{Kind::I8Array} ||
        type == Type{Kind::I16Array} || type == Type{Kind::U16Array} || type == Type{Kind::U32Array} ||
        type == Type{Kind::LongArray} || type == Type{Kind::ULongArray} || type == Type{Kind::SingleArray} ||
        type == Type{Kind::DoubleArray} || type == Type{Kind::StringArray} || type == Type{Kind::ObjectArray}) {
        return static_cast<uint32_t>(type.kind);
    }
    if ((type.kind == Kind::Object || type.kind == Kind::Delegate || type.kind == Kind::Exception) &&
        (type.token >> 24) == 2u) {
        return type.token;
    }
    if ((type.kind == Kind::ObjectArray || type.kind == Kind::StructArray) &&
        (type.token >> 24) == 2u && (type.token & 0xFFFFFFu) <= rid_mask) {
        return local_array_ref_tag | (type.token & rid_mask);
    }
    return UINT32_MAX;
}

inline Type reference_address_pointee(const Module& module, uint32_t token) {
    if (!token) return {Kind::String};
    if (token <= UINT16_MAX) {
        const auto kind = static_cast<Kind>(token);
        if (kind == Kind::Object) return {Kind::Object};
        for (const auto& item : builtin_arrays) {
            if (item.kind == kind) return {kind};
        }
        return {};
    }
    if ((token >> 24) == 2u) {
        const auto t = module.type(token);
        if (t.kind == Kind::Object || t.kind == Kind::Delegate || t.kind == Kind::Exception) return t;
        return {};
    }
    if ((token & 0xC0000000u) == local_array_ref_tag) {
        const uint32_t def = 0x02000000u | (token & rid_mask);
        const auto it = module.classes.find(def);
        if (it == module.classes.end() || it->second.generic) return {};
        if (it->second.value_type) {
            return module.type(def) == Type{Kind::Struct, def} ? Type{Kind::StructArray, def} : Type{};
        }
        return local_reference_vector(module.classes, def);
    }
    return {};
}

inline Type out_address_type(const Module& module, uint16_t code) {
    if (is_primitive_code(code)) {
        switch (code) {
        case 0x08u: return {Kind::ByRef};
        case 0x03u: return {Kind::CharAddress};
        case 0x02u: case 0x04u: case 0x05u: case 0x06u: case 0x07u: case 0x09u:
            return {Kind::ByRef, code};
        case 0x0Au: case 0x0Bu: case 0x0Cu: case 0x0Du:
            return {Kind::NativeAddress, code};
        case 0x18u: case 0x19u:
            return {sizeof(void*) == 4 ? Kind::ByRef : Kind::NativeAddress, code};
        case 0x0Eu: return {Kind::ReferenceAddress, 0u};
        case 0x1Cu: return {Kind::ReferenceAddress, static_cast<uint32_t>(Kind::Object)};
        default: return {};
        }
    }
    if (code >= array_base && code < array_base + std::size(builtin_arrays))
        return {Kind::ReferenceAddress, static_cast<uint32_t>(builtin_arrays[code - array_base].kind)};
    if (code >= int_pair_base && code < int_pair_base + 4u)
        return address_type(code_to_int_pair(code));
    switch (code) {
    case decimal_code:     return {Kind::DecimalAddress};
    case date_time_code:   return {Kind::DateTimeAddress};
    case time_span_code:   return {Kind::TimeSpanAddress};
    case guid_code:        return {Kind::GuidAddress};
    case date_only_code:   return {Kind::DateOnlyAddress};
    case time_only_code:   return {Kind::TimeOnlyAddress};
    case date_offset_code: return {Kind::DateTimeOffsetAddress};
    default: break;
    }
    if ((code & 0xC000u) == local_def_tag) {
        const uint32_t def = 0x02000000u | (code & rid_mask);
        if (!is_local_def_supported(module, def)) return {};
        if (const auto tag = enum_storage_tag(module, def)) {
            return {tag >= 10u ? Kind::NativeAddress : Kind::ByRef, def};
        }
        const auto t = module.type(def);
        if (t.kind == Kind::Struct) return {Kind::StructAddress, def};
        if (t.kind == Kind::Object || t.kind == Kind::Delegate || t.kind == Kind::Exception)
            return {Kind::ReferenceAddress, def};
        return {};
    }
    if ((code & 0xC000u) == local_arr_tag) {
        const auto t = value_type(module, code);
        if (t.kind == Kind::Void) return {};
        return {Kind::ReferenceAddress, local_array_ref_tag | (code & rid_mask)};
    }
    if ((code & 0xF000u) == nested_pair_tag) {
        const auto t = value_type(module, code);
        return t.kind == Kind::ClosedPair ? Type{Kind::ClosedPairAddress, t.token} : Type{};
    }
    return {};
}

// Address type corresponding to a substituted generic parameter (used for out K / out V in generic helpers).
inline Type byref_of_generic_argument(const Module& module, Type target) {
    const auto code = encode_type(module, target);
    return code ? out_address_type(module, code) : Type{};
}

inline bool valid_pair(const Module& module, Type pair) {
    const auto [k, v] = split_pair(pair);
    return k && v && value_type(module, k).kind != Kind::Void && value_type(module, v).kind != Kind::Void;
}

inline bool is_closed_pair_ref(const Module& module, uint32_t token) {
    return (token >> 24) == 1u &&
           runtime_type(module, token & 0xFFFFFFu, "KeyValuePair`2", map_namespace);
}

inline uint32_t find_runtime_ref(const Module& module, std::string_view name,
                                 std::string_view ns = "System") {
    for (uint32_t rid = 1; rid <= module.tables.count(1); ++rid) {
        if (runtime_type(module, rid, name, ns)) return 0x01000000u | rid;
    }
    return 0;
}

inline metadata::TypeNode to_type_node(const Module& module, uint16_t code) {
    using E = metadata::ElementType;
    metadata::TypeNode node{};
    if (is_primitive_code(code)) {
        node.kind = static_cast<E>(code);
        return node;
    }
    if (code >= array_base && code < array_base + std::size(builtin_arrays)) {
        node.kind = E::SzArray;
        node.children.emplace_back().kind = static_cast<E>(builtin_arrays[code - array_base].element);
        return node;
    }
    if ((code & 0xC000u) == local_def_tag) {
        const uint32_t def = 0x02000000u | (code & rid_mask);
        const auto it = module.classes.find(def);
        if (it == module.classes.end()) return {};
        const bool is_val = it->second.value_type || enum_storage_tag(module, def) != 0;
        node.kind = is_val ? E::ValueType : E::Class;
        node.type_token = def;
        return node;
    }
    if ((code & 0xC000u) == local_arr_tag) {
        const uint32_t def = 0x02000000u | (code & rid_mask);
        const auto it = module.classes.find(def);
        if (it == module.classes.end()) return {};
        node.kind = E::SzArray;
        auto& elem = node.children.emplace_back();
        elem.kind = it->second.value_type ? E::ValueType : E::Class;
        elem.type_token = def;
        return node;
    }
    if (code >= decimal_code && code <= date_offset_code) {
        const char* name = code == decimal_code ? "Decimal" :
            code == date_time_code ? "DateTime" : code == time_span_code ? "TimeSpan" :
            code == guid_code ? "Guid" : code == date_only_code ? "DateOnly" :
            code == time_only_code ? "TimeOnly" : "DateTimeOffset";
        const auto ref = find_runtime_ref(module, name);
        if (!ref) return {};
        node.kind = E::ValueType;
        node.type_token = ref;
        return node;
    }
    if ((code >= int_pair_base && code < int_pair_base + 4u) || (code & 0xF000u) == nested_pair_tag) {
        const auto ref = find_runtime_ref(module, "KeyValuePair`2", map_namespace);
        if (!ref) return {};
        const auto [k, v] = (code & 0xF000u) == nested_pair_tag
            ? std::make_pair(static_cast<uint16_t>((code >> 6) & 0x3Fu), static_cast<uint16_t>(code & 0x3Fu))
            : split_pair(code_to_int_pair(code));
        node.kind = E::GenericInst;
        auto& head = node.children.emplace_back();
        head.kind = E::ValueType;
        head.type_token = ref;
        node.children.push_back(to_type_node(module, k));
        node.children.push_back(to_type_node(module, v));
        if (node.children[1].kind == E{} || node.children[2].kind == E{}) return {};
        return node;
    }
    return {};
}

// Parse a KeyValuePair<TKey, TValue> TypeSpec in the caller module (with optional
// caller generic scopes) and return its canonical Type (IntPair or ClosedPair).
inline Type parse_pair_spec(const Module& module, uint32_t spec_token,
                            const std::vector<Type>* methods = nullptr,
                            const std::vector<Type>* types = nullptr) {
    if ((spec_token >> 24) != 27u) return {};
    const uint32_t rid = spec_token & 0xFFFFFFu;
    if (!rid || rid > module.tables.count(27)) return {};
    const metadata::GenericScope scope{
        static_cast<uint32_t>(types ? types->size() : 0u),
        static_cast<uint32_t>(methods ? methods->size() : 0u)};
    const auto spec = metadata::read_type_spec(module.pe, module.tables, spec_token, scope);
    const auto& node = spec.type;
    if (node.kind != metadata::ElementType::GenericInst || node.children.size() != 3) return {};
    const auto& head = node.children[0];
    if (head.kind != metadata::ElementType::ValueType || !is_closed_pair_ref(module, head.type_token))
        return {};
    const auto k = encode_node(module, node.children[1], methods, types);
    const auto v = encode_node(module, node.children[2], methods, types);
    const auto result = pair_type(k, v);
    return valid_pair(module, result) ? result : Type{};
}

}  // namespace kvp_slot

// Validated original CoreLib IL execution graph for closed
// System.Collections.Generic.KeyValuePair<TKey, TValue> construction,
// KeyValuePair.Create<TKey, TValue>, Key/Value getters, and Deconstruct.
class LinkedKeyValuePair final {
public:
    enum class Op : uint8_t { Ctor, Create, Key, Value, Deconstruct };
    enum class Step : uint8_t { None, FieldKey, FieldValue, CallCtor, CallKey, CallValue, StoreKey, StoreValue };
    struct Body {
        Function fn;
        std::vector<Step> steps;
    };

    LinkedKeyValuePair(const Module& core, uint32_t pair_type_def, uint32_t factory_type_def,
                       uint32_t target_method, const Call& call, Op op, uint16_t key_code, uint16_t val_code,
                       uint8_t key_narrow, uint8_t val_narrow, Type key_type, Type val_type);

    static Call candidate(const Module& caller, uint32_t token, const Function& scope,
                          Op& op, uint16_t& key_code, uint16_t& val_code);

    bool matches(const Call& other) const {
        return other.method == binding_.method && other.builtin == Builtin::LinkedKeyValuePair &&
               other.owner == binding_.owner && other.id == binding_.id &&
               other.signature.instance == binding_.signature.instance &&
               other.signature.result == binding_.signature.result &&
               other.signature.parameters == binding_.signature.parameters &&
               !other.specialization;
    }

    Op op() const { return op_; }
    bool constructs() const { return op_ == Op::Ctor; }
    bool creates() const { return op_ == Op::Create; }
    const Call& call() const { return binding_; }
    const Module& core() const { return core_; }
    const Body& body(size_t index) const { return bodies_.at(index); }
    uint16_t key_code() const { return key_code_; }
    uint16_t val_code() const { return val_code_; }
    uint8_t key_narrow() const { return key_narrow_; }
    uint8_t val_narrow() const { return val_narrow_; }
    Type key_type() const { return key_type_; }
    Type val_type() const { return val_type_; }
    Type pair_type() const { return op_ == Op::Create ? binding_.signature.result : binding_.owner; }
    size_t bytes() const { return bytes_; }

private:
    struct Binder;
    const Module& core_;
    Call binding_;
    Op op_;
    uint16_t key_code_;
    uint16_t val_code_;
    uint8_t key_narrow_;
    uint8_t val_narrow_;
    Type key_type_;
    Type val_type_;
    std::array<Body, 3> bodies_{};
    size_t bytes_ = 0;
};

}  // namespace novaclr::vm::typed

#endif
