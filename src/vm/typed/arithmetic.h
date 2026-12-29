#ifndef NOVACLR_VM_TYPED_ARITHMETIC_H
#define NOVACLR_VM_TYPED_ARITHMETIC_H

#include "interp/arithmetic.h"
#include "vm/typed/plan.h"

#include <cstdint>

namespace novaclr::vm::typed {

// Report the exception only after leaving the shared noexcept operation.
struct ArithmeticResult {
    int32_t value = 0;
    const char* reason = nullptr;

    int32_t fail(int32_t status, const char* message) noexcept {
        reason = message;
        return status;
    }

    int32_t finish(uint32_t method, uint32_t il, int32_t status) const {
        if (status != 0) {
            typed::fail(method, il, status, reason);
        }
        return value;
    }
};

// Both IL operands are verified i32 values. Use unsigned bit patterns for
// wrapping operations. The caller takes the branch only for a nonzero result.
[[nodiscard]] inline int32_t binary(uint32_t method, uint32_t il, uint32_t op,
                                    int32_t left, int32_t right) {
    const auto a = static_cast<uint32_t>(left);
    const auto b = static_cast<uint32_t>(right);
    switch (op) {
    case 0x58: return interp::signed_bits(a + b);
    case 0x59: return interp::signed_bits(a - b);
    case 0x5a: return interp::signed_bits(a * b);
    case 0x5b: case 0x5c: case 0x5d: case 0x5e: {
        constexpr ir::Op ops[] = {ir::Op::Div, ir::Op::DivUn, ir::Op::Rem, ir::Op::RemUn};
        ArithmeticResult result;
        const auto status = interp::divide(result, ops[op - 0x5b], left, right, result.value);
        return result.finish(method, il, status);
    }
    case 0x5f: return interp::signed_bits(a & b);
    case 0x60: return interp::signed_bits(a | b);
    case 0x61: return interp::signed_bits(a ^ b);
    case 0x62: return interp::signed_bits(a << (b & 31u));
    case 0x63: return interp::shift_right(left, b);
    case 0x64: return interp::signed_bits(a >> (b & 31u));
    case 0xd6: case 0xd7: case 0xd8: case 0xd9: case 0xda: case 0xdb: {
        ArithmeticResult result;
        const auto status = interp::checked(result, op, left, right, result.value);
        return result.finish(method, il, status);
    }
    // Short branch, long branch and comparison instruction, where available.
    case 0x2e: case 0x3b: case 0xfe01: return left == right;
    case 0x2f: case 0x3c: return left >= right;
    case 0x30: case 0x3d: case 0xfe02: return left > right;
    case 0x31: case 0x3e: return left <= right;
    case 0x32: case 0x3f: case 0xfe04: return left < right;
    case 0x33: case 0x40: return left != right;
    case 0x34: case 0x41: return a >= b;
    case 0x35: case 0x42: case 0xfe03: return a > b;
    case 0x36: case 0x43: return a <= b;
    case 0x37: case 0x44: case 0xfe05: return a < b;
    default: fail(method, il, 5, "unsupported binary i32 opcode");
    }
}

[[nodiscard]] inline int32_t unary(uint32_t method, uint32_t il, uint32_t op, int32_t value) {
    switch (op) {
    case 0x2c: case 0x39: return value == 0;
    case 0x2d: case 0x3a: return value != 0;
    case 0x65: return interp::signed_bits(0u - static_cast<uint32_t>(value));
    case 0x66: return interp::signed_bits(~static_cast<uint32_t>(value));
    case 0x69: case 0x6d: return value;  // conv.i4 and conv.u4 preserve all 32 bits.
    case 0x67: case 0x68: case 0xd1: case 0xd2:
    case 0x82: case 0x83: case 0x84: case 0x86: case 0x87: case 0x88:
    case 0xb3: case 0xb4: case 0xb5: case 0xb6: case 0xb7: case 0xb8: {
        ArithmeticResult result;
        const auto status = interp::convert(result, op, value, result.value);
        return result.finish(method, il, status);
    }
    default: fail(method, il, 5, "unsupported unary i32 opcode");
    }
}

}  // namespace novaclr::vm::typed

#endif
