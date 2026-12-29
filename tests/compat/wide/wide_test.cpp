#include "vm/numerics/wide.h"

#include <array>
#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <fstream>

namespace {

using novaclr::ir::Op;
using namespace novaclr::vm::numerics;

#define CHECK(condition) do { if (!(condition)) { \
    std::fprintf(stderr, "wide failure at %d: %s\n", __LINE__, #condition); std::exit(1); \
} } while (false)

constexpr Integer sentinel{Width::I64, 0x2179656b20646162ull};

bool untouched(Integer value) {
    return value.width == sentinel.width && value.bits == sentinel.bits;
}

void check_rejections() {
    Integer value = sentinel;
    CHECK(evaluate_wide(Op::Call, 0, 0, 0, value) == Fault::Unsupported && untouched(value));
    CHECK(evaluate_wide(Op::Checked, 7, 8, 0, value) == Fault::Unsupported && untouched(value));
    CHECK(convert_integer(0x76, sentinel, Width::I64, value) == Fault::Unsupported && untouched(value));
    CHECK(convert_integer(0x6a, {Width::I32, UINT64_MAX}, Width::I64, value) == Fault::Unsupported);
    CHECK(untouched(value));
    CHECK(convert_integer(0x6a, sentinel, static_cast<Width>(16), value) == Fault::Unsupported);
    CHECK(untouched(value));
    CHECK(convert_integer(0x6a, {static_cast<Width>(8), 7}, Width::I64, value) == Fault::Unsupported);
    CHECK(untouched(value));
    CHECK(evaluate_wide(Op::Div, 42, 0, 0, value) == Fault::DivideByZero && untouched(value));
    CHECK(evaluate_wide(Op::Add, UINT64_MAX, 2, 0, value) == Fault::None);
    CHECK(value.width == Width::I64 && value.bits == 1);
}

Op decode(uint32_t op) {
    switch (op) {
    case 0x39: return Op::BrFalse;
    case 0x3a: return Op::BrTrue;
    case 0x3b: return Op::Beq;
    case 0x3c: return Op::Bge;
    case 0x3d: return Op::Bgt;
    case 0x3e: return Op::Ble;
    case 0x3f: return Op::Blt;
    case 0x40: return Op::BneUn;
    case 0x41: return Op::BgeUn;
    case 0x42: return Op::BgtUn;
    case 0x43: return Op::BleUn;
    case 0x44: return Op::BltUn;
    case 0x58: return Op::Add;
    case 0x59: return Op::Sub;
    case 0x5a: return Op::Mul;
    case 0x5b: return Op::Div;
    case 0x5c: return Op::DivUn;
    case 0x5d: return Op::Rem;
    case 0x5e: return Op::RemUn;
    case 0x5f: return Op::And;
    case 0x60: return Op::Or;
    case 0x61: return Op::Xor;
    case 0x62: return Op::Shl;
    case 0x63: return Op::Shr;
    case 0x64: return Op::ShrUn;
    case 0x65: return Op::Neg;
    case 0x66: return Op::Not;
    case 0xfe01: return Op::Ceq;
    case 0xfe02: return Op::Cgt;
    case 0xfe03: return Op::CgtUn;
    case 0xfe04: return Op::Clt;
    case 0xfe05: return Op::CltUn;
    default: return Op::Checked;
    }
}

using Row = std::array<uint8_t, 30>;

uint64_t read(const Row& data, unsigned start, unsigned width) {
    uint64_t result = 0;
    for (unsigned i = 0; i < width; ++i) {
        result |= static_cast<uint64_t>(data[start + i]) << (8 * i);
    }
    return result;
}

void compare(std::ifstream& input) {
    std::array<uint32_t, 3> counts{};
    std::array<uint32_t, 65536> operations{};
    uint32_t index = 0;
    Row row{};
    while (input.read(reinterpret_cast<char*>(row.data()), row.size())) {
        const auto op = static_cast<uint32_t>(read(row, 0, 2));
        const auto a = read(row, 4, 8);
        const auto b = read(row, 12, 8);
        const auto expected = read(row, 22, 8);
        const auto width = static_cast<Width>(row[2]);
        const auto native = static_cast<Width>(row[3]);
        CHECK(row[21] < counts.size());
        Integer actual = sentinel;
        const auto fault = row[3] ? convert_integer(op, {width, a}, native, actual)
                                  : evaluate_wide(decode(op), a, b, op, actual);
        const auto wanted = row[21] == 0 ? Fault::None :
                            row[21] == 1 ? Fault::Overflow : Fault::DivideByZero;
        const bool output_ok = wanted == Fault::None ?
            actual.width == static_cast<Width>(row[20]) && actual.bits == expected :
            untouched(actual) && !expected;
        if (fault != wanted || !output_ok) {
            std::fprintf(stderr, "record %u IL=%04x source=%u native=%u x=%016" PRIx64
                         " y=%016" PRIx64 " expected=%u/%u/%016" PRIx64
                         " actual=%u/%u/%016" PRIx64 "\n",
                         index, op, static_cast<unsigned>(width), static_cast<unsigned>(native),
                         a, b, static_cast<unsigned>(wanted), static_cast<unsigned>(row[20]), expected,
                         static_cast<unsigned>(fault), static_cast<unsigned>(actual.width), actual.bits);
            std::exit(1);
        }
        ++operations[op];
        ++counts[row[21]];
        ++index;
    }
    CHECK(input.eof() && !input.bad() && !input.gcount());
    uint32_t pairs = 0;
    uint32_t casts = 0;
    for (const auto count : operations) {
        if (count == 43 * 43 + 512) {
            ++pairs;
        } else if (count == 4 * (43 + 512)) {
            ++casts;
        } else {
            CHECK(count == 0);
        }
    }
    CHECK(pairs == 38 && casts == 30 && counts[1] && counts[2]);
    std::printf("wide: %u records, %u values, %u overflows, %u divisions by zero\n",
                index, counts[0], counts[1], counts[2]);
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 2);
    check_rejections();
    std::ifstream input(argv[1], std::ios::binary);
    CHECK(input);
    compare(input);
    return 0;
}
