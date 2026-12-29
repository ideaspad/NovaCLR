#ifndef NOVACLR_VM_TYPED_JSON_STREAM_H
#define NOVACLR_VM_TYPED_JSON_STREAM_H

#include "vm/typed/json_stream_bind.h"
#include "vm/typed/json_document.h"

namespace novaclr::vm::typed::json_scan {

using json_dom::Error;
using json_dom::invalid;
using json_dom::malformed;
using Token = bcl::net10::json::TokenType;

struct Settings {
    uint32_t depth = 0;
    uint32_t comments = 0;
    bool trailing = false;
    bool multiple = false;

    uint32_t read(Op op) const {
        if (op == Op::DepthLimit) return depth;
        if (op == Op::Comments) return comments;
        if (op == Op::Trailing) return trailing;
        if (op == Op::Multiple) return multiple;
        throw StorageError{3, "invalid JSON reader option"};
    }

    void set(Op op, uint32_t arg) {
        if ((op == Op::DepthLimit && arg > INT32_MAX) || (op == Op::Comments && arg > 2))
            throw Error{"System.ArgumentOutOfRangeException", u"value"};
        if (op == Op::DepthLimit) depth = arg;
        else if (op == Op::Comments) comments = arg;
        else if (op == Op::Trailing) trailing = arg != 0;
        else if (op == Op::Multiple) multiple = arg != 0;
        else throw StorageError{3, "invalid JSON reader option"};
    }
};

struct Lexeme {
    uint32_t kind = 0;
    uint32_t depth = 0;
    uint32_t stack_depth = 0;
    uint32_t start = 0;
    uint32_t consumed = 0;
    uint32_t offset = 0;
    uint32_t length = 0;
    bool escaped = false;
    // A span-backed token occupies one contiguous buffer. Preserve the CLI
    // field independently of the escape bit when exposing a reader snapshot.
    bool has_value_sequence = false;
    bool valid = true;
    std::string decoded;

    bool opens() const { return kind == 1 || kind == 3; }
    bool closes() const { return kind == 2 || kind == 4; }
    void require(uint32_t expected) const { if (kind != expected) invalid(); }
    const std::string& text() const {
        if (!valid || (kind != 5 && kind != 7)) invalid();
        return decoded;
    }
};

inline uint32_t kind(Token type) {
    switch (type) {
    case Token::StartObject: return 1;
    case Token::EndObject: return 2;
    case Token::StartArray: return 3;
    case Token::EndArray: return 4;
    case Token::PropertyName: return 5;
    case Token::String: return 7;
    case Token::Number: return 8;
    case Token::True: return 9;
    case Token::False: return 10;
    case Token::Null: return 11;
    default: throw StorageError{3, "invalid JSON token"};
    }
}

// Tokens store offsets, never views into movable backing storage. The state of
// a partial block includes only its committed prefix. Unconsumed bytes have to
// be presented again by the caller, just as with a ref-struct reader.
struct Block {
    std::string input;
    uint32_t storage = 0, start = 0, prefix = 0;
    bool final = false;
    bool error = false;
    bool incomplete = false;
    bool multi_segment = false;
    bool missing_root = false;
    std::vector<Lexeme> tokens{Lexeme{}};

    void tokenize(Settings& cfg, size_t& budget) {
        std::string data = input;
        std::vector<Lexeme> comments;
        if (cfg.comments) {
            bool quoted = false;
            for (size_t i = 0; i < data.size(); ++i) {
                if (quoted && data[i] == '\\') { ++i; continue; }
                if (data[i] == '"') { quoted = !quoted; continue; }
                if (quoted || data[i] != '/' || i + 1 >= data.size() || (data[i + 1] != '/' && data[i + 1] != '*'))
                    continue;
                const bool block = data[i + 1] == '*';
                const auto end = block ? data.find("*/", i + 2) : data.find_first_of("\r\n", i + 2);
                if (end == std::string::npos && (block || !final)) {
                    error = final;
                    incomplete = !final;
                    data.resize(i);
                    break;
                }
                const auto limit = end == std::string::npos ? data.size() : end;
                auto after = limit + (block ? 2 : 0);
                if (!block && after < data.size()) {
                    if (data[after] == '\r' && after + 1 < data.size() && data[after + 1] == '\n') ++after;
                    ++after;
                }
                if (cfg.comments == 2) {
                    if (!budget) throw StorageError{7, "JSON token limit"};
                    --budget;
                    Lexeme comment;
                    comment.kind = 6;
                    comment.start = static_cast<uint32_t>(i);
                    comment.offset = comment.start + 2;
                    comment.length = static_cast<uint32_t>(limit - (i + 2));
                    comment.consumed = static_cast<uint32_t>(after);
                    comments.push_back(comment);
                }
                data.replace(i, after - i, after - i, ' ');
                i = after - 1;
            }
        }
        if (cfg.trailing) data = json_dom::normalize(data, {cfg.depth, true, true, false});
        uint32_t depth = 0;
        size_t comment_index = 0;
        const auto emit_comments = [&](size_t until) {
            while (comment_index < comments.size() && comments[comment_index].start < until) {
                auto& comment = comments[comment_index++];
                comment.depth = depth;
                comment.stack_depth = depth;
                tokens.push_back(comment);
            }
        };
        size_t position = 0;
        bool seen = false;
        const std::string_view view(data);
        for (;;) {
            // CurrentState exposes the reader's effective options even before
            // the first Read, including for an empty or partial input block.
            bcl::net10::json::Utf8JsonReader scan(view.substr(position), cfg.depth);
            cfg.depth = scan.max_depth();
            const auto first = view.find_first_not_of(" \t\r\n", position);
            if (first == std::string_view::npos) {
                emit_comments(data.size());
                if (!seen && final && !cfg.multiple && comments.empty()) missing_root = true;
                break;
            }
            if (seen && !cfg.multiple) {
                emit_comments(first);
                error = true;
                break;
            }
            for (;;) {
                if (scan.read() != bcl::net10::json::ReadResult::Token) {
                    const auto offset = position + scan.error().offset;
                    emit_comments(offset);
                    // The final-buffer parser reports a comma at EOF at the
                    // comma itself. In a partial block it is uncommitted if
                    // a complete array item or property value precedes it.
                    bool separator = false;
                    if (!final && depth && offset + 1 == data.size() && data[offset] == ',') {
                        auto prior = tokens.rbegin();
                        while (prior != tokens.rend() && prior->kind == 6) ++prior;
                        separator = prior != tokens.rend() && (prior->closes() || prior->kind >= 7) &&
                                    view.find_first_not_of(" \t\r\n", prior->consumed) == offset;
                    }
                    if (!final && (offset >= data.size() || separator)) incomplete = true;
                    else error = true;
                    return;
                }
                const auto& tok = scan.token();
                const auto end = position + scan.bytes_consumed();
                emit_comments(position + tok.start);
                if (!final && end == data.size() && tok.type == Token::Number) {
                    incomplete = true;
                    return;
                }
                if (!budget) throw StorageError{7, "JSON token limit"};
                --budget;
                Lexeme next;
                next.kind = kind(tok.type);
                next.start = static_cast<uint32_t>(position + tok.start);
                next.depth = static_cast<uint32_t>(tok.depth);
                next.consumed = static_cast<uint32_t>(end);
                next.offset = next.start + (next.kind == 5 || next.kind == 7 ? 1u : 0u);
                next.length = static_cast<uint32_t>(tok.value.size());
                next.escaped = tok.escaped;
                if (next.kind == 5 || next.kind == 7) next.valid = scan.get_string(next.decoded);
                depth = next.depth + (next.opens() ? 1u : 0u);
                next.stack_depth = depth;
                tokens.push_back(std::move(next));
                if (!depth) {
                    seen = true;
                    position = end;
                    break;
                }
            }
        }
    }
};

struct Cursor {
    uint32_t settings = 0;
    uint32_t block = 0;
    uint32_t index = 0;
    uint32_t consumed = 0;
    uint32_t start = 0;
    // The current storage is a single span. A resume prefix from a prior
    // reader does not count as an earlier segment in this reader's input.
    uint64_t consumed_before_segment = 0;
    // A continuation keeps the escape bit but never the previous span.
    // Read resets both fields even when the token kind stays unchanged.
    bool value_available = false;
    bool value_escaped = false;
    bool container = false;
    bool before_comment = false;
    uint64_t line = 0;
    uint64_t byte_position = 0;
};

class Pool {
    std::vector<Settings> settings_{Settings{}};
    std::vector<Block> blocks_{Block{}};
    std::vector<Cursor> cursors_{Cursor{}};
    size_t bytes_left_ = 4u * 1024u * 1024u;
    size_t tokens_left_ = 131072;

public:
    Settings settings(uint32_t id) const { return settings_.at(id); }
    uint32_t snapshot(Settings value) {
        if (settings_.size() >= 65536) throw StorageError{7, "JSON reader options limit"};
        settings_.push_back(value);
        return static_cast<uint32_t>(settings_.size() - 1);
    }
    Cursor state(uint32_t id) const { return cursors_.at(id); }
    // A linked segment detaches its value once before the first mutation.
    // Nested calls share that cursor. Earlier copies keep the old index.
    Cursor& detached(uint32_t id) {
        if (!id || id + 1 != cursors_.size()) throw StorageError{3, "invalid detached JSON reader"};
        return cursors_.back();
    }
    const Block& block(Cursor cursor) const { return blocks_.at(cursor.block); }
    const Lexeme& current(Cursor cursor) const { return block(cursor).tokens.at(cursor.index); }
    uint32_t save(Cursor cursor) {
        if (cursors_.size() >= 262144) throw StorageError{7, "JSON reader state limit"};
        cursors_.push_back(cursor);
        return static_cast<uint32_t>(cursors_.size() - 1);
    }

    uint32_t begin(Cursor prior, uint32_t buffer, uint32_t offset, std::string input, bool final,
                   bool multi_segment = false) {
        const auto& prev = block(prior);
        const auto prefix = prev.prefix + prior.consumed;
        if (blocks_.size() >= 4096 || input.size() + prefix > bytes_left_) throw StorageError{7, "JSON reader input limit"};
        bytes_left_ -= input.size() + prefix;
        Block next;
        next.input = prev.input.substr(0, prefix);
        next.input += input;
        next.prefix = prefix;
        next.storage = buffer;
        next.start = offset;
        next.final = final;
        next.multi_segment = multi_segment;
        auto effective = settings(prior.settings);
        next.tokenize(effective, tokens_left_);
        if (effective.depth != settings(prior.settings).depth) prior.settings = snapshot(effective);
        Cursor cursor{prior.settings, static_cast<uint32_t>(blocks_.size())};
        cursor.value_escaped = prior.value_escaped;
        cursor.container = prior.container;
        cursor.before_comment = prior.before_comment;
        cursor.line = prior.line;
        cursor.byte_position = prior.byte_position;
        while (cursor.index + 1 < next.tokens.size() && next.tokens[cursor.index + 1].consumed <= prefix) ++cursor.index;
        blocks_.push_back(std::move(next));
        return save(cursor);
    }

    // Legacy callers request a complete Read. The linked Read method
    // checks a missing root itself after the segment reports exhaustion.
    bool read(Cursor& cursor) const {
        cursor.value_available = false;
        cursor.value_escaped = false;
        const bool read_token = consume(cursor);
        if (!read_token && block(cursor).missing_root) malformed();
        return read_token;
    }

    // Use the same indexed token storage for the marked leaf services and
    // the legacy reader. A linked consumer leaves a partial separator for
    // ConsumeNextTokenOrRollback's managed field stores to restore.
    bool consume(Cursor& cursor, bool linked = false) const {
        const auto& src = block(cursor);
        if (cursor.index + 1 >= src.tokens.size()) {
            if (!src.incomplete && !src.error) cursor.consumed = static_cast<uint32_t>(src.input.size()) - src.prefix;
            else {
                // Whitespace belongs to the completed prefix. Preserve the
                // comma and any incomplete token for the caller's next span.
                const auto start = src.prefix + cursor.consumed;
                const auto offset = src.input.find_first_not_of(" \t\r\n", start);
                const auto position = offset == std::string::npos ? src.input.size() : offset;
                cursor.consumed = static_cast<uint32_t>(position) - src.prefix;
                if (position < src.input.size()) {
                    const auto next = src.input[position] == ',' ?
                        src.input.find_first_not_of(" \t\r\n", position + 1) : position;
                    cursor.start = static_cast<uint32_t>(next == std::string::npos ? position : next) - src.prefix;
                    if (linked && src.incomplete && src.input[position] == ',') {
                        const auto after = next == std::string::npos ? src.input.size() : next;
                        cursor.consumed = static_cast<uint32_t>(after) - src.prefix;
                    }
                }
            }
            if (src.error) malformed();
            return false;
        }
        const auto& next = src.tokens[cursor.index + 1];
        if (next.start < src.prefix) throw StorageError{5, "JSON token split before committed prefix"};
        if (src.prefix + cursor.consumed > next.start)
            throw StorageError{3, "invalid JSON token offset"};
        ++cursor.index;
        if (!linked || next.start != src.prefix + cursor.consumed) cursor.start = next.start - src.prefix;
        cursor.byte_position += next.consumed - (src.prefix + cursor.consumed);
        cursor.consumed = next.consumed - src.prefix;
        if (!next.depth && !next.closes() && next.kind != 6) cursor.container = next.opens();
        cursor.value_available = true;
        cursor.value_escaped = next.escaped;
        return true;
    }

    bool skip(Cursor& cursor) const {
        // TrySkip rolls back only when the input ends mid-value. Malformed
        // input leaves the cursor at the last read, as a byref call would.
        const auto before = cursor;
        const auto advance = [&] {
            if (read(cursor)) return true;
            cursor = before;
            return false;
        };
        if (current(cursor).kind == 5 && !advance()) return false;
        if (current(cursor).opens()) {
            const auto depth = current(cursor).depth;
            do {
                if (!advance()) return false;
            } while (!current(cursor).closes() || current(cursor).depth != depth);
        }
        return true;
    }

    uint32_t parse(Cursor& cursor, json_dom::Pool& dom, bool standalone, bool attempt = false) const {
        const auto cfg = settings(cursor.settings);
        if (cfg.comments == 2) throw Error{"System.ArgumentException", u"reader"};
        if (!current(cursor).kind || current(cursor).kind == 5) {
            if (!read(cursor)) {
                if (attempt) return 0;
                malformed();
            }
        }
        const auto& token = current(cursor);
        if (token.closes() || token.kind == 6) malformed();
        if (!skip(cursor)) {
            if (attempt) return 0;
            malformed();
        }
        auto source = block(cursor).input.substr(token.start, current(cursor).consumed - token.start);
        const auto config = dom.snapshot({cfg.depth, cfg.trailing, true, cfg.comments != 0});
        return dom.parse(std::move(source), config, standalone);
    }
};

}  // namespace novaclr::vm::typed::json_scan
#endif
