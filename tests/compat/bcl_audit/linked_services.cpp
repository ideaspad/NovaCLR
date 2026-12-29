// TASK-054. Exercise the VM boundaries separately from managed helper frames.
#include "metadata/image.h"
#include "metadata/pe.h"
#include "vm/typed/linked_format.h"
#include "vm/typed/linked_resource.h"
#include "vm/typed/linked_signature.h"
#include "vm/typed/resource_manifest.h"
#include "vm/typed/storage.h"

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace novaclr;
using namespace novaclr::vm::typed;

void check(bool condition, const char* name) {
    if (!condition) throw std::runtime_error(name);
}

template<class Operation>
void reject(int32_t status, const char* name, Operation operation) {
    try {
        operation();
    } catch (const StorageError& error) {
        if (error.status == status) return;
        std::fprintf(stderr, "expected %d, got %d (%s)\n", status, error.status, error.reason);
    }
    throw std::runtime_error(name);
}

void signatures() {
    LinkedSignature slots;
    check(linked_signature({0, 3, 9, 2, 4, 5}, 0, false, slots), "mixed scalar signature");
    const std::vector<Type> types{{Kind::I32, 2}, {Kind::I32}, {Kind::I32}};
    check(slots.signature.parameters == types && slots.signature.result == Type{Kind::I32}, "stack types");
    check(!linked_signature({0, 1, 8}, 0, false, slots), "truncated argument");
    check(!linked_signature({0, 0, 8, 8}, 0, false, slots), "trailing bytes");
    check(!linked_signature({0, 1, 8, 0x10, 8}, 0, false, slots), "byref argument");
    check(!linked_signature({0, 1, 14, 28}, 0, false, slots), "reference escape");
    check(slots.result == 9 && slots.parameters == std::vector<uint8_t>{2, 4, 5} &&
          slots.signature.parameters == types, "rejection changed prior signature");
    std::vector<uint8_t> many(35, 8);
    many[0] = 0;
    many[1] = 32;
    check(linked_signature(many, 0, false, slots) && slots.parameters.size() == 32, "argument limit");
    many[1] = 33;
    many.push_back(8);
    check(!linked_signature(many, 0, false, slots) && slots.parameters.size() == 32, "excess arguments");

    // Static void Helper<T>(T, T), encoded as two ECMA-335 MVAR 0 slots.
    const std::vector<uint8_t> helper{0x10, 1, 2, 1, 0x1e, 0, 0x1e, 0};
    check(!linked_signature(helper, 0, true, slots), "open method");
    check(!linked_signature(helper, 0x1c, true, slots), "non-scalar instantiation");
    check(!linked_signature({0x10, 1, 1, 1, 0x1e, 1}, 8, true, slots), "wrong method variable");
    check(linked_signature(helper, 0x0b, true, slots) && slots.signature.result == Type{Kind::Void} &&
          slots.parameters == std::vector<uint8_t>{11, 11} &&
          slots.signature.parameters == std::vector<Type>(2, Type{Kind::I64}), "closed helper");

    constexpr uint64_t bits = 0x12345678abcd8080ULL;
    check(linked_narrow(2, bits) == 0x80 && linked_narrow(3, bits) == 0x8080, "Boolean/Char");
    check(linked_narrow(4, bits) == 0xffffff80 && linked_narrow(5, bits) == 0x80, "I1/U1");
    check(linked_narrow(6, bits) == 0xffff8080 && linked_narrow(7, bits) == 0x8080, "I2/U2");
    check(linked_narrow(12, bits) == 0xabcd8080 && linked_narrow(13, bits) == bits, "R4/R8 bits");
    check(linked_narrow(0x18, bits) == static_cast<uintptr_t>(bits), "native width");
}

void formatting() {
    reject(5, "format specifier", [] { linked_format(u"{0:X2}", 8, 1, 8, 2); });
    reject(5, "unsupported box", [] { linked_format(u"{0}", 14, 1, 8, 2); });
    reject(6, "missing argument", [] { linked_format(u"{2}", 8, 1, 8, 2); });
    reject(7, "excessive alignment", [] { linked_format(u"{0,9999999}", 8, 1, 8, 2); });
    reject(5, "named argument specifier", [] { linked_format(u"{1:X2}", u"5", u"Mode"); });
    check(linked_format(u"{{{1}}} {0}", u"-2147483648", u"Mode") == u"{Mode} -2147483648",
          "boxed scalar and type name");
    // string.Format(CultureInfo.InvariantCulture, ...) in .NET 10.
    check(linked_format(u"{{{1,4}}} {0} {1}", 4, 0xff, 5, 0xff) == u"{ 255} -1 255", "signedness");
    check(linked_format(u"{0}:{1}", 12, 0x80000000, 13, 0x7ff0000000000000ULL) == u"-0:Infinity",
          "floating-point format");
}

void resources(const char* path) {
    std::ifstream input(path, std::ios::binary);
    const std::vector<uint8_t> original{std::istreambuf_iterator<char>(input), {}};
    check(!original.empty() && !input.bad(), "cannot read CoreLib");
    auto image = metadata::parse_image(original.data(), original.size());
    // Neutral strings read independently with System.Resources.ResourceReader
    // from System.Private.CoreLib.Strings.resources in .NET 10.0.14.
    const std::u16string key = u"Argument_MinMaxValue";
    const std::u16string pattern = u"'{0}' cannot be greater than {1}.";
    metadata::FileRange range{};
    size_t version = 0;
    {
        const Module module(image);
        check(linked_resource(module, key) == pattern, "min/max template");
        check(linked_resource(module, u"Overflow_NegateTwosCompNum") ==
              u"Negating the minimum value of a twos complement number is invalid.", "overflow message");
        reject(5, "unknown key", [&] { linked_resource(module, u"Missing_NovaCLR_Key"); });
        Plan plan;
        size_t remaining = 1u << 20;
        io_record::resources::manifest(module, plan, remaining, 0);
        range = plan.resource_files.at("System.Private.CoreLib.Strings.resources");
        version = module.tables.offset(32, 1, 1);
    }
    // Rebuild metadata views after each edit. Never change the supplied file.
    const auto replace = [&](size_t offset, uint32_t word) {
        for (size_t i = 0; i < 4; ++i) image.bytes.at(offset + i) = static_cast<uint8_t>(word >> (8 * i));
    };
    const auto corrupt = [&](size_t offset, uint32_t word, int32_t status, const char* name) {
        replace(offset, word);
        reject(status, name, [&] { linked_resource(image, key); });
        replace(offset, metadata::ByteReader(original).read32(offset));
    };
    const metadata::ByteReader file(original, range);
    check(range.size >= 20 && range.offset >= 4, "neutral resource header");
    const size_t header_size = file.read32(range.offset + 8);
    check(header_size <= range.size - 20, "manager header size");
    const size_t count = range.offset + 16 + header_size;
    const std::string_view payload(reinterpret_cast<const char*>(original.data() + range.offset), range.size);
    const size_t text = payload.find("'{0}' cannot be greater than {1}.");
    check(text != payload.npos, "neutral resource layout");
    corrupt(version, 9, 5, "wrong assembly version");
    corrupt(range.offset - 4, UINT32_MAX, 3, "invalid resource size");
    corrupt(count, UINT32_MAX, 7, "resource count limit");
    corrupt(range.offset + text, UINT32_MAX, 3, "invalid UTF-8");
    replace(range.offset + text, 0x80989ff0); // UTF-8 U+1F600 in place of the first four ASCII bytes
    check(linked_resource(image, key) == u"\U0001f600" + pattern.substr(4), "modified UTF-8 payload");
    replace(range.offset + text, file.read32(range.offset + text));
    check(image.bytes == original && linked_format(linked_resource(image, key), 8, 9, 8, 0) ==
          u"'9' cannot be greater than 0.", "resource recovery");
}
}  // namespace

int main(int argc, char** argv) try {
    check(argc == 2, "usage: bcl_linked_services System.Private.CoreLib.dll");
    signatures();
    formatting();
    resources(argv[1]);
    std::puts("PASS linked scalar signatures, invariant format, neutral resources and recovery");
    return 0;
} catch (const novaclr::vm::typed::StorageError& error) {
    std::fprintf(stderr, "storage %d %s\n", error.status, error.reason);
    return 1;
} catch (const novaclr::metadata::ParseError& error) {
    std::fprintf(stderr, "metadata %d %s\n", error.status, error.reason);
    return 1;
} catch (const novaclr::ir::Error& error) {
    std::fprintf(stderr, "IL %d %s\n", error.status, error.reason);
    return 1;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
