#include "il/decode.h"

#include <cstdio>
#include <cstdlib>
#include <initializer_list>

namespace {

using novaclr::Bytes;
using novaclr::il::Code;
using novaclr::il::decode;
using std::uint8_t;
using std::uint32_t;

void require(bool ok, const char* message) {
    if (!ok) {
        std::fprintf(stderr, "numeric decoder failed: %s\n", message);
        std::exit(1);
    }
}

void malformed(Bytes bytes, uint32_t offset) {
    try {
        (void)decode(bytes);
    } catch (const novaclr::Failure& failure) {
        require(failure.code == novaclr::Error::BadImage && failure.il_offset == offset,
                "wrong malformed instruction location");
        return;
    }
    require(false, "invalid numeric stream was accepted");
}

// Explicit ECMA byte assignments. The following ret must not be consumed
// as an operand, even when a short form sits adjacent to a token form.
void group(unsigned first, std::initializer_list<Code> expected) {
    for (const auto op : expected) {
        const uint8_t bytes[] = {0, static_cast<uint8_t>(first++), 0x2a};
        const auto result = decode({bytes, sizeof(bytes)});
        require(result.size() == 3 && result[1].code == op && result[1].il_offset == 1 &&
                result[1].next_offset == 2 && !result[1].operand && !result[1].high &&
                result[2].code == Code::Ret, "numeric opcode or width changed");
    }
}

void numeric_bytes() {
    group(0x46, {Code::LdindI1, Code::LdindU1, Code::LdindI2, Code::LdindU2,
                 Code::LdindI4, Code::LdindU4, Code::LdindI8, Code::LdindI,
                 Code::LdindR4, Code::LdindR8, Code::LdindRef, Code::StindRef,
                 Code::StindI1, Code::StindI2, Code::StindI4, Code::StindI8,
                 Code::StindR4, Code::StindR8});
    group(0x58, {Code::Add, Code::Sub, Code::Mul, Code::Div, Code::DivUn, Code::Rem, Code::RemUn,
                 Code::And, Code::Or, Code::Xor, Code::Shl, Code::Shr, Code::ShrUn, Code::Neg, Code::Not,
                 Code::ConvI1, Code::ConvI2, Code::ConvI4, Code::ConvI8, Code::ConvR4, Code::ConvR8,
                 Code::ConvU4, Code::ConvU8});
    group(0x76, {Code::ConvRUn});
    group(0x82, {Code::ConvOvfI1Un, Code::ConvOvfI2Un, Code::ConvOvfI4Un, Code::ConvOvfI8Un,
                 Code::ConvOvfU1Un, Code::ConvOvfU2Un, Code::ConvOvfU4Un, Code::ConvOvfU8Un,
                 Code::ConvOvfIUn, Code::ConvOvfUUn});
    group(0x90, {Code::LdelemI1, Code::LdelemU1, Code::LdelemI2, Code::LdelemU2,
                 Code::LdelemI4, Code::LdelemU4, Code::LdelemI8, Code::LdelemI,
                 Code::LdelemR4, Code::LdelemR8, Code::LdelemRef, Code::StelemI,
                 Code::StelemI1, Code::StelemI2, Code::StelemI4, Code::StelemI8,
                 Code::StelemR4, Code::StelemR8, Code::StelemRef});
    group(0xb3, {Code::ConvOvfI1, Code::ConvOvfU1, Code::ConvOvfI2, Code::ConvOvfU2,
                 Code::ConvOvfI4, Code::ConvOvfU4, Code::ConvOvfI8, Code::ConvOvfU8});
    group(0xc3, {Code::Ckfinite});
    group(0xd1, {Code::ConvU2, Code::ConvU1, Code::ConvI, Code::ConvOvfI, Code::ConvOvfU,
                 Code::AddOvf, Code::AddOvfUn, Code::MulOvf, Code::MulOvfUn,
                 Code::SubOvf, Code::SubOvfUn});
    group(0xdf, {Code::StindI, Code::ConvU});
}

void literal_bits() {
    const uint8_t bytes[] = {0, 0x21, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88,
                             0x22, 0, 0, 0, 0x80, 0x23, 1, 0, 0, 0, 0, 0, 0xf8, 0x7f, 0x2a};
    const auto result = decode({bytes, sizeof(bytes)});
    require(result.size() == 5 &&
            result[1].code == Code::LdcI8 && result[1].operand == 0x44332211 &&
            result[1].high == 0x88776655 &&
            result[2].code == Code::LdcR4 && result[2].operand == 0x80000000 && !result[2].high &&
            result[3].code == Code::LdcR8 && result[3].operand == 1 &&
            result[3].high == 0x7ff80000 && result[4].code == Code::Ret,
            "truncated, reinterpreted or reordered literal bits");
    for (const uint32_t offset : {1u, 10u, 15u}) {
        const auto width = offset == 10 ? 4u : 8u;
        for (uint32_t n = 0; n < width; ++n) {
            malformed({bytes, offset + 1 + n}, offset);
        }
    }
}

void boundaries() {
    for (auto byte : std::initializer_list<uint8_t>{0x8f, 0xa3, 0xa4}) {
        const uint8_t body[] = {0, byte, 0x55, 0x44, 0x33, 0x02, 0x2a};
        const auto result = decode({body, sizeof(body)});
        require(result.size() == 3 && result[1].operand == 0x02334455 &&
                result[1].next_offset == 6, "typed vector token width");
        malformed({body, 5}, 1);
    }
    for (auto byte : std::initializer_list<uint8_t>{0x77, 0x78, 0xa6, 0xb2, 0xbb, 0xc4}) {
        const uint8_t body[] = {0, byte, 0x2a};
        malformed({body, sizeof(body)}, 1);
    }
    for (auto byte : std::initializer_list<uint8_t>{0x5b, 0x82, 0x90, 0x9c, 0xb3, 0xc3, 0xd7}) {
        const uint8_t body[] = {0, 0xfe, 0x12, 1, byte, 0x2a};
        malformed({body, sizeof(body)}, 1);
    }
    const uint8_t memory[] = {0xfe, 0x12, 1, 0x46, 0xfe, 0x13, 0xdf};
    const auto result = decode({memory, sizeof(memory)});
    require(result.size() == 2 && result[0].code == Code::LdindI1 && result[0].il_offset == 0 &&
            result[1].code == Code::StindI && result[1].il_offset == 4,
            "indirect access lost first prefix position");
    const uint8_t mid[] = {0x2b, 4, 0x21, 0, 0, 0, 0, 0, 0, 0, 0, 0x2a};
    malformed({mid, sizeof(mid)}, 0);
}

}  // namespace

int main() {
    numeric_bytes();
    literal_bits();
    boundaries();
    std::puts("Numeric CIL decoding, exact bits and malformed boundaries passed");
}
