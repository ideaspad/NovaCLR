#ifndef NOVACLR_VM_TYPED_JSON_WRITER_H
#define NOVACLR_VM_TYPED_JSON_WRITER_H

#include "bcl/net10/encoding/utf8.h"
#include "vm/typed/json_bind.h"

#include <cmath>
#include <cstring>

namespace novaclr::vm::typed::json_write {

using io_record::BadArgument;

inline std::u16string decode(const std::vector<uint8_t>& data) {
    std::u16string result(data.size(), 0);
    bcl::net10::encoding::Decoder decoder;
    const auto status = decoder.convert(data.data(), data.size(), result.data(), result.size(), true);
    if (!status.completed) throw StorageError{3, "JSON UTF-8 decoding failed"};
    result.resize(status.written);
    return result;
}

inline std::string escape(std::u16string_view input, bool strict) {
    if (input.size() > 1048576) throw StorageError{7, "JSON text limit"};
    constexpr auto hex = "0123456789ABCDEF";
    std::string output;
    output.reserve(input.size());
    for (size_t i = 0; i < input.size(); ++i) {
        auto c = input[i];
        switch (c) {
        case '\n': output += "\\n"; continue;
        case '\r': output += "\\r"; continue;
        case '\t': output += "\\t"; continue;
        case '\b': output += "\\b"; continue;
        case '\f': output += "\\f"; continue;
        case '\\': output += "\\\\"; continue;
        default: break;
        }
        if (c >= 32 && c < 127 && c != '"' && c != '\'' && c != '&' &&
            c != '<' && c != '>' && c != '+' && c != 96) {
            output += static_cast<char>(c);
            continue;
        }
        if (c >= 0xd800 && c <= 0xdbff &&
            (i + 1 == input.size() || input[i + 1] < 0xdc00 || input[i + 1] > 0xdfff)) {
            if (strict) throw BadArgument{"System.ArgumentException", {}};
            c = 0xfffd;
        }
        if (c >= 0xdc00 && c <= 0xdfff && (!i || input[i - 1] < 0xd800 || input[i - 1] > 0xdbff)) {
            if (strict) throw BadArgument{"System.ArgumentException", {}};
            c = 0xfffd;
        }
        output += "\\u";
        output += hex[c >> 12];
        output += hex[(c >> 8) & 15];
        output += hex[(c >> 4) & 15];
        output += hex[c & 15];
    }
    return output;
}

inline std::string comment_text(std::u16string_view input) {
    if (input.size() > 1048576) throw StorageError{7, "JSON comment limit"};
    if (input.find(u"*/") != std::u16string_view::npos) throw BadArgument{"System.ArgumentException", {}};
    bcl::net10::encoding::Encoder encoder;
    std::string result(3 * input.size() + 4, 0);
    const auto status = encoder.convert(input.data(), input.size(), reinterpret_cast<uint8_t*>(result.data() + 2),
                                        input.size() * 3, true);
    if (!status.completed) throw StorageError{3, "JSON UTF-8 encoding failed"};
    result[0] = '/';
    result[1] = '*';
    result.resize(status.written + 2);
    return result + "*/";
}

inline std::string base64(const std::vector<uint8_t>& input) {
    constexpr auto alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string output;
    for (size_t i = 0; i < input.size(); i += 3) {
        const auto count = input.size() - i;
        const auto word = (input[i] << 16) | (count > 1 ? input[i + 1] << 8 : 0) | (count > 2 ? input[i + 2] : 0);
        output += alphabet[word >> 18];
        output += alphabet[(word >> 12) & 63];
        output += count > 1 ? alphabet[(word >> 6) & 63] : '=';
        output += count > 2 ? alphabet[word & 63] : '=';
    }
    return output;
}

inline std::string ascii(std::u16string_view input) {
    std::string output;
    output.reserve(input.size());
    for (const auto c : input) {
        if (c > 127) throw StorageError{5, "non-ASCII JSON scalar format"};
        output += static_cast<char>(c);
    }
    return output;
}

inline std::string date_text(std::u16string_view raw) {
    auto value = ascii(raw);
    if (value.size() >= 27 && value[19] == '.') {
        size_t pos = 27;
        while (pos > 20 && value[pos - 1] == '0') --pos;
        if (pos == 20) --pos;
        value.erase(pos, 27 - pos);
    }
    return value;
}

struct Settings {
    bool indent = false;
    bool skip = false;
    uint32_t width = 2;
    uint32_t character = ' ';
    uint32_t maximum = 0;
#ifdef _WIN32
    bool crlf = true;
#else
    bool crlf = false;
#endif

    uint32_t read(Op op, StringPool& strings) const {
        switch (op) {
        case Op::Indent: return indent;
        case Op::Skip: return skip;
        case Op::Width: return width;
        case Op::Character: return character;
        case Op::Maximum: return maximum;
        case Op::NewLine: return strings.create(crlf ? u"\r\n" : u"\n");
        default: throw StorageError{3, "unknown JSON option"};
        }
    }

    void set(Op op, uint32_t arg, StringPool& strings) {
        switch (op) {
        case Op::Indent: indent = arg != 0; return;
        case Op::Skip: skip = arg != 0; return;
        case Op::Width: if (arg <= 127) { width = arg; return; } break;
        case Op::Character: if (arg == ' ' || arg == '\t') { character = arg; return; } break;
        case Op::Maximum: if (arg <= INT32_MAX) { maximum = arg; return; } break;
        case Op::NewLine:
            if (!arg) throw BadArgument{"System.ArgumentNullException", u"value"};
            if (strings.text(arg) == u"\r\n") { crlf = true; return; }
            if (strings.text(arg) == u"\n") { crlf = false; return; }
            break;
        default: throw StorageError{3, "unknown JSON option"};
        }
        throw BadArgument{"System.ArgumentOutOfRangeException", u"value"};
    }
};

struct Level {
    bool object = false;
    bool any = false;
    bool property = false;
    bool comment = false;
};

struct Writer {
    uint32_t stream = 0;
    uint32_t config = 0;
    uint64_t committed = 0;
    std::string pending;
    enum class Fragment { None, Characters, Bytes, Base64 };
    Fragment fragment = Fragment::None;
    char16_t surrogate = 0;
    std::vector<uint8_t> carry;
    std::vector<Level> levels{Level{}}; // An implicit outer level holds the single top-level value.

    // Keep only the unfinished code point or base64 group between calls.
    // The rest is visible to BytesPending and can be flushed immediately.
    void segment(const Settings& cfg, Fragment kind, std::u16string_view chars, std::vector<uint8_t> bytes,
                 bool last, size_t& budget) {
        if (fragment != Fragment::None && fragment != kind) throw BadArgument{"System.InvalidOperationException", {}};
        if (chars.size() > 1048576 || bytes.size() > 1048576) throw StorageError{7, "JSON segment limit"};
        std::string part;
        std::vector<uint8_t> next;
        char16_t high = 0;
        if (kind == Fragment::Characters) {
            std::u16string units;
            if (surrogate) units += surrogate;
            units.append(chars);
            if (!last && !units.empty() && units.back() >= 0xd800 && units.back() <= 0xdbff) {
                high = units.back();
                units.pop_back();
            }
            part = escape(units, false);
        } else {
            bytes.insert(bytes.begin(), carry.begin(), carry.end());
            size_t length = bytes.size();
            if (!last && kind == Fragment::Base64) length -= length % 3;
            else if (!last && length) {
                size_t i = length - 1;
                while (i && length - i < 4 && (bytes[i] & 0xc0u) == 0x80u) --i;
                const auto c = bytes[i];
                const auto count = c >= 0xc2 && c <= 0xdf ? 2u : c >= 0xe0 && c <= 0xef ? 3u :
                                   c >= 0xf0 && c <= 0xf4 ? 4u : 1u;
                if (length - i < count) length = i;
            }
            next.assign(bytes.begin() + length, bytes.end());
            bytes.resize(length);
            part = kind == Fragment::Base64 ? base64(bytes) : escape(decode(bytes), false);
        }
        if (last) part += '"';
        if (fragment == Fragment::None) append(Op::String, cfg, false, {}, '"' + part, budget);
        else {
            if (part.size() > budget) throw StorageError{7, "JSON segment output limit"};
            budget -= part.size();
            pending += part;
        }
        fragment = last ? Fragment::None : kind;
        surrogate = high;
        carry = std::move(next);
    }

    uint32_t depth() const { return static_cast<uint32_t>(levels.size() - 1); }

    void append(Op op, const Settings& cfg, bool named, std::string key, std::string value, size_t& budget) {
        if (!stream) throw BadArgument{"System.NullReferenceException", {}};
        if (fragment != Fragment::None) throw BadArgument{"System.InvalidOperationException", {}};
        auto& level = levels.back();
        const bool start = op == Op::Object || op == Op::Array;
        const bool end = op == Op::EndObject || op == Op::EndArray;
        const bool comment = op == Op::Comment;
        bool invalid = false;
        if (end) invalid = !depth() || (level.object != (op == Op::EndObject)) || level.property;
        else if (!comment) {
            if (named) invalid = !level.object || level.property;
            else invalid = (level.object && !level.property) || (!depth() && level.any);
        }
        if ((invalid && !cfg.skip) || (start && depth() >= cfg.maximum))
            throw BadArgument{"System.InvalidOperationException", {}};
        if (start && depth() >= 4096) throw StorageError{7, "JSON nesting limit"};
        if (end && !depth()) throw StorageError{5, "unbalanced JSON with validation disabled"};

        std::string token;
        if (!end && !comment && !level.property && level.any) token += ',';
        const bool line = end ? level.any || level.comment : (comment || !level.property) && (depth() || level.any || level.comment);
        if (cfg.indent && line && op != Op::Raw) {
            token += cfg.crlf ? "\r\n" : "\n";
            token.append((depth() - static_cast<uint32_t>(end)) * cfg.width, static_cast<char>(cfg.character));
        }
        if (named) {
            token += '"';
            token += key;
            token += cfg.indent ? "\": " : "\":";
        }
        if (start || end) token += start ? (op == Op::Object ? '{' : '[') : (op == Op::EndObject ? '}' : ']');
        else token += value;
        if (token.size() > budget) throw StorageError{7, "JSON output limit"};
        budget -= token.size();
        pending += token;
        if (comment) level.comment = true;
        else if (end) levels.pop_back();
        else {
            level.property = op == Op::Name;
            if (!level.property) level.any = true;
            if (start) levels.push_back({op == Op::Object});
        }
    }
};

// All handles are invocation-local. Options are immutable snapshots, including
// the one captured by a writer, so changing a copied struct cannot alias it.
struct Pool {
    std::vector<Settings> configurations{Settings{}};
    std::vector<Writer> writers;
    size_t budget = 4u * 1024u * 1024u;

    uint32_t snapshot(const Settings& cfg) {
        if (configurations.size() >= 65536) throw StorageError{7, "JSON options limit"};
        configurations.push_back(cfg);
        return static_cast<uint32_t>(configurations.size() - 1);
    }

    uint32_t create(uint32_t stream, uint32_t config) {
        if (writers.size() >= 4096) throw StorageError{7, "JSON writers limit"};
        auto cfg = configurations.at(config);
        if (!cfg.maximum) {
            cfg.maximum = 1000;
            config = snapshot(cfg);
        }
        writers.emplace_back();
        writers.back().stream = stream;
        writers.back().config = config;
        return static_cast<uint32_t>(writers.size());
    }

    Writer& get(uint32_t id) {
        if (!id) throw BadArgument{"System.NullReferenceException", {}};
        return writers.at(id - 1);
    }

    void flush(uint32_t id, Bytes& bytes, io_record::MemoryStreams& streams, bool dispose) {
        auto& w = get(id);
        if (!w.stream) {
            if (dispose) return;
            throw BadArgument{"System.ObjectDisposedException", {}};
        }
        const auto size = static_cast<uint32_t>(w.pending.size());
        if (size) {
            const auto buffer = bytes.create(static_cast<int32_t>(size));
            for (uint32_t i = 0; i < size; ++i) bytes.write(buffer, i, static_cast<uint8_t>(w.pending[i]));
            streams.invoke(bytes, w.stream, io_record::StreamOp::Write, buffer, 0, size);
            w.committed += size;
            w.pending.clear();
        }
        streams.invoke(bytes, w.stream, io_record::StreamOp::Flush, 0, 0, 0);
        if (dispose) {
            const auto config = w.config;
            w = Writer{};
            w.config = config;
        }
    }
};

}  // namespace novaclr::vm::typed::json_write
#endif
