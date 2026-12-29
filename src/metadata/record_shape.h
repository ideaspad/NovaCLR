#ifndef NOVACLR_METADATA_RECORD_SHAPE_H
#define NOVACLR_METADATA_RECORD_SHAPE_H

#include "metadata/type_spec.h"

#include <cstddef>
#include <cstdint>

namespace novaclr::metadata::record_shape {

// Private projections, never ECMA-335 element tags. A TypeRef lookup
// supplies a definition (F0 for a pair, F1..F7 for tuples). Only a
// validated tree can specialize it. Ordering is always Item1, Item2.
inline constexpr uint8_t int_pair = 0xf0;
inline constexpr uint8_t i4 = static_cast<uint8_t>(ElementType::I4);
inline constexpr uint8_t i8 = static_cast<uint8_t>(ElementType::I8);

constexpr bool is_pair(uint32_t tag) {
    return tag == int_pair || tag == 0xe1 || tag == 0xe4 || tag == 0xe5;
}
constexpr bool is_tuple(uint32_t tag) {
    // D0 and D5 are homogeneous pairs. Preserve their existing paths.
    return tag > 0xd0 && tag < 0xe0 && tag != 0xd5;
}
constexpr uint8_t definition(uint8_t tag) {
    return is_pair(tag) ? int_pair : is_tuple(tag) ? int_pair + 2 : tag;
}
constexpr uint8_t arity(uint8_t tag) {
    const auto base = definition(tag);
    return base == int_pair ? 2 : base > int_pair && base <= int_pair + 7
        ? static_cast<uint8_t>(base - int_pair) : 0;
}
constexpr uint8_t pair_tag(uint8_t first, uint8_t second) {
    if ((first != i4 && first != i8) || (second != i4 && second != i8)) return 0;
    if (first == i4 && second == i4) return int_pair;
    return static_cast<uint8_t>(0xe0u | (first == i8 ? 1u : 0u) | (second == i8 ? 4u : 0u));
}
constexpr uint8_t pair_element(uint8_t tag, size_t index) {
    if (!is_pair(tag) || index > 1) return 0;
    return tag & (index ? 4 : 1) ? i8 : i4;
}

// Two bits per field. Values 0/1 are Int32/Int64, 2/3 a mixed pair
// in one of its two orders. A nested field must itself be a flat mixed
// tuple, so recursive decoding never exceeds two constructed nodes deep.
constexpr uint8_t tuple_tag(uint8_t first, uint8_t second) {
    const auto field = [](uint8_t value) {
        return value == i4 ? 0 : value == i8 ? 1 : value == 0xd1 ? 2 : value == 0xd4 ? 3 : -1;
    };
    const auto a = field(first);
    const auto b = field(second);
    if (a < 0 || b < 0 || (a == 1 && b == 1)) return 0;
    return !a && !b ? int_pair + 2 : static_cast<uint8_t>(0xd0 | a | (b << 2));
}
constexpr uint8_t tuple_element(uint8_t tag, size_t index) {
    if (!is_tuple(tag) || index > 1) return 0;
    constexpr uint8_t children[] = {i4, i8, 0xd1, 0xd4};
    return children[(tag >> (index ? 2 : 0)) & 3];
}
constexpr uint8_t element(uint8_t tag, size_t index) {
    if (is_pair(tag)) return pair_element(tag, index);
    if (is_tuple(tag)) return tuple_element(tag, index);
    return index < arity(tag) ? i4 : 0;
}

inline bool record_head(const TypeNode& node) {
    if (node.kind != ElementType::GenericInst || node.children.size() < 2 ||
        node.children.size() > 8 || node.type_token) return false;
    const auto& head = node.children.front();
    return head.kind == ElementType::ValueType && (head.type_token >> 24) == 1 &&
           (head.type_token & 0xffffffu) && head.children.empty();
}

// Keep a single original TypeRef per closure. Nested tuples require
// that same token in the same scope. The caller verifies the module
// identity before binding a definition or propagating this shape.
template<class Leaf>
uint8_t project(const TypeNode& node, uint8_t base, Leaf leaf) {
    const auto& parts = node.children;
    if (!record_head(node) || base != definition(base) || arity(base) != parts.size() - 1) return 0;
    const auto scalar = [&](const TypeNode& part) -> uint8_t {
        if (!part.children.empty() || part.type_token) return 0;
        const auto tag = leaf(part);
        return tag == i4 || tag == i8 ? tag : 0;
    };
    if (base == int_pair) return pair_tag(scalar(parts[1]), scalar(parts[2]));
    if (base != int_pair + 2) {
        for (size_t i = 1; i < parts.size(); ++i)
            if (scalar(parts[i]) != i4) return 0;
        return base;
    }
    const auto field = [&](const TypeNode& part) -> uint8_t {
        if (part.kind != ElementType::GenericInst) return scalar(part);
        const auto& inner = part.children;
        if (!record_head(part) || inner.size() != 3 || inner[0].type_token != parts[0].type_token) return 0;
        return tuple_tag(scalar(inner[1]), scalar(inner[2]));
    };
    return tuple_tag(field(parts[1]), field(parts[2]));
}

inline uint8_t closed(const TypeNode& node, uint8_t base) {
    return project(node, base, [](const TypeNode& part) { return static_cast<uint8_t>(part.kind); });
}

}  // namespace novaclr::metadata::record_shape

#endif
