#ifndef NOVACLR_INTERP_ARITHMETIC_H
#define NOVACLR_INTERP_ARITHMETIC_H

#include "interp/execute.h"

#include <cstdint>

namespace novaclr::interp {

// In C++17 both out-of-range signed casts and right shifts of negative
// signed operands are implementation-defined. Work on the 32-bit pattern.
constexpr int32_t signed_bits(uint32_t value) noexcept {
    return value <= INT32_MAX ? static_cast<int32_t>(value)
                              : -1 - static_cast<int32_t>(~value);
}

constexpr int32_t shift_right(int32_t value, uint32_t count) noexcept {
    const uint32_t bits = static_cast<uint32_t>(value);
    const uint32_t mask = value < 0 ? UINT32_MAX : 0;
    return signed_bits(((bits ^ mask) >> (count & 31u)) ^ mask);
}

// The scalar frame and the typed backend supply the same nonthrowing
// fail(status, reason) protocol. Neither writes output on failure.
// The .un variants interpret both operands as u32. Two u32 factors can
// exceed INT64_MAX, so signed and unsigned products need distinct paths.
template<class FailureSink>
[[nodiscard]] inline int32_t checked(FailureSink& frame, uint32_t opcode, int32_t left,
                                     int32_t right, int32_t& output) noexcept {
    if (opcode & 1u) {
        const uint64_t a = static_cast<uint32_t>(left);
        const uint64_t b = static_cast<uint32_t>(right);
        uint64_t value;
        switch (opcode) {
        case 0xd7: value = a + b; break;
        case 0xd9: value = a * b; break;
        case 0xdb:
            if (a < b) {
                return frame.fail(6, "System.OverflowException");
            }
            value = a - b;
            break;
        default: return frame.fail(6, "invalid checked unsigned opcode");
        }
        if (value > UINT32_MAX) {
            return frame.fail(6, "System.OverflowException");
        }
        output = signed_bits(static_cast<uint32_t>(value));
    } else {
        const int64_t a = left;
        const int64_t b = right;
        int64_t value;
        switch (opcode) {
        case 0xd6: value = a + b; break;
        case 0xd8: value = a * b; break;
        case 0xda: value = a - b; break;
        default: return frame.fail(6, "invalid checked signed opcode");
        }
        if (value < INT32_MIN || value > INT32_MAX) {
            return frame.fail(6, "System.OverflowException");
        }
        output = static_cast<int32_t>(value);
    }
    return 0;
}

// Both projected I4 inputs and full-width temporaries use this same
// conversion table. The low word is committed only after the range check.
template<class FailureSink>
[[nodiscard]] inline int32_t convert_integer(FailureSink& frame, uint32_t opcode,
                                             int64_t signed_source, uint64_t unsigned_source,
                                             int32_t& output) noexcept {
    const auto bits = static_cast<uint32_t>(unsigned_source);
    bool overflow;
    switch (opcode & 0xffu) {
    // Check before discarding the high word, at this instruction's IL offset.
    case 0x6a: case 0x6e: case 0xd3: case 0xe0: case 0xb9: case 0x89:
        overflow = false; break;
    case 0x85: overflow = unsigned_source > INT64_MAX; break;
    case 0x8a: overflow = unsigned_source > INTPTR_MAX; break;
    case 0x8b:
        if constexpr (sizeof(void*) == 4) overflow = unsigned_source > UINT32_MAX;
        else overflow = false;
        break;
    case 0xba: overflow = signed_source < 0; break;
    case 0xd4:
        if constexpr (sizeof(void*) == 4) overflow = signed_source < INT32_MIN || signed_source > INT32_MAX;
        else overflow = false;
        break;
    case 0xd5:
        overflow = signed_source < 0;
        if constexpr (sizeof(void*) == 4) overflow |= signed_source > UINT32_MAX;
        break;
    // Unchecked narrowing truncates first. Explicit sign extension avoids
    // implementation-defined signed casts for a set high bit.
    case 0x67: output = static_cast<int32_t>((bits & 0xffu) ^ 0x80u) - 128; return 0;
    case 0x68: output = static_cast<int32_t>((bits & 0xffffu) ^ 0x8000u) - 32768; return 0;
    case 0xd1: output = static_cast<int32_t>(bits & 0xffffu); return 0;
    case 0xd2: output = static_cast<int32_t>(bits & 0xffu); return 0;
    // conv.ovf.*.un takes an unsigned source, even for signed destinations.
    case 0x82: overflow = unsigned_source > INT8_MAX; break;
    case 0x83: overflow = unsigned_source > INT16_MAX; break;
    case 0x84: overflow = unsigned_source > INT32_MAX; break;
    case 0x86: overflow = unsigned_source > UINT8_MAX; break;
    case 0x87: overflow = unsigned_source > UINT16_MAX; break;
    case 0x88: overflow = unsigned_source > UINT32_MAX; break;
    case 0xb3: overflow = signed_source < INT8_MIN || signed_source > INT8_MAX; break;
    case 0xb4: overflow = signed_source < 0 || signed_source > UINT8_MAX; break;
    case 0xb5: overflow = signed_source < INT16_MIN || signed_source > INT16_MAX; break;
    case 0xb6: overflow = signed_source < 0 || signed_source > UINT16_MAX; break;
    case 0xb7: overflow = signed_source < INT32_MIN || signed_source > INT32_MAX; break;
    case 0xb8: overflow = signed_source < 0 || signed_source > UINT32_MAX; break;
    default: return frame.fail(6, "invalid conversion opcode");
    }
    if (overflow) {
        return frame.fail(6, "System.OverflowException");
    }
    output = signed_bits(bits);
    return 0;
}

template<class FailureSink>
[[nodiscard]] inline int32_t convert(FailureSink& frame, uint32_t opcode, int32_t value,
                                     int32_t& output) noexcept {
    const auto bits = static_cast<uint32_t>(value);
    // Reconstruct both interpretations before conv.ovf.* selects one.
    // Native extensions are I4 identities on Wasm32 even if the emitter
    // that prepared the IR ran on x64.
    int64_t signed_source = value;
    uint64_t unsigned_source = bits;
    const auto extension_kind = static_cast<ir::Extension>(opcode >> 8);
    if (extension_kind > ir::Extension::Signed64OnWasm32) {
        return frame.fail(6, "invalid conversion source");
    }
    if (extension_kind != ir::Extension::None &&
        !(ir::native_width(extension_kind) && sizeof(void*) == 4)) {
        if (ir::sign_extended(extension_kind, sizeof(void*) == 8)) {
            unsigned_source = static_cast<uint64_t>(signed_source);
        } else {
            signed_source = bits;
        }
    }
    return convert_integer(frame, opcode, signed_source, unsigned_source, output);
}

template<class FailureSink>
[[nodiscard]] inline int32_t divide(FailureSink& frame, ir::Op op, int32_t left,
                                    int32_t right, int32_t& output) noexcept {
    if (right == 0) {
        return frame.fail(6, "System.DivideByZeroException");
    }
    if (op == ir::Op::DivUn || op == ir::Op::RemUn) {
        const auto a = static_cast<uint32_t>(left);
        const auto b = static_cast<uint32_t>(right);
        output = signed_bits(op == ir::Op::DivUn ? a / b : a % b);
    } else {
        // The unrepresentable quotient also traps for signed remainder.
        if (left == INT32_MIN && right == -1) {
            return frame.fail(6, "System.OverflowException");
        }
        output = op == ir::Op::Div ? left / right : left % right;
    }
    return 0;
}

}  // namespace novaclr::interp

#endif
