#include "vm/numeric/float_ops.h"

#include <charconv>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <set>
#include <string>
#include <utility>

namespace {

using namespace novaclr::vm::numeric;

FloatKind kind(const std::string& name) {
    if (name == "f32") return FloatKind::F32;
    if (name == "f64") return FloatKind::F64;
    if (name == "i32") return FloatKind::I32;
    if (name == "i64") return FloatKind::I64;
    return FloatKind::Invalid;
}

bool nan_bits(FloatKind type, uint64_t bits) {
    if (type == FloatKind::F32 && bits <= UINT32_MAX) {
        return (bits & 0x7fffffffu) > 0x7f800000u;
    }
    return type == FloatKind::F64 && (bits & UINT64_C(0x7fffffffffffffff)) > UINT64_C(0x7ff0000000000000);
}

bool rejected(FloatResult result, int32_t status) {
    return result.status == status && result.value.kind == FloatKind::Invalid &&
           result.value.bits == 0 && result.reason && *result.reason;
}

bool invalid_inputs() {
    constexpr FloatValue single{FloatKind::F32, 0x3f800000u};
    constexpr FloatValue wide{FloatKind::F64, 0};
    constexpr FloatValue i32{FloatKind::I32, 7};
    constexpr FloatValue bad{FloatKind::F32, UINT64_C(1) << 32};
    return rejected(float_binary(0x58, single, wide), 3) &&
           rejected(float_binary(0x58, single, bad), 3) &&
           rejected(float_binary(0x58, i32, i32), 3) &&
           rejected(float_binary(0x65, wide, wide), 5) &&
           rejected(float_binary(0x5c, wide, wide), 5) &&
           rejected(float_binary(0xfffe01, wide, wide), 5) &&
           rejected(float_unary(0x69, bad), 3) &&
           rejected(float_unary(0x6c, {FloatKind::I32, UINT64_MAX}), 3) &&
           rejected(float_unary(0x6c, {static_cast<FloatKind>(255), 0}), 3) &&
           rejected(float_unary(0xc3, i32), 3) &&
           rejected(float_unary(0x76, single), 3) &&
           rejected(float_unary(0x59, single), 5) &&
           rejected(float_unary(0xffffffffu, wide), 5);
}

bool compare(FloatResult result, FloatKind target, const std::string& expected) {
    if (expected == "System.OverflowException" || expected == "System.ArithmeticException") {
        return rejected(result, 6) && result.reason == expected;
    }
    if (result.status != 0 || result.reason || result.value.kind != target) {
        return false;
    }
    uint64_t bits;
    const auto end = expected.data() + expected.size();
    const auto parse = std::from_chars(expected.data(), end, bits);
    return parse.ec == std::errc{} && parse.ptr == end &&
           (bits == result.value.bits || (nan_bits(target, bits) && nan_bits(target, result.value.bits)));
}

}  // namespace

int main(int argc, char* argv[]) {
    using namespace novaclr::vm::numeric;
    if (argc != 2 || !invalid_inputs()) {
        std::fprintf(stderr, "missing cases file or invalid operand accepted\n");
        return 2;
    }
    std::ifstream input(argv[1]);
    uint32_t arity, op;
    uint64_t left, right;
    std::string source, target, expected;
    std::set<std::pair<FloatKind, uint32_t>> operations;
    unsigned rows = 0, overflows = 0, nonfinite = 0, nans = 0;
    while (input >> arity >> source >> op >> target >> left >> right >> expected) {
        ++rows;
        const auto type = kind(source);
        if (type == FloatKind::Invalid || kind(target) == FloatKind::Invalid || (arity != 1 && arity != 2)) {
            std::fprintf(stderr, "invalid reference at row %u\n", rows);
            return 1;
        }
        const auto result = arity == 1 ? float_unary(op, {type, left})
                                       : float_binary(op, {type, left}, {type, right});
        if (!compare(result, kind(target), expected)) {
            std::fprintf(stderr, "row %u %s opcode %x (%llx, %llx) expected %s %s, got kind %u bits %llu status %d %s\n",
                         rows, source.c_str(), op, static_cast<unsigned long long>(left),
                         static_cast<unsigned long long>(right), target.c_str(), expected.c_str(),
                         static_cast<unsigned>(result.value.kind), static_cast<unsigned long long>(result.value.bits),
                         result.status, result.reason ? result.reason : "-");
            return 1;
        }
        operations.emplace(type, op);
        overflows += op != 0xc3 && expected == "System.OverflowException";
        nonfinite += op == 0xc3 && expected == "System.OverflowException";
        nans += nan_bits(result.value.kind, result.value.bits);
    }
    std::printf("floating %u rows, %zu typed operations, %u overflow, %u ckfinite, %u NaN results, 13 rejections\n",
                rows, operations.size(), overflows, nonfinite, nans);
    return input.eof() && rows == 161621 && operations.size() == 106 &&
           overflows == 397 && nonfinite == 10 && nans ? 0 : 1;
}
