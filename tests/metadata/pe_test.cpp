#include "metadata/image.h"
#include "metadata/pe.h"

#include <cstdio>
#include <cstdlib>
#include <limits>

namespace {

using novaclr::metadata::ByteReader;
using novaclr::metadata::ParseError;
using novaclr::metadata::PeView;
using Bytes = std::vector<uint8_t>;

void check(bool ok, int line) {
    if (!ok) {
        std::fprintf(stderr, "pe_test failure at line %d\n", line);
        std::exit(1);
    }
}

template<class Action>
void reject(size_t offset, Action action) {
    try {
        action();
    } catch (const ParseError& error) {
        if (error.status == 3 && error.offset == offset) {
            return;
        }
        std::fprintf(stderr, "unexpected %s at %zu\n", error.reason, error.offset);
    }
    std::fprintf(stderr, "expected invalid image at %zu\n", offset);
    std::exit(1);
}

void put(Bytes& data, size_t offset, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) {
        data.at(offset + i) = static_cast<uint8_t>(value >> (8 * i));
    }
}

// Synthetic PE32+ envelope. One section at RVA 0x2000, file offset 0x200.
// Its last 16 raw bytes are alignment padding. Tables are opaque at this layer.
Bytes make_image() {
    Bytes data(0x400);
    put(data, 0, 0x5a4d);
    put(data, 0x3c, 0x80);
    put(data, 0x80, 0x4550);
    put(data, 0x84, 0x00018664);
    put(data, 0x94, 0x202200f0);
    put(data, 0x98, 0x20b);
    put(data, 0xb8, 0x2000);
    put(data, 0xbc, 0x200);
    put(data, 0xd0, 0x4000);
    put(data, 0xd4, 0x200);
    put(data, 0x104, 16);
    put(data, 0x178, 0x2000);
    put(data, 0x17c, 72);
    put(data, 0x190, 0x1f0);
    put(data, 0x194, 0x2000);
    put(data, 0x198, 0x200);
    put(data, 0x19c, 0x200);
    put(data, 0x200, 72);
    put(data, 0x204, 0x50002);
    put(data, 0x208, 0x2100);
    put(data, 0x20c, 64);
    put(data, 0x210, 1);
    put(data, 0x300, 0x424a5342);
    put(data, 0x304, 0x10001);
    put(data, 0x30c, 4);
    put(data, 0x310, 'v');
    put(data, 0x314, 1u << 16);
    put(data, 0x318, 40);
    put(data, 0x31c, 24);
    put(data, 0x320, 0x7e23);
    return data;
}

void test_bounds() {
    Bytes data(1);
    reject(0, [&] { (void)PeView(data); });
    data = make_image();
    const size_t max_size = std::numeric_limits<size_t>::max();
    reject(max_size, [&] { (void)ByteReader(data).read64(max_size); });
    reject(1, [&] { ByteReader(data).require(1, max_size, "overflow"); });
    for (size_t size = 0; size < data.size(); ++size) {
        const Bytes prefix(data.data(), data.data() + size);
        try {
            (void)PeView(prefix);
            check(false, __LINE__);
        } catch (const ParseError& error) {
            check(error.status == 3, __LINE__);
        }
    }
    check(PeView(data).stream("#~").offset == 0x328, __LINE__);
    put(data, 0x318, 44);
    reject(0x318, [&] { (void)PeView(data); });
    data = make_image();
    put(data, 0x19c, 0x400);
    reject(0x19c, [&] { (void)PeView(data); });
    data = make_image();
    put(data, 0x318, 0x20);
    reject(0x318, [&] { (void)PeView(data); });
    data = make_image();
    put(data, 0x84, 0x00028664);
    put(data, 0x1b8, 0x100);
    put(data, 0x1bc, 0x2000);
    reject(0x1bc, [&] { (void)PeView(data); });
}

void test_method_ranges() {
    Bytes data = make_image();
    data[0x3ee] = 6;
    data[0x3ef] = 0x2a;
    const auto tiny = PeView(data).method_body(0x21ee, 8, {});
    check(tiny.body.size == 2 && tiny.il.offset == 0x3ef && tiny.max_stack == 8, __LINE__);
    data[0x3ee] = 10;
    reject(0x3ee, [&] { (void)PeView(data).method_body(0x21ee, 8, {}); });
    reject(8, [&] { (void)PeView(data).method_body(0x21f0, 8, {}); });

    // Fat body with 3 IL bytes, 1 padding byte, small and fat EH sections.
    put(data, 0x250, 0x2301b);
    put(data, 0x254, 3);
    put(data, 0x258, 0x11000001);
    put(data, 0x260, 0x1081);
    put(data, 0x268, 0x01000101);
    put(data, 0x26c, 0x01000002);
    put(data, 0x270, 0x1c41);
    put(data, 0x274, 2);
    put(data, 0x27c, 1);
    put(data, 0x280, 2);
    put(data, 0x284, 1);
    reject(0x26c, [&] { (void)PeView(data).method_body(0x2050, 8, {1, 2, 3}); });
    const auto read_fat = [&] { return PeView(data).method_body(0x2050, 8, {2, 0, 0}); };
    const auto fat = read_fat();
    check(fat.body.size == 60 && fat.il.offset == 0x25c && fat.il.size == 3, __LINE__);
    check(fat.local_signature == 0x11000001 && fat.max_stack == 2, __LINE__);
    check(fat.init_locals && fat.has_sections, __LINE__);
    put(data, 0x270, 0xfffffc41);
    reject(0x270, read_fat);
    put(data, 0x254, 0xffffffff);
    reject(0x254, read_fat);
}

}  // namespace

int main() {
    test_bounds();
    test_method_ranges();
}
