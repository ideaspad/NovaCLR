#include "bcl/net10/encoding/utf16.h"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace novaclr::bcl::net10::encoding;

void check(bool value) {
    if (!value) throw std::runtime_error("Encoding invariant failed");
}

template<class T>
std::vector<T> parse(const std::string& hex) {
    if (hex == "-") return {};
    constexpr size_t digits = 2 * sizeof(T);
    check(hex.size() % digits == 0);
    std::vector<T> result;
    for (size_t i = 0; i < hex.size(); i += digits) {
        result.push_back(static_cast<T>(std::stoul(hex.substr(i, digits), nullptr, 16)));
    }
    return result;
}

struct Row {
    char direction;
    bool begin, strict, flush;
    size_t capacity;
    std::string source, status;
    int32_t consumed;
    size_t written;
    bool completed;
    int32_t index;
    std::string invalid, output;
};

template<class Input, class Output, class Converter>
bool compare(Converter& converter, const Row& r, size_t line) {
    const auto input = parse<Input>(r.source);
    const auto expected = parse<Output>(r.output);
    const auto invalid = parse<Input>(r.invalid);
    check(expected.size() == r.capacity && r.capacity <= 32);
    const Output sentinel = sizeof(Output) == 1 ? static_cast<Output>(0x55) : static_cast<Output>(0x5555);
    std::vector<Output> output(r.capacity + 2, sentinel);
    const auto result = converter.convert(input.data(), input.size(), output.data() + 1, r.capacity, r.flush);
    check(output.front() == sentinel && output.back() == sentinel);
    check(result.consumed <= input.size() && result.written <= r.capacity);
    check(!result.replay || (result.replay == 1 && !result.consumed &&
          !result.completed && result.status == Status::Ok && r.direction == 'D' && !r.begin));
    bool same = std::equal(expected.begin(), expected.end(), output.begin() + 1);
    if (r.status == "ok") {
        same = same && result.status == Status::Ok && result.reported_consumed() == r.consumed &&
               result.written == r.written && result.completed == r.completed;
    } else if (r.status == "invalid") {
        same = same && result.status == Status::InvalidData && result.index == r.index &&
               result.invalid_count == invalid.size() &&
               std::equal(invalid.begin(), invalid.end(), result.invalid.begin());
    } else {
        same = same && r.status == "space" && result.status == Status::NoSpace;
    }
    if (!same) {
        std::cerr << "row " << line << " source=" << r.source << " expected=" << r.status
                  << " actual status=" << static_cast<unsigned>(result.status)
                  << " used=" << result.reported_consumed() << " written=" << result.written
                  << " completed=" << result.completed << " index=" << result.index << '\n';
    }
    return same;
}

template<class MakeDecoder, class MakeEncoder>
void rows(std::istream& in, size_t count, MakeDecoder make_decoder, MakeEncoder make_encoder) {
    auto decoder = make_decoder(Fallback::Replace);
    auto encoder = make_encoder(Fallback::Replace);
    Row r{};
    size_t line = 0, failures = 0, decode = 0, invalid = 0, space = 0, partial = 0, replay = 0;
    while (in >> r.direction >> r.begin >> r.strict >> r.flush >> r.capacity >> r.source >>
           r.status >> r.consumed >> r.written >> r.completed >> r.index >> r.invalid >> r.output) {
        ++line;
        check(r.direction == 'D' || r.direction == 'E');
        if (r.begin) {
            const auto mode = r.strict ? Fallback::Strict : Fallback::Replace;
            if (r.direction == 'D') decoder = make_decoder(mode);
            else encoder = make_encoder(mode);
        }
        if (r.direction == 'D') ++decode;
        if (r.status == "invalid") ++invalid;
        if (r.status == "space") ++space;
        if (r.status == "ok" && !r.completed) ++partial;
        if (r.consumed < 0) ++replay;
        const bool same = r.direction == 'D' ? compare<uint8_t, char16_t>(decoder, r, line) :
                                              compare<char16_t, uint8_t>(encoder, r, line);
        if (!same && ++failures >= 12) break;
    }
    check(!failures && in.eof() && line == count && invalid && space && partial);
    std::cout << "decode=" << decode << " encode=" << line - decode << " strict_errors=" << invalid
              << " no_space=" << space << " partial=" << partial << " replay=" << replay << '\n';
}

template<class D, class E>
void scalars(std::istream& in, D decoder, E encoder) {
    const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{in}, {});
    size_t offset = 0, total = 0;
    for (uint32_t cp = 0; cp <= 0x10ffff; ++cp) {
        if (cp >= 0xd800 && cp <= 0xdfff) continue;
        char16_t units[2]{};
        const size_t size = cp < 0x10000 ? 1 : 2;
        if (size == 1) {
            units[0] = static_cast<char16_t>(cp);
        } else {
            units[0] = static_cast<char16_t>(0xd800 + ((cp - 0x10000) >> 10));
            units[1] = static_cast<char16_t>(0xdc00 + (cp & 0x3ff));
        }
        uint8_t encoded[4]{};
        size_t count = 0;
        for (size_t i = 0; i < size; ++i) {
            const auto e = encoder.convert(units + i, 1, encoded + count, 4 - count, false);
            check(e.status == Status::Ok && e.completed && e.consumed == 1);
            count += e.written;
        }
        check(count && count <= bytes.size() - offset);
        check(std::equal(encoded, encoded + count, bytes.begin() + static_cast<std::ptrdiff_t>(offset)));
        char16_t actual[2]{};
        for (size_t i = 0; i < count; ++i) {
            const auto d = decoder.convert(bytes.data() + offset + i, 1, actual, 2, false);
            check(d.status == Status::Ok && d.completed && d.consumed == 1);
            check(d.written == (i + 1 == count ? size : 0));
        }
        check(std::equal(units, units + size, actual));
        offset += count;
        ++total;
    }
    check(bytes.size() == offset && total == 1112064);
    check(encoder.convert(nullptr, 0, nullptr, 0, true).completed);
    check(decoder.convert(nullptr, 0, nullptr, 0, true).completed);
    std::cout << "scalars=" << total << " bytes=" << offset << '\n';
}

void preambles(std::istream& in) {
    for (const bool emit : {false, true}) {
        for (const auto preamble : {utf8_preamble(emit), utf16_preamble(ByteOrder::Little, emit),
                                    utf16_preamble(ByteOrder::Big, emit)}) {
            std::string hex;
            check(static_cast<bool>(in >> hex));
            const auto bytes = parse<uint8_t>(hex);
            check(bytes.size() == preamble.size && bytes.size() <= preamble.bytes.size());
            check(std::equal(bytes.begin(), bytes.end(), preamble.bytes.begin()));
        }
    }
    check((in >> std::ws).eof());
}

void utf16_reset(ByteOrder order) {
    Utf16Decoder d(order, Fallback::Strict);
    Utf16Encoder e(order, Fallback::Strict);
    uint8_t bytes[] = {0x00, 0xd8, 0xff, 0};
    if (order == ByteOrder::Big) std::swap(bytes[0], bytes[1]);
    char16_t units[] = {0xd800, 0xdc00};
    check(d.convert(bytes, SIZE_MAX, units, 2, false).status == Status::InvalidArgument);
    check(e.convert(units, 1, nullptr, 1, false).status == Status::InvalidArgument);
    check(d.convert(bytes, 3, nullptr, 0, false).completed);
    check(e.convert(units, 1, nullptr, 0, false).completed);
    d.reset();
    e.reset();
    check(d.convert(nullptr, 0, nullptr, 0, true).completed);
    check(e.convert(units + 1, 1, bytes, 4, true).status == Status::InvalidData);
    Utf16Encoder replacement(order);
    const char16_t invalid[] = {u'A', 0xdc00};
    check(!replacement.convert(invalid, 2, bytes, 2, true).completed);
    replacement.reset();
    check(replacement.convert(nullptr, 0, nullptr, 0, true).completed);
}

void reset_and_bounds() {
    Decoder d(Fallback::Strict);
    Encoder e(Fallback::Strict);
    uint8_t octets[] = {0xe2, 0x82, 0xac, 0};
    char16_t units[] = {0xd800, 0xdc00};
    check(d.convert(nullptr, 1, units, 2, false).status == Status::InvalidArgument);
    check(e.convert(units, 1, nullptr, 1, false).status == Status::InvalidArgument);
    check(d.convert(octets, SIZE_MAX, units, 2, false).status == Status::InvalidArgument);
    check(e.convert(units, 1, octets, SIZE_MAX, false).status == Status::InvalidArgument);
    check(d.convert(octets, 2, nullptr, 0, false).completed);
    check(e.convert(units, 1, nullptr, 0, false).completed);
    d.reset();
    e.reset();
    check(d.convert(octets + 2, 1, units, 2, true).status == Status::InvalidData);
    check(e.convert(units + 1, 1, octets, 4, true).status == Status::InvalidData);
    Encoder replacement;
    const char16_t invalid[] = {u'A', 0xdc00};
    check(!replacement.convert(invalid, 2, octets, 1, true).completed);
    replacement.reset();
    check(replacement.convert(nullptr, 0, nullptr, 0, true).completed);
}
}  // namespace

int main(int argc, char** argv) try {
    if (argc != 8) return 2;
    std::ifstream log(argv[1]);
    std::ifstream all(argv[2], std::ios::binary);
    std::cout << "UTF-8 ";
    rows(log, 38434, [](Fallback f) { return Decoder(f); }, [](Fallback f) { return Encoder(f); });
    scalars(all, Decoder(Fallback::Strict), Encoder(Fallback::Strict));
    reset_and_bounds();
    std::ifstream bom(argv[3]);
    preambles(bom);
    for (const auto order : {ByteOrder::Little, ByteOrder::Big}) {
        const bool big = order == ByteOrder::Big;
        std::ifstream steps(argv[big ? 6 : 4]);
        std::ifstream bytes(argv[big ? 7 : 5], std::ios::binary);
        std::cout << (big ? "UTF-16BE " : "UTF-16LE ");
        rows(steps, big ? 39672 : 39730,
             [order](Fallback f) { return Utf16Decoder(order, f); },
             [order](Fallback f) { return Utf16Encoder(order, f); });
        scalars(bytes, Utf16Decoder(order, Fallback::Strict), Utf16Encoder(order, Fallback::Strict));
        utf16_reset(order);
    }
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
