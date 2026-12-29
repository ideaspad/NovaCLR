#ifndef NOVACLR_VM_TYPED_IMPORTED_INSTANCE_H
#define NOVACLR_VM_TYPED_IMPORTED_INSTANCE_H

#include "vm/typed/bind_extension.h"

namespace novaclr::vm::typed {

// Caller-relative keys use a TypeRef RID and an exact argument code.
// Codes 16..19 are unused by the supported single-argument forms.
inline constexpr uint32_t imported_instance_tag = 0xe6000000u;
inline constexpr uint32_t imported_member_mask = 0xfffu;

// Imported closed classes replace the defining plan's owner ordinal with
// a caller projection. Erased Object still needs the same GC slot and the
// separate string ID. A field with an exact reference type stays one slot.
inline bool erased_object_field(const Field& field) {
    return field.type == Type{Kind::Object} && (field.owner_instance ||
        ((field.owner & 0xff000000u) == imported_instance_tag && (field.definition >> 24) == 4));
}

struct ImportedInstance {
    uint32_t owner = 0;
    uint32_t key = 0;
    std::vector<Type> arguments;
};

inline uint32_t imported_pair_code(const std::vector<Type>& types) {
    if (types.size() != 2) return 0;
    uint32_t code = 4;
    for (const auto type : types) {
        if (type != Type{Kind::I32} && type != Type{Kind::String}) return 0;
        code = (code << 1) | (type.kind == Kind::String ? 1u : 0u);
    }
    return code;
}

inline std::vector<Type> imported_pair_types(uint32_t code) {
    if (code < 16 || code > 19) return {};
    return {{code & 2u ? Kind::String : Kind::I32}, {code & 1u ? Kind::String : Kind::I32}};
}

inline bool read_imported_pair(Shape& shape, std::vector<Type>& types) {
    auto probe = shape;
    if (!probe.take({2})) return false;
    std::vector<Type> resolved;
    for (size_t index = 0; index < 2; ++index) {
        if (probe.take({8})) resolved.push_back({Kind::I32});
        else if (probe.take({14})) resolved.push_back({Kind::String});
        else return false;
    }
    shape.commit(probe);
    types = std::move(resolved);
    return true;
}

// The three generic vector arguments already have exact traced storage.
inline Type imported_vector(Type argument) {
    if (argument == Type{Kind::I32}) return {Kind::Array};
    if (argument == Type{Kind::String}) return {Kind::StringArray};
    if (argument == Type{Kind::Object}) return {Kind::ObjectArray};
    return {};
}

// A nested application type H<G<P>> keeps both caller TypeRefs. Single
// argument and pair codes are below 0x100, named arguments start at 0x800.
// The intervening ranges hold a checked inner RID and its exact leaf kind.
struct ImportedLeaf {
    uint8_t element;
    uint32_t code;
    Kind kind;
};

inline constexpr ImportedLeaf imported_leaves[] = {
    {8, 8, Kind::I32}, {14, 14, Kind::String}, {28, 28, Kind::Object},
    {8, 29, Kind::Array}, {14, 30, Kind::StringArray}, {28, 31, Kind::ObjectArray}
};
static_assert(sizeof(imported_leaves) / sizeof(ImportedLeaf) < 8);

inline ImportedInstance imported_instance(Shape& shape) {
    auto probe = shape;
    ImportedInstance result;
    if (!probe.take({0x12}) || !probe.type_ref(result.owner) ||
        (result.owner & 0xffffffu) > imported_member_mask) return {};
    if (read_imported_pair(probe, result.arguments)) {
        result.key = imported_instance_tag | ((result.owner & imported_member_mask) << 12) |
                     imported_pair_code(result.arguments);
        shape.commit(probe);
        return result;
    }
    if (!probe.take({1})) return {};
    uint32_t inner = 0;
    if (probe.take({0x15, 0x12}) && (!probe.type_ref(inner) || !(inner & 0xffu) ||
        (inner & 0xffffffu) > 0xffu || !probe.take({1}))) return {};
    Type argument{};
    const bool vector = probe.take({0x1d});
    uint32_t code = 0;
    uint32_t index = 0;
    for (const auto& leaf : imported_leaves) {
        ++index;
        if (vector != (leaf.code >= 29) || !probe.take({leaf.element})) continue;
        code = leaf.code;
        argument = {leaf.kind};
        break;
    }
    if (inner) {
        if (!code) return {};
        argument = {Kind::Object, imported_instance_tag | ((inner & 0xffu) << 12) | code};
        code = (index << 8) | (inner & 0xffu);
    } else if (!code) {
        uint32_t token = 0;
        if (vector || !probe.take({0x12}) || !probe.type_ref(token) || (token & 0xffffffu) > 0x7ffu) return {};
        code = 0x800u | (token & 0x7ffu);
        argument = {Kind::Object, token};
    }
    result.arguments.push_back(argument);
    result.key = imported_instance_tag | ((result.owner & imported_member_mask) << 12) | code;
    shape.commit(probe);
    return result;
}

}  // namespace novaclr::vm::typed

#endif
