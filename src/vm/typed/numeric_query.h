#ifndef NOVACLR_VM_TYPED_NUMERIC_QUERY_H
#define NOVACLR_VM_TYPED_NUMERIC_QUERY_H

#include "vm/typed/bind_extension.h"

namespace novaclr::vm::typed::numeric_query {

// The low byte holds the exact scalar element tag (VALUETYPE for Decimal).
// Int32 uses IntEnumerable. A plain Int64 tag identifies a deferred
// projection, distinct from a concrete LongArray and a nullable query.
constexpr uint32_t optional = 0x100;
constexpr uint32_t parallel = 0x200;
inline bool scalar(uint32_t tag) {
    return tag == 8 || tag == 10 || tag == 12 || tag == 13 || tag == 17;
}

inline uint32_t read_scalar(Shape& shape) {
    for (const auto tag : {8u, 10u, 12u, 13u})
        if (shape.take({static_cast<uint8_t>(tag)})) return tag;
    return shape.take({0x11}) && shape.runtime("Decimal") ? 17u : 0u;
}

// These extra nullable payloads have no matching numeric LINQ overloads.
inline bool nullable_i4(uint32_t tag) {
    return (tag >= 3 && tag <= 7) || tag == 9;
}

inline uint32_t read_nullable_scalar(Shape& shape) {
    for (const auto tag : {3u, 4u, 5u, 6u, 7u, 9u})
        if (shape.take({static_cast<uint8_t>(tag)})) return tag;
    return shape.take({0x0b}) ? 0x0bu : read_scalar(shape);
}

inline uint32_t read_tag(Shape& shape) {
    if (!shape.take({0x15, 0x11})) return read_scalar(shape);
    if (!shape.runtime("Nullable`1") || !shape.take({1})) return 0;
    const auto scalar_tag = read_scalar(shape);
    return scalar_tag ? optional | scalar_tag : 0;
}

inline Type scalar_type(uint32_t tag) {
    switch (tag) {
    case 8: return {Kind::I32};
    case 10: return {Kind::I64};
    case 12: return {Kind::F32};
    case 13: return {Kind::F64};
    case 17: return {Kind::Decimal};
    default: return {};
    }
}

// Only these nullable payloads have exact, reversible GC box tags.
// Decimal uses a separate value pool and must not travel through an Int64 box.
inline Type nullable_box(Type value) {
    if (value == Type{Kind::NullableBool}) return {Kind::Boolean};
    if (value.kind != Kind::NullableNumeric) return {};
    if (value.token == 0x03) return {Kind::Character};
    if (value.token == 0x04) return {Kind::I8};
    if (value.token == 0x05) return {Kind::U8};
    if (value.token == 0x06) return {Kind::I16};
    if (value.token == 0x07) return {Kind::U16};
    if (value.token == 0x09) return {Kind::U32};
    if (value.token == 0x0b) return {Kind::U64};
    const auto type = scalar_type(value.token);
    if (type.kind == Kind::I64 || type.kind == Kind::F32 || type.kind == Kind::F64) return type;
    return {};
}

inline Type value_type(uint32_t tag) {
    if (!(tag & optional)) return scalar_type(tag);
    if (tag == (optional | 8)) return {Kind::NullableInt};
    return {Kind::NullableNumeric, tag & ~optional};
}

inline Type nullable_array(Type value) {
    if (value == Type{Kind::NullableInt}) return {Kind::NullableIntegerArray, 8};
    if (value == Type{Kind::NullableNumeric, 10}) return {Kind::NullableIntegerArray, 10};
    return {};
}

inline uint32_t projection(Shape& shape) {
    if (!shape.take({0x15, 0x12}) || !shape.runtime("Func`2") || !shape.take({2, 8})) return 0;
    const auto tag = read_tag(shape);
    return tag == 8 ? 0 : tag;
}

inline uint32_t selector(const Module& module, uint32_t rid) {
    const auto& tables = module.tables;
    if (!rid || rid > tables.count(27)) return 0;
    Shape shape(module, tables.blob(tables.get(27, rid, 0)));
    const auto tag = projection(shape);
    return shape.end() ? tag : 0;
}

}  // namespace novaclr::vm::typed::numeric_query
#endif
