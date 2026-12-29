#include "metadata/field_data.h"
#include "metadata/image.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <vector>

namespace {

using novaclr::metadata::ByteReader;
using novaclr::metadata::ParseError;
using novaclr::metadata::PeView;
using novaclr::metadata::Tables;
using novaclr::metadata::read_byte_data;
using novaclr::metadata::read_i32_data;
using Bytes = std::vector<uint8_t>;

void check(bool condition, int line) {
    if (!condition) {
        std::fprintf(stderr, "FieldRVA test failed at line %d\n", line);
        std::exit(1);
    }
}

template<class Action>
void reject(int status, size_t offset, Action action) {
    try {
        action();
    } catch (const ParseError& error) {
        if (error.status == status && error.offset == offset && error.reason && error.reason[0]) {
            return;
        }
        std::fprintf(stderr, "got %d at %zu: %s\n", error.status, error.offset, error.reason);
    }
    std::fprintf(stderr, "expected %d at %zu\n", status, offset);
    std::exit(1);
}

void test_rejections(const PeView& pe, const Tables& tables) {
    check(tables.count(29) == 5 && tables.count(15) == 5, __LINE__);
    const auto rid = tables.get(29, 1, 1);
    const auto token = 0x04000000u | rid;
    const auto expected = read_i32_data(pe, tables, token);
    const auto octets = read_byte_data(pe, tables, token);
    check(octets.size() == expected.size() * 4, __LINE__);
    for (size_t i = 0; i < octets.size(); ++i) {
        const auto bits = static_cast<uint32_t>(expected[i / 4]);
        check(octets[i] == static_cast<uint8_t>(bits >> (8 * (i % 4))), __LINE__);
    }
    const auto count_at = tables.count_offset(4);
    for (const auto bad : {0x04000000u, 0x04ffffffu, 0x06000001u}) {
        reject(3, count_at, [&] { read_i32_data(pe, tables, bad); });
        reject(3, count_at, [&] { read_byte_data(pe, tables, bad); });
    }
    const Bytes other = pe.bytes();
    reject(3, count_at, [&] { read_i32_data(PeView(other), tables, token); });
    reject(3, count_at, [&] { read_byte_data(PeView(other), tables, token); });

    const auto change = [&](size_t pos, size_t width, uint32_t value, int status, size_t at,
                            bool check_octets = true) {
        Bytes damaged = pe.bytes();
        for (size_t i = 0; i < width; ++i) {
            damaged.at(pos + i) = static_cast<uint8_t>(value >> (i * 8));
        }
        const PeView view(damaged);
        const Tables mutated(view);
        reject(status, at, [&] { read_i32_data(view, mutated, token); });
        if (check_octets) reject(status, at, [&] { read_byte_data(view, mutated, token); });
        check(read_byte_data(pe, tables, token) == octets, __LINE__);
        check(read_i32_data(pe, tables, token) == expected, __LINE__);
    };

    const auto flags = tables.get(4, rid, 0);
    const auto at = tables.offset(4, rid, 0);
    change(at, 2, flags & ~0x10u, 3, at);
    change(at, 2, flags & ~0x100u, 3, at);
    change(at, 2, flags | 0x40u, 3, at);
    change(at, 2, flags & ~0x20u, 5, at);

    const auto rva = tables.get(29, 1, 0);
    const auto rva_at = tables.offset(29, 1, 0);
    const auto duplicate = tables.offset(29, 2, 1);
    change(duplicate, 2, rid, 3, duplicate);
    const auto other_rva = tables.offset(29, 2, 0);
    change(other_rva, 4, rva, 3, other_rva);
    if (expected.size() > 1) {
        change(other_rva, 4, rva + 4, 3, other_rva);
    }
    change(rva_at, 4, 0xffffffffu, 3, rva_at);
    change(rva_at, 4, rva + 1, 3, rva_at, false);
    const ByteReader file(pe.bytes());
    const auto metadata_rva = file.read32(pe.cli().offset + 8);
    change(rva_at, 4, metadata_rva, 3, rva_at);
    change(rva_at, 4, metadata_rva - 4, 3, rva_at);
    const auto remaining = pe.map_rva(rva, rva_at, "fixture mapping").size;
    change(rva_at, 4, rva + static_cast<uint32_t>((remaining - 1) & ~size_t{3}), 3, rva_at);

    const auto sig = tables.blob(tables.get(4, rid, 2));
    // The small fixture's TypeDefOrRef is one byte. Never patch a different shape.
    check(sig.size == 3 && (file.read8(sig.offset + 2) & 0x83) == 0, __LINE__);
    const auto type = static_cast<uint32_t>(file.read8(sig.offset + 2)) >> 2;
    change(sig.offset, 1, 0, 3, sig.offset);
    change(sig.offset + 1, 1, 0x12, 5, sig.offset + 1);
    change(sig.offset + 2, 1, 0, 3, sig.offset + 2);
    const auto type_at = tables.offset(2, type, 0);
    change(type_at, 4, tables.get(2, type, 0) & ~0x10u, 5, type_at);
    const auto base_at = tables.offset(2, type, 3);
    change(base_at, 2, 0, 3, base_at);
    const auto type_ref = tables.get(2, type, 3) >> 2;
    const auto scope_at = tables.offset(1, type_ref, 0);
    const auto assembly_ref = tables.get(1, type_ref, 0) >> 2;
    change(tables.offset(35, assembly_ref, 0), 2, 9, 5, scope_at);
    uint32_t layout = 1;
    while (tables.get(15, layout, 2) != type) {
        ++layout;
    }
    const auto other_row = layout == 1 ? 2u : 1u;
    const auto owner_at = tables.offset(15, layout, 2);
    change(owner_at, 2, tables.get(15, other_row, 2), 3, sig.offset + 1);
    change(tables.offset(15, other_row, 2), 2, type, 3,
           tables.offset(15, layout == 1 ? other_row : layout, 2));
    const auto pack_at = tables.offset(15, layout, 0);
    const auto size_at = tables.offset(15, layout, 1);
    change(pack_at, 2, 3, 3, pack_at);
    change(pack_at, 2, 2, 5, pack_at);
    change(pack_at, 2, 8, 5, pack_at);
    // An aligned Pack=1 initializer has the same bytes as the Pack=4
    // span fixture. A smaller packing value never relaxes i32 alignment.
    Bytes packed = pe.bytes();
    packed.at(pack_at) = 1;
    packed.at(pack_at + 1) = 0;
    const auto test_packed = [&] {
        const PeView view(packed);
        const Tables parsed(view);
        return read_i32_data(view, parsed, token);
    };
    check(test_packed() == expected, __LINE__);
    packed.at(rva_at) ^= 1;
    reject(3, rva_at, test_packed);
    packed.at(rva_at) ^= 1;
    packed.at(size_at) ^= 1;
    reject(3, size_at, test_packed);
    packed.at(size_at) ^= 1;
    check(test_packed() == expected, __LINE__);
    change(size_at, 4, 0, 3, size_at);
    change(size_at, 4, 7, 3, size_at, false);
    change(size_at, 4, 1024 * 1024 + 4, 7, size_at);
}

}  // namespace

int main(int argc, char** argv) {
    check(argc == 3, __LINE__);
    std::ifstream input(argv[1], std::ios::binary);
    std::ifstream oracle(argv[2]);
    check(input.good() && oracle.good(), __LINE__);
    const Bytes bytes(std::istreambuf_iterator<char>{input}, {});
    const PeView pe(bytes);
    const Tables tables(pe);
    for (size_t i = 0; i < 5; ++i) {
        uint32_t token = 0;
        size_t length = 0;
        check(static_cast<bool>(oracle >> token >> length), __LINE__);
        auto values = read_i32_data(pe, tables, token);
        check(values.size() == length && length > 0, __LINE__);
        for (int32_t value : values) {
            int32_t expected = 0;
            check((oracle >> expected) && expected == value, __LINE__);
        }
        values.front() ^= 1;
        check(values != read_i32_data(pe, tables, token), __LINE__);
    }
    check((oracle >> std::ws).eof(), __LINE__);
    test_rejections(pe, tables);
    std::puts("FieldRVA: 5 managed comparisons, rejection and recovery checks passed");
}
