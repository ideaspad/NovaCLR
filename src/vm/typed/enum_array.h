#ifndef NOVACLR_VM_TYPED_ENUM_ARRAY_H
#define NOVACLR_VM_TYPED_ENUM_ARRAY_H

#include "vm/typed/array_identity.h"
#include "vm/typed/enum_bind.h"

namespace novaclr::vm::typed {

// Only the allocation and element instructions use primitive storage.
// Assignment and call signatures keep the exact local enum TypeDef.
inline const ArrayIdentity* enum_array_storage(const Module& module, uint32_t token) {
    const auto tag = enum_storage_tag(module, token);
    if (!tag) return nullptr;
    for (const auto& shape : array_identities) {
        if (shape.element == tag) return &shape;
    }
    return nullptr;
}

// Transient formatter boxes use the same storage table as array elements.
// The verifier checks the local TypeDef and value__ field against this tag.
inline uint8_t enum_box_storage(Type type) {
    if (type.token >> 24 != 2) return 0;
    for (const auto& shape : array_identities) {
        if (shape.element >= 4 && shape.element <= 11 && shape.element != 8 &&
            shape.element_kind == type.kind) return shape.element;
    }
    return 0;
}

inline bool enum_array_kind(Kind kind) {
    return kind == Kind::I8Array || kind == Kind::ByteArray || kind == Kind::I16Array || kind == Kind::U16Array ||
           kind == Kind::Array || kind == Kind::U32Array || kind == Kind::LongArray || kind == Kind::ULongArray;
}

inline bool local_enum_array(Type type) {
    return (type.token >> 24) == 2 && enum_array_kind(type.kind);
}

// Keep the TypeDef in the method instantiation. Only scalar locals and
// memory operations use the primitive tags expected by the frame.
inline Type enum_scalar_storage(uint8_t tag) {
    if (tag >= 10) return {Kind::I64, tag == 11 ? 11u : 0u};
    return {Kind::I32, tag == 8 ? 0u : tag};
}

// Only a matching closed ldobj/stobj/initobj can consume this borrow.
// Keep the array pool's address kind so live I4/U4 owners remain GC roots.
inline Type enum_element_address(uint8_t tag, uint32_t token) {
    return {tag < 8 ? Kind::NarrowElementAddress : tag < 10 ? Kind::ByRef : Kind::NativeAddress, token};
}

inline uint32_t enum_element_instruction(uint8_t element, bool store) {
    if (store) return 0x9cu + ((element - 4u) / 2u);
    return element >= 10 ? 0x96u : 0x90u + (element - 4u);
}

// I4 and U4 have the same stack bits. Keep both load forms for an
// existing I4 enum. ECMA-335 uses a single load for I8 and U8.
inline bool enum_element_opcode(uint8_t element, uint32_t op, bool store) {
    return op == enum_element_instruction(element, store) || (!store && element == 8 && op == 0x95);
}

}  // namespace novaclr::vm::typed

#endif
