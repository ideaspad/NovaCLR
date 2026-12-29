#ifndef NOVACLR_VM_TYPED_IO_FIELD_PARSER_H
#define NOVACLR_VM_TYPED_IO_FIELD_PARSER_H

#include "vm/typed/io_record.h"
#include "vm/typed/numbers.h"
#include "vm/typed/rune.h"
#include "vm/typed/storage.h"

namespace novaclr::vm::typed::io_record {

// Handles refer to the current execution's StringPool, Readers and MemoryStreams.
// Widths are Int32[] heap references, including arrays mutated after assignment.
class FieldParsers {
    using View = std::u16string_view;
    using Op = FieldOp;
    struct State {
        uint32_t source = 0, input = 0, comments = 0, delimiters = 0, widths = 0, error = 0;
        uint64_t line = 1, error_number = UINT64_MAX;
        size_t position = 0;
        bool stream = false, leave_open = false, closed = false;
        bool fixed = false, quoted = true, trim = true;
    };
    std::vector<State> records_;
    size_t comparisons_ = 16 * 1024 * 1024;

    static bool space(char16_t ch) {
        return (ch >= 9 && ch <= 13) || ch == ' ' || ch == 0x85 || ch == 0xa0 || ch == 0x1680 ||
               (ch >= 0x2000 && ch <= 0x200a) || ch == 0x2028 || ch == 0x2029 || ch == 0x202f ||
               ch == 0x205f || ch == 0x3000;
    }
    static View strip(View value) {
        while (!value.empty() && space(value.front())) value.remove_prefix(1);
        while (!value.empty() && space(value.back())) value.remove_suffix(1);
        return value;
    }
    static void validate_tokens(StringPool& strings, uint32_t array, bool comments, bool quoted) {
        if (!array) return;
        const auto& items = strings.array(array);
        if (items.size() > 1024) throw StorageError{7, "field token count limit"};
        for (const auto id : items) {
            const auto value = id ? View(strings.text(id)) : View{};
            if (comments) {
                if (std::any_of(value.begin(), value.end(), space))
                    throw BadArgument{"System.ArgumentException", u"CommentTokens"};
            } else if (value.empty() || value.find_first_of(u"\r\n") != View::npos ||
                       (quoted && value.find('"') != View::npos)) {
                throw BadArgument{"System.ArgumentException", u"Delimiters"};
            }
        }
    }
    static int32_t validate_widths(const Storage& storage, uint32_t array) {
        const auto count = array ? storage.length(array) : 0;
        if (count > 1024) throw StorageError{7, "field width count limit"};
        for (int32_t i = 0; i + 1 < count; ++i)
            if (storage.element(array, i) < 1) throw BadArgument{"System.ArgumentException", u"FieldWidths"};
        return count;
    }
    size_t match(View value, uint32_t tokens, StringPool& strings) {
        if (!tokens) return 0;
        for (const auto id : strings.array(tokens)) {
            if (!id) continue;
            const auto& token = strings.text(id);
            const auto cost = 1 + std::min(value.size(), token.size());
            if (cost > comparisons_) throw StorageError{7, "field comparison limit"};
            comparisons_ -= cost;
            if (!token.empty() && value.substr(0, token.size()) == token) return token.size();
        }
        return 0;
    }
    static bool newline(char16_t c) { return c == '\r' || c == '\n'; }
    static View read_line(State& state, View input) {
        const auto start = state.position;
        while (state.position < input.size() && !newline(input[state.position])) ++state.position;
        const auto line = input.substr(start, state.position - start);
        if (state.position < input.size() && input[state.position++] == '\r' &&
            state.position < input.size() && input[state.position] == '\n') ++state.position;
        ++state.line;
        return line;
    }
    bool next(State& state, View input, StringPool& strings) {
        while (state.position < input.size()) {
            auto after = state;
            const auto line = read_line(after, input);
            const auto value = strip(line);
            if (!value.empty() && !match(value, state.comments, strings)) return true;
            state = after;
        }
        return false;
    }
    [[noreturn]] static void malformed(State& state, uint64_t line_number, View line, StringPool& strings) {
        state.error = strings.create(line);
        state.error_number = line_number;
        throw BadArgument{"Microsoft.VisualBasic.FileIO.MalformedLineException", {}};
    }
    static uint32_t fixed_fields(State& state, View input, StringPool& strings,
                                 const Storage& storage, int32_t count) {
        const auto line_number = state.line;
        const auto line = read_line(state, input);
        auto starts = strings.element_starts(strings.create(line));
        starts.push_back(static_cast<int32_t>(line.size()));
        size_t offset = 0;
        const auto output = strings.new_array(count);
        for (int32_t i = 0; i < count; ++i) {
            const auto width = storage.element(state.widths, i);
            const size_t end = width <= 0 ? starts.size() - 1 : offset + static_cast<size_t>(width);
            if (end >= starts.size()) malformed(state, line_number, line, strings);
            const auto field = line.substr(starts[offset], starts[end] - starts[offset]);
            strings.set_element(output, i, strings.create(state.trim ? strip(field) : field));
            offset = end;
        }
        return output;
    }
    uint32_t delimited_fields(State& state, View input, StringPool& strings) {
        std::vector<uint32_t> fields;
        const auto start = state.position;
        const auto line_number = state.line;
        auto& pos = state.position;
        const auto fail = [&]() {
            const auto end = input.find_first_of(u"\r\n", pos);
            read_line(state, input);
            malformed(state, line_number, input.substr(start, end - start), strings);
        };
        for (;;) {
            const auto first = pos;
            size_t delim = 0;
            if (state.quoted) {
                while (pos < input.size() && !newline(input[pos]) && space(input[pos]) &&
                       !match(input.substr(pos), state.delimiters, strings)) ++pos;
            }
            if (state.quoted && pos < input.size() && input[pos] == '"') {
                ++pos;
                std::u16string field;
                for (;;) {
                    if (pos == input.size()) fail();
                    const auto ch = input[pos++];
                    if (ch == '"') {
                        if (pos >= input.size() || input[pos] != '"') break;
                        ++pos;
                    } else if (ch == '\r' || (ch == '\n' && input[pos - 2] != '\r')) ++state.line;
                    field.push_back(ch);
                }
                while (pos < input.size() && !newline(input[pos])) {
                    delim = match(input.substr(pos), state.delimiters, strings);
                    if (delim) break;
                    if (!space(input[pos])) fail();
                    ++pos;
                }
                fields.push_back(strings.create(state.trim ? strip(field) : View(field)));
            } else {
                pos = first;
                while (pos < input.size() && !newline(input[pos])) {
                    delim = match(input.substr(pos), state.delimiters, strings);
                    if (delim) break;
                    ++pos;
                }
                const auto field = input.substr(first, pos - first);
                fields.push_back(strings.create(state.trim ? strip(field) : field));
            }
            if (!delim) break;
            pos += delim;
        }
        read_line(state, input);
        const auto output = strings.new_array(static_cast<int32_t>(fields.size()));
        for (size_t i = 0; i < fields.size(); ++i)
            strings.set_element(output, static_cast<int32_t>(i), fields[i]);
        return output;
    }
    Number open(const Call& call, const std::array<uint32_t, 4>& args, StringPool& strings,
                Readers& readers, Chars& chars, MemoryStreams& streams, Bytes& bytes) {
        if (records_.size() >= 1024) throw StorageError{7, "field parser count limit"};
        const auto& params = call.signature.parameters;
        State state;
        state.source = args[0];
        state.stream = params.at(0) == stream_type;
        if (!state.source) throw BadArgument{"System.ArgumentNullException", u"stream"};
        state.leave_open = args[3] != 0;
        if (state.stream) {
            auto encoding = params.size() >= 2 ? args[1] : shared_utf8_encoding();
            if (!encoding) throw BadArgument{"System.ArgumentNullException", u"defaultEncoding"};
            if (!streams.invoke(bytes, state.source, StreamOp::CanRead, 0, 0, 0))
                throw BadArgument{"System.ArgumentException", u"stream"};
            std::vector<uint8_t> data;
            for (;;) {
                const auto ch = streams.invoke(bytes, state.source, StreamOp::ReadByte, 0, 0, 0);
                if (ch == UINT32_MAX) break;
                if (data.size() >= 16384) throw StorageError{7, "field parser byte limit"};
                data.push_back(static_cast<uint8_t>(ch));
            }
            stream_detect(encoding, params.size() < 3 || args[2] != 0, data);
            state.input = strings.create(decode_io_text(encoding, data, true));
        } else {
            if (state.source > 4096) throw StorageError{5, "field parser requires an in-memory text reader"};
            state.input = readers.invoke(state.source, End, strings, chars, 0, 0, 0);
        }
        // The emulated reader only handles text fitting a single initial BCL buffer.
        if (strings.text(state.input).size() > 4096) throw StorageError{7, "field parser character limit"};
        state.comments = strings.new_array(0);
        state.error = strings.create(u"");
        records_.push_back(state);
        return {Kind::IoRecord, static_cast<uint32_t>(records_.size())};
    }

public:
    void append_roots(std::vector<gc::Ref>& roots) const {
        for (const auto& record : records_) if (record.widths) roots.push_back(record.widths);
    }
    Number invoke(const Call& call, uint32_t receiver, const std::array<uint32_t, 4>& args,
                  StringPool& strings, Storage& storage, Readers& readers, Chars& chars,
                  MemoryStreams& streams, Bytes& bytes) {
        const auto op = static_cast<Op>(call.id);
        if (op == Op::New) return open(call, args, strings, readers, chars, streams, bytes);
        if (!receiver || receiver > records_.size()) throw StorageError{3, "invalid field parser"};
        auto& state = records_[receiver - 1];
        const auto a = args[0];
        const auto input = View(strings.text(state.input));
        const auto output = [&](uint64_t bits) { return Number{call.signature.result.kind, bits}; };
        switch (op) {
        case Op::Close:
            if (!state.closed && !state.leave_open) {
                if (state.stream) streams.invoke(bytes, state.source, StreamOp::Close, 0, 0, 0);
                else readers.invoke(state.source, Close, strings, chars, 0, 0, 0);
            }
            state.closed = true;
            state.position = input.size();
            return {};
        case Op::Peek:
        case Op::Eof: {
            if (op == Op::Peek && (!a || a > INT32_MAX))
                throw BadArgument{"System.ArgumentException", u"numberOfChars"};
            auto copy = state;
            const auto more = next(copy, input, strings);
            if (op == Op::Eof) return output(!more);
            if (!more) return output(0);
            const auto line = read_line(copy, input);
            return output(strings.create(line.substr(0, a)));
        }
        case Op::Fields: {
            const auto count = state.fixed ? validate_widths(storage, state.widths) : 0;
            if (state.fixed && !count) throw BadArgument{"System.ArgumentException", u"FieldWidths"};
            if (!state.fixed) {
                if (!state.delimiters || !strings.array_length(state.delimiters))
                    throw BadArgument{"System.ArgumentException", u"Delimiters"};
                validate_tokens(strings, state.delimiters, false, state.quoted);
            }
            if (!next(state, input, strings)) return output(0);
            return output(state.fixed ? fixed_fields(state, input, strings, storage, count) :
                                        delimited_fields(state, input, strings));
        }
        case Op::Line:
            if (state.position == input.size()) return output(0);
            return output(strings.create(read_line(state, input)));
        case Op::Tail: {
            if (state.position == input.size()) return output(0);
            const auto tail = input.substr(state.position);
            state.position = input.size();
            return output(strings.create(tail));
        }
        case Op::Comments: return output(state.comments);
        case Op::Delimiters: return output(state.delimiters);
        case Op::Widths: return output(state.widths);
        case Op::Error: return output(state.error);
        case Op::ErrorNumber: return output(state.error_number);
        case Op::Number: return output(state.position == input.size() ? UINT64_MAX : state.line);
        case Op::Layout: return output(state.fixed);
        case Op::Quotes: return output(state.quoted);
        case Op::Trim: return output(state.trim);
        case Op::SetComments:
            validate_tokens(strings, a, true, false);
            state.comments = a;
            return {};
        case Op::SetDelimiters:
            validate_tokens(strings, a, false, false);
            state.delimiters = a;
            return {};
        case Op::SetWidths:
            validate_widths(storage, a);
            state.widths = a;
            return {};
        case Op::SetLayout:
            if (a > 1) throw BadArgument{"System.ComponentModel.InvalidEnumArgumentException", u"value"};
            state.fixed = a != 0;
            return {};
        case Op::SetQuotes: state.quoted = a != 0; return {};
        case Op::SetTrim: state.trim = a != 0; return {};
        default: throw StorageError{3, "invalid field parser operation"};
        }
    }
};
}  // namespace novaclr::vm::typed::io_record

#endif
