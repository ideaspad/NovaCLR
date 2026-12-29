#include "vm/text/string.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <string>
#include <utility>

namespace {

using novaclr::gc::Heap;
using novaclr::vm::text::Status;
using novaclr::vm::text::String;

#define CHECK(expression) do { if (!(expression)) { \
    std::fprintf(stderr, "TASK-019 line %d: %s\n", __LINE__, #expression); \
    std::exit(EXIT_FAILURE); \
} } while (false)

std::string encode(const String& value) {
    constexpr char digits[] = "0123456789ABCDEF";
    std::int32_t count = -1;
    CHECK(value.length(count) == Status::Ok);
    std::string text;
    for (int i = 0; i < count; ++i) {
        char16_t unit = 0;
        CHECK(value.at(i, unit) == Status::Ok);
        for (int bit = 12; bit >= 0; bit -= 4) {
            text.push_back(digits[(unit >> bit) & 15]);
        }
    }
    return count ? text : ".";
}

String decode(Heap& heap, const std::string& hex) {
    String value;
    if (hex != "-") {
        std::u16string units;
        if (hex != ".") {
            CHECK(hex.size() % 4 == 0);
            for (std::size_t i = 0; i < hex.size(); i += 4) {
                units.push_back(static_cast<char16_t>(std::stoul(hex.substr(i, 4), nullptr, 16)));
            }
        }
        CHECK(String::from_units(heap, units, value) == Status::Ok);
    }
    return value;
}

void check_ownership() {
    Heap heap;
    Heap other;
    heap.set_stress(true);
    {
        String value, foreign;
        std::uint8_t bytes[] = {0x41, 0, 0, 0, 0x3d, 0xd8, 0, 0xde, 0, 0xdc, 1};
        CHECK(String::from_user_string(heap, bytes, sizeof(bytes), value) == Status::Ok);
        bytes[0] = 0;
        CHECK(encode(value) == "00410000D83DDE00DC00");
        CHECK(String::from_user_string(heap, nullptr, 1, value) == Status::InvalidLiteral);
        CHECK(String::from_user_string(heap, bytes, 0, value) == Status::InvalidLiteral);
        CHECK(String::from_user_string(heap, bytes, 2, value) == Status::InvalidLiteral);
        CHECK(String::from_user_string(heap, bytes, SIZE_MAX, value) == Status::Limit);
        bytes[0] = 2;
        CHECK(String::from_user_string(heap, bytes, 1, value) == Status::InvalidLiteral);
        CHECK(value.substring(2, INT32_MAX, value) == Status::ArgumentOutOfRange);
        CHECK(encode(value) == "00410000D83DDE00DC00");
        CHECK(String::from_units(other, u"X", foreign) == Status::Ok);
        CHECK(String::concat(heap, value, foreign, value) == Status::InvalidReference);
        std::int32_t index = 77;
        CHECK(value.index_of(foreign, 0, 5, index) == Status::InvalidReference && index == 77);
        CHECK(String::compare_ordinal(value, foreign, index) == Status::InvalidReference && index == 77);
        CHECK(value.substring(1, 2, value) == Status::Ok && encode(value) == "0000D83D");
        CHECK(String::concat(heap, value, value, value) == Status::Ok);
        String moved(std::move(value));
        CHECK(value.is_null() && heap.collect() && heap.live_count() == 1);
        CHECK(encode(moved) == "0000D83D0000D83D");
    }
    CHECK(heap.collect() && heap.live_count() == 0);
    CHECK(other.collect() && other.live_count() == 0);
}

std::string evaluate(Heap& heap, const std::string& op, const String& left,
                     const String& right, int start, int count) {
    String result;
    std::int32_t number = -888;
    char16_t unit = 123;
    bool flag = false;
    Status status = Status::InvalidReference;
    if (op == "length") {
        status = left.length(number);
    } else if (op == "at") {
        status = left.at(start, unit);
    } else if (op == "sub") {
        status = left.substring(start, count, result);
    } else if (op == "tail") {
        status = left.substring(start, result);
    } else if (op == "concat") {
        status = String::concat(heap, left, right, result);
    } else if (op == "compare") {
        status = String::compare_ordinal(left, right, number);
    } else if (op == "equals") {
        status = String::equals(left, right, flag);
    } else if (op == "find") {
        status = left.index_of(right, start, count, number);
    } else if (op == "contains") {
        status = left.contains(right, flag);
    }
    if (status == Status::Ok) {
        if (op == "sub" || op == "tail" || op == "concat") {
            return encode(result);
        }
        if (op == "equals" || op == "contains") {
            return flag ? "1" : "0";
        }
        return std::to_string(op == "at" ? static_cast<int>(unit) : number);
    }
    CHECK(result.is_null() && number == -888 && unit == 123 && !flag);
    switch (status) {
    case Status::ArgumentOutOfRange: return "System.ArgumentOutOfRangeException";
    case Status::ArgumentNull: return "System.ArgumentNullException";
    case Status::IndexOutOfRange: return "System.IndexOutOfRangeException";
    case Status::NullReference: return "System.NullReferenceException";
    default: std::exit(EXIT_FAILURE);
    }
}

}  // namespace

int main() {
    check_ownership();
    Heap heap;
    heap.set_stress(true);
    std::string op, a, b;
    int start = 0, count = 0;
    while (std::cin >> op >> a >> b >> start >> count) {
        const auto left = decode(heap, a);
        const auto right = decode(heap, b);
        std::cout << evaluate(heap, op, left, right, start, count) << '\n';
    }
    CHECK(std::cin.eof() && heap.collect() && !heap.live_count());
}
