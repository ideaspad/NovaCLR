#include "metadata/cli_image.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <vector>

namespace {

using novaclr::Bytes;
using novaclr::Error;
using novaclr::Failure;
using novaclr::metadata::CliImage;
using Buffer = std::vector<std::uint8_t>;

void require(bool value, const char* reason) {
    if (!value) {
        throw std::runtime_error(reason);
    }
}

Buffer read_file(const char* path) {
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    const auto length = static_cast<std::streamoff>(stream.tellg());
    require(length > 0 && length <= UINT32_MAX, "fixture size");
    Buffer bytes(static_cast<std::size_t>(length));
    stream.seekg(0);
    stream.read(reinterpret_cast<char*>(bytes.data()), length);
    require(stream.good(), "read fixture");
    return bytes;
}

Bytes view(const Buffer& bytes) {
    return {bytes.data(), static_cast<std::uint32_t>(bytes.size())};
}

std::unique_ptr<CliImage> load_copy(Buffer bytes) {
    auto image = std::make_unique<CliImage>(view(bytes));
    std::fill(bytes.begin(), bytes.end(), std::uint8_t{0});
    return image;
}

template<class Operation>
Failure expect(Error code, Operation operation) {
    try {
        operation();
    } catch (const Failure& failure) {
        if (failure.code != code) {
            throw;
        }
        return failure;
    }
    throw std::runtime_error("expected rejection");
}

// Byte and row coordinates below are fixture assertions from the independent
// PEReader observations in docs/evidence/kernel-contracts.md, section 6.
void test_pair(const CliImage& cases, const CliImage& probe) {
    cases.check_target_x64();
    probe.check_target_x64();
    cases.check_target_wasm32();
    probe.check_target_wasm32();
    require(!cases.is_reference_assembly() && !probe.is_reference_assembly(), "implementation images");
    require(cases.assembly_name() == "KernelCases" && probe.assembly_name() == "Probe", "image names");
    require(!cases.pe().entry_point() && probe.pe().entry_point(), "library and managed executable");
    constexpr auto owner = "Nova.Tests.KernelCases";
    const auto first = cases.resolve_i32(owner, "Clamp", "i32(i32)");
    const auto second = probe.resolve_i32("Probe", "Clamp", "i32(i32,i32)");
    require(first == 0x06000001 && first == second, "same token in different images");
    require(cases.tables().file_offset(first) == 0x5ec && probe.tables().file_offset(second) == 0x4b2,
            "independent method rows");
    const auto a = cases.method(first);
    const auto b = probe.method(second);
    require(a.rva == 0x2050 && b.rva == 0x2050 && a.parameter_count == 1 && b.parameter_count == 2,
            "signature and RVA");
    require(a.owner == 0x02000002 && a.name == "Clamp", "declaration");
    const auto x = cases.scalar_body(first);
    const auto y = probe.scalar_body(second);
    require(x.il.size == 16 && y.il.size == 14 && x.file_offset == 0x251 && y.file_offset == 0x251,
            "tiny headers");
    require(x.il.data[2] == 0x32 && y.il.data[2] == 0x2f && x.max_stack == 8 && y.max_stack == 8,
            "borrowed IL remains distinct");
    const auto wrap = cases.scalar_body(cases.resolve_i32(owner, "Wrap", "i32(i32)"));
    require(wrap.file_offset == 0x262 && wrap.il.size == 4 && wrap.il.data[2] == 0x58,
            "unaligned tiny header");
    const auto unwind = cases.resolve_i32(owner, "Unwind", "i32(i32)");
    const auto fat = cases.body(unwind);
    require(fat.has_eh && !fat.clauses.empty() && fat.local_signature, "fat method with exception regions");
    require(expect(Error::Unsupported, [&] { cases.scalar_body(unwind); }).token == unwind,
            "EH is unsupported only on scalar preparation");
    expect(Error::ResolutionFailed, [&] { cases.resolve_i32(owner, "Clamp", "i32(i32,i32)"); });
    expect(Error::ResolutionFailed, [&] { probe.resolve_i32("Probe", "Clamp", "i32(i32)"); });
    expect(Error::ResolutionFailed, [&] { cases.resolve_i32("KernelCases", "Clamp", "i32(i32)"); });
    expect(Error::ResolutionFailed, [&] { cases.resolve_i32(owner, "Touch", "i32(i32)"); });
    expect(Error::ResolutionFailed, [&] { cases.resolve_i32(owner, "Bump", "i32()"); });
    expect(Error::ResolutionFailed, [&] { probe.resolve_i32("Probe", "ViaSpan", "i32(i32)"); });
    require(probe.resolve_i32("Program", "Main", "i32()") == probe.pe().entry_point(),
            "explicit lookup of the managed entry token");
    expect(Error::ResolutionFailed, [&] { cases.method(0x02000001); });
    for (const char* invalid : {"", "i32", "i32( )", "i32(i32,)", "i32(,i32)", "i32(i32)i32"}) {
        expect(Error::BadArgument, [&] { cases.resolve_i32(owner, "Clamp", invalid); });
    }
}

void test_entry_index(Buffer bytes) {
    const auto index = load_copy(bytes)->pe().entry_point_offset();
    require(bytes.at(index + 3) == 6, "expected entry MethodDef");
    bytes.at(index + 2) = 1;  // Valid MethodDef tag, row greater than 65,536.
    const auto failure = expect(Error::BadImage, [&] { CliImage image(view(bytes)); });
    require(failure.file_offset == index, "invalid entry point row location");
}

void test_stages(const Buffer& original) {
    require(original.size() > 0xafa, "wrong fixture");
    expect(Error::BadImage, [&] { CliImage image({original.data(), 0x250}); });
    auto modified = original;
    modified[0x5f4] = 0xff;
    modified[0x5f5] = 0xff;
    const auto failure = expect(Error::BadImage, [&] { CliImage image(view(modified)); });
    require(failure.file_offset == 0x5f4, "method name index location");
    modified = original;
    require(modified[0xafa] == 0x08, "expected an i32 parameter in the original signature");
    modified[0xafa] = 0x21;
    const auto invalid = expect(Error::BadImage, [&] { CliImage image(view(modified)); });
    require(invalid.file_offset == 0xafa && invalid.token == 0x06000001, "signature element location");
    modified = original;
    // Neither edit changes the structure of the image. The verifier owns
    // instruction boundary and stack merge checks, not the metadata reader.
    for (std::uint8_t operand : {std::uint8_t{2}, std::uint8_t{3}}) {
        modified[0x254] = operand;
        const auto image = load_copy(modified);
        const auto token = image->resolve_i32("Nova.Tests.KernelCases", "Clamp", "i32(i32)");
        require(image->scalar_body(token).il.data[3] == operand, "verifier input");
    }
    require(load_copy(original)->body(0x06000001).il.data[3] == 0x0a, "restore original");
}

}  // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 3, "expected KernelCases.dll and Probe.dll paths");
        const auto cases = read_file(argv[1]);
        const auto probe = read_file(argv[2]);
        test_stages(cases);
        test_entry_index(probe);
        for (bool reverse : {false, true}) {
            const auto first = load_copy(reverse ? probe : cases);
            const auto second = load_copy(reverse ? cases : probe);
            test_pair(reverse ? *second : *first, reverse ? *first : *second);
        }
        std::puts("CLI image directory and scalar lookup passed");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "%s, offset 0x%08x, token 0x%08x\n",
                     failure.reason, failure.file_offset, failure.token);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
