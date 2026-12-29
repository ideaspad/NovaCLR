#include "vm/typed/numbers.h"

#include <cstdio>
#include <cstdlib>
#include <string_view>

namespace {

using namespace novaclr::vm::typed;

void require(bool condition, int line) {
    if (!condition) {
        std::fprintf(stderr, "numeric adapter assertion failed at %d\n", line);
        std::exit(1);
    }
}

#define CHECK(condition) require((condition), __LINE__)

template<class Run>
bool fault(Run run, int status, std::string_view reason = {}) {
    try {
        run();
        return false;
    } catch (const StorageError& error) {
        return error.status == status && error.reason && (reason.empty() || reason == error.reason);
    }
}

}  // namespace

int main() {
    using namespace novaclr::vm::typed;
    const auto minus_one = numeric_constant(0x20, UINT32_MAX);
    const auto negative = numeric_constant(0x21, UINT64_C(0x8000000000000000));
    const auto single = numeric_constant(0x22, 0x3f800000);
    const auto wide = numeric_constant(0x23, UINT64_C(0x4000000000000000));
    CHECK(numeric_unary(0x6a, minus_one).bits == UINT64_MAX);
    CHECK(numeric_unary(0x6e, minus_one).bits == UINT32_MAX);
    CHECK(numeric_unary(0x76, minus_one).bits == UINT64_C(0x41efffffffe00000));
    const auto native_kind = sizeof(void*) == 4 ? Kind::I32 : Kind::I64;
    CHECK(numeric_unary(0xd3, minus_one).bits == UINTPTR_MAX);
    CHECK(numeric_unary(0xe0, minus_one).bits == UINT32_MAX);
    CHECK(numeric_unary(0x8a, {Kind::I32, 42}).kind == native_kind);
    CHECK(numeric_unary(0x8b, minus_one).bits == UINT32_MAX);
    CHECK(numeric_unary(0xd3, single).kind == native_kind);
    CHECK(numeric_unary(0xe0, wide).bits == 2);
    CHECK(numeric_unary(0xd4, wide).bits == 2);
    CHECK(numeric_unary(0xd5, single).kind == native_kind);
    CHECK(numeric_unary(0x2d, negative).bits == 1);
    CHECK(numeric_unary(0x39, negative).bits == 0);
    const auto sum = numeric_binary(0x58, single, wide);
    CHECK(sum.kind == Kind::F64 && sum.bits == UINT64_C(0x4008000000000000));
    CHECK(numeric_binary(0x3d, wide, single).bits == 1);
    CHECK(numeric_binary(0x63, negative, minus_one).bits == UINT64_MAX);
    CHECK(numeric_binary(0x64, negative, minus_one).bits == 1);
    CHECK(numeric_binary(0x5a, minus_one, minus_one).bits == 1);
    CHECK(fault([&] { return numeric_binary(0x5b, negative, {Kind::I64, 0}); },
                6, "System.DivideByZeroException"));
    CHECK(fault([&] { return numeric_binary(0xd6, negative, negative); }, 6, "System.OverflowException"));
    CHECK(fault([&] { return numeric_binary(0xd7, minus_one, minus_one); }, 6, "System.OverflowException"));
    CHECK(fault([&] { return numeric_unary(0xb7, negative); }, 6, "System.OverflowException"));
    CHECK(fault([&] { return numeric_binary(0x58, minus_one, negative); }, 3));
    CHECK(fault([&] { return numeric_binary(0x58, single, negative); }, 3));
    CHECK(fault([&] { return numeric_binary(0x62, negative, negative); }, 3));
    CHECK(fault([&] { return numeric_binary(0x58, {Kind::Object, 0}, minus_one); }, 3));
    CHECK(fault([&] { return numeric_constant(0x22, UINT64_MAX); }, 3));
    CHECK(fault([&] { return numeric_unary(0x69, {Kind::I32, UINT64_MAX}); }, 3));
    CHECK(fault([&] { return numeric_unary(0x76, wide); }, 3));
    CHECK(fault([&] { return numeric_unary(0x8b, single); }, 3));
    CHECK(fault([&] { return numeric_unary(0xd5, minus_one); }, 6, "System.OverflowException"));
    CHECK(fault([&] { return numeric_binary(UINT32_MAX, negative, negative); }, 5));
    CHECK(fault([&] { return numeric_unary(0x58, single); }, 5));
    CHECK(fault([&] { return numeric_constant(0x24, 0); }, 5));
    std::puts("numeric adapter: constants, widening, mixed precision, branches and 16 faults OK");
}
