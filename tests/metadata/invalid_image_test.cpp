#include "novaclr.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

namespace {

#define CHECK(expr) do { \
    if (!(expr)) { \
        std::fprintf(stderr, "L03 failed at line %d: %s\n", __LINE__, #expr); \
        std::exit(EXIT_FAILURE); \
    } \
} while (false)

using Bytes = std::vector<uint8_t>;

Bytes read_probe(const char* path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const std::streamoff length = file.tellg();
    CHECK(length > 0 && length <= UINT32_MAX);
    Bytes bytes(static_cast<size_t>(length));
    CHECK(file.seekg(0).read(reinterpret_cast<char*>(bytes.data()), length));
    return bytes;
}

uint32_t read_le(const Bytes& bytes, size_t offset, size_t width = 4) {
    CHECK(offset <= bytes.size() && width <= bytes.size() - offset);
    uint32_t value = 0;
    for (size_t i = 0; i < width; ++i) {
        value |= static_cast<uint32_t>(bytes[offset + i]) << (8 * i);
    }
    return value;
}

void write_le(Bytes& bytes, size_t offset, uint32_t value, size_t width = 4) {
    CHECK(offset <= bytes.size() && width <= bytes.size() - offset);
    for (size_t i = 0; i < width; ++i) {
        bytes[offset + i] = static_cast<uint8_t>(value >> (8 * i));
    }
}

struct Mapping {
    size_t file_offset;
    size_t remaining;
    size_t raw_pointer_field;
};

Mapping map_rva(const Bytes& bytes, size_t pe, uint32_t rva) {
    const size_t section_count = read_le(bytes, pe + 6, 2);
    size_t section = pe + 24 + read_le(bytes, pe + 20, 2);
    for (size_t i = 0; i < section_count; ++i, section += 40) {
        const uint32_t base = read_le(bytes, section + 12);
        const size_t length = std::min(read_le(bytes, section + 8), read_le(bytes, section + 16));
        if (rva >= base && rva - base < length) {
            const size_t raw = read_le(bytes, section + 20);
            CHECK(raw <= bytes.size() && length <= bytes.size() - raw);
            const size_t delta = rva - base;
            return {raw + delta, length - delta, section + 20};
        }
    }
    std::fprintf(stderr, "L03 fixture RVA outside sections\n");
    std::exit(EXIT_FAILURE);
}

// Read only the SDK Probe's compressed, narrow tables. Fail if its layout changes
// instead of accidentally corrupting an unrelated field and accepting any error.
struct MethodTable {
    size_t start;
    size_t count;
    static constexpr size_t row_bytes = 14;
};

MethodTable locate_methods(const Bytes& bytes, size_t metadata) {
    const size_t flags = metadata + 16 + read_le(bytes, metadata + 12);
    const size_t stream_count = read_le(bytes, flags + 2, 2);
    size_t stream = flags + 4;
    size_t tables = 0;
    for (size_t i = 0; i < stream_count; ++i) {
        size_t name_end = stream + 8;
        while (read_le(bytes, name_end, 1) != 0) {
            ++name_end;
        }
        if (name_end == stream + 10 && bytes[stream + 8] == '#' && bytes[stream + 9] == '~') {
            tables = metadata + read_le(bytes, stream);
            break;
        }
        stream = (name_end + 4) & ~size_t{3};
    }
    CHECK(tables != 0 && read_le(bytes, tables + 6, 1) == 0);
    std::array<size_t, 64> rows{};
    size_t cursor = tables + 24;
    for (size_t i = 0; i < rows.size(); ++i) {
        if ((read_le(bytes, tables + 8 + i / 8, 1) & (1u << (i % 8))) != 0) {
            rows[i] = read_le(bytes, cursor);
            CHECK(rows[i] < (1u << 14));  // ResolutionScope and TypeDefOrRef use two tag bits.
            cursor += 4;
        }
    }
    // Module, TypeRef, TypeDef, FieldPtr, Field, MethodPtr precede MethodDef.
    constexpr size_t widths[] = {10, 6, 14, 2, 6, 2, MethodTable::row_bytes};
    CHECK(rows[6] != 0);
    for (size_t i = 0; i <= 6; ++i) {
        CHECK(cursor <= bytes.size() && rows[i] <= (bytes.size() - cursor) / widths[i]);
        if (i != 6) {
            cursor += rows[i] * widths[i];
        }
    }
    return {cursor, rows[6]};
}

Mapping locate_fat_body(const Bytes& bytes, size_t pe, MethodTable methods) {
    for (size_t i = 0; i < methods.count; ++i) {
        const uint32_t rva = read_le(bytes, methods.start + i * MethodTable::row_bytes);
        if (rva != 0) {
            const Mapping body = map_rva(bytes, pe, rva);
            if ((bytes[body.file_offset] & 3) == 3) {
                return body;
            }
        }
    }
    std::fprintf(stderr, "L03 fixture needs a fat method body\n");
    std::exit(EXIT_FAILURE);
}

std::string diagnostic() {
    uint32_t needed = 0;
    CHECK(novaclr_diagnostic(nullptr, 0, &needed) == 0 && needed > 1);
    std::vector<char> dest(needed, '?');
    const uint32_t capacity = needed;
    CHECK(novaclr_diagnostic(dest.data(), capacity, &needed) == 0 && needed == capacity);
    CHECK(dest.back() == '\0' && std::strlen(dest.data()) + 1 == needed);
    return dest.data();
}

void expect_rejection(uint64_t context, uint64_t valid, const Bytes& bad,
                      size_t file_offset, const char* stage) {
    std::string first_error;
    for (int attempt = 0; attempt < 2; ++attempt) {
        uint64_t output = UINT64_MAX;
        const int32_t status = novaclr_load(context, bad.data(), static_cast<uint32_t>(bad.size()), &output);
        const std::string error = diagnostic();
        std::fprintf(stderr, "L03 expected %s at %zu, got %d %s\n", stage, file_offset,
                     static_cast<int>(status), error.c_str());
        CHECK(status == 3 && output == UINT64_MAX);
        CHECK(error.find("load: file_offset=" + std::to_string(file_offset) + ": ") == 0);
        CHECK(error.find(stage) != std::string::npos);
        CHECK(attempt == 0 || first_error == error);
        first_error = error;

        uint64_t method = 0;
        CHECK(novaclr_resolve(context, valid, "Probe", "Clamp", "i32(i32,i32)", &method) == 0);
        CHECK(method != 0 && diagnostic() == error);
    }
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 2);
    const Bytes probe = read_probe(argv[1]);
    const size_t pe = read_le(probe, 0x3c);
    const size_t optional = pe + 24;
    const uint32_t magic = read_le(probe, optional, 2);
    CHECK(magic == 0x10b || magic == 0x20b);
    const size_t directories = optional + (magic == 0x10b ? 96 : 112);
    const Mapping cli = map_rva(probe, pe, read_le(probe, directories + 14 * 8));
    const Mapping metadata = map_rva(probe, pe, read_le(probe, cli.file_offset + 8));
    const MethodTable methods = locate_methods(probe, metadata.file_offset);
    const Mapping body = locate_fat_body(probe, pe, methods);

    uint64_t context = 0;
    uint64_t valid = 0;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context != 0);
    CHECK(novaclr_load(context, probe.data(), static_cast<uint32_t>(probe.size()), &valid) == 0);
    CHECK(valid != 0);
    expect_rejection(context, valid, Bytes{probe.front()}, 0, "PE");

    Bytes bad = probe;
    write_le(bad, cli.raw_pointer_field, static_cast<uint32_t>(probe.size()));
    expect_rejection(context, valid, bad, cli.raw_pointer_field, "section");

    bad = probe;
    write_le(bad, methods.start + 8, UINT16_MAX, 2);
    expect_rejection(context, valid, bad, methods.start + 8, "string");

    bad = probe;
    write_le(bad, methods.start + 10, UINT16_MAX, 2);
    expect_rejection(context, valid, bad, methods.start + 10, "blob");

    // Leave the file, section and metadata extents intact. Declare exactly one
    // byte more IL than fits in the mapped section, even if raw padding follows.
    bad = probe;
    const size_t header = (read_le(probe, body.file_offset, 2) >> 12) * 4;
    CHECK(header >= 12 && header <= body.remaining);
    write_le(bad, body.file_offset + 4, static_cast<uint32_t>(body.remaining - header + 1));
    expect_rejection(context, valid, bad, body.file_offset + 4, "method");

    CHECK(novaclr_destroy(context) == 0);
    std::puts("TASK-003 L03 invalid image recovery OK");
    return 0;
}
