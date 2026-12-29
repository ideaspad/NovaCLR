#include "bcl/net10/json/reader.h"

#include <charconv>
#include <iostream>
#include <stdexcept>

namespace {

using namespace novaclr::bcl::net10::json;

void check(bool passed) {
    if (!passed) throw std::runtime_error("reader state invariant failed");
}

std::string hex(std::string_view bytes) {
    constexpr char alphabet[] = "0123456789ABCDEF";
    std::string value;
    for (const auto c : bytes) {
        const auto b = static_cast<uint8_t>(c);
        value += alphabet[b >> 4];
        value += alphabet[b & 15];
    }
    return value;
}

uint32_t parse(std::string_view text, int base) {
    uint32_t value{};
    const auto end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, value, base);
    check(result.ec == std::errc{} && result.ptr == end);
    return value;
}

void describe(const Utf8JsonReader& reader) {
    constexpr const char* names[]{
        "None", "StartObject", "EndObject", "StartArray", "EndArray", "PropertyName",
        "String", "Number", "True", "False", "Null"
    };
    const auto& token = reader.token();
    std::cout << names[static_cast<size_t>(token.type)] << ',' << token.depth << ',' << token.start
              << ',' << reader.bytes_consumed() << ',' << token.escaped << ',' << hex(token.value);
    std::string value = "untouched";
    const bool valid = reader.get_string(value);
    if (!valid) check(value == "untouched");
    if (token.type == TokenType::String || token.type == TokenType::PropertyName) {
        std::cout << ',' << (valid ? hex(value) : "invalid");
    } else {
        check(!valid);
    }
    int64_t i = -7;
    uint64_t u = 9;
    const bool signed_ok = reader.try_get_int64(i);
    const bool unsigned_ok = reader.try_get_uint64(u);
    check((signed_ok || i == -7) && (unsigned_ok || u == 9));
    if (token.type == TokenType::Number) {
        std::cout << ',' << (signed_ok ? std::to_string(i) : "-")
                  << ',' << (unsigned_ok ? std::to_string(u) : "-");
    } else {
        check(!signed_ok && !unsigned_ok);
    }
    std::cout << '|';
}

void run(std::string_view row) {
    const auto space = row.find(' ');
    check(space != std::string_view::npos);
    const auto depth = parse(row.substr(0, space), 10);
    row.remove_prefix(space + 1);
    check(row.size() % 2 == 0);
    std::string input;
    for (size_t i = 0; i < row.size(); i += 2) {
        input.push_back(static_cast<char>(parse(row.substr(i, 2), 16)));
    }
    Utf8JsonReader reader(input, depth);
    while (true) {
        const auto before = reader.token();
        const auto start = reader.bytes_consumed();
        const auto result = reader.read();
        if (result == ReadResult::Token) {
            check(start < reader.bytes_consumed() && reader.bytes_consumed() <= input.size());
            describe(reader);
            continue;
        }
        const auto error = reader.error();
        check(reader.read() == result && reader.error().offset == error.offset);
        const auto after = reader.token();
        check(before.start == after.start && before.type == after.type && before.depth == after.depth &&
              before.value == after.value && before.escaped == after.escaped);
        if (result == ReadResult::End) {
            check(reader.bytes_consumed() == input.size());
            std::cout << "end," << reader.bytes_consumed() << '\n';
        } else {
            check(start == reader.bytes_consumed() && error.offset <= input.size());
            std::cout << "error," << error.line << ',' << error.byte_in_line << '\n';
        }
        return;
    }
}

}  // namespace

int main() try {
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    std::string row;
    while (std::getline(std::cin, row)) run(row);
    return std::cin.eof() ? 0 : 2;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
