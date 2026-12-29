#include "bcl/net10/guid.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using novaclr::bcl::net10::Guid;
using novaclr::bcl::net10::GuidStatus;

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (0)

Guid::Bytes decode_bytes(const std::string& hex) {
    Guid::Bytes bytes{};
    CHECK(hex.size() == 32);
    for (size_t i = 0; i < bytes.size(); ++i) {
        bytes[i] = static_cast<uint8_t>(std::stoul(hex.substr(2 * i, 2), nullptr, 16));
    }
    return bytes;
}

struct Text {
    std::u16string units;
    Guid::Text view;

    explicit Text(const std::string& hex) {
        if (hex == "null") {
            return;
        }
        if (hex != "-") {
            CHECK(hex.size() % 4 == 0);
            for (size_t i = 0; i < hex.size(); i += 4) {
                units += static_cast<char16_t>(std::stoul(hex.substr(i, 4), nullptr, 16));
            }
        }
        view = units;
    }
};

Guid from_hex(const std::string& hex) {
    Guid value;
    const auto bytes = decode_bytes(hex);
    CHECK(Guid::from_bytes(bytes.data(), bytes.size(), true, value) == GuidStatus::Success);
    return value;
}

void check_parse(std::istream& row, bool exact) {
    std::string raw, spec, status, expected;
    CHECK(row >> raw >> spec >> status >> expected);
    const Text input(raw);
    const Text format(spec);
    const Guid sentinel = from_hex("FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF");
    Guid parsed = sentinel;
    const auto result = exact ? Guid::parse_exact(input.view, format.view, parsed)
                              : Guid::parse(input.view, parsed);
    if (status == "OK") {
        CHECK(result == GuidStatus::Success && parsed.to_byte_array(true) == decode_bytes(expected));
    } else {
        CHECK(parsed == sentinel);
        CHECK((status == "FormatException" && result == GuidStatus::Format) ||
              (status == "ArgumentNullException" && result == GuidStatus::ArgumentNull));
    }
    Guid tried = sentinel;
    const bool success = exact ? Guid::try_parse_exact(input.view, format.view, tried)
                               : Guid::try_parse(input.view, tried);
    CHECK(success == (status == "OK"));
    CHECK(tried.to_byte_array(true) == decode_bytes(expected));
}

void check_format(std::istream& row) {
    std::string input, spec, expected;
    CHECK(row >> input >> spec >> expected);
    const Guid value = from_hex(input);
    const Text format(spec);
    std::array<char16_t, 70> dest{};
    dest.fill(u'?');
    const auto before = dest;
    size_t written = SIZE_MAX;
    if (expected == "FormatException") {
        CHECK(value.try_format(format.units, dest.data(), dest.size(), written) == GuidStatus::Format);
        CHECK(written == 0 && dest == before);
        return;
    }
    CHECK(!expected.empty() && expected.size() < dest.size());
    CHECK(value.try_format(format.units, dest.data(), expected.size() - 1, written)
          == GuidStatus::DestinationTooShort);
    CHECK(written == 0 && dest == before);
    CHECK(value.try_format(format.units, dest.data(), expected.size(), written) == GuidStatus::Success);
    CHECK(written == expected.size() && dest[written] == u'?');
    CHECK(std::equal(expected.begin(), expected.end(), dest.begin()));
}

void check_value(std::istream& row, std::vector<Guid>& values, std::vector<Guid>& ordered) {
    std::string big, little, rhs, equal, sorted;
    int comparison;
    CHECK(row >> big >> little >> rhs >> comparison >> equal >> sorted);
    const Guid value = from_hex(big);
    values.push_back(value);
    ordered.push_back(from_hex(sorted));
    const Guid other = from_hex(rhs);
    CHECK(value.compare_to(other) == comparison && other.compare_to(value) == -comparison);
    CHECK((value == other) == (equal == "True") && (value != other) == (equal == "False"));
    CHECK(value.to_byte_array() == decode_bytes(little));
    for (bool big_endian : {false, true}) {
        const auto expected = decode_bytes(big_endian ? big : little);
        Guid decoded;
        CHECK(Guid::from_bytes(expected.data(), 16, big_endian, decoded) == GuidStatus::Success);
        CHECK(value == decoded);
        std::array<uint8_t, 17> dest{};
        dest.fill(0xcc);
        const auto before = dest;
        size_t written = SIZE_MAX;
        CHECK(!value.try_write_bytes(dest.data(), 15, big_endian, written));
        CHECK(written == 0 && dest == before);
        CHECK(value.try_write_bytes(dest.data(), 16, big_endian, written));
        CHECK(written == 16 && dest[16] == 0xcc);
        CHECK(std::equal(expected.begin(), expected.end(), dest.begin()));
    }
}

void check_length(std::istream& row) {
    size_t length;
    std::string status;
    CHECK(row >> length >> status);
    uint8_t data[18]{};
    CHECK(length <= sizeof(data));
    const Guid sentinel = from_hex("FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF");
    Guid value = sentinel;
    CHECK(Guid::from_bytes(nullptr, length, false, value) == GuidStatus::ArgumentNull);
    CHECK(value == sentinel);
    const auto result = Guid::from_bytes(data, length, false, value);
    CHECK((status == "ArgumentException" && result == GuidStatus::Argument && value == sentinel) ||
          (status == "OK" && result == GuidStatus::Success && value == Guid{}));
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        return 1;
    }
    std::ifstream file(argv[1]);
    std::string line;
    size_t count = 0;
    size_t errors = 0;
    std::vector<Guid> values, ordered;
    while (std::getline(file, line)) {
        ++count;
        try {
            std::istringstream row(line);
            char op;
            CHECK(row >> op);
            switch (op) {
                case 'P': check_parse(row, false); break;
                case 'E': check_parse(row, true); break;
                case 'F': check_format(row); break;
                case 'V': check_value(row, values, ordered); break;
                case 'L': check_length(row); break;
                default: throw std::runtime_error("invalid oracle row");
            }
            CHECK((row >> std::ws).eof());
        } catch (const std::exception& failure) {
            if (++errors <= 10) {
                std::fprintf(stderr, "Guid row %zu: %s\n", count, failure.what());
            }
        }
    }
    std::sort(values.begin(), values.end(), [](const Guid& lhs, const Guid& rhs) {
        return lhs.compare_to(rhs) < 0;
    });
    if (values.empty() || values != ordered) {
        std::fprintf(stderr, "Guid sort order mismatch\n");
        ++errors;
    }
    std::printf("TASK-023 NovaCLR Guid rows=%zu mismatches=%zu\n", count, errors);
    return count != 0 && file.eof() && errors == 0 ? 0 : 1;
}
