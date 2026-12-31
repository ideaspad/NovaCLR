#include "il/decode.h"

#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

using novaclr::il::Code;
using std::uint8_t;
using std::uint32_t;
using IL = std::vector<uint8_t>;

void require(bool ok, const char* message) {
    if (!ok) {
        std::fprintf(stderr, "block decoder failed: %s\n", message);
        std::exit(1);
    }
}

auto decode(const IL& bytes) {
    return novaclr::il::decode({bytes.data(), static_cast<uint32_t>(bytes.size())});
}

void malformed(const IL& bytes, uint32_t offset) {
    try {
        (void)decode(bytes);
    } catch (const novaclr::Failure& failure) {
        require(failure.code == novaclr::Error::BadImage && failure.il_offset == offset,
                "wrong malformed instruction location");
        return;
    }
    require(false, "accepted malformed block or prefix");
}

// Test every interior byte, including the start of a second prefix and the
// opcode itself. Only the initial prefix is an instruction boundary.
void boundaries(const IL& instruction) {
    const auto size = static_cast<uint32_t>(instruction.size());
    for (uint32_t offset = 0; offset < size; ++offset) {
        const auto delta = static_cast<uint8_t>(offset);
        const IL short_br{0x2b, delta}, leave{0xde, delta}, long_br{0x38, delta, 0, 0, 0};
        const IL table{0x45, 1, 0, 0, 0, delta, 0, 0, 0};
        for (auto body : {short_br, leave, long_br, table}) {
            const auto boundary = body.size();
            body.insert(body.end(), instruction.begin(), instruction.end());
            body.push_back(0x2a);
            if (offset) {
                malformed(body, 0);
            } else {
                const auto decoded = decode(body);
                require(decoded.size() == 3 && decoded[1].il_offset == boundary,
                        "valid branch into first prefix lost");
            }
        }
        IL backward(instruction);
        backward.push_back(0x2b);
        backward.push_back(static_cast<uint8_t>(offset - size - 2));
        if (offset) {
            malformed(backward, size);
        } else {
            require(decode(backward)[1].operand == 0, "backward branch into first prefix");
        }
        IL partial{0};
        partial.insert(partial.end(), instruction.begin(), instruction.begin() + offset);
        if (offset) {
            malformed(partial, 1);
        }
    }
}

void blocks() {
    const auto data = decode({0x70, 0x56, 0x34, 0x12, 0x02, 0xfe, 0x17, 0xfe, 0x18, 0x2a});
    require(data.size() == 4 && data[0].code == Code::Cpobj && data[0].operand == 0x02123456 &&
            data[1].code == Code::Cpblk && data[1].il_offset == 5 && data[1].next_offset == 7 &&
            data[2].code == Code::Initblk && data[2].il_offset == 7 && data[2].next_offset == 9 &&
            data[3].code == Code::Ret, "incorrect block opcode or width");
    boundaries({0x70, 0x56, 0x34, 0x12, 0x02});
    for (const auto op : IL{0x17, 0x18}) {
        for (const auto alignment : IL{1, 2, 4}) {
            const IL bytes{0xfe, 0x12, alignment, 0xfe, op};
            const auto block = decode(bytes).at(0);
            require(block.prefixes.size() == 1 && block.prefixes[0].code == Code::Unaligned &&
                    block.prefixes[0].operand == alignment && block.il_offset == 0 &&
                    block.next_offset == bytes.size(), "block alignment or IL position lost");
            boundaries(bytes);
        }
        for (const auto bad : IL{0, 3, 5, 8, 0xff}) {
            malformed({0, 0xfe, 0x12, bad, 0xfe, op}, 1);
        }
        malformed({0, 0xfe, 0x12, 1, 0xfe, 0x12, 2, 0xfe, op}, 1);
        malformed({0, 0xfe, 0x1e, 0xfe, op}, 1);
        // Decoding a prefix chain grants no permission to execute it.
        boundaries({0xfe, 0x13, 0xfe, 0x12, 1, 0xfe, op});
        boundaries({0xfe, 0x12, 2, 0xfe, 0x13, 0xfe, op});
    }
    malformed({0, 0xfe, 0x12, 1, 0x70, 1, 0, 0, 2}, 1);
}

void addresses() {
    const IL readonly_address{0xfe, 0x1e, 0x8f, 0x12, 0, 0, 0x01};
    const auto address = decode(readonly_address).at(0);
    require(address.code == Code::Ldelema && address.prefixes.size() == 1 &&
            address.prefixes[0].code == Code::Readonly && address.operand == 0x01000012,
            "readonly array address lost");
    boundaries(readonly_address);
    boundaries({0xfe, 0x12, 1, 0x4a});
    boundaries({0xfe, 0x12, 2, 0x7d, 1, 0, 0, 4});
    malformed({0, 0xfe, 0x1e, 0xfe, 0x1e, 0x8f, 1, 0, 0, 2}, 1);
    malformed({0, 0xfe, 0x1e, 0x4a}, 1);
    malformed({0, 0xfe, 0x1e, 0x70, 1, 0, 0, 2}, 1);
    malformed({0, 0xfe, 0x12, 1, 0x8f, 1, 0, 0, 2}, 1);
}

}  // namespace

int main() {
    blocks();
    addresses();
    std::puts("Block CIL, readonly and unaligned prefix boundary checks passed");
}
