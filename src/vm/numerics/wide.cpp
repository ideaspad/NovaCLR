#include "wide.h"

namespace novaclr::vm::numerics {
namespace {

constexpr uint64_t sign = uint64_t{1} << 63;

constexpr uint64_t magnitude(uint64_t bits) noexcept {
    return bits & sign ? 0 - bits : bits;
}

constexpr bool valid(Width width) noexcept {
    return width == Width::I32 || width == Width::I64;
}

constexpr uint64_t mask(unsigned width) noexcept {
    return UINT64_MAX >> (64 - width);
}

Fault checked(uint32_t opcode, uint64_t a, uint64_t b, uint64_t& value) noexcept {
    bool overflow;
    switch (opcode) {
    case 0xd6:  // add.ovf
        value = a + b;
        overflow = ((a ^ value) & (b ^ value) & sign) != 0;
        break;
    case 0xd7:
        value = a + b;
        overflow = value < a;
        break;
    case 0xd8: {  // mul.ovf: a negative product can have magnitude 2^63.
        const uint64_t limit = (a ^ b) & sign ? sign : sign - 1;
        const auto factor = magnitude(b);
        overflow = factor && magnitude(a) > limit / factor;
        value = a * b;
        break;
    }
    case 0xd9:
        overflow = b && a > UINT64_MAX / b;
        value = a * b;
        break;
    case 0xda:
        value = a - b;
        overflow = ((a ^ b) & (a ^ value) & sign) != 0;
        break;
    case 0xdb:
        overflow = a < b;
        value = a - b;
        break;
    default:
        return Fault::Unsupported;
    }
    return overflow ? Fault::Overflow : Fault::None;
}

struct Conversion {
    unsigned width;
    bool signed_target;
    bool checked;
    bool unsigned_source;
};

// For unchecked widening conv.i8 sign-extends and conv.u8 zero-extends.
// For conv.ovf.* the .un suffix controls the source independently.
Conversion decode(uint32_t opcode, unsigned native) noexcept {
    switch (opcode) {
    case 0x67: return {8, true, false, false};
    case 0x68: return {16, true, false, false};
    case 0x69: return {32, true, false, false};
    case 0x6a: return {64, true, false, false};
    case 0xd2: return {8, false, false, true};
    case 0xd1: return {16, false, false, true};
    case 0x6d: return {32, false, false, true};
    case 0x6e: return {64, false, false, true};
    case 0xd3: return {native, true, false, false};
    case 0xe0: return {native, false, false, true};
    case 0xd4: return {native, true, true, false};
    case 0xd5: return {native, false, true, false};
    case 0x8a: return {native, true, true, true};
    case 0x8b: return {native, false, true, true};
    default:
        // conv.ovf.i1/u1/.../i8/u8 are interleaved, while the .un family
        // lists four signed and then four unsigned destinations.
        if (opcode >= 0xb3 && opcode <= 0xba) {
            const auto i = opcode - 0xb3;
            return {8u << (i / 2), (i & 1) == 0, true, false};
        }
        if (opcode >= 0x82 && opcode <= 0x89) {
            const auto i = opcode - 0x82;
            return {8u << (i % 4), i < 4, true, true};
        }
        return {};
    }
}

}  // namespace

Fault evaluate_wide(ir::Op op, uint64_t a, uint64_t b, uint32_t immediate,
                    Integer& out) noexcept {
    using ir::Op;
    const auto predicate = [&](bool flag) {
        out = {Width::I32, flag ? 1u : 0u};
        return Fault::None;
    };
    uint64_t value = 0;
    switch (op) {
    case Op::Add: value = a + b; break;
    case Op::Sub: value = a - b; break;
    case Op::Mul: value = a * b; break;
    case Op::Neg: value = 0 - a; break;
    case Op::Not: value = ~a; break;
    case Op::And: value = a & b; break;
    case Op::Or: value = a | b; break;
    case Op::Xor: value = a ^ b; break;
    case Op::Shl: value = a << (b & 63); break;
    case Op::ShrUn: value = a >> (b & 63); break;
    case Op::Shr: {
        const uint64_t fill = a & sign ? UINT64_MAX : 0;
        value = ((a ^ fill) >> (b & 63)) ^ fill;
        break;
    }
    case Op::Div:
    case Op::Rem: {
        if (!b) {
            return Fault::DivideByZero;
        }
        if (a == sign && b == UINT64_MAX) {
            return Fault::Overflow;  // Remainder traps on an unrepresentable quotient too.
        }
        const auto x = magnitude(a);
        const auto y = magnitude(b);
        const bool quotient = op == Op::Div;
        value = quotient ? x / y : x % y;
        if ((quotient ? a ^ b : a) & sign) {
            value = 0 - value;
        }
        break;
    }
    case Op::DivUn:
    case Op::RemUn:
        if (!b) {
            return Fault::DivideByZero;
        }
        value = op == Op::DivUn ? a / b : a % b;
        break;
    case Op::Checked: {
        const auto fault = checked(immediate, a, b, value);
        if (fault != Fault::None) {
            return fault;
        }
        break;
    }
    case Op::BrTrue: return predicate(a != 0);
    case Op::BrFalse: return predicate(a == 0);
    case Op::Ceq:
    case Op::Beq: return predicate(a == b);
    case Op::BneUn: return predicate(a != b);
    case Op::Cgt:
    case Op::Bgt: return predicate((a ^ sign) > (b ^ sign));
    case Op::Clt:
    case Op::Blt: return predicate((a ^ sign) < (b ^ sign));
    case Op::Bge: return predicate((a ^ sign) >= (b ^ sign));
    case Op::Ble: return predicate((a ^ sign) <= (b ^ sign));
    case Op::CgtUn:
    case Op::BgtUn: return predicate(a > b);
    case Op::CltUn:
    case Op::BltUn: return predicate(a < b);
    case Op::BgeUn: return predicate(a >= b);
    case Op::BleUn: return predicate(a <= b);
    default: return Fault::Unsupported;
    }
    out = {Width::I64, value};
    return Fault::None;
}

Fault convert_integer(uint32_t opcode, Integer source, Width native_width, Integer& out) noexcept {
    if (!valid(source.width) || !valid(native_width) ||
        (source.width == Width::I32 && source.bits > UINT32_MAX)) {
        return Fault::Unsupported;
    }
    const auto target = decode(opcode, static_cast<unsigned>(native_width));
    if (!target.width) {
        return Fault::Unsupported;
    }
    const auto input_width = static_cast<unsigned>(source.width);
    const bool negative = !target.unsigned_source && (source.bits >> (input_width - 1)) != 0;
    const uint64_t bits = negative ? source.bits | ~mask(input_width) : source.bits;
    const auto target_sign = uint64_t{1} << (target.width - 1);
    if (target.checked) {
        if (negative) {
            if (!target.signed_target || magnitude(bits) > target_sign) {
                return Fault::Overflow;
            }
        } else if (bits > (target.signed_target ? target_sign - 1 : mask(target.width))) {
            return Fault::Overflow;
        }
    }
    const auto low = mask(target.width);
    uint64_t value = bits & low;
    if (target.signed_target && (value & target_sign)) {
        value |= ~low;
    }
    out = target.width == 64 ? Integer{Width::I64, value}
                             : Integer{Width::I32, value & UINT32_MAX};
    return Fault::None;
}

}  // namespace novaclr::vm::numerics
