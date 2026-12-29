#include "metadata/image.h"
#include "metadata/tables.h"
#include "metadata/utf8.h"

#include <cstdio>
#include <vector>

namespace {

using novaclr::metadata::FileRange;
using novaclr::metadata::ParseError;
using novaclr::metadata::Tables;

#define CHECK(expr) do { \
    if (!(expr)) { \
        std::fprintf(stderr, "%s failed at line %d: %s\n", __func__, __LINE__, #expr); \
        return false; \
    } \
} while (0)

// L03. Synthetic stream slices exercise the physical layout in ECMA-335
// II.22 and II.24.2.6 independently of PE mapping and symbol resolution.
struct Fixture {
    std::vector<uint8_t> bytes;
    FileRange data{}, strings{}, blobs{}, guids{};
    size_t extends_field, last_field, signature, mvid, field_list;
    size_t simple_width, coded_width, heap_width;

    void set(size_t at, uint32_t value, size_t width) {
        for (size_t i = 0; i < width; ++i) {
            bytes.at(at + i) = static_cast<uint8_t>(value >> (8 * i));
        }
    }

    size_t append(uint32_t value, size_t width) {
        const size_t at = bytes.size();
        bytes.resize(at + width);
        set(at, value, width);
        return at;
    }

    Fixture(bool wide, bool wide_heaps) {
        const uint32_t fields = wide ? 65536 : 65535;
        const uint32_t refs = wide ? 16384 : 16383;
        const uint32_t index = wide_heaps ? 65536 : 1;
        simple_width = wide ? 4 : 2;
        coded_width = wide ? 4 : 2;
        heap_width = wide_heaps ? 4 : 2;
        bytes.resize(12);  // Nonzero stream offset for diagnostics.
        data.offset = bytes.size();
        append(0, 4);
        append(2, 2);
        append(wide_heaps ? 7 : 0, 1);
        append(1, 1);
        append(0x10017, 4);  // Module, TypeRef, TypeDef, Field, FieldLayout
        append(0, 4);
        append(0, 4);
        append(0, 4);
        append(1, 4);
        append(refs, 4);
        append(2, 4);
        append(fields, 4);
        append(1, 4);

        append(0, 2);
        append(index, heap_width);
        mvid = append(index, heap_width);
        append(0, heap_width);
        append(0, heap_width);
        for (uint32_t i = 0; i < refs; ++i) {
            append(4, coded_width);  // ResolutionScope = Module[1]
            append(index, heap_width);
            append(0, heap_width);
        }
        for (uint32_t i = 0; i < 2; ++i) {
            append(0, 4);
            append(index, heap_width);
            append(0, heap_width);
            extends_field = append((refs << 2) | 1, coded_width);  // TypeRef
            field_list = append(i == 0 ? 1 : fields, simple_width);
            append(1, 2);
        }
        for (uint32_t i = 0; i < fields; ++i) {
            append(0, 2);
            append(index, heap_width);
            signature = append(index, heap_width);
        }
        append(0, 4);
        last_field = append(fields, simple_width);
        data.size = bytes.size() - data.offset;
        strings = {bytes.size(), index + 2};
        bytes.resize(strings.offset + strings.size);
        bytes[strings.offset + index] = 'T';
        blobs = {bytes.size(), index + 3};
        bytes.resize(blobs.offset + index);
        bytes.insert(bytes.end(), {2, 6, 8});
        guids = {bytes.size(), index * 16};
        bytes.resize(guids.offset + guids.size);
        bytes.back() = 1;
    }

    Tables read() const {
        return Tables(bytes, data, strings, blobs, guids);
    }

    bool rejected_at(size_t expected) const {
        try {
            read();
        } catch (const ParseError& error) {
            if (error.status == 3 && error.offset == expected && error.reason[0] != '\0') {
                return true;
            }
            std::fprintf(stderr, "expected %zu, got %zu (%s)\n", expected, error.offset, error.reason);
        }
        return false;
    }
};

bool test_compressed_blob_lengths() {
    // Empty table set followed by a standalone #Blob stream. Check both
    // transitions and that the length excludes its own prefix.
    std::vector<uint8_t> bytes(24);
    bytes[4] = 2;
    bytes[7] = 1;
    bytes.insert(bytes.end(), {0, 0x80, 0x80});
    bytes.resize(bytes.size() + 128);
    bytes.insert(bytes.end(), {0xc0, 0, 0x40, 0});
    bytes.resize(bytes.size() + 16384);
    bytes.insert(bytes.end(), {0x80, 0x01, 0, 0xc0});
    const Tables t(bytes, {0, 24}, {}, {24, bytes.size() - 24}, {});
    CHECK(t.blob(0).size == 0);
    CHECK(t.blob(1).offset == 27 && t.blob(1).size == 128);
    CHECK(t.blob(131).offset == 159 && t.blob(131).size == 16384);
    for (uint32_t invalid : {16519u, 16522u}) {
        try {
            t.blob(invalid);
            return false;
        } catch (const ParseError& error) {
            CHECK(error.status == 3 && error.offset == 24 + invalid);
        }
    }
    return true;
}

bool test_utf8_and_repeated_suffixes() {
    using novaclr::metadata::valid_utf8;
    CHECK(valid_utf8("A\xc2\x80\xe0\xa0\x80\xf4\x8f\xbf\xbf"));
    CHECK(!valid_utf8("\x80"));
    CHECK(!valid_utf8("\xc0\x80"));
    CHECK(!valid_utf8("\xe0\x9f\xbf"));
    CHECK(!valid_utf8("\xed\xa0\x80"));
    CHECK(!valid_utf8("\xf0\x8f\xbf\xbf"));
    CHECK(!valid_utf8("\xf4\x90\x80\x80"));
    CHECK(!valid_utf8("\xe1\x80"));
    CHECK(!valid_utf8("\xc2\x41"));

    Fixture f(false, false);
    f.bytes[f.strings.offset + 1] = 0xc0;
    CHECK(f.rejected_at(f.strings.offset + 1));
    f.bytes[f.strings.offset + 1] = 'T';
    --f.strings.size;  // The next stream's first zero must not terminate this string.
    CHECK(f.rejected_at(f.strings.offset + 1));
    f.strings = {f.bytes.size(), 1026};
    f.bytes.push_back(0);
    f.bytes.resize(f.bytes.size() + 1024, 'T');
    f.bytes.push_back(0);
    try {
        f.read();
        return false;
    } catch (const ParseError& error) {
        CHECK(error.status == 7);
    }
    return true;
}

bool test_index_widths(bool wide, bool wide_heaps) {
    Fixture f(wide, wide_heaps);
    const uint32_t fields = wide ? 65536 : 65535;
    const uint32_t refs = wide ? 16384 : 16383;
    const uint32_t index = wide_heaps ? 65536 : 1;
    {
        const Tables t = f.read();
        CHECK(t.count(1) == refs && t.count(4) == fields);
        CHECK(t.offset(2, 2, 3) == f.extends_field);
        CHECK(t.get(2, 2, 3) == ((refs << 2) | 1));
        CHECK(t.get(2, 2, 4) == fields);
        CHECK(t.get(16, 1, 1) == fields);
        CHECK(t.string(t.get(0, 1, 1)) == "T");
        CHECK(t.guid(t.get(0, 1, 2)).offset == f.bytes.size() - 16);
        const FileRange sig = t.blob(t.get(4, fields, 2));
        CHECK(sig.offset == f.blobs.offset + index + 1 && sig.size == 2);
    }
    f.set(f.mvid, index + 1, f.heap_width);
    CHECK(f.rejected_at(f.mvid));
    f.set(f.mvid, index, f.heap_width);
    f.set(f.extends_field, 7, f.coded_width);  // Reserved TypeDefOrRef tag
    CHECK(f.rejected_at(f.extends_field));
    f.set(f.extends_field, ((refs + 1) << 2) | 1, f.coded_width);
    CHECK(f.rejected_at(f.extends_field));
    f.set(f.extends_field, 5, f.coded_width);
    f.set(f.field_list, 0, f.simple_width);
    CHECK(f.rejected_at(f.field_list));
    f.set(f.field_list, fields, f.simple_width);
    f.set(f.signature, index + 3, f.heap_width);
    CHECK(f.rejected_at(f.signature));
    f.set(f.signature, index, f.heap_width);
    f.set(f.last_field, fields + 1, f.simple_width);  // Zero when narrow
    CHECK(f.rejected_at(f.last_field));
    return true;
}

bool test_truncation_and_invalid_heaps() {
    Fixture f(false, false);
    --f.data.size;
    CHECK(f.rejected_at(f.data.offset + 40));  // FieldLayout count
    ++f.data.size;
    f.bytes[f.blobs.offset + 1] = 3;
    CHECK(f.rejected_at(f.blobs.offset + 1));
    f.bytes[f.blobs.offset + 1] = 0xff;
    CHECK(f.rejected_at(f.blobs.offset + 1));
    f.bytes[f.blobs.offset + 1] = 2;
    f.set(f.data.offset + 36, UINT32_MAX, 4);
    CHECK(f.rejected_at(f.data.offset + 36));
    return true;
}

}  // namespace

int main() {
    try {
        if (!test_compressed_blob_lengths() || !test_utf8_and_repeated_suffixes() ||
            !test_truncation_and_invalid_heaps() || !test_index_widths(false, false) ||
            !test_index_widths(true, false) || !test_index_widths(false, true) ||
            !test_index_widths(true, true)) {
            return 1;
        }
    } catch (const ParseError& error) {
        std::fprintf(stderr, "unexpected parse failure at %zu: %s\n", error.offset, error.reason);
        return 1;
    }
    std::puts("L03 narrow/wide table and heap bounds OK");
    return 0;
}
