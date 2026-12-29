#ifndef NOVACLR_VM_TYPED_NFLOAT_H
#define NOVACLR_VM_TYPED_NFLOAT_H

#include "vm/typed/bind_extension.h"
#include "vm/typed/numbers.h"

#include <string>

namespace novaclr::vm::typed {

inline bool nfloat_ref(const Module& module, uint32_t rid) {
    return assembly_type_ref(module, rid, "NFloat", "System.Runtime.InteropServices",
                             "System.Runtime.InteropServices, Version=10.0.0.0, Culture=neutral, "
                             "PublicKeyToken=b03f5f7f11d50a3a, Flags=0");
}

inline bool nfloat_type(Shape& shape) {
    uint32_t token = 0;
    return shape.take({0x11}) && shape.type_ref(token) && nfloat_ref(shape.module(), token & 0xffffffu);
}

constexpr uint8_t nfloat_tag = 0x84;
constexpr Type nfloat_address{Kind::NativeAddress, 0x104u};

enum class NFloatOp : uint32_t {
    None, Construct, Value, Compare, Equals, CompareObject, EqualsObject, Hash,
    Text, Parse, TryParse, TryFormat
};

inline NFloatOp nfloat_operation(const Call& call) {
    // The low byte is the exact scalar family. Only NFloat's instance and
    // text operations have this high-byte discriminator.
    return call.builtin == Builtin::MathScalar && (call.id & 0xff0000ffu) == (0xf0000000u | nfloat_tag)
        ? static_cast<NFloatOp>((call.id >> 8) & 0xffffu) : NFloatOp::None;
}

bool bind_constrained_nfloat(const Module& module, uint32_t token, uint32_t constraint, Call& result);
Number nfloat_instance(NFloatOp op, Number receiver, Number argument);
Number nfloat_parse(std::u16string_view input, uint32_t style);
// Family marker in the low byte. The next byte retains the exact ECMA
// primitive type or the Half tag so a narrow result cannot change width.
constexpr uint32_t scalar_input_tag = 0x86;
inline uint8_t scalar_input_type(const Call& call) {
    return call.builtin == Builtin::MathScalar && (call.id & 0xffu) == scalar_input_tag
        ? static_cast<uint8_t>(call.id >> 8) : 0;
}
Number scalar_parse(std::u16string_view input, uint32_t style, uint8_t tag);

std::u16string nfloat_format(uint64_t bits, std::u16string_view spec);

}  // namespace novaclr::vm::typed

#endif
