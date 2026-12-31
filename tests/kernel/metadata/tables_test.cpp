#include "metadata/cli_tables.h"

#include <cstdio>
#include <stdexcept>
#include <vector>

namespace {

using novaclr::Failure;
using novaclr::metadata::CliTables;
using U32 = std::uint32_t;
using Buffer = std::vector<std::uint8_t>;

constexpr U32 base = 0x340;

void check(bool condition, const char* name) {
    if (!condition) throw std::runtime_error(name);
}

template<class Action>
void reject(Action action, U32 offset = novaclr::unknown_offset, U32 token = 0) {
    try {
        action();
    } catch (const Failure& failure) {
        check(failure.code == novaclr::Error::BadImage, "wrong rejection");
        if (offset != novaclr::unknown_offset) check(failure.file_offset == offset, "wrong offset");
        if (token) check(failure.token == token, "wrong token");
        return;
    }
    throw std::runtime_error("malformed metadata accepted");
}

U32 size_of(const Buffer& bytes) {
    return static_cast<U32>(bytes.size());
}

void write(Buffer& bytes, U32 start, U32 value, U32 width = 4) {
    for (U32 i = 0; i < width; ++i) bytes.at(start + i) = static_cast<std::uint8_t>(value >> (8 * i));
}

void append(Buffer& bytes, U32 value, U32 width = 4) {
    const auto start = size_of(bytes);
    bytes.resize(start + width);
    write(bytes, start, value, width);
}

void align(Buffer& bytes) {
    while (bytes.size() % 4) bytes.push_back(0);
}

// Hand-authored physical tables (II.22/24). No PE, resolver, or execution.
// A single Module, TypeRefs, three TypeDefs, Fields and a TypeSpec. The
// second and third field lists share an end sentinel. Parameters vary the
// three independent width rules, not just total file length.
struct Fixture {
    Buffer image;
    U32 tables;
    U32 names;
    U32 blobs;
    U32 users;
    U32 types;
    U32 fields;
    U32 spec;
    U32 name_index;
    U32 blob_index;

    Fixture(U32 refs = 1, U32 field_count = 1, bool wide_heaps = false) {
        const U32 heap = wide_heaps ? 4 : 2;
        const U32 coded = refs >= 16384 ? 4 : 2;
        const U32 simple = field_count >= 65536 ? 4 : 2;
        name_index = wide_heaps ? 65536 : 1;
        blob_index = wide_heaps ? 65536 : 1;
        image.resize(24);
        write(image, 0, 0x424a5342);
        write(image, 4, 0x10001);
        write(image, 12, 4);
        write(image, 16, 'v');
        write(image, 22, 5, 2);
        const auto descriptor = [&](const char* name) {
            const auto header = size_of(image);
            image.resize(header + 8);
            while (*name) image.push_back(static_cast<std::uint8_t>(*name++));
            image.push_back(0);
            align(image);
            return header;
        };
        const U32 table_header = descriptor("#~");
        const U32 string_header = descriptor("#Strings");
        const U32 blob_header = descriptor("#Blob");
        const U32 guid_header = descriptor("#GUID");
        const U32 us_header = descriptor("#US");
        const auto finish = [&](U32 header, U32 start) {
            align(image);
            write(image, header, start);
            write(image, header + 4, size_of(image) - start);
        };

        tables = size_of(image);
        image.resize(tables + 24);
        write(image, tables + 4, wide_heaps ? 0x01070002 : 0x01000002);
        write(image, tables + 8, 0x08000017);
        for (auto count : {1u, refs, 3u, field_count, 1u}) append(image, count);
        append(image, 0, 2);
        append(image, name_index, heap);
        append(image, wide_heaps ? 4096 : 1, heap);
        append(image, 0, heap);
        append(image, 0, heap);
        for (U32 i = 0; i < refs; ++i) {
            append(image, 4, coded); // Module row 1
            append(image, name_index, heap);
            append(image, 0, heap);
        }
        types = size_of(image);
        for (U32 i = 0; i < 3; ++i) {
            append(image, i);
            append(image, name_index, heap);
            append(image, 0, heap);
            append(image, (refs << 2) | 1, coded);
            append(image, i ? field_count + 1 : 1, simple);
            append(image, 1, 2);
        }
        fields = size_of(image);
        for (U32 i = 0; i < field_count; ++i) {
            append(image, 0, 2);
            append(image, name_index, heap);
            append(image, blob_index, heap);
        }
        spec = size_of(image);
        append(image, blob_index, heap);
        finish(table_header, tables);

        names = size_of(image);
        image.resize(names + name_index);
        image.insert(image.end(), {'A', 0xc3, 0xa9, 0, 0xff}); // Unreferenced garbage is allowed.
        finish(string_header, names);
        blobs = size_of(image);
        image.resize(blobs + blob_index);
        image.insert(image.end(), {2, 6, 8, 0x80, 0x80});
        image.resize(image.size() + 128);
        image.insert(image.end(), {0xc0, 0, 0x40, 0});
        image.resize(image.size() + 16384);
        finish(blob_header, blobs);
        const U32 guids = size_of(image);
        image.resize(guids + (wide_heaps ? 65536 : 16), 0x42);
        finish(guid_header, guids);
        users = size_of(image);
        image.insert(image.end(), {0, 3, 0x41, 0, 0, 3, 0x2d, 0, 1});
        finish(us_header, users);
    }

    CliTables read() const {
        return CliTables({image.data(), size_of(image)}, base);
    }
};

void boundaries() {
    for (const auto& sample : {Fixture(), Fixture(16383, 65534), Fixture(16384, 65536),
                               Fixture(1, 2, true), Fixture(16384, 65536, true)}) {
        const auto tables = sample.read();
        check(tables.file_offset(0x02000001) == base + sample.types, "type start");
        check(tables.file_offset(0x04000001) == base + sample.fields, "field start");
        check(tables.file_offset(0x1b000001) == base + sample.spec, "spec start");
        check(tables.column(0x02000001, 3) == 4 * tables.rows(1) + 1, "coded width");
        check(tables.column(0x02000003, 4) == tables.rows(4) + 1, "list width");
        check(tables.column(0x1b000001, 0) == sample.blob_index, "blob width");
        check(tables.string(sample.name_index + 1) == "\xc3\xa9", "valid string suffix");
        check(tables.guid(tables.column(1, 2)).data[15] == 0x42, "GUID is one-based");
        check(tables.blob_file_offset(sample.blob_index) == base + sample.blobs + sample.blob_index + 1,
              "payload file offset");
        check(tables.blob(sample.blob_index + 3).size == 128, "two-byte length");
        check(tables.blob(sample.blob_index + 133).size == 16384, "four-byte length");
        check(tables.user_string(1).size == 2 && tables.user_string(5).data[0] == 45, "user string");
        reject([&] { tables.column(0, 0); });
        reject([&] { tables.column(0x2d000001, 0); });
        reject([&] { tables.column(1, 5); });
        reject([&] { tables.string(sample.name_index + 2); });
        reject([&] { tables.user_string(0xffffffffu); });
    }
}

void invalid_inputs() {
    const Fixture sample;
    const auto malformed = [&](U32 at, U32 value, U32 width, U32 error, U32 token = 0) {
        auto copy = sample;
        write(copy.image, at, value, width);
        reject([&] { copy.read(); }, base + error, token);
    };
    malformed(12, UINT32_MAX, 4, 12);
    malformed(16, 0xc0, 1, 16);
    malformed(16, 0x31313131, 4, 12);
    malformed(24, UINT32_MAX, 4, 24);
    malformed(36, sample.tables, 4, 36);
    malformed(sample.tables + 12, 0x80000000, 4, sample.tables + 8);
    malformed(sample.tables + 28, UINT32_MAX, 4, sample.tables + 28);
    malformed(sample.tables + 48, 2, 2, sample.tables + 48, 1);
    malformed(sample.types + 8, 7, 2, sample.types + 8, 0x02000001);
    malformed(sample.types + 8, 9, 2, sample.types + 8, 0x02000001);
    malformed(sample.types + 10, 2, 2, sample.types + 10, 0x02000001);
    malformed(sample.types + 38, 1, 2, sample.types + 38, 0x02000003);
    malformed(sample.fields + 2, 0xffff, 2, sample.fields + 2, 0x04000001);
    malformed(sample.fields + 2, 3, 2, sample.fields + 2, 0x04000001);
    malformed(sample.names + 2, 0xc0, 1, sample.tables + 46, 1);
    malformed(sample.fields + 4, 0xffff, 2, sample.fields + 4, 0x04000001);
    malformed(sample.blobs + 1, 0x0180, 2, sample.blobs + 1, 0x04000001);
    malformed(sample.blobs + 1, 0xffffffdf, 4, sample.blobs + 1, 0x04000001);
    auto large = Fixture(1, 1, true);
    large.image[large.tables + 6] &= 6;
    reject([&] { large.read(); }, base + large.tables + 6);
    // Ordinary images keep both directions of the II.24.2.4 check. A
    // compatibility exception for framework IL cannot leak into this reader.
    auto flag = sample;
    flag.image[flag.users + 4] = 1; // 'A' needs a zero flag.
    reject([&] { flag.read().user_string(1); }, base + flag.users + 1);
    flag = sample;
    flag.image[flag.users + 8] = 2;
    reject([&] { flag.read().user_string(5); }, base + flag.users + 5);
    for (U32 length : {0u, 2u, 7u}) {
        auto copy = sample;
        write(copy.image, copy.users + 5, length, 1);
        reject([&] { copy.read().user_string(5); }, base + copy.users + 5);
    }
    flag.image[flag.users + 8] = 0;
    reject([&] { flag.read().user_string(5); }, base + flag.users + 5);
    // Roslyn and ilasm set the terminal byte to 1 for all code units >= 0x007f
    // (including Latin-1 U+0080..U+00FF such as NBSP U+00A0), and 0 for 0x007e.
    for (U32 ch : {0x7fu, 0x80u, 0xa0u, 0xffu}) {
        auto special = sample;
        special.image[special.users + 6] = static_cast<std::uint8_t>(ch);
        special.image[special.users + 8] = 1;
        check(special.read().user_string(5).data[0] == static_cast<std::uint8_t>(ch),
              "high Latin-1 user string with flag 1");
        special.image[special.users + 8] = 0;
        reject([&] { special.read().user_string(5); }, base + special.users + 5);
    }
    {
        auto ascii = sample;
        ascii.image[ascii.users + 2] = 0x7eu;
        ascii.image[ascii.users + 4] = 0;
        check(ascii.read().user_string(1).data[0] == 0x7eu, "0x7e user string with flag 0");
        ascii.image[ascii.users + 4] = 1;
        reject([&] { ascii.read().user_string(1); }, base + ascii.users + 1);
    }
    for (U32 end : {0u, 16u, 25u, 33u, sample.tables, size_of(sample.image) - 1}) {
        reject([&] { CliTables({sample.image.data(), end}, base); });
    }
    reject([&] { CliTables({sample.image.data(), size_of(sample.image)}, UINT32_MAX); });
    check(sample.read().rows(2) == 3, "valid retry");
}

}  // namespace

int main() {
    try {
        boundaries();
        invalid_inputs();
        std::puts("CLI metadata table boundaries OK");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "unexpected metadata error %s at %x\n", failure.reason, failure.file_offset);
    } catch (const std::exception& failure) {
        std::fprintf(stderr, "%s\n", failure.what());
    }
    return 1;
}
