#ifndef NOVACLR_VM_TYPED_BOXED_ADDRESS_H
#define NOVACLR_VM_TYPED_BOXED_ADDRESS_H

#include "vm/typed/plan.h"

namespace novaclr::vm::typed {

// Project an exact substituted CLI element to the same operand as its TypeRef.
Type closed_box_operand(Type type);

namespace boxed_address {

// Int32 keeps its existing ByRef path, including its established call rules.
inline bool supports(Type type) {
    return !type.token && ((boxable(type.kind) && type.kind != Kind::I32) ||
           type.kind == Kind::HalfBits || type.kind == Kind::I64 || type.kind == Kind::U64 ||
           type.kind == Kind::F32 || type.kind == Kind::F64 || native_box(type.kind));
}

inline Type address(Type type) {
    return {Kind::BoxAddress, static_cast<uint32_t>(type.kind)};
}

inline Kind stack(Kind kind) {
    return boxable(kind) ? Kind::I32 : wide_box_stack(kind);
}

inline bool narrow(Kind kind) {
    return boxable(kind) || kind == Kind::HalfBits;
}

inline bool store(uint32_t op) {
    return (op >= 0x52 && op <= 0x57) || op == 0xdf || op == 0x81;
}

inline bool access(uint32_t op) {
    return (op >= 0x46 && op <= 0x4f) || op == 0x71 || store(op);
}

// ldobj/stobj name the exact closed value type. Indirect opcodes also
// distinguish native integers from fixed widths and signed narrow reads.
inline bool matches(Kind kind, uint32_t op, Type operand) {
    if (!supports({kind})) return false;
    switch (op) {
    case 0x71: case 0x81: return operand == Type{kind};
    case 0x46: return kind == Kind::I8;
    case 0x47: return kind == Kind::U8 || kind == Kind::Boolean;
    case 0x48: return kind == Kind::I16;
    case 0x49: return kind == Kind::U16 || kind == Kind::Character;
    case 0x4b: case 0x54: return kind == Kind::U32;
    case 0x4c: case 0x55: return kind == Kind::I64 || kind == Kind::U64;
    case 0x4d: case 0xdf: return native_box(kind);
    case 0x4e: case 0x56: return kind == Kind::F32;
    case 0x4f: case 0x57: return kind == Kind::F64;
    case 0x52: return kind == Kind::I8 || kind == Kind::U8 || kind == Kind::Boolean;
    case 0x53: return kind == Kind::I16 || kind == Kind::U16 || kind == Kind::Character;
    default: return false;
    }
}

} // namespace boxed_address
} // namespace novaclr::vm::typed
#endif
