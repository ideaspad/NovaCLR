#ifndef NOVACLR_VM_TYPED_IO_WRITER_H
#define NOVACLR_VM_TYPED_IO_WRITER_H

#include "vm/typed/builder.h"
#include "vm/typed/io_reader.h"
#include "vm/typed/rune.h"

namespace novaclr::vm::typed::io_record {

enum WriterOp : uint32_t {
    SyncWriter = 200, WriterBuilder, WriterText, WriterClose, WriterFlush,
    GetNewLine, SetNewLine, WriterEncoding, WriterProvider,
    WriteBase = 256, WriteString = WriteBase + 14, WriteArray, WriteRange,
    WriteSpan, WriteBuilder, WriteDecimal, LineFlag = 512
};

inline bool bind_writer(const BindingRequest& request, Type owner, Call& result, uint8_t convention = 32) {
    constexpr Type number{Kind::I32}, text{Kind::String}, builder{Kind::Builder};
    constexpr Type provider{Kind::InvariantCulture};
    const auto bind = [&](uint32_t op, Type output, std::vector<Type> params = {}) {
        result = {{output, params, true}, owner, request.token, Builtin::IoRecord, op};
        return true;
    };
    auto s = request.shape;
    const auto name = request.name;
    if (name == ".ctor" && owner == string_writer) {
        if (s.end({0x20, 0, 1})) return bind(0, {});
        if (s.take({0x20, 1, 1, 0x12})) {
            if (s.runtime("IFormatProvider") && s.end()) return bind(0, {}, {provider});
            return s.runtime("StringBuilder", "System.Text") && s.end() && bind(0, {}, {builder});
        }
        return s.take({0x20, 2, 1, 0x12}) && s.runtime("StringBuilder", "System.Text") &&
               s.take({0x12}) && s.runtime("IFormatProvider") && s.end() && bind(0, {}, {builder, provider});
    }
    if (name == "Synchronized" && owner == writer && s.take({0, 1, 0x12}) &&
        s.runtime("TextWriter", "System.IO") && s.take({0x12}) && s.runtime("TextWriter", "System.IO") && s.end()) {
        result = {{writer, {writer}, false}, {}, request.token, Builtin::IoRecord, SyncWriter};
        return true;
    }
    if (name == "get_Encoding")
        return s.take({0x20, 0, 0x12}) && s.runtime("Encoding", "System.Text") &&
               s.end() && bind(WriterEncoding, {Kind::Encoding});
    if (name == "get_FormatProvider" && owner == writer)
        return s.take({0x20, 0, 0x12}) && s.runtime("IFormatProvider") && s.end() &&
               bind(WriterProvider, provider);
    if (owner == string_writer && name == "GetStringBuilder")
        return s.take({0x20, 0, 0x12}) && s.runtime("StringBuilder", "System.Text") &&
               s.end() && bind(WriterBuilder, builder);
    if (owner == string_writer && name == "ToString")
        return s.end({0x20, 0, 14}) && bind(WriterText, text);
    if (name == "Close" || (owner == writer && name == "Dispose"))
        return s.end({0x20, 0, 1}) && bind(WriterClose, {});
    if (owner == writer && name == "Flush") return s.end({0x20, 0, 1}) && bind(WriterFlush, {});
    if (owner == writer && name == "get_NewLine") return s.end({0x20, 0, 14}) && bind(GetNewLine, text);
    if (owner == writer && name == "set_NewLine") return s.end({0x20, 1, 1, 14}) && bind(SetNewLine, {}, {text});
    const bool line = name == "WriteLine";
    if (!line && name != "Write") return false;
    const uint32_t flag = line ? uint32_t{LineFlag} : 0u;
    if (line && owner == writer && s.end({convention, 0, 1})) return bind(flag | WriteBase, {});
    if ((owner == writer || !line) && s.end({convention, 3, 1, 0x1d, 3, 8, 8}))
        return bind(flag | WriteRange, {}, {{Kind::CharArray}, number, number});
    if (!s.take({convention, 1, 1})) return false;
    if (s.take({0x12}))
        return convention && s.runtime("StringBuilder", "System.Text") && s.end() && bind(flag | WriteBuilder, {}, {builder});
    if (s.take({0x15, 0x11}))
        return s.runtime("ReadOnlySpan`1") && s.end({1, 3}) &&
               bind(flag | WriteSpan, {}, {{Kind::ReadOnlyCharSpan}});
    if (owner == string_writer && line) return false;
    if (s.end({14})) return bind(flag | WriteString, {}, {text});
    if (s.end({3})) return bind(flag | (WriteBase + 3), {}, {number});
    if (owner != writer) return false;
    if (s.end({0x1d, 3})) return bind(flag | WriteArray, {}, {{Kind::CharArray}});
    if (s.take({0x11})) return s.runtime("Decimal") && s.end() && bind(flag | WriteDecimal, {}, {{Kind::Decimal}});
    for (const uint8_t tag : {uint8_t{2}, uint8_t{8}, uint8_t{9}, uint8_t{10}, uint8_t{11}, uint8_t{12}, uint8_t{13}}) {
        if (!s.end({tag})) continue;
        const Kind type = tag <= 9 ? Kind::I32 : tag <= 11 ? Kind::I64 : tag == 12 ? Kind::F32 : Kind::F64;
        return bind(flag | (WriteBase + tag), {}, {{type}});
    }
    return false;
}

// The synchronized wrapper and the original writer share a single buffer,
// newline property and lifetime. References are confined to this invocation.
class Writers {
    friend class TextStreams;
    static constexpr uint32_t writer_tag = 0x10000000u;
    struct State {
        uint32_t builder = 0;
        uint32_t wraps = 0;
        uint32_t newline = 0;
        bool closed = false;
        bool string_writer = false;
        uint32_t encoding = 0;
    };
    std::vector<State> writers_;
    uint32_t null_ = 0;
    uint32_t append(State state) {
        if (writers_.size() >= 4096) throw StorageError{7, "writer limit"};
        writers_.push_back(state);
        return writer_tag | static_cast<uint32_t>(writers_.size());
    }
    State& get(uint32_t id) {
        if (!id) throw StorageError{6, "System.NullReferenceException"};
        id ^= writer_tag;
        if (!id || id > writers_.size()) throw StorageError{3, "invalid writer"};
        return writers_[id - 1];
    }
    static uint32_t newline(State& state, StringPool& strings) {
        if (!state.newline) {
#if defined(_WIN32)
            state.newline = strings.create(u"\r\n");
#else
            state.newline = strings.create(u"\n");
#endif
        }
        return state.newline;
    }
public:
    static bool is_writer(uint32_t id) { return (id & 0xf0000000u) == writer_tag; }

    void close(uint32_t id) {
        const auto wraps = get(id).wraps;
        auto& state = get(wraps ? wraps : id);
        if (state.builder) state.closed = true;
    }

    uint32_t encoding(uint32_t id, uint32_t& serial) {
        const auto wraps = get(id).wraps;
        auto& state = get(wraps ? wraps : id);
        if (!state.encoding) state.encoding = writer_encoding(serial, state.builder == 0);
        return state.encoding;
    }

    uint32_t null_writer() {
        if (!null_) null_ = append({});
        return null_;
    }
    uint32_t create(uint32_t builder) {
        if (!builder) throw BadArgument{"System.ArgumentNullException", u"sb"};
        return append({builder, 0, 0, false, true, 0});
    }
    uint32_t allocate_string_writer() {
        return append({0, 0, 0, true, true, 0});
    }
    bool is_string_writer(uint32_t id) const {
        if (!is_writer(id)) return false;
        const auto slot = id ^ writer_tag;
        return slot && slot <= writers_.size() && writers_[slot - 1].string_writer;
    }
    uint32_t builder_field(uint32_t id) {
        auto& state = get(id);
        if (!state.string_writer) throw StorageError{3, "expected StringWriter"};
        return state.builder;
    }
    void set_builder_field(uint32_t id, uint32_t builder) {
        auto& state = get(id);
        if (!state.string_writer) throw StorageError{3, "expected StringWriter"};
        state.builder = builder;
    }
    bool is_open_field(uint32_t id) {
        auto& state = get(id);
        if (!state.string_writer) throw StorageError{3, "expected StringWriter"};
        return !state.closed;
    }
    void set_is_open_field(uint32_t id, bool open) {
        auto& state = get(id);
        if (!state.string_writer) throw StorageError{3, "expected StringWriter"};
        state.closed = !open;
    }
    uint32_t newline_field(uint32_t id) {
        auto& state = get(id);
        if (!state.string_writer) throw StorageError{3, "expected StringWriter"};
        return state.newline;
    }
    void set_newline_field(uint32_t id, uint32_t text) {
        auto& state = get(id);
        if (!state.string_writer) throw StorageError{3, "expected StringWriter"};
        state.newline = text;
    }
    uint32_t retained_builder(uint32_t id) const {
        if (!is_writer(id)) return 0;
        const auto slot = id ^ writer_tag;
        if (!slot || slot > writers_.size()) return 0;
        const auto wraps = writers_[slot - 1].wraps;
        const auto target = wraps ? (wraps ^ writer_tag) : slot;
        if (!target || target > writers_.size()) return 0;
        return writers_[target - 1].builder;
    }
    uint32_t retained_newline(uint32_t id) const {
        if (!is_writer(id)) return 0;
        const auto slot = id ^ writer_tag;
        if (!slot || slot > writers_.size()) return 0;
        const auto wraps = writers_[slot - 1].wraps;
        const auto target = wraps ? (wraps ^ writer_tag) : slot;
        if (!target || target > writers_.size()) return 0;
        return writers_[target - 1].newline;
    }
    uint32_t sync(uint32_t id) {
        if (!id) throw BadArgument{"System.ArgumentNullException", u"writer"};
        return get(id).wraps ? id : append({0, id});
    }
    uint32_t snapshot(uint32_t id, Builders& builders, StringPool& strings) {
        if (get(id).wraps) return strings.create(u"System.IO.TextWriter+SyncTextWriter");
        if (id == null_) return strings.create(u"System.IO.TextWriter+NullTextWriter");
        return builders.to_string(get(id).builder, strings);
    }
    bool is_null(uint32_t id) const { return id && id == null_; }

    uint32_t invoke(uint32_t id, uint32_t operation, Builders& builders, StringPool& strings, Chars& chars,
                    uint64_t bits, uint32_t index, uint32_t count, std::u16string_view decimal) {
        const uint32_t wraps = get(id).wraps;
        auto& state = get(wraps ? wraps : id);
        const uint32_t input = static_cast<uint32_t>(bits);
        switch (operation) {
        case WriterClose: if (state.builder) state.closed = true; return 0;
        case WriterFlush: return 0;
        case WriterBuilder: return state.builder;
        case WriterText: return builders.to_string(state.builder, strings);
        case GetNewLine: return newline(state, strings);
        case SetNewLine: state.newline = input; return 0;
        default: break;
        }
        if (!state.builder) return 0;
        return render(state, operation, builders, strings, chars, bits, index, count, decimal,
                      [&](std::u16string_view value) { builders.append_text(state.builder, value); });
    }

private:
    template<class Add>
    static uint32_t render(State& state, uint32_t operation, Builders& builders, StringPool& strings,
                           Chars& chars, uint64_t bits, uint32_t index, uint32_t count,
                           std::u16string_view decimal, const Add& add) {
        const auto input = static_cast<uint32_t>(bits);
        const bool line = (operation & LineFlag) != 0;
        const uint32_t op = operation & ~uint32_t{LineFlag};
        if (op == WriteRange) {
            if (!input) throw BadArgument{"System.ArgumentNullException", u"buffer"};
            if (index > INT32_MAX) throw BadArgument{"System.ArgumentOutOfRangeException", u"index"};
            if (count > INT32_MAX) throw BadArgument{"System.ArgumentOutOfRangeException", u"count"};
            const auto size = chars.size(input);
            if (index > size || count > size - index) throw BadArgument{"System.ArgumentException", {}};
        }
        if (op == WriteArray && !input && !line) return 0;
        if (state.closed) throw StorageError{6, "System.ObjectDisposedException"};
        switch (op) {
        case WriteBase: break;
        case WriteString: if (input) add(strings.text(input)); break;
        case WriteBuilder: if (input) add(strings.text(builders.to_string(input, strings))); break;
        case WriteArray: if (input) add(chars.array(input)); break;
        case WriteRange: add(chars.array(input).substr(index, count)); break;
        case WriteSpan: add(chars.view(input, index, count, strings)); break;
        case WriteDecimal: add(decimal); break;
        default: add(builder_scalar(static_cast<uint8_t>(op - WriteBase), bits)); break;
        }
        if (line) add(strings.text(newline(state, strings)));
        return 0;
    }
};

}  // namespace novaclr::vm::typed::io_record

#endif
