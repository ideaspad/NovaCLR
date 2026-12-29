#include "bcl/net10/json/reader.h"

#include "metadata/utf8.h"

#include <charconv>
#include <utility>

namespace novaclr::bcl::net10::json {
namespace {

bool space(char c) {
    return c == ' ' || c == '\r' || c == '\n' || c == '\t';
}

void skip_space(std::string_view input, size_t& i) {
    while (i < input.size() && space(input[i])) ++i;
}

bool digit(char c) {
    return c >= '0' && c <= '9';
}

int hex(char c) {
    if (digit(c)) return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool digits(std::string_view input, size_t& i) {
    const auto start = i;
    while (i < input.size() && digit(input[i])) ++i;
    return i != start;
}

bool number(std::string_view input, size_t& i, bool root) {
    if (input[i] == '-') ++i;
    if (i < input.size() && input[i] == '0') {
        ++i;
    } else if (!digits(input, i)) {
        return false;
    }
    if (i < input.size() && input[i] == '.') {
        ++i;
        if (!digits(input, i)) return false;
    }
    if (i < input.size() && (input[i] == 'e' || input[i] == 'E')) {
        ++i;
        if (i < input.size() && (input[i] == '-' || input[i] == '+')) ++i;
        if (!digits(input, i)) return false;
    }
    // Unlike strings and literals, numbers require a delimiter in containers.
    if (i == input.size()) return root;
    const char c = input[i];
    return space(c) || c == ']' || c == '}' || c == ',' || c == '/';
}

constexpr std::string_view escapes = "\"\\/bfnrt";
constexpr std::string_view decoded = "\"\\/\b\f\n\r\t";

bool quoted(std::string_view input, size_t& i, bool& escaped) {
    ++i;
    while (i < input.size()) {
        const auto c = static_cast<uint8_t>(input[i]);
        if (c < 0x20) return false;
        ++i;
        if (c == '"') return true;
        if (c != '\\') continue;
        escaped = true;
        if (i == input.size()) return false;
        if (input[i] == 'u') {
            ++i;
            for (int j = 0; j < 4; ++j, ++i) {
                if (i == input.size() || hex(input[i]) < 0) return false;
            }
        } else {
            if (escapes.find(input[i]) == std::string_view::npos) return false;
            ++i;
        }
    }
    return false;
}

// quoted() has checked the four digits in every escape. Validate paired
// surrogates during GetString, not during the syntax scan.
uint32_t unit(std::string_view text, size_t& i) {
    uint32_t value = 0;
    for (int j = 0; j < 4; ++j) value = value * 16 + static_cast<uint32_t>(hex(text[i++]));
    return value;
}

bool unicode(std::string_view text, size_t& i, std::string& result) {
    auto value = unit(text, i);
    if (value >= 0xd800 && value <= 0xdbff) {
        if (text.size() - i < 6 || text[i] != '\\' || text[i + 1] != 'u') return false;
        i += 2;
        const auto low = unit(text, i);
        if (low < 0xdc00 || low > 0xdfff) return false;
        value = 0x10000 + (value - 0xd800) * 1024 + (low - 0xdc00);
    } else if (value >= 0xdc00 && value <= 0xdfff) {
        return false;
    }
    if (value < 0x80) {
        result.push_back(static_cast<char>(value));
        return true;
    }
    const auto trailing = value < 0x800 ? 1 : value < 0x10000 ? 2 : 3;
    const uint32_t lead = trailing == 1 ? 0xc0 : trailing == 2 ? 0xe0 : 0xf0;
    result.push_back(static_cast<char>(lead | (value >> (6 * trailing))));
    for (int shift = 6 * (trailing - 1); shift >= 0; shift -= 6) {
        result.push_back(static_cast<char>(0x80 | ((value >> shift) & 63)));
    }
    return true;
}

template<class Integer>
bool integer(const Token& token, Integer& destination) noexcept {
    if (token.type != TokenType::Number) return false;
    const auto begin = token.value.data();
    const auto end = begin + token.value.size();
    Integer value{};
    const auto result = std::from_chars(begin, end, value);
    if (result.ec != std::errc{} || result.ptr != end) return false;
    destination = value;
    return true;
}

}  // namespace

ReadResult Utf8JsonReader::fail(size_t offset) noexcept {
    // Only a terminal error needs coordinates. No per-byte line tracking on
    // the success path, and at most one additional pass over the prefix.
    error_.offset = offset;
    for (size_t i = 0; i < offset; ++i) {
        if (input_[i] == '\n') {
            ++error_.line;
            error_.byte_in_line = 0;
        } else {
            ++error_.byte_in_line;
        }
    }
    state_ = ReadResult::Error;
    return state_;
}

ReadResult Utf8JsonReader::read() {
    if (state_ != ReadResult::Token) return state_;
    size_t i = consumed_;
    skip_space(input_, i);
    const auto last = token_.type;
    if (closing_.empty() && last != TokenType::None) {
        if (i != input_.size()) return fail(i);
        consumed_ = i;
        state_ = ReadResult::End;
        return state_;
    }
    if (i == input_.size()) return fail(i);
    bool property = false;
    if (!closing_.empty() && last != TokenType::PropertyName) {
        const auto closer = closing_.back();
        if (input_[i] == closer) {
            closing_.pop_back();
            const auto kind = closer == '}' ? TokenType::EndObject : TokenType::EndArray;
            token_ = {kind, closing_.size(), i, input_.substr(i, 1)};
            consumed_ = i + 1;
            return ReadResult::Token;
        }
        if (last != TokenType::StartArray && last != TokenType::StartObject) {
            if (input_[i] != ',' || i + 1 == input_.size()) return fail(i);
            ++i;
            skip_space(input_, i);
            if (i == input_.size()) return fail(i);
        }
        property = closer == '}';
    }

    const char c = input_[i];
    Token next{TokenType::None, closing_.size(), i, {}};
    if (property && c != '"') return fail(i);
    if (c == '"') {
        if (!quoted(input_, i, next.escaped)) return fail(i);
        next.type = property ? TokenType::PropertyName : TokenType::String;
        next.value = input_.substr(next.start + 1, i - next.start - 2);
        if (property) {
            skip_space(input_, i);
            if (i == input_.size() || input_[i] != ':') return fail(i);
            ++i;
        }
    } else {
        if (c == '{' || c == '[') {
            if (closing_.size() == max_depth_) return fail(i);
            closing_.push_back(c == '{' ? '}' : ']');
            next.type = c == '{' ? TokenType::StartObject : TokenType::StartArray;
            ++i;
        } else if (c == '-' || digit(c)) {
            if (!number(input_, i, closing_.empty())) return fail(i);
            next.type = TokenType::Number;
        } else {
            std::string_view literal;
            switch (c) {
            case 't': literal = "true"; next.type = TokenType::True; break;
            case 'f': literal = "false"; next.type = TokenType::False; break;
            case 'n': literal = "null"; next.type = TokenType::Null; break;
            default: return fail(i);
            }
            for (const char expected : literal) {
                if (i == input_.size() || input_[i] != expected) return fail(i);
                ++i;
            }
        }
        next.value = input_.substr(next.start, i - next.start);
    }
    token_ = next;
    consumed_ = i;
    return ReadResult::Token;
}

bool Utf8JsonReader::get_string(std::string& utf8) const {
    if (token_.type != TokenType::String && token_.type != TokenType::PropertyName) return false;
    const auto text = token_.value;
    if (!metadata::valid_utf8(text)) return false;
    if (!token_.escaped) {
        utf8.assign(text);
        return true;
    }
    std::string decoded_text;
    decoded_text.reserve(text.size());
    size_t i = 0;
    while (i < text.size()) {
        const char c = text[i++];
        if (c != '\\') {
            decoded_text.push_back(c);
            continue;
        }
        const char escape = text[i++];
        if (escape == 'u') {
            if (!unicode(text, i, decoded_text)) return false;
        } else {
            decoded_text.push_back(decoded[escapes.find(escape)]);
        }
    }
    utf8 = std::move(decoded_text);
    return true;
}

bool Utf8JsonReader::try_get_int64(int64_t& value) const noexcept {
    return integer(token_, value);
}

bool Utf8JsonReader::try_get_uint64(uint64_t& value) const noexcept {
    return integer(token_, value);
}

}  // namespace novaclr::bcl::net10::json
