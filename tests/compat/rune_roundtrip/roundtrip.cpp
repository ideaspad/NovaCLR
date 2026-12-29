#include "metadata/image.h"
#include "vm/typed/rune.h"
#include "vm/typed/linked_scalar.h"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
using namespace novaclr::vm::typed;

std::vector<uint8_t> read_file(const char* path) {
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    const auto size = stream.tellg();
    if (size <= 0 || size > 32 * 1024 * 1024) throw std::runtime_error("invalid input size");
    std::vector<uint8_t> data(static_cast<size_t>(size));
    stream.seekg(0);
    if (!stream.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()))) {
        throw std::runtime_error("could not read input");
    }
    return data;
}

struct Reader {
    const std::vector<uint8_t>& data;
    size_t offset = 0;

    const uint8_t* take(size_t count) {
        if (count > data.size() - offset) throw std::runtime_error("truncated oracle");
        const auto* at = data.data() + offset;
        offset += count;
        return at;
    }
    uint32_t byte() { return *take(1); }
    uint32_t scalar() {
        const auto* p = take(4);
        return p[0] | (uint32_t{p[1]} << 8) | (uint32_t{p[2]} << 16) | (uint32_t{p[3]} << 24);
    }
};

// Check the generator's real MemberRefs. The exhaustive byte comparison
// below tests the low-level text codec independently of the public Rune IL.
void require_managed(const Module& module, std::string_view name) {
    const auto& tables = module.tables;
    for (uint32_t row = 1; row <= tables.count(10); ++row) {
        if (tables.string(tables.get(10, row, 1)) != name) continue;
        const auto token = 0x0a000000u | row;
        novaclr::metadata::MemberIdentity ref;
        if (novaclr::metadata::read_member_identity(module.pe, tables, token, ref) ||
            ref.type != "System.Text.Rune") continue;
        BindingRequest request{module, token, 0, tables.get(10, row, 0), name,
            Shape(module, tables.blob(tables.get(10, row, 2))), false, false};
        Call call{};
        if (!bind_rune(request, call) && linked_candidate(ref)) return;
        throw std::runtime_error("expected managed Rune member");
    }
    throw std::runtime_error("missing managed Rune member");
}

void sequences(Reader& input) {
    for (uint32_t row = 0; row < 200000; ++row) {
        const auto length = input.byte();
        if (length > 9) throw std::runtime_error("invalid sequence size");
        const auto* source = input.take(length);
        if (row < 65536 && (length != 2 || source[0] != (row & 255) || source[1] != (row >> 8))) {
            throw std::runtime_error("missing two-byte case");
        }
        for (const bool last : {false, true}) {
            const auto status = input.byte();
            const auto scalar = input.scalar();
            const auto used = input.byte();
            uint8_t bytes[4]{};
            const auto count = std::min(length, 4u);
            std::memcpy(bytes, source + (last ? length - count : 0), count);
            const auto got = codec_decode_utf8(bytes, count, last);
            if (got.result != status || got.scalar != scalar || got.count != used) {
                std::cerr << "row " << row << (last ? " back" : " front")
                          << " expected " << status << '/' << scalar << '/' << used
                          << " actual " << got.result << '/' << got.scalar << '/' << got.count << '\n';
                throw std::runtime_error("UTF-8 status/scalar/consumed mismatch");
            }
        }
    }
}

bool roundtrip(uint32_t point, const uint8_t* expected, uint32_t length) {
    uint8_t bytes[4]{};
    const auto written = codec_encode_utf8(point, bytes, 4);
    if (written != length || std::memcmp(bytes, expected, length)) {
        return false;
    }
    for (const bool last : {false, true}) {
        const auto result = codec_decode_utf8(bytes, length, last);
        if (result.result != 0 || result.scalar != point || result.count != length) return false;
    }
    uint8_t guard[] = {0xa5, 0xa5, 0xa5, 0xa5};
    if (codec_encode_utf8(point, guard, length - 1) != 0) return false;
    for (auto byte : guard) if (byte != 0xa5) return false;
    return true;
}

void verify(const char* dll, const char* reference) {
    const auto data = read_file(dll);
    const auto image = novaclr::metadata::parse_image(data.data(), data.size());
    const Module module(image);
    require_managed(module, "DecodeFromUtf8");
    require_managed(module, "DecodeLastFromUtf8");
    require_managed(module, "EncodeToUtf8");
    require_managed(module, "TryEncodeToUtf8");
    const auto expected = read_file(reference);
    Reader input{expected};
    if (std::memcmp(input.take(4), "NRU1", 4)) throw std::runtime_error("invalid oracle header");
    sequences(input);
    uint32_t count = 0;
    for (uint32_t point = 0; point <= 0x10ffff; ++point) {
        if (point >= 0xd800 && point <= 0xdfff) continue;
        const auto length = input.byte();
        if (length < 1 || length > 4 || !roundtrip(point, input.take(length), length)) {
            std::cerr << "U+" << std::hex << point << '\n';
            throw std::runtime_error("UTF-8 bytes, roundtrip, or short destination mismatch");
        }
        ++count;
    }
    if (input.offset != expected.size()) throw std::runtime_error("trailing oracle data");
    std::cout << "NovaCLR Rune decodes=400000 scalars=" << count << " short=" << count << '\n';
}
}  // namespace

int main(int argc, char** argv) {
    if (argc != 3) return 2;
    try {
        verify(argv[1], argv[2]);
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
    } catch (const novaclr::vm::typed::CharError& e) {
        std::cerr << e.type << '\n';
    } catch (...) {
        std::cerr << "unexpected metadata or runtime exception\n";
    }
    return 1;
}
