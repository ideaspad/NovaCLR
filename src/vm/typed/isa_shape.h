#ifndef NOVACLR_VM_TYPED_ISA_SHAPE_H
#define NOVACLR_VM_TYPED_ISA_SHAPE_H

#include "vm/typed/bind_extension.h"
#include "vm/typed/hardware.h"

namespace novaclr::vm::typed {
// Low bits identify pointer operands. No pointer is ever materialized or
// dereferenced on an unavailable instruction. Bit 5 requests scale validation.
inline constexpr uint32_t isa_gather_scale = 1u << 5;

namespace isa_detail {

// Slot identities are independent of the order of TypeRefs or TypeSpecs in a
// particular image. Distinguish the five vector families, all twelve numeric
// element types and a single vector from a homogeneous tuple of two to four.
struct Element {
    uint8_t tag;
    std::string_view name;
};
inline constexpr Element elements[] = {
    {4, "SByte"}, {5, "Byte"}, {6, "Int16"}, {7, "UInt16"}, {8, "Int32"}, {9, "UInt32"},
    {10, "Int64"}, {11, "UInt64"}, {12, "Single"}, {13, "Double"}, {0x18, "IntPtr"}, {0x19, "UIntPtr"}
};
inline constexpr std::string_view families[] = {
    "Vector64`1", "Vector128`1", "Vector256`1", "Vector512`1", "Vector`1"
};
inline constexpr uint32_t element_count = sizeof(elements) / sizeof(elements[0]);
inline constexpr uint32_t family_count = sizeof(families) / sizeof(families[0]);
inline constexpr uint32_t vector_count = family_count * element_count;

inline uint32_t vector_token(Shape& shape) {
    auto cursor = shape;
    uint32_t ref = 0;
    if (!cursor.take({0x15, 0x11}) || !cursor.type_ref(ref) || !cursor.take({1})) return 0;
    const auto rid = ref & 0xffffff;
    const auto& module = cursor.module();
    const auto& tables = module.tables;
    const auto name = tables.string(tables.get(1, rid, 1));
    uint32_t family = 0;
    while (family < family_count && name != families[family]) ++family;
    if (family == family_count) return 0;
    if (family == family_count - 1) {
        constexpr auto vectors = "System.Numerics.Vectors, Version=10.0.0.0, Culture=neutral, "
                                 "PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
        if (!assembly_type_ref(module, rid, name, "System.Numerics", vectors)) return 0;
    } else if (!assembly_type_ref(module, rid, name, hardware_detail::ns, hardware_detail::assembly)) {
        return 0;
    }
    for (uint32_t index = 0; index < element_count; ++index) {
        if (cursor.take({elements[index].tag})) {
            shape.commit(cursor);
            return family * element_count + index + 1;
        }
    }
    return 0;
}

inline uint8_t tuple_prefix(Shape& shape) {
    for (uint8_t arity = 2; arity <= 4; ++arity) {
        auto cursor = shape;
        char name[] = "ValueTuple`2";
        name[sizeof(name) - 2] = static_cast<char>('0' + arity);
        if (cursor.take({0x15, 0x11}) && cursor.runtime(name) && cursor.take({arity})) {
            shape.commit(cursor);
            return arity;
        }
    }
    return 0;
}

}  // namespace isa_detail

inline constexpr bool valid_isa_token(uint32_t token) {
    return token != 0 && token <= 4 * isa_detail::vector_count;
}

// Probe transactionally. In particular, leave ordinary ValueTuple<T,...>
// untouched for the existing scalar tuple decoder.
inline bool isa_value(Shape& shape, Type& type) {
    auto cursor = shape;
    const auto arity = isa_detail::tuple_prefix(cursor);
    const auto vector = isa_detail::vector_token(cursor);
    if (!vector) return false;
    for (uint8_t i = 1; i < arity; ++i) {
        if (isa_detail::vector_token(cursor) != vector) return false;
    }
    type = {Kind::IsaValue, vector + (arity ? arity - 1u : 0u) * isa_detail::vector_count};
    shape.commit(cursor);
    return true;
}

inline Type isa_operand_type(const Module& module, uint32_t token) {
    const auto row = token & 0xffffff;
    if (token >> 24 != 27 || !row || row > module.tables.count(27)) return {};
    Shape shape(module, module.tables.blob(module.tables.get(27, row, 0)));
    Type type;
    if (!isa_value(shape, type) || !shape.end()) return {};
    return type;
}

}  // namespace novaclr::vm::typed

#endif
