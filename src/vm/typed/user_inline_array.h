#ifndef NOVACLR_VM_TYPED_USER_INLINE_ARRAY_H
#define NOVACLR_VM_TYPED_USER_INLINE_ARRAY_H

#include "bcl/net10/corelib.h"
#include "metadata/type_spec.h"
#include "vm/typed/plan.h"
#include "vm/typed/type_attributes.h"

#include <cstdint>
#include <string_view>

namespace novaclr::vm::typed::user_inline_array {

inline constexpr uint32_t max_length = 4096;

enum class Op : uint32_t {
    ElementRef = 1,
    FirstElementRef = 2,
    AsSpan = 3,
    AsReadOnlySpan = 4,
    ElementRefReadOnly = 5,
    FirstElementRefReadOnly = 6,
};

struct Info {
    uint32_t type_def = 0;
    uint32_t length = 0;
    uint8_t element_tag = 0;  // 0 for open generic InlineArray<T>
    bool generic = false;
};

inline constexpr bool supported_element_tag(uint8_t tag) noexcept {
    switch (tag) {
    case 2: case 3: case 4: case 5: case 6: case 7:
    case 8: case 10: case 11: case 12: case 13:
    case 14: case 28:
        return true;
    default:
        return false;
    }
}

inline constexpr uint32_t encode_token(uint32_t type_def, uint8_t element_tag) noexcept {
    return (static_cast<uint32_t>(element_tag) << 24) | (type_def & 0xffffffu);
}

inline constexpr uint8_t element_tag(uint32_t token) noexcept {
    return static_cast<uint8_t>(token >> 24);
}

inline constexpr uint32_t type_def_token(uint32_t token) noexcept {
    return 0x02000000u | (token & 0xffffffu);
}

inline constexpr Type span_type(uint8_t tag, bool readonly) noexcept {
    switch (tag) {
    case 8: return {readonly ? Kind::ReadOnlySpan : Kind::Span};
    case 5: return {readonly ? Kind::ReadOnlyByteSpan : Kind::ByteSpan};
    case 3: return {readonly ? Kind::ReadOnlyCharSpan : Kind::CharSpan};
    case 12: return {readonly ? Kind::ReadOnlySingleSpan : Kind::SingleSpan};
    case 2: case 4: case 6: case 7: case 10: case 11: case 13:
        return {readonly ? Kind::ReadOnlyNumericSpan : Kind::NumericSpan, tag};
    case 14: return readonly ? Type{Kind::ReadOnlyStringSpan} : Type{};
    case 28: return readonly ? Type{Kind::ReadOnlyObjectSpan} : Type{};
    default: return {};
    }
}

inline constexpr Type element_address_type(uint8_t tag) noexcept {
    switch (tag) {
    case 8: return {Kind::ByRef};
    case 5: return {Kind::ByteAddress};
    case 3: return {Kind::CharAddress};
    case 12: return {Kind::SingleAddress};
    case 2: case 4: case 6: case 7:
        return {Kind::NarrowElementAddress, tag};
    case 10: case 11: case 13:
        return {Kind::NativeAddress, tag};
    case 14: return {Kind::StringElementAddress};
    case 28: return {Kind::ObjectElementAddress};
    default: return {};
    }
}

inline constexpr bool is_reference_element(uint8_t tag) noexcept {
    return tag == 14 || tag == 28;
}

inline bool find_attribute(const Module& module, uint32_t type_def, int32_t& length, size_t& attr_offset) {
    const auto rid = type_def & 0xffffffu;
    if ((type_def >> 24) != 2 || !rid || rid > module.tables.count(2)) return false;
    const auto& tables = module.tables;
    const auto owner = (rid << 5) | 3u;  // HasCustomAttribute.TypeDef
    const metadata::ByteReader bytes(module.image.bytes);
    bool found = false;
    for (uint32_t row = 1; row <= tables.count(12); ++row) {
        if (tables.get(12, row, 0) != owner) continue;
        const auto ctor = tables.get(12, row, 1);
        if ((ctor & 7u) != 3 || !(ctor >> 3) || (ctor >> 3) > tables.count(10)) continue;
        const auto parent = tables.get(10, ctor >> 3, 0);
        if ((parent & 7u) != 1 || !bcl::net10::is_runtime_ref(tables, parent >> 3, module.image.bytes,
                "System.Runtime.CompilerServices", "InlineArrayAttribute")) continue;
        const auto sig = tables.blob(tables.get(10, ctor >> 3, 2));
        if (tables.string(tables.get(10, ctor >> 3, 1)) != ".ctor" || sig.size != 4 ||
            bytes.read8(sig.offset) != 0x20 || bytes.read8(sig.offset + 1) != 1 ||
            bytes.read8(sig.offset + 2) != 1 || bytes.read8(sig.offset + 3) != 8) {
            throw metadata::ParseError{3, tables.offset(12, row, 1), "invalid InlineArrayAttribute constructor"};
        }
        if (found) {
            throw metadata::ParseError{3, tables.offset(12, row, 1), "duplicate InlineArrayAttribute"};
        }
        const auto blob = tables.blob(tables.get(12, row, 2));
        attr_offset = blob.offset;
        if (blob.size != 8 || bytes.read16(blob.offset) != 0x0001u || bytes.read16(blob.offset + 6) != 0x0000u) {
            throw metadata::ParseError{3, blob.offset, "invalid InlineArrayAttribute blob"};
        }
        const uint32_t raw = bytes.read32(blob.offset + 2);
        length = raw <= INT32_MAX ? static_cast<int32_t>(raw) : -1 - static_cast<int32_t>(~raw);
        found = true;
    }
    return found;
}

inline bool has_attribute(const Module& module, uint32_t type_def) {
    int32_t length = 0;
    size_t offset = 0;
    return find_attribute(module, type_def, length, offset);
}

// Inspects a local TypeDef marked with [InlineArray(N)]. Returns true with
// populated Info if marked and valid; returns false if not marked; throws
// ParseError (status 3/5/7) if marked with invalid length/layout/fields.
inline bool inspect(const Module& module, uint32_t type_def, Info& out) {
    int32_t raw_length = 0;
    size_t attr_offset = 0;
    if (!find_attribute(module, type_def, raw_length, attr_offset)) return false;
    const auto rid = type_def & 0xffffffu;
    const auto& tables = module.tables;
    const auto at = tables.offset(2, rid, 0);
    if (raw_length <= 0) {
        throw metadata::ParseError{3, attr_offset, "invalid InlineArray length"};
    }
    if (static_cast<uint32_t>(raw_length) > max_length) {
        throw metadata::ParseError{7, attr_offset, "InlineArray length limit"};
    }
    const auto flags = tables.get(2, rid, 0);
    const auto base = tables.get(2, rid, 3);
    const bool is_value = (base & 3u) == 1 &&
        bcl::net10::is_runtime_ref(tables, base >> 2, module.image.bytes, "System", "ValueType");
    if (!is_value || (flags & 0x11a0u) != 0x100u) {
        throw metadata::ParseError{3, at, "InlineArray requires sealed System.ValueType"};
    }
    const auto layout_kind = flags & 0x18u;
    if (layout_kind == 0x10u || layout_kind == 0x18u) {
        throw metadata::ParseError{3, at, "InlineArray forbids explicit layout"};
    }
    if (byref_like_attribute(module.image, tables, type_def, [](uint32_t) {})) {
        throw metadata::ParseError{3, at, "InlineArray cannot be byref-like"};
    }
    uint32_t arity = 0;
    for (uint32_t row = 1; row <= tables.count(42); ++row) {
        if (tables.get(42, row, 2) == (rid << 1)) {
            if (tables.get(42, row, 0) != arity) {
                throw metadata::ParseError{3, tables.offset(42, row, 0), "invalid InlineArray generic parameter"};
            }
            ++arity;
        }
    }
    if (arity > 1) {
        throw metadata::ParseError{5, at, "unsupported InlineArray generic arity"};
    }
    const auto first = tables.get(2, rid, 4);
    const auto limit = rid == tables.count(2) ? tables.count(4) + 1 : tables.get(2, rid + 1, 4);
    uint32_t instance_field = 0;
    for (auto row = first; row < limit; ++row) {
        const auto fflags = tables.get(4, row, 0);
        if (fflags & 0x10u) continue;  // static fields are allowed by ECMA-335
        if (instance_field) {
            throw metadata::ParseError{3, tables.offset(4, row, 0), "InlineArray must declare exactly one instance field"};
        }
        instance_field = row;
    }
    if (!instance_field) {
        throw metadata::ParseError{3, at, "InlineArray must declare exactly one instance field"};
    }
    const auto fflags = tables.get(4, instance_field, 0);
    const auto fblob = tables.blob(tables.get(4, instance_field, 2));
    if ((fflags & 0x140u) || fblob.size < 2 || module.image.bytes[fblob.offset] != 6) {
        throw metadata::ParseError{3, tables.offset(4, instance_field, 0), "invalid InlineArray field signature"};
    }
    const auto node = metadata::decode_type_spec(
        module.image.bytes.data() + fblob.offset + 1, fblob.size - 1, fblob.offset + 1,
        {tables.count(2), tables.count(1), arity, 0});
    if (arity == 1) {
        if (node.kind != metadata::ElementType::Var || node.variable != 0) {
            throw metadata::ParseError{5, node.file_offset, "generic InlineArray field must be !0"};
        }
        out = {type_def, static_cast<uint32_t>(raw_length), 0, true};
        return true;
    }
    const auto tag = static_cast<uint8_t>(node.kind);
    if (!supported_element_tag(tag)) {
        throw metadata::ParseError{5, node.file_offset, "unsupported InlineArray element type"};
    }
    out = {type_def, static_cast<uint32_t>(raw_length), tag, false};
    return true;
}

inline bool valid_buffer_type(const Module& module, Type type, uint32_t* out_length = nullptr) {
    if (type.kind != Kind::InlineBuffer) return false;
    const uint8_t tag = element_tag(type.token);
    if (!supported_element_tag(tag)) return false;
    const uint32_t def = type_def_token(type.token);
    Info info{};
    if (!inspect(module, def, info)) return false;
    if (!info.generic && info.element_tag != tag) return false;
    if (out_length) *out_length = info.length;
    return true;
}

}  // namespace novaclr::vm::typed::user_inline_array

#endif
