#include "metadata/field_data.h"
#include "metadata/image.h"
#include "metadata/type_spec.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string_view>
#include <vector>

namespace {
using novaclr::metadata::ByteReader;
using novaclr::metadata::ElementType;
using novaclr::metadata::ParseError;
using novaclr::metadata::PeView;
using novaclr::metadata::Tables;
using novaclr::metadata::read_byte_data;
using novaclr::metadata::read_core_byte_data;
using novaclr::metadata::read_core_u32_data;
using novaclr::metadata::read_i32_data;
using Bytes = std::vector<uint8_t>;
using Words = std::vector<uint32_t>;

void check(bool condition, int line) {
    if (condition) return;
    std::fprintf(stderr, "CoreLib FieldRVA check failed at line %d\n", line);
    std::exit(1);
}

template<class Action>
void reject(int status, size_t offset, Action action) {
    try {
        action();
    } catch (const ParseError& error) {
        if (error.status == status && error.offset == offset && error.reason && *error.reason) return;
        std::fprintf(stderr, "got %d at %zu: %s\n", error.status, error.offset, error.reason);
    }
    std::fprintf(stderr, "expected %d at %zu\n", status, offset);
    std::exit(1);
}

uint32_t matching(const Tables& t, size_t table, size_t column, uint32_t value) {
    for (uint32_t row = 1; row <= t.count(table); ++row) {
        if (t.get(table, row, column) == value) return row;
    }
    check(false, __LINE__);
    return 0;
}

// Resolve the actual ldtoken operand, including the method instantiation.
// The production reader is independent of the declaring method and its name.
uint32_t source_field(const PeView& pe, const Tables& t, std::string_view getter) {
    const ByteReader reader(pe.bytes());
    for (uint32_t row = 1; row <= t.count(6); ++row) {
        if (t.string(t.get(6, row, 3)) != getter) continue;
        const auto body = pe.method_body(t.get(6, row, 0), t.offset(6, row, 0),
                                         {t.count(1), t.count(2), t.count(27)});
        const auto at = body.il.offset;
        check(body.il.size == 11 && reader.read8(at) == 0xd0 && reader.read8(at + 5) == 0x28 &&
              reader.read8(at + 10) == 0x2a, __LINE__);
        const auto spec = novaclr::metadata::read_method_spec(pe, t, reader.read32(at + 6));
        check(spec.arguments.size() == 1 && spec.arguments.front().kind == ElementType::U4 &&
              (spec.method_token >> 24) == 6 &&
              t.string(t.get(6, spec.method_token & 0xffffffu, 3)) == "CreateSpan", __LINE__);
        return reader.read32(at + 1);
    }
    check(false, __LINE__);
    return 0;
}

void put(Bytes& data, size_t at, size_t width, uint32_t value) {
    check(width >= 1 && width <= 4, __LINE__);
    for (size_t i = 0; i < width; ++i) {
        data.at(at + i) = static_cast<uint8_t>(value);
        value >>= 8;
    }
    check(value == 0, __LINE__);
}

Words verify(const Bytes& bytes) {
    const PeView pe(bytes);
    const Tables t(pe);
    const ByteReader reader(bytes);
    const auto token = source_field(pe, t, "get_UInt32Powers10");
    const auto normal = source_field(pe, t, "get_DaysToMonth365");
    const auto leap = source_field(pe, t, "get_DaysToMonth366");
    check(normal != leap && normal != token && leap != token, __LINE__);
    check(read_core_u32_data(pe, t, normal) ==
          Words({0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334, 365}), __LINE__);
    check(read_core_u32_data(pe, t, leap) ==
          Words({0, 31, 60, 91, 121, 152, 182, 213, 244, 274, 305, 335, 366}), __LINE__);
    std::printf("DateTime fields=%08x,%08x words=26 OK\n", normal, leap);
    const auto rid = token & 0xffffffu;
    const auto expected = read_core_u32_data(pe, t, token);
    check(expected == Words({1, 10, 100, 1000, 10000, 100000, 1000000, 10000000,
                             100000000, 1000000000}), __LINE__);
    const auto rva_row = matching(t, 29, 1, rid);
    const auto rva_at = t.offset(29, rva_row, 0);
    const auto rva = t.get(29, rva_row, 0);
    const auto range = pe.map_payload_rva(rva, rva_at, "field data");
    const auto sig = t.blob(t.get(4, rid, 2));
    const auto carrier = novaclr::metadata::decode_type_spec(bytes.data() + sig.offset + 1,
        sig.size - 1, sig.offset + 1, {t.count(2), t.count(1), 0, 0}).type_token & 0xffffffu;
    const auto layout = matching(t, 15, 2, carrier);
    const auto value = t.get(2, carrier, 3) >> 2;
    const auto object = t.get(2, value, 3) >> 2;
    const auto base_at = t.offset(2, carrier, 3);
    reject(3, base_at, [&] { read_i32_data(pe, t, token); });
    reject(3, base_at, [&] { read_byte_data(pe, t, token); });
    for (auto invalid : {0x04000000u, 0x04ffffffu, 0x06000001u}) {
        reject(3, t.count_offset(4), [&] { read_core_u32_data(pe, t, invalid); });
    }
    const Bytes other(bytes);
    reject(3, t.count_offset(4), [&] { read_core_u32_data(PeView(other), t, token); });
    int mutations = 0;
    const auto change = [&](size_t pos, size_t width, uint32_t replacement, int status, size_t at) {
        auto copy = bytes;
        put(copy, pos, width, replacement);
        reject(status, at, [&] {
            const PeView view(copy);
            const Tables tables(view);
            read_core_u32_data(view, tables, token);
        });
        check(expected == read_core_u32_data(pe, t, token), __LINE__);
        ++mutations;
    };
    const auto identity_at = t.offset(32, 1, 7);
    change(t.offset(32, 1, 1), 2, 9, 5, identity_at);
    const auto key = t.blob(t.get(32, 1, 6));
    change(key.offset + key.size - 1, 1, reader.read8(key.offset + key.size - 1) ^ 1u, 5, identity_at);
    const auto flags = t.get(4, rid, 0);
    const auto flags_at = t.offset(4, rid, 0);
    change(flags_at, 2, flags & ~0x10u, 3, flags_at);
    change(flags_at, 2, flags & ~0x20u, 5, flags_at);
    change(flags_at, 2, flags | 0x40u, 3, flags_at);
    change(flags_at, 2, flags & ~0x100u, 3, flags_at);
    change(sig.offset, 1, 0, 3, sig.offset);
    change(sig.offset + 1, 1, 0x12, 5, sig.offset + 1);
    const auto type_at = t.offset(2, carrier, 0);
    change(type_at, 4, t.get(2, carrier, 0) & ~0x100u, 5, type_at);
    change(type_at, 4, t.get(2, carrier, 0) & ~0x10u, 5, type_at);
    const auto coded = t.offset(2, carrier, 4) - base_at;
    change(base_at, coded, 0, 3, base_at);
    change(base_at, coded, object << 2, 3, base_at);
    change(t.offset(2, value, 3), coded, 0, 3, t.offset(2, value, 3));
    change(t.offset(2, object, 3), coded, value << 2, 3, t.offset(2, object, 3));
    change(t.offset(2, value, 0), 4, t.get(2, value, 0) & ~0x80u, 3, t.offset(2, value, 0));
    change(t.offset(2, object, 0), 4, t.get(2, object, 0) | 0x80u, 3, t.offset(2, object, 0));
    const auto generic = t.offset(42, 1, 2);
    change(generic, t.offset(42, 1, 3) - generic, value << 1, 3, t.offset(2, value, 0));
    change(generic, t.offset(42, 1, 3) - generic, carrier << 1, 3, generic);
    const auto nested = t.offset(41, 1, 0);
    change(nested, t.offset(41, 1, 1) - nested, object, 3, t.offset(2, object, 0));
    // Reuse an unrelated System type's namespace while duplicating the name.
    uint32_t sibling = 1;
    while (sibling <= t.count(2) &&
           (sibling == value || sibling == object || t.string(t.get(2, sibling, 2)) != "System")) ++sibling;
    check(sibling <= t.count(2), __LINE__);
    const auto name = t.offset(2, sibling, 1);
    const auto name_size = t.offset(2, sibling, 2) - name;
    change(name, name_size, t.get(2, value, 1), 3, name);
    change(name, name_size, t.get(2, object, 1), 3, name);
    const auto pack_at = t.offset(15, layout, 0);
    change(pack_at, 2, 3, 3, pack_at);
    change(pack_at, 2, 8, 5, pack_at);
    const auto size_at = t.offset(15, layout, 1);
    change(size_at, 4, 0, 3, size_at);
    change(size_at, 4, 39, 3, size_at);
    change(size_at, 4, 1024 * 1024 + 4, 7, size_at);
    check(layout + 2 <= t.count(15) && rva_row + 2 <= t.count(29), __LINE__);
    const auto duplicate_layout = t.offset(15, layout + 1, 2);
    change(duplicate_layout, t.offset(15, layout + 2, 0) - duplicate_layout,
           carrier, 3, duplicate_layout);
    const auto duplicate_field = t.offset(29, rva_row + 1, 1);
    change(duplicate_field, t.offset(29, rva_row + 2, 0) - duplicate_field, rid, 3, duplicate_field);
    const auto next = t.offset(29, rva_row + 1, 0);
    change(next, 4, rva + 4, 3, next);
    change(rva_at, 4, rva + 1, 3, rva_at);
    change(rva_at, 4, 0xffffffffu, 3, rva_at);
    const auto metadata_rva = reader.read32(pe.cli().offset + 8);
    change(rva_at, 4, metadata_rva, 3, rva_at);
    change(rva_at, 4, metadata_rva - 4, 3, rva_at);
    change(rva_at, 4, rva + static_cast<uint32_t>((range.size - 1) & ~size_t{3}), 3, rva_at);
    // Preserve all unsigned bits, read actual bytes and retain no borrowed pointers.
    auto copy = bytes;
    put(copy, range.offset, 4, 0x80000000u);
    put(copy, range.offset + 36, 4, 0xffffffffu);
    const PeView view(copy);
    const Tables parsed(view);
    auto replaced = expected;
    replaced.front() = 0x80000000u;
    replaced.back() = 0xffffffffu;
    check(replaced == read_core_u32_data(view, parsed, token), __LINE__);
    check(expected == read_core_u32_data(pe, t, token), __LINE__);
    std::printf("CoreLib field=%08x RVA=%08x words=%zu mutations=%d recovery OK\n",
                token, rva, expected.size(), mutations);
    return expected;
}

Bytes read_file(const char* path) {
    std::ifstream stream(path, std::ios::binary);
    check(stream.good(), __LINE__);
    return Bytes((std::istreambuf_iterator<char>(stream)), {});
}

// The reference delegate returns the contents. Independently follow the
// getter's ldsflda and actual length constant to select the storage in the PE.
void verify_bytes(const Bytes& image, int count, char** pairs) {
    const PeView pe(image);
    const Tables tables(pe);
    const ByteReader reader(image);
    size_t total = 0;
    for (int i = 0; i < count; i += 2) {
        char* end = nullptr;
        const auto method = std::strtoul(pairs[i], &end, 16);
        const auto rid = static_cast<uint32_t>(method & 0xffffffu);
        check(*end == '\0' && method >> 24 == 6 && rid && rid <= tables.count(6), __LINE__);
        const auto body = pe.method_body(tables.get(6, rid, 0), tables.offset(6, rid, 0),
                                          {tables.count(1), tables.count(2), tables.count(27)});
        const auto at = body.il.offset;
        check(body.il.size == 16 && reader.read8(at) == 0x7f && reader.read8(at + 5) == 0x20 &&
              reader.read8(at + 10) == 0x73 && reader.read8(at + 15) == 0x2a, __LINE__);
        const auto token = reader.read32(at + 1);
        const auto length = reader.read32(at + 6);
        const auto expected = read_file(pairs[i + 1]);
        check(length == expected.size() && length > 0, __LINE__);
        const auto actual = read_core_byte_data(pe, tables, token, length);
        check(actual == expected, __LINE__);
        total += length;

        const auto field = token & 0xffffffu;
        const auto signature = tables.offset(4, field, 2);
        for (auto invalid : {0u, length - 1, length + 1, 0xffffffffu}) {
            reject(3, signature, [&] { read_core_byte_data(pe, tables, token, invalid); });
        }
        if (i == 0) {
            reject(3, tables.count_offset(4), [&] { read_core_byte_data(pe, tables, rid, length); });
            auto copy = image;
            reject(3, tables.count_offset(4), [&] { read_core_byte_data(PeView(copy), tables, token, length); });
            const auto flags = tables.offset(4, field, 0);
            put(copy, flags, 2, tables.get(4, field, 0) & ~0x20u);
            reject(5, flags, [&] {
                const PeView view(copy);
                read_core_byte_data(view, Tables(view), token, length);
            });
            copy = image;
            put(copy, tables.offset(32, 1, 1), 2, 9);
            reject(5, tables.offset(32, 1, 7), [&] {
                const PeView view(copy);
                read_core_byte_data(view, Tables(view), token, length);
            });
            // A payload change must be observed only by the altered image.
            copy = image;
            const auto row = matching(tables, 29, 1, field);
            const auto data = pe.map_payload_rva(tables.get(29, row, 0), tables.offset(29, row, 0), "RVA");
            copy.at(data.offset + length - 1) ^= 0xff;
            auto changed = expected;
            changed.back() ^= 0xff;
            const PeView view(copy);
            check(read_core_byte_data(view, Tables(view), token, length) == changed, __LINE__);
        }
        check(read_core_byte_data(pe, tables, token, length) == expected, __LINE__);
        std::printf("getter=%08lx field=%08x bytes=%u OK\n", method, token, length);
    }
    std::printf("PASS CoreLib byte tables=%d bytes=%zu\n", count / 2, total);
}

}  // namespace

int main(int argc, char** argv) try {
    check(argc >= 2 && argc % 2 == 0, __LINE__);
    const auto words = verify(read_file(argv[1]));
    if (argc > 2) verify_bytes(read_file(argv[1]), argc - 2, argv + 2);
    check(words.size() == 10 && words.back() == 1000000000u, __LINE__);
    std::puts("PASS CreateSpan<UInt32> data, isolation, bounds, identity and input release");
    return 0;
} catch (const ParseError& error) {
    std::fprintf(stderr, "unexpected %d at %zu: %s\n", error.status, error.offset, error.reason);
    return 1;
}
