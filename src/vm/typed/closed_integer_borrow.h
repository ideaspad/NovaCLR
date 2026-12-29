#ifndef NOVACLR_VM_TYPED_CLOSED_INTEGER_BORROW_H
#define NOVACLR_VM_TYPED_CLOSED_INTEGER_BORROW_H

#include "vm/typed/integer_borrows.h"

namespace novaclr::vm::typed {

// A closed generic variable keeps its CLI tag in Type.token. For ldobj and
// stobj the planner instead uses the same primitive projection as unbox.
// Both forms must demand exactly the same pointee from the caller.
inline Type closed_integer_borrow(Type type) {
    using Element = metadata::ElementType;
    constexpr auto native = sizeof(void*) == 4 ? Kind::ByRef : Kind::NativeAddress;
    if (type.kind == Kind::I32 && (narrow_integer_element(type.token) ||
        type.token == static_cast<uint32_t>(Element::U4))) return {Kind::ByRef, type.token};
    if (type == Type{Kind::I64}) return {Kind::NativeAddress, static_cast<uint32_t>(Element::I8)};
    if (type == Type{Kind::I64, static_cast<uint32_t>(Element::U8)}) return {Kind::NativeAddress, type.token};
    if (type.kind == (sizeof(void*) == 4 ? Kind::I32 : Kind::I64) &&
        (type.token == static_cast<uint32_t>(Element::NativeInt) ||
         type.token == static_cast<uint32_t>(Element::NativeUInt))) return {native, type.token};
    if (type.token) return {};
    switch (type.kind) {
    case Kind::I8: return {Kind::ByRef, static_cast<uint32_t>(Element::I1)};
    case Kind::U8: return {Kind::ByRef, static_cast<uint32_t>(Element::U1)};
    case Kind::I16: return {Kind::ByRef, static_cast<uint32_t>(Element::I2)};
    case Kind::U16: return {Kind::ByRef, static_cast<uint32_t>(Element::U2)};
    case Kind::U32: return {Kind::ByRef, static_cast<uint32_t>(Element::U4)};
    case Kind::U64: return {Kind::NativeAddress, static_cast<uint32_t>(Element::U8)};
    case Kind::BoxIntPtr: return {native, static_cast<uint32_t>(Element::NativeInt)};
    case Kind::BoxUIntPtr: return {native, static_cast<uint32_t>(Element::NativeUInt)};
    default: return {};
    }
}

// Re-project the exact local MethodDef in this body's method argument scope.
bool valid_closed_integer_signature(const Module& module, const Function& body);

}  // namespace novaclr::vm::typed

#endif
