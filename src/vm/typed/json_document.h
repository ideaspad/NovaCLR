#ifndef NOVACLR_VM_TYPED_JSON_DOCUMENT_H
#define NOVACLR_VM_TYPED_JSON_DOCUMENT_H

#include "bcl/net10/encoding/utf8.h"
#include "bcl/net10/json/reader.h"
#include "vm/typed/json_document_bind.h"
#include "vm/typed/storage.h"

#include <charconv>
#include <map>
#include <set>

namespace novaclr::vm::typed::json_dom {

using Token = bcl::net10::json::TokenType;
struct Error {
    const char* type;
    const char16_t* parameter = nullptr;
};
[[noreturn]] inline void invalid() { throw Error{"System.InvalidOperationException"}; }
[[noreturn]] inline void malformed() { throw Error{"System.Text.Json.JsonException"}; }
[[noreturn]] inline void format() { throw Error{"System.FormatException"}; }

inline std::u16string utf16(std::string_view bytes) {
    if (bytes.empty()) return {};
    std::u16string units(bytes.size(), 0);
    bcl::net10::encoding::Decoder decoder(bcl::net10::encoding::Fallback::Strict);
    const auto result = decoder.convert(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(),
                                        units.data(), units.size(), true);
    if (!result.completed) invalid();
    units.resize(result.written);
    return units;
}

inline std::string utf8(std::u16string_view units) {
    if (units.empty()) return {};
    if (units.size() > 1048576) throw StorageError{7, "JSON document input limit"};
    std::string bytes(units.size() * 3, 0);
    bcl::net10::encoding::Encoder encoder(bcl::net10::encoding::Fallback::Strict);
    const auto result = encoder.convert(units.data(), units.size(), reinterpret_cast<uint8_t*>(bytes.data()),
                                        bytes.size(), true);
    if (!result.completed) throw Error{"System.ArgumentException"};
    bytes.resize(result.written);
    return bytes;
}

struct Settings {
    uint32_t depth = 0;
    bool trailing = false;
    bool duplicates = true;
    bool comments = false;

    uint32_t read(Op op) const {
        switch (op) {
        case Op::Depth: return depth;
        case Op::Duplicates: return duplicates;
        case Op::Trailing: return trailing;
        case Op::Comments: return comments;
        default: throw StorageError{3, "invalid JSON document option"};
        }
    }

    void set(Op op, uint32_t value) {
        if (op == Op::Depth && value > INT32_MAX) throw Error{"System.ArgumentOutOfRangeException", u"value"};
        if (op == Op::Comments && value > 1) throw Error{"System.ArgumentOutOfRangeException", u"value"};
        switch (op) {
        case Op::Depth: depth = value; break;
        case Op::Duplicates: duplicates = value != 0; break;
        case Op::Trailing: trailing = value != 0; break;
        case Op::Comments: comments = value != 0; break;
        default: throw StorageError{3, "invalid JSON document option"};
        }
    }
};

// For optional comment skipping and trailing commas, neutralize only the
// corresponding bytes. All offsets remain relative to the original payload,
// including whitespace, comments and escapes returned by GetRawText.
inline std::string normalize(std::string_view source, Settings cfg) {
    std::string output(source);
    if (!cfg.comments && !cfg.trailing) return output;
    bool quoted = false;
    size_t previous = std::string::npos;
    bool trailing = false;
    for (size_t i = 0; i < source.size(); ++i) {
        const auto c = source[i];
        if (quoted) {
            if (c == '\\') ++i;
            else if (c == '"') quoted = false;
            continue;
        }
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
        if (c == '/' && cfg.comments && i + 1 < source.size() && (source[i + 1] == '/' || source[i + 1] == '*')) {
            const bool block = source[i + 1] == '*';
            const auto end = block ? source.find("*/", i + 2) : source.find_first_of("\n\r", i + 2);
            if (block && end == std::string::npos) malformed();
            const auto next = end == std::string::npos ? source.size() : end + (block ? 2 : 0);
            output.replace(i, next - i, next - i, ' ');
            i = next - 1;
            continue;
        }
        if (c == '"') quoted = true;
        if ((c == '}' || c == ']') && trailing && cfg.trailing) output[previous] = ' ';
        trailing = c == ',' && previous != std::string::npos &&
            source[previous] != ',' && source[previous] != '[' && source[previous] != '{';
        previous = i;
    }
    return output;
}

struct Node {
    uint32_t document = 0;
    Token token = Token::None;
    size_t start = 0, end = 0, name_start = 0;
    std::string name, value;
    bool valid_name = true, valid_value = true;
    std::vector<uint32_t> children;

    void require(Token expected) const { if (token != expected) invalid(); }

    uint32_t kind() const {
        switch (token) {
        case Token::StartObject: return 1;
        case Token::StartArray: return 2;
        case Token::String: return 3;
        case Token::Number: return 4;
        case Token::True: return 5;
        case Token::False: return 6;
        case Token::Null: return 7;
        default: return 0;
        }
    }

    const std::string& key() const {
        if (!valid_name) invalid();
        return name;
    }

    const std::string& string() const {
        require(Token::String);
        if (!valid_value) invalid();
        return value;
    }
};

struct Cursor {
    uint32_t parent = 0;
    uint32_t offset = 0;
};

struct Document {
    std::string source;
    bool disposed = false;
};

class Pool {
    // A clone can safely share immutable source bytes and node storage. Its
    // handle, including handles returned by subsequent lookups, is independent
    // of the JsonDocument disposal flag.
    static constexpr uint32_t detached = 0x80000000u;
    std::vector<Document> documents_;
    std::vector<Node> nodes_{Node{}};
    std::vector<Cursor> cursors_{Cursor{}};
    std::vector<Settings> settings_{Settings{}};
    size_t remaining_ = 4u * 1024u * 1024u;

public:
    uint32_t parse(std::string source, uint32_t options_id, bool standalone) {
        const auto cfg = settings_.at(options_id);
        if (source.size() > remaining_ || documents_.size() >= 4096) throw StorageError{7, "JSON document limit"};
        remaining_ -= source.size();
        const auto input = normalize(source, cfg);
        bcl::net10::json::Utf8JsonReader reader(input, cfg.depth);
        const auto root = static_cast<uint32_t>(nodes_.size());
        const auto document = static_cast<uint32_t>(documents_.size());
        std::vector<uint32_t> parents;
        std::set<std::pair<uint32_t, std::string>> keys;
        std::string key;
        size_t name_start = 0;
        bool valid_name = true;
        using Read = bcl::net10::json::ReadResult;
        for (;;) {
            const auto next = reader.read();
            if (next == Read::Error) malformed();
            if (next == Read::End) break;
            const auto& token = reader.token();
            if (token.type == Token::PropertyName) {
                key.clear();
                valid_name = reader.get_string(key);
                if (!cfg.duplicates && (!valid_name || !keys.emplace(parents.back(), key).second)) malformed();
                name_start = token.start;
                continue;
            }
            if (token.type == Token::EndArray || token.type == Token::EndObject) {
                nodes_[parents.back()].end = reader.bytes_consumed();
                parents.pop_back();
                continue;
            }
            if (nodes_.size() >= 65536 || parents.size() >= 4096) throw StorageError{7, "JSON node limit"};
            const auto index = static_cast<uint32_t>(nodes_.size());
            if (!parents.empty()) nodes_[parents.back()].children.push_back(index);
            nodes_.emplace_back();
            auto& n = nodes_.back();
            n.document = document;
            n.token = token.type;
            n.start = token.start;
            n.end = reader.bytes_consumed();
            n.name_start = name_start;
            n.name = std::move(key);
            key.clear();
            n.valid_name = valid_name;
            valid_name = true;
            if (token.type == Token::String) n.valid_value = reader.get_string(n.value);
            if (token.type == Token::StartArray || token.type == Token::StartObject) parents.push_back(index);
        }
        documents_.push_back({std::move(source)});
        return standalone ? clone(root) : root;
    }

    Settings setting(uint32_t id) const { return settings_.at(id); }
    uint32_t snapshot(Settings cfg) {
        if (settings_.size() >= 65536) throw StorageError{7, "JSON document settings limit"};
        settings_.push_back(cfg);
        return static_cast<uint32_t>(settings_.size() - 1);
    }

    static uint32_t clone(uint32_t id) { return id | detached; }

    void dispose(uint32_t root) {
        if (!root) throw Error{"System.NullReferenceException"};
        documents_.at(nodes_.at(root).document).disposed = true;
    }

    const Node& get(uint32_t id) const {
        if (!id) invalid();
        const auto& node = nodes_.at(id & ~detached);
        if (!(id & detached) && documents_.at(node.document).disposed)
            throw Error{"System.ObjectDisposedException"};
        return node;
    }

    std::string_view raw(const Node& node, bool include_key = false) const {
        const auto start = include_key ? node.name_start : node.start;
        return std::string_view(documents_.at(node.document).source).substr(start, node.end - start);
    }

    uint32_t at(uint32_t id, uint32_t index) const {
        const auto& entries = get(id).children;
        if (index >= entries.size()) throw Error{"System.IndexOutOfRangeException"};
        return entries[index] | (id & detached);
    }

    uint32_t find(uint32_t id, std::string_view key) const {
        const auto& obj = get(id);
        obj.require(Token::StartObject);
        for (auto it = obj.children.rbegin(); it != obj.children.rend(); ++it)
            if (nodes_.at(*it).key() == key) return *it | (id & detached);
        return 0;
    }

    // Remove decimal point and redundant zeroes before comparing numbers.
    // Converting through binary floating point would conflate distinct large
    // integers or very small exponents.
    static std::pair<std::string, int64_t> number(std::string_view raw) {
        const bool negative = raw.front() == '-';
        size_t pos = negative ? 1 : 0;
        std::string digits;
        bool fraction = false;
        int64_t power = 0;
        for (; pos < raw.size() && raw[pos] != 'e' && raw[pos] != 'E'; ++pos) {
            if (raw[pos] == '.') fraction = true;
            else {
                digits += raw[pos];
                if (fraction) --power;
            }
        }
        const auto first = digits.find_first_not_of('0');
        if (first == std::string::npos) return {"0", 0};
        digits.erase(0, first);
        while (digits.back() == '0') {
            digits.pop_back();
            ++power;
        }
        if (negative) digits.insert(0, 1, '-');
        if (pos < raw.size()) {
            ++pos;
            const bool minus = raw[pos] == '-';
            if (minus || raw[pos] == '+') ++pos;
            int64_t exponent = 0;
            while (pos < raw.size()) {
                if (exponent > 1000000000) throw StorageError{7, "JSON exponent limit"};
                exponent = exponent * 10 + (raw[pos++] - '0');
            }
            power += minus ? -exponent : exponent;
        }
        return {std::move(digits), power};
    }

    bool equal(uint32_t left, uint32_t right) const {
        std::vector<std::pair<uint32_t, uint32_t>> work{{left, right}};
        while (!work.empty()) {
            const auto pair = work.back();
            work.pop_back();
            const auto& a = get(pair.first);
            const auto& b = get(pair.second);
            if (a.token != b.token || a.children.size() != b.children.size()) return false;
            switch (a.token) {
            case Token::Number: if (number(raw(a)) != number(raw(b))) return false; break;
            case Token::String: if (a.string() != b.string()) return false; break;
            case Token::StartArray:
                for (size_t i = 0; i < a.children.size(); ++i)
                    work.emplace_back(clone(a.children[i]), clone(b.children[i]));
                break;
            case Token::StartObject: {
                // Distinct keys can appear in any order. Repeated names must
                // pair their values in the order in which they occur.
                std::map<std::string_view, std::vector<uint32_t>> by_name;
                for (auto i = a.children.rbegin(); i != a.children.rend(); ++i)
                    by_name[nodes_.at(*i).key()].push_back(*i);
                for (const auto index : b.children) {
                    auto& matches = by_name[nodes_.at(index).key()];
                    if (matches.empty()) return false;
                    work.emplace_back(clone(matches.back()), clone(index));
                    matches.pop_back();
                }
                break;
            }
            default: break;
            }
        }
        return true;
    }

    uint32_t cursor(Cursor value) {
        if (cursors_.size() >= 131072) throw StorageError{7, "JSON enumeration limit"};
        cursors_.push_back(value);
        return static_cast<uint32_t>(cursors_.size() - 1);
    }
    Cursor state(uint32_t id) const { return cursors_.at(id); }
};

inline std::vector<uint8_t> binary(std::string_view text) {
    constexpr std::string_view alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::vector<uint8_t> bytes;
    uint32_t word = 0;
    uint32_t count = 0;
    uint32_t padding = 0;
    for (const char c : text) {
        if (c == '\t' || c == '\n' || c == '\r' || c == ' ') continue;
        word <<= 6;
        if (c == '=') {
            if (++padding > 2 || count % 4 < 2) format();
        } else {
            const auto digit = alphabet.find(c);
            if (padding || digit == std::string::npos) format();
            word |= static_cast<uint32_t>(digit);
        }
        if (++count % 4 == 0) {
            bytes.push_back(static_cast<uint8_t>(word >> 16));
            if (padding < 2) bytes.push_back(static_cast<uint8_t>(word >> 8));
            if (!padding) bytes.push_back(static_cast<uint8_t>(word));
            word = 0;
        }
    }
    if (count % 4) format();
    return bytes;
}

inline bool parse_integer(std::string_view raw, uint32_t tag, uint64_t& bits) {
    const auto* begin = raw.data();
    const auto* end = begin + raw.size();
    const auto width = 8u << ((tag - 4) / 2);
    if (tag & 1u) {
        uint64_t value = 0;
        const auto parsed = std::from_chars(begin, end, value);
        if (parsed.ec != std::errc{} || parsed.ptr != end || (width < 64 && value >= (uint64_t{1} << width)))
            return false;
        bits = value;
    } else {
        int64_t value = 0;
        const auto parsed = std::from_chars(begin, end, value);
        if (parsed.ec != std::errc{} || parsed.ptr != end) return false;
        if (width < 64) {
            const auto limit = int64_t{1} << (width - 1);
            if (value < -limit || value >= limit) return false;
        }
        bits = static_cast<uint64_t>(value);
    }
    return true;
}

}  // namespace novaclr::vm::typed::json_dom
#endif
