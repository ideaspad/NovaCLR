#ifndef NOVACLR_VM_TYPED_NUMBERS_H
#define NOVACLR_VM_TYPED_NUMBERS_H

#include "vm/typed/storage.h"

#include <cstdint>

namespace novaclr::vm::typed {

// Numeric stack value, independent of the storage used by the caller.
// I32 and F32 always have zero upper bits. The opcode selects signedness.
struct Number {
    Kind kind;
    uint64_t bits;
};

// Use the original CLI opcode, including the high FE byte. Failures throw
// StorageError so that the execution loop can attach the original IL site.
[[nodiscard]] Number numeric_constant(uint32_t op, uint64_t bits);
[[nodiscard]] Number numeric_unary(uint32_t op, Number value);
[[nodiscard]] Number numeric_binary(uint32_t op, Number left, Number right);

// A native integer and an I4 offset may participate in CLI add/sub.
// The verifier must first establish native identity, independently of width.
inline constexpr bool native_additive(uint32_t op) {
    return op == 0x58 || op == 0x59 || op == 0xd6 || op == 0xd7 || op == 0xda || op == 0xdb;
}

// An immediately following conv.r4 fixes the precision of conv.r.un.
// Do not round a UInt64 first to binary64 and then to binary32: integer
// bits discarded at the first step can decide a tie at the second. Keep
// the intermediate stack kind and the two original instruction charges.
[[nodiscard]] inline Number numeric_unsigned_float(Number value, uint32_t next_op) {
    if (value.kind != Kind::I64 || next_op != 0x6b) return numeric_unary(0x76, value);
    Number single;
    if (value.bits <= INT64_MAX) {
        single = numeric_unary(0x6b, value);
    } else {
        // Fit in signed 64 bits, retaining a sticky low bit. In this range
        // it is strictly below every binary32 rounding bit. Scaling the
        // rounded half by two is exact.
        const auto half = numeric_unary(0x6b, {Kind::I64, (value.bits >> 1) | (value.bits & 1)});
        single = numeric_binary(0x58, half, half);
    }
    return numeric_unary(0x6c, single);
}

}  // namespace novaclr::vm::typed

#endif
