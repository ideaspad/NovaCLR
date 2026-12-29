#include "metadata/user_string.h"

#include "metadata/image.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <set>

namespace {

namespace meta = novaclr::metadata;
using Bytes = std::vector<uint8_t>;

#define CHECK(expr) do { if (!(expr)) { \
    std::fprintf(stderr, "line %d: %s\n", __LINE__, #expr); std::exit(1); \
} } while (false)

constexpr uint32_t first_token = 0x70000001;
constexpr size_t operand = 0x1234;

template<class F>
void reject(F read, size_t offset, int32_t status = 3) {
    try {
        read();
    } catch (const meta::ParseError& error) {
        CHECK(error.status == status && error.offset == offset && error.reason && *error.reason);
        return;
    }
    CHECK(false);
}

void test_tokens_and_lifetime() {
    std::u16string copy;
    {
        // Nonzero stream origin, unreferenced garbage, deliberately unaligned UTF-16.
        const Bytes bytes{0xab, 0, 0xff, 0xff, 5, 0x34, 0x12, 0, 0, 1, 0xcc};
        const meta::UserStringHeap heap(bytes, {1, 9});
        copy = heap.read(0x70000003, operand, 2);
        reject([&] { heap.read(0x70000003, operand, 1); }, 4, 7);
        for (uint32_t token : {0x70000000u, 0x70000009u, 0x70ffffffu, 0x01000003u}) {
            reject([&] { heap.read(token, operand); }, operand);
        }
        CHECK(heap.read(0x70000003, operand) == copy);
        const meta::UserStringHeap absent(bytes, {0, 0});
        reject([&] { absent.read(first_token, operand); }, operand);
        reject([&] { meta::UserStringHeap bad(bytes, {0, 1}); }, 0);
        reject([&] { meta::UserStringHeap bad(bytes, {SIZE_MAX, 1}); }, SIZE_MAX);
    }
    CHECK(copy.size() == 2 && copy[0] == 0x1234 && copy[1] == 0);
}

void test_compressed_lengths_and_flags() {
    const auto invalid = [](const Bytes& bytes, size_t offset) {
        const meta::UserStringHeap heap(bytes, {0, bytes.size()});
        reject([&] { heap.read(first_token, operand); }, offset);
    };
    invalid({0, 0}, 1);
    invalid({0, 2, 0, 0}, 1);
    invalid({0, 0xe0, 0, 0, 1, 0}, 1);
    invalid({0, 0x80}, 1);
    invalid({0, 0xc0, 0, 0}, 1);
    invalid({0, 0x80, 1, 0}, 1);
    invalid({0, 0xc0, 0, 0, 1, 0}, 1);
    invalid({0, 0xdf, 0xff, 0xff, 0xff}, 5);
    invalid({0, 1, 2}, 2);
    invalid({0, 1, 1}, 2);
    invalid({0, 3, 'A', 0, 1}, 4);
    invalid({0, 3, 0, 1, 0}, 4);
    invalid({0, 5, 0xe9, 0, 0, 1, 0}, 6);
    const Bytes spill{0, 3, 'A', 0, 0};
    const meta::UserStringHeap truncated(spill, {0, 4});
    reject([&] { truncated.payload(first_token, operand); }, 2);

    const Bytes empty{0, 1, 0};
    CHECK(meta::UserStringHeap(empty, {0, empty.size()}).read(first_token, operand, 0).empty());
    for (uint8_t flag : {uint8_t{0}, uint8_t{1}}) {
        const Bytes latin{0, 3, 0xe9, 0, flag};
        CHECK(meta::UserStringHeap(latin, {0, latin.size()}).read(first_token, operand) == u"\u00e9");
    }
    for (uint8_t unit : Bytes{1, 8, 0x0e, 0x1f, 0x27, 0x2d, 0x7f}) {
        invalid({0, 3, unit, 0, 0}, 4);
    }
}

Bytes load(const char* path) {
    std::ifstream file(path, std::ios::binary);
    CHECK(file);
    return {std::istreambuf_iterator<char>(file), {}};
}

void test_dotnet(const meta::Image& image, const Bytes& expected) {
    const meta::PeView pe(image.bytes);
    const auto stream = pe.stream("#US");
    const meta::UserStringHeap heap(pe);
    const meta::ByteReader reference(expected);
    std::set<uint32_t> tokens;
    size_t cases = 0;
    size_t cursor = 0;
    size_t units = 0;
    while (cursor < expected.size()) {
        const uint32_t method = reference.read32(cursor);
        const uint32_t token = reference.read32(cursor + 4);
        const uint32_t count = reference.read32(cursor + 8);
        cursor += 12;
        CHECK((method >> 24) == 6);
        const auto& body = image.methods.at((method & 0xffffffu) - 1);
        const meta::ByteReader il(image.bytes, {body.il_offset, body.il_size});
        CHECK(body.token == method && body.il_size == 6 && il.read8(body.il_offset) == 0x72);
        const size_t at = body.il_offset + 1;
        CHECK(il.read32(at) == token && il.read8(at + 4) == 0x2a);
        const auto literal = heap.read(token, at, count);
        const auto payload = heap.payload(token, at);
        const size_t prefix = count < 64 ? 1 : (count < 8192 ? 2 : 4);
        CHECK(payload.offset == stream.offset + (token & 0xffffffu) + prefix);
        CHECK(literal.size() == count && payload.size == 2 * count + 1);
        for (const char16_t unit : literal) {
            CHECK(unit == reference.read16(cursor));
            cursor += 2;
        }
        // A corrupt flag in a real DLL must fail at the exact absolute byte,
        // while the previously verified image stays reusable.
        Bytes changed = image.bytes;
        const size_t flag = payload.offset + payload.size - 1;
        changed[flag] = 2;
        const meta::UserStringHeap bad{meta::PeView(changed)};
        reject([&] { bad.read(token, at); }, flag);
        CHECK(heap.read(token, at) == literal);
        tokens.insert(token);
        units += count;
        ++cases;
    }
    CHECK(cases == 13 && tokens.size() == 12);
    std::printf("NovaCLR #US: %zu methods, %zu tokens, %zu code units, %zu flag errors rejected\n",
                cases, tokens.size(), units, cases);
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 3);
    try {
        test_tokens_and_lifetime();
        test_compressed_lengths_and_flags();
        const Bytes input = load(argv[1]);
        test_dotnet(meta::parse_image(input.data(), input.size()), load(argv[2]));
    } catch (const meta::ParseError& error) {
        std::fprintf(stderr, "unexpected status %d, file offset %zu: %s\n",
                     error.status, error.offset, error.reason);
        return 1;
    }
    return 0;
}
