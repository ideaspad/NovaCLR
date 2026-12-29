#include "vm/typed/arithmetic.h"

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <set>
#include <string>

namespace {

using namespace novaclr;

constexpr uint32_t method = 0x0600002au;
constexpr uint32_t offset = 0x1a3u;

bool check(uint32_t arity, uint32_t op, int32_t x, int32_t y, const std::string& expected,
           int32_t error_status) {
    try {
        const auto result = arity == 1 ? vm::typed::unary(method, offset, op, x)
                                       : vm::typed::binary(method, offset, op, x, y);
        return error_status == 0 && expected == std::to_string(result);
    } catch (const ir::Error& error) {
        return error_status != 0 && error.status == error_status && error.token == method &&
               error.il_offset == offset && error.reason && expected == error.reason;
    }
}

}  // namespace

int main(int argc, char* argv[]) {
    if (argc != 2) {
        return 2;
    }
    std::ifstream input(argv[1]);
    uint32_t arity, op;
    int32_t x, y;
    std::string expected;
    std::set<uint32_t> unary, binary;
    unsigned rows = 0, overflow = 0, zero = 0;
    while (input >> arity >> op >> x >> y >> expected) {
        ++rows;
        const bool overflows = expected == "System.OverflowException";
        const bool divides_by_zero = expected == "System.DivideByZeroException";
        overflow += overflows;
        zero += divides_by_zero;
        if ((arity != 1 && arity != 2) ||
            !check(arity, op, x, y, expected, overflows || divides_by_zero ? 6 : 0)) {
            std::fprintf(stderr, "row %u opcode %x (%d, %d) expected %s\n",
                         rows, op, x, y, expected.c_str());
            return 1;
        }
        (arity == 1 ? unary : binary).insert(op);
    }
    if (!input.eof() || rows != 24 * 32 + 44 * 32 * 32 || unary.size() != 24 ||
        binary.size() != 44 || overflow == 0 || zero != 4 * 32) {
        std::fprintf(stderr, "incomplete reference data (%u rows)\n", rows);
        return 1;
    }
    // Reject unknown opcodes, truncated FE prefixes, wrong arities and i64 conversions.
    for (uint32_t unsupported : {0x58u, 0x6au, 0x85u, 0xff0069u, 0xfeu, UINT32_MAX}) {
        if (!check(1, unsupported, 0, 0, "unsupported unary i32 opcode", 5)) {
            return 1;
        }
    }
    for (uint32_t unsupported : {0x65u, 0x45u, 0x01u, 0xfffe01u, 0xfeu, UINT32_MAX}) {
        if (!check(2, unsupported, 0, 0, "unsupported binary i32 opcode", 5)) {
            return 1;
        }
    }
    std::printf("typed i32: %u rows, %u overflows, %u zero divisors, 12 rejections\n",
                rows, overflow, zero);
    return 0;
}
