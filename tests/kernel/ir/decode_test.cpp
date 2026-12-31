#include "il/decode.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

using novaclr::Error;
using novaclr::Failure;
using novaclr::il::Code;
using Body = std::vector<std::uint8_t>;

void check(bool condition, const char* detail) {
    if (!condition) {
        std::fprintf(stderr, "CIL decode test: %s\n", detail);
        std::exit(1);
    }
}

auto decode_body(const Body& body) {
    return novaclr::il::decode({body.data(), static_cast<std::uint32_t>(body.size())});
}

void reject(const Body& body, std::uint32_t offset, Error error = Error::BadImage) {
    try {
        decode_body(body);
    } catch (const Failure& failure) {
        check(failure.code == error && failure.il_offset == offset &&
              failure.file_offset == novaclr::unknown_offset && failure.token == 0,
              failure.reason);
        return;
    }
    check(false, "invalid input accepted");
}

// Hand-assembled ECMA-335 III instruction streams. Stack and signature
// validity are intentionally outside these structural tests.
void test_constants_and_indices() {
    const auto values = decode_body({
        0x15, 0x16, 0x1e, 0x1f, 0x80, 0x20, 0xff, 0x00, 0x80, 0x7f,
        0x21, 1, 2, 3, 4, 5, 6, 7, 8,
        0x22, 0x37, 0x00, 0xc0, 0x7f, 0x23, 0, 0, 0, 0, 0, 0, 0, 0x80
    });
    check(values.size() == 8 && values[0].operand == UINT32_MAX &&
          values[1].operand == 0 && values[2].operand == 8 &&
          values[3].code == Code::LdcI4 && values[3].operand == 0xffffff80u &&
          values[4].operand == 0x7f8000ffu, "i32 macro or signed byte");
    check(values[5].code == Code::LdcI8 && values[5].operand == 0x04030201 &&
          values[5].high == 0x08070605 && values[6].code == Code::LdcR4 &&
          values[6].operand == 0x7fc00037 && values[7].code == Code::LdcR8 &&
          values[7].high == 0x80000000u && values[7].operand == 0, "raw payload bits");

    const auto macros = decode_body({2, 5, 6, 9, 10, 13});
    check(macros.size() == 6 && macros[1].code == Code::Ldarg &&
          macros[3].code == Code::Ldloc && macros[5].code == Code::Stloc &&
          macros[1].operand == 3 && macros[2].operand == 0 && macros[5].operand == 3,
          "argument and local macros");
    const Code variables[] = {Code::Ldarg, Code::Ldarga, Code::Starg,
                              Code::Ldloc, Code::Ldloca, Code::Stloc};
    for (std::uint8_t i = 0; i < 6; ++i) {
        const auto pair = decode_body({static_cast<std::uint8_t>(0x0e + i), 0xff,
                                       0xfe, static_cast<std::uint8_t>(9 + i), 0x34, 0x80});
        check(pair.size() == 2 && pair[0].code == variables[i] &&
              pair[1].code == variables[i] && pair[0].operand == 255 &&
              pair[1].operand == 0x8034 && pair[1].next_offset == 6, "variable widths");
    }
}

void test_branches_and_switch() {
    const Code branches[] = {Code::Br, Code::Brfalse, Code::Brtrue, Code::Beq, Code::Bge,
                             Code::Bgt, Code::Ble, Code::Blt, Code::BneUn, Code::BgeUn,
                             Code::BgtUn, Code::BleUn, Code::BltUn};
    for (std::uint8_t i = 0; i < 13; ++i) {
        const auto body = decode_body({static_cast<std::uint8_t>(0x2b + i), 5,
                                       static_cast<std::uint8_t>(0x38 + i), 0xf9, 255, 255, 255,
                                       0x2a});
        check(body.size() == 3 && body[0].code == branches[i] && body[0].operand == 7 &&
              body[1].code == branches[i] && body[1].operand == 0, "branch displacement");
    }
    const auto leave = decode_body({0xde, 0, 0xdd, 0xf9, 255, 255, 255});
    check(leave[0].code == Code::Leave && leave[0].operand == 2 &&
          leave[1].code == Code::Leave && leave[1].operand == 0, "leave short and long");
    const auto table = decode_body({0, 0x45, 3, 0, 0, 0, 0xee, 255, 255, 255,
                                    1, 0, 0, 0, 1, 0, 0, 0, 0, 0x2a});
    check(table.size() == 4 && table[1].code == Code::Switch && table[1].operand == 3 &&
          table[1].next_offset == 18 &&
          table[1].targets == std::vector<std::uint32_t>{0, 19, 19}, "switch offsets");
    check(decode_body({0x45, 0, 0, 0, 0, 0x2a})[0].targets.empty(), "empty switch");
    reject({0x45, 0xff, 0xff, 0xff, 0xff}, 0);
    reject({0x45, 1, 0, 0, 0, 0xfc, 255, 255, 255, 0x2a}, 0);
    reject({0, 0x45, 1, 0, 0, 0, 0, 0, 0, 0}, 1);
    reject({0x2b, 0xfd}, 0);
    reject({0x2b, 0}, 0);
    reject({0x38, 0, 0, 0, 0x80}, 0);
    reject({0x38, 255, 255, 255, 0x7f}, 0);
    reject({0x2a, 0x2b, 1, 0x1f, 0x2a}, 1); // Even a dead edge must hit a boundary.
    reject({0x2b, 1, 0xfe, 1, 0x2a}, 0);
}

void test_prefixes_and_tokens() {
    Body input{0x2b, 0, 0xfe, 0x13, 0xfe, 0x12, 2, 0x4a, 0x2a};
    const auto body = decode_body(input);
    check(body.size() == 3 && body[1].code == Code::LdindI4 &&
          body[1].il_offset == 2 && body[1].next_offset == 8 &&
          body[1].prefixes.size() == 2 && body[1].prefixes[0].code == Code::Volatile &&
          body[1].prefixes[1].il_offset == 4 && body[1].prefixes[1].operand == 2,
          "prefix grouping");
    for (std::uint8_t delta = 1; delta <= 5; ++delta) {
        input[1] = delta;
        reject(input, 0);
    }
    const auto token = decode_body({0xfe, 0x16, 1, 0, 0, 0x1b,
                                    0xfe, 6, 2, 0, 0, 0x0a, 0x2a});
    check(token.size() == 2 && token[0].code == Code::Ldftn &&
          token[0].operand == 0x0a000002 && token[0].prefixes.size() == 1 &&
          token[0].prefixes[0].operand == 0x1b000001, "constrained static address");
    decode_body({0xfe, 0x12, 4, 0xfe, 0x13, 0xfe, 0x17});
    decode_body({0xfe, 0x14, 0x28, 1, 0, 0, 6, 0x2a});
    decode_body({0xfe, 0x1e, 0x8f, 1, 0, 0, 2});
    decode_body({0xfe, 0x19, 6, 0x94});
    reject({0xfe, 0x13, 0xfe, 0x13, 0x4a}, 0);
    reject({0xfe, 0x13, 0x58}, 0);
    reject({0xfe, 0x12, 3, 0x4a}, 0);
    reject({0xfe, 0x12, 1, 0x7e, 1, 0, 0, 4}, 0);
    reject({0xfe, 0x16, 1, 0, 0, 2, 0x2a}, 0);
    reject({0xfe, 0x1e, 0x58}, 0);
    reject({0xfe, 0x19, 8, 0x94}, 0);
    reject({0xfe, 0x14, 0x28, 1, 0, 0, 6, 0, 0x2a}, 0);
}

void test_extent_and_recovery() {
    reject({}, 0);
    reject({0, 0x24}, 1);
    reject({0, 0xfe, 0x08}, 1);
    reject({0xff}, 0);
    const Body instructions[] = {
        {0xfe, 0x01}, {0x1f, 0}, {0xfe, 0x0c, 0, 0}, {0x20, 1, 2, 3, 4},
        {0x23, 1, 2, 3, 4, 5, 6, 7, 8}, {0x72, 1, 0, 0, 0x70},
        {0x45, 1, 0, 0, 0, 0xf7, 255, 255, 255},
        {0xfe, 0x16, 1, 0, 0, 2, 0x6f, 1, 0, 0, 6}
    };
    for (const auto& instruction : instructions) {
        Body truncated{0};
        for (auto byte : instruction) {
            truncated.push_back(byte);
            if (truncated.size() <= instruction.size()) {
                reject(truncated, 1);
            }
        }
        check(decode_body(truncated).size() == 2, "complete operand after truncation");
    }
    reject(Body(novaclr::il::max_code_bytes + 1, 0), novaclr::unknown_offset,
           Error::LimitExceeded);
    reject(Body(novaclr::il::max_instructions + 1, 0), novaclr::il::max_instructions,
           Error::LimitExceeded);
    check(decode_body({0x2a}).front().code == Code::Ret, "decode after rejection");
}

}  // namespace

int main() {
    try {
        test_constants_and_indices();
        test_branches_and_switch();
        test_prefixes_and_tokens();
        test_extent_and_recovery();
        std::puts("CIL instruction decoding OK");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "Unexpected IL %u: %s\n", failure.il_offset, failure.reason);
        return 1;
    }
}
