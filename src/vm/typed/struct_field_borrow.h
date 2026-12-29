#ifndef NOVACLR_VM_TYPED_STRUCT_FIELD_BORROW_H
#define NOVACLR_VM_TYPED_STRUCT_FIELD_BORROW_H

#include "vm/typed/bind_extension.h"
#include "vm/typed/root_bind.h"

namespace novaclr::vm::typed::struct_field_borrow {

// Verification identities only. A live address retains its ValuePool
// slot and actual FieldDef, or its heap array and exact element index.
// Short tags encode STRING, SZARRAY I4 and SZARRAY OBJECT. None overlaps
// a local TypeDef (0x02) or a non-forwardable FieldDef (0x04).
inline constexpr Type object{Kind::StructReferenceAddress};
inline constexpr Type text{Kind::StructReferenceAddress, 0x0e};
inline constexpr Type vector{Kind::StructReferenceAddress, 0x1d08};
inline constexpr Type objects{Kind::StructReferenceAddress, 0x1d1c};

// The slot type stays fixed even after a whole-value replacement.
// Object[] has a zero vector token, so its byref needs its own short
// tag to keep it distinct from a borrow of a single Object field.
inline bool reference_vector(Type type) {
    return type == Type{Kind::ObjectArray} || typed_reference_vector(type) ||
           root_bind::wrapper_element(type) != Type{};
}

inline Type read_vector(Shape& source) {
    if (const auto weak = root_bind::read_wrapper_vector(source); weak != Type{}) return weak;
    auto cursor = source;
    uint32_t token = 0;
    if (!cursor.take({0x1d})) return {};
    if (const auto item = cursor.closed_local_reference(); item != Type{}) {
        const auto type = closed_reference_vector(source.module(), {Kind::TypeHandle, item.token});
        if (type != Type{}) source.commit(cursor);
        return type;
    }
    if (!cursor.take({0x12}) || !cursor.type_def(token)) return {};
    const auto& classes = source.module().classes;
    const auto found = classes.find(token);
    if (found == classes.end()) return {};
    const auto type = local_reference_vector(classes, token);
    if (type != Type{}) source.commit(cursor);
    return type;
}

inline Type pointee(Type address) {
    if (address == object) return {Kind::Object};
    if (address == text) return {Kind::String};
    if (address == vector) return {Kind::Array};
    if (address == objects) return {Kind::ObjectArray};
    if (address.kind == Kind::StructReferenceAddress && reference_vector({Kind::ObjectArray, address.token}))
        return {Kind::ObjectArray, address.token};
    if (address.kind == Kind::StructReferenceAddress && (address.token >> 24) == 2 &&
        (address.token & 0xffffffu)) return {Kind::Object, address.token};
    return {};
}

inline bool projected(Type address) {
    return pointee(address) != Type{};
}

// Match the same canonical raw slot on the field and in each direct
// MethodDef or local. Never infer its identity from the stored object.
inline Type read(Shape& source) {
    if (source.take({0x1c})) return object;
    if (source.take({0x0e})) return text;
    if (source.take({0x1d, 0x08})) return vector;
    if (source.take({0x1d, 0x1c})) return objects;
    if (const auto type = read_vector(source); type != Type{})
        return {Kind::StructReferenceAddress, type.token};
    auto cursor = source;
    uint32_t token = 0;
    if (!cursor.take({0x12}) || !cursor.type_def(token)) return {};
    const auto& classes = source.module().classes;
    const auto found = classes.find(token);
    if (found == classes.end() || found->second.generic || found->second.value_type ||
        found->second.delegate || (!found->second.is_interface && !found->second.instance_supported)) return {};
    source.commit(cursor);
    return {Kind::StructReferenceAddress, token};
}

}  // namespace novaclr::vm::typed::struct_field_borrow

#endif
