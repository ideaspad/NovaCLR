#include "il/decode.h"

#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

using novaclr::il::Code;
using std::uint8_t;
using std::uint32_t;
using Body = std::vector<uint8_t>;

void require(bool ok, const char* reason) {
    if (!ok) {
        std::fprintf(stderr, "transfer decoder failed: %s\n", reason);
        std::exit(1);
    }
}

auto read_body(const Body& body) {
    return novaclr::il::decode({body.data(), static_cast<uint32_t>(body.size())});
}

void invalid(const Body& body, uint32_t il) {
    try {
        (void)read_body(body);
    } catch (const novaclr::Failure& failure) {
        require(failure.code == novaclr::Error::BadImage && failure.il_offset == il,
                "incorrect malformed instruction location");
        return;
    }
    require(false, "invalid control transfer accepted");
}

void destinations(const Body& instruction) {
    for (uint8_t i = 0; i <= instruction.size(); ++i) {
        for (auto bytes : {Body{0x2b, i}, Body{0x38, i, 0, 0, 0},
                           Body{0x45, 1, 0, 0, 0, i, 0, 0, 0}}) {
            const auto first = bytes.size();
            bytes.insert(bytes.end(), instruction.begin(), instruction.end());
            bytes.push_back(0x2a);
            if (i == 0 || i == instruction.size()) {
                const auto decoded = read_body(bytes);
                require(decoded.size() == 3 && decoded[1].il_offset == first &&
                        decoded[2].il_offset == first + instruction.size() &&
                        decoded[2].code == Code::Ret, "call prefix or separate ret target lost");
            } else {
                invalid(bytes, 0);
            }
        }
    }
}

void transfers() {
    const auto body = read_body({1, 0x27, 0x56, 0x34, 0x12, 0x06});
    require(body.size() == 2 && body[0].code == Code::Break && body[0].next_offset == 1 &&
            body[1].code == Code::Jmp && body[1].operand == 0x06123456 &&
            body[1].next_offset == 6, "break width or jump token lost");
    destinations({0x27, 0x56, 0x34, 0x12, 0x06});
    invalid({1, 0x27, 1, 0, 0}, 1);
    for (const auto call : Body{0x28, 0x29, 0x6f}) {
        const uint8_t table = call == 0x29 ? 0x11 : 0x06;
        const Body transfer{0xfe, 0x14, call, 3, 0, 0, table};
        destinations(transfer);
        Body partial{1};
        for (auto byte : transfer) {
            partial.push_back(byte);
            invalid(partial, 1);
        }
        partial.push_back(1);
        partial.push_back(0x2a);
        invalid(partial, 1);
        invalid({1, 0xfe, 0x14, 0xfe, 0x14, call, 3, 0, 0, table, 0x2a}, 1);
    }
    invalid({1, 0xfe, 0x14, 0x27, 1, 0, 0, 6, 0x2a}, 1);
    invalid({1, 0xfe, 0x14, 1, 0x2a}, 1);
    invalid({1, 0xfe, 0x14, 0x28, 1, 0, 0, 6, 0x2b, 0, 0x2a}, 1);
    // Keep the declared order for the verifier. Recognizing the boundaries
    // of a prefix chain does not permit the transfer layer to drop a prefix.
    for (bool tail_first : {false, true}) {
        const Body tail{0xfe, 0x14}, constrained{0xfe, 0x16, 2, 0, 0, 2};
        Body chain = tail_first ? tail : constrained;
        const auto& suffix = tail_first ? constrained : tail;
        chain.insert(chain.end(), suffix.begin(), suffix.end());
        chain.insert(chain.end(), {0x6f, 3, 0, 0, 6});
        destinations(chain);
        chain.push_back(0x2a);
        const auto decoded = read_body(chain);
        const auto& prefixes = decoded[0].prefixes;
        require(prefixes.size() == 2 && prefixes[0].il_offset == 0 &&
                prefixes[1].il_offset == (tail_first ? 2u : 6u) &&
                prefixes[tail_first ? 0 : 1].code == Code::Tail &&
                prefixes[tail_first ? 1 : 0].code == Code::Constrained &&
                prefixes[tail_first ? 1 : 0].operand == 0x02000002,
                "combined prefix order or constrained token changed");
    }
}

// ECMA-335 III.2.2 syntax only. FE 19 is reserved by the target CoreCLR
// and never grants this implementation permission to skip any check.
void masks(const Body& instruction, unsigned allowed) {
    for (unsigned mask = 0; mask <= 255; ++mask) {
        Body bytes{1, 0xfe, 0x19, static_cast<uint8_t>(mask)};
        bytes.insert(bytes.end(), instruction.begin(), instruction.end());
        if (!mask || (mask & ~allowed)) {
            invalid(bytes, 1);
        } else {
            const auto decoded = read_body(bytes);
            require(decoded.size() == 2 && decoded[1].prefixes.size() == 1 &&
                    decoded[1].prefixes[0].code == Code::No &&
                    decoded[1].prefixes[0].operand == mask, "check mask lost");
        }
    }
}

void no_prefix() {
    masks({0x74, 1, 0, 0, 2}, 1);
    masks({0x79, 1, 0, 0, 2}, 1);
    masks({0x8f, 1, 0, 0, 2}, 7);
    masks({0x94}, 6);
    masks({0x9e}, 6);
    masks({0xa2}, 7);
    masks({0xa4, 1, 0, 0, 2}, 7);
    masks({0x7b, 1, 0, 0, 4}, 4);
    masks({0x7d, 1, 0, 0, 4}, 4);
    masks({0x6f, 1, 0, 0, 6}, 4);
    masks({0xfe, 7, 1, 0, 0, 6}, 4);
    masks({0x28, 1, 0, 0, 6}, 0);
    masks({0x27, 1, 0, 0, 6}, 0);
    masks({1}, 0);
    destinations({0xfe, 0x19, 6, 0x94});
    invalid({1, 0xfe, 0x19}, 1);
    invalid({1, 0xfe, 0x19, 6}, 1);
    invalid({1, 0xfe, 0x19, 2, 0xfe, 0x19, 4, 0x94}, 1);
}

}  // namespace

int main() {
    transfers();
    no_prefix();
    std::puts("Jump, breakpoint, tail prefix, return boundary and no. syntax checks passed");
}
