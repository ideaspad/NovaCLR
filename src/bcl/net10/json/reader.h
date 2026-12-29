#ifndef NOVACLR_BCL_NET10_JSON_READER_H
#define NOVACLR_BCL_NET10_JSON_READER_H

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace novaclr::bcl::net10::json {

enum class TokenType : uint8_t {
    None, StartObject, EndObject, StartArray, EndArray, PropertyName, String,
    Number, True, False, Null
};
enum class ReadResult { Token, End, Error };

struct Token {
    TokenType type = TokenType::None;
    size_t depth = 0;
    size_t start = 0;
    std::string_view value; // ValueSpan excludes quotes, preserves escapes.
    bool escaped = false;
};
struct ErrorLocation {
    size_t offset = 0;
    size_t line = 0;
    size_t byte_in_line = 0;
};

// A single final buffer, one root value, no comments or trailing commas.
// The input must remain unchanged and outlive this reader and all token views.
class Utf8JsonReader {
public:
    explicit Utf8JsonReader(std::string_view input, uint32_t max_depth = 0)
        : input_(input), max_depth_(max_depth ? max_depth : 64u) {}

    // End and Error are terminal. Error retains the last committed token and
    // byte count. Use error() for the failing input position (zero-based).
    ReadResult read();
    const Token& token() const noexcept { return token_; }
    uint32_t max_depth() const noexcept { return max_depth_; }
    size_t bytes_consumed() const noexcept { return consumed_; }
    ErrorLocation error() const noexcept { return error_; }

    // On failure, the destination is unchanged. Only strings and property
    // names can be decoded. Numbers must have integer syntax and fit.
    bool get_string(std::string& utf8) const;
    bool try_get_int64(int64_t& value) const noexcept;
    bool try_get_uint64(uint64_t& value) const noexcept;

private:
    ReadResult fail(size_t offset) noexcept;
    std::string_view input_;
    uint32_t max_depth_;
    std::vector<char> closing_;
    size_t consumed_ = 0;
    Token token_;
    ErrorLocation error_;
    ReadResult state_ = ReadResult::Token;
};

}  // namespace novaclr::bcl::net10::json

#endif
