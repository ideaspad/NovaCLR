#include "metadata/cli_pe.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <vector>

namespace {

using novaclr::Bytes;
using novaclr::Error;
using novaclr::Failure;
using novaclr::metadata::CliPe;
using novaclr::metadata::PeMode;
using std::uint8_t;
using std::uint32_t;
using File = std::vector<uint8_t>;

void check(bool passed, const char* reason) {
    if (!passed) {
        std::fprintf(stderr, "PE test failed: %s\n", reason);
        std::exit(1);
    }
}

// Inputs and coordinates come from docs/evidence/kernel-contracts.md.
File read_file(const char* path, uint32_t size) {
    std::ifstream input(path, std::ios::binary);
    File bytes(size);
    input.read(reinterpret_cast<char*>(bytes.data()), size);
    check(input.good() && input.peek() == EOF, "wrong fixture size");
    return bytes;
}

Bytes view(const File& file) {
    return {file.data(), static_cast<uint32_t>(file.size())};
}

template <class Action>
void reject(Action action, Error code, uint32_t file_offset) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code != code || failure.file_offset != file_offset ||
            failure.il_offset != novaclr::unknown_offset) {
            std::fprintf(stderr, "Expected file offset %08x, got %08x (%s)\n",
                         file_offset, failure.file_offset, failure.reason);
            std::exit(1);
        }
        return;
    }
    check(false, "accepted invalid input");
}

void put32(File& bytes, uint32_t offset, uint32_t value) {
    for (uint32_t i = 0; i < 4; ++i) {
        bytes.at(offset + i) = static_cast<uint8_t>(value >> (i * 8));
    }
}

void test_real_images(const File& cases, const File& probe) {
    const CliPe dll(view(cases));
    const CliPe exe(view(probe));
    check(dll.machine() == 0x14c && dll.flags() == 1 && !dll.pe32_plus(), "PE32 AnyCPU");
    check(!dll.entry_point() && exe.entry_point() == 0x0600000a && exe.entry_point_offset() == 0x21c,
          "managed entry token");
    check(dll.metadata().data == cases.data() + 0x464 && dll.metadata().size == 0x6e0,
          "metadata directory");
    const auto first = dll.body(0x2050);
    const auto second = exe.body(0x2050);
    check(first.file_offset == 0x251 && first.il.size == 16 && first.il.data[3] == 10 &&
          !first.has_eh && !first.init_locals && first.max_stack == 8, "tiny method");
    check(second.file_offset == first.file_offset && second.il.size == 14 &&
          second.il.data[3] == 2 && second.il.data != first.il.data, "same RVA in another file");

    const auto fill = dll.body(0x20cc);
    check(fill.il.size == 144 && fill.init_locals && !fill.has_eh && fill.max_stack == 4 &&
          fill.local_signature == 0x11000001, "fat method without exception regions");
    const auto unwind = dll.body(0x21ec);
    check(unwind.file_offset == 0x3f8 && unwind.il.size == 69 && unwind.max_stack == 2 &&
          unwind.init_locals && unwind.has_eh && unwind.clauses.size() == 2, "fat EH method");
    const auto& filter = unwind.clauses[0];
    const auto& cleanup = unwind.clauses[1];
    check(filter.flags == 1 && filter.try_offset == 6 && filter.try_length == 9 &&
          filter.handler_offset == 41 && filter.handler_length == 6 &&
          filter.class_token_or_filter_offset == 15 && filter.file_offset == 0x444, "filter");
    check(cleanup.flags == 2 && cleanup.try_length == 41 && cleanup.handler_offset == 47 &&
          cleanup.handler_length == 14 && cleanup.file_offset == 0x450, "finally");
}

void test_container(const File& original) {
    reject([] { CliPe image({nullptr, 0}); }, Error::BadArgument, novaclr::unknown_offset);
    reject([&] { CliPe image({original.data(), 0x250}); }, Error::BadImage, 0x18c);
    for (uint32_t size = 1; size < original.size(); ++size) {
        try {
            CliPe image({original.data(), size});
            check(false, "accepted a truncated section or header");
        } catch (const Failure& failure) {
            check(failure.code == Error::BadImage, "wrong error for truncated input");
        }
    }

    const auto corrupt = [&](uint32_t at, uint32_t value, uint32_t error_offset) {
        File bytes = original;
        put32(bytes, at, value);
        reject([&] { CliPe image(view(bytes)); }, Error::BadImage, error_offset);
    };
    corrupt(60, UINT32_MAX, 60);            // e_lfanew
    corrupt(0x94, 0xe0, 0x96);             // COFF executable characteristic removed.
    corrupt(0xbc, 1, 0xb8);               // Invalid on-disk alignment.
    corrupt(0xf4, 14, 0xf4);               // No CLI directory.
    corrupt(0x168, 0x29b7, 0x16c);        // Only the last virtual byte remains.
    corrupt(0x184, 0xffffe000, 0x184);     // RVA wraps.
    corrupt(0x1b4, 0x200, 0x1b4);         // The second raw section aliases the first.
    corrupt(0x208, 71, 0x208);             // Short COR header.
    corrupt(0x20c, 0, 0x20c);
    corrupt(0x210, 0x2008, 0x210);         // Metadata overlaps the COR header.
    corrupt(0x214, UINT32_MAX, 0x214);
    corrupt(0x21c, 0x02000001, 0x21c);     // Entry cannot be TypeDef.

    File bytes = original;
    put32(bytes, 0x218, 0);
    reject([&] { CliPe image(view(bytes)); }, Error::Unsupported, 0x218);
    reject([&] { CliPe image(view(bytes), PeMode::FrameworkIL); }, Error::Unsupported, 0x218);
    put32(bytes, 0x218, 3);
    check(CliPe(view(bytes)).flags() == 3, "preserve 32-bit requirement for seal");
    const CliPe restored(view(original));
    check(restored.at_rva(0x29b7, 1).size == 1, "last virtual byte");
    reject([&] { restored.at_rva(0x29b7, 2); }, Error::BadImage, 0xbb7);
    reject([&] { restored.at_rva(UINT32_MAX, 1); }, Error::BadImage, novaclr::unknown_offset);
}

// Optional input: the locked 10.0.14 win-x64 implementation. The expected
// System.Object.ReferenceEquals body was read independently with PEReader.
void test_framework(File core) {
    reject([&] { CliPe image(view(core)); }, Error::Unsupported, 0x14d8);
    {
        const CliPe image(view(core), PeMode::FrameworkIL);
        check(image.pe32_plus() && image.machine() == 0x8664 && image.flags() == 12,
              "framework PE32+");
        const auto body = image.body(0x833d08);
        const uint8_t expected[]{0x02, 0x03, 0xfe, 0x01, 0x2a};
        check(body.il.size == sizeof(expected) && std::memcmp(body.il.data, expected, sizeof(expected)) == 0,
              "framework IL from MethodDef RVA");
    }
    put32(core, 0x151c, UINT32_MAX);
    reject([&] { CliPe image(view(core), PeMode::FrameworkIL); }, Error::BadImage, 0x1510);
}

void test_method_ranges(const File& original) {
    const auto corrupt = [&](uint32_t at, uint32_t value, uint32_t error_offset) {
        File bytes = original;
        put32(bytes, at, value);
        reject([&] { CliPe(view(bytes)).body(0x21ec); }, Error::BadImage, error_offset);
    };
    corrupt(0x3ec, 0x0002201b, 0x3ec);  // Fat header smaller than three words.
    corrupt(0x3f0, UINT32_MAX, 0x3f0);
    corrupt(0x3f0, 109, 0x3f0);         // One byte into metadata.
    corrupt(0x3f4, 0x11000000, 0x3f4);
    corrupt(0x440, 0x1b01, 0x440);      // Partial small clause.
    corrupt(0x440, 0xffffff41, 0x441);  // Truncated fat section.
    corrupt(0x448, 0x06450009, 0x449);  // Handler starts outside the body.
    corrupt(0x44c, 41, 0x44c);          // Empty filter.
    const CliPe image(view(original));
    reject([&] { image.body(0x2264); }, Error::BadImage, 0x464);
}

// Synthesize a second, fat EH section adjacent to a small catch. This test
// checks physical decoding only. The altered IL is never executed.
void test_chained_sections(File bytes) {
    put32(bytes, 0x2cc, 0x0004301b);
    put32(bytes, 0x2d0, 20);
    put32(bytes, 0x2ec, 0x1081);
    put32(bytes, 0x2f0, 0);
    put32(bytes, 0x2f4, 0x04000404);
    put32(bytes, 0x2f8, 0x01000001);
    put32(bytes, 0x2fc, 0x1c41);
    put32(bytes, 0x300, 4);
    put32(bytes, 0x304, 8);
    put32(bytes, 0x308, 4);
    put32(bytes, 0x30c, 12);
    put32(bytes, 0x310, 8);
    put32(bytes, 0x314, 0);
    const auto body = CliPe(view(bytes)).body(0x20cc);
    check(body.clauses.size() == 2 && body.clauses[0].class_token_or_filter_offset == 0x01000001 &&
          body.clauses[1].flags == 4 && body.clauses[1].handler_offset == 12 &&
          body.clauses[1].handler_length == 8, "mixed EH sections");
    put32(bytes, 0x308, UINT32_MAX);
    reject([&] { CliPe(view(bytes)).body(0x20cc); }, Error::BadImage, 0x304);
}

// Grow the last section of a fixture copy and place a synthetic EH table
// there. Repeated regions exercise only the metadata storage budget.
void test_clause_limit(File bytes) {
    constexpr uint32_t table = 0x1010;
    constexpr uint32_t section_size = 0x18200;
    bytes.resize(0x1000 + section_size);
    put32(bytes, 0xd0, 0x20000);  // SizeOfImage
    put32(bytes, 0x1d0, section_size);
    put32(bytes, 0x1d8, section_size);
    put32(bytes, 0x1000, 0x0001300b);
    put32(bytes, 0x1004, 4);
    put32(bytes, 0x1008, 0);
    for (uint32_t i = 0; i < 4097; ++i) {
        const uint32_t p = table + 4 + i * 24;
        put32(bytes, p, 2);
        put32(bytes, p + 8, 2);
        put32(bytes, p + 12, 2);
        put32(bytes, p + 16, 2);
    }
    put32(bytes, table, ((4 + 4096 * 24) << 8) | 0x41);
    check(CliPe(view(bytes)).body(0x6000).clauses.size() == 4096, "exact EH budget");
    put32(bytes, table, ((4 + 4097 * 24) << 8) | 0x41);
    reject([&] { CliPe(view(bytes)).body(0x6000); }, Error::LimitExceeded, table);
}

}  // namespace

int main(int argc, char** argv) {
    check(argc == 3 || argc == 4, "expected KernelCases.dll, Probe.dll and optional win-x64 CoreLib");
    try {
        const auto cases = read_file(argv[1], 4608);
        const auto probe = read_file(argv[2], 5120);
        test_real_images(cases, probe);
        test_container(cases);
        test_method_ranges(cases);
        test_chained_sections(cases);
        test_clause_limit(cases);
        test_real_images(cases, probe);
        if (argc == 4) {
            test_framework(read_file(argv[3], 16033616));
            std::puts("Framework-only ReadyToRun IL view passed");
        }
    } catch (const Failure& f) {
        std::fprintf(stderr, "Unexpected PE failure at %08x: %s\n", f.file_offset, f.reason);
        return 1;
    }
    std::puts("CLI PE headers, section bounds, tiny/fat methods and EH passed");
    return 0;
}
