#ifndef NOVACLR_VM_TYPED_IO_READER_H
#define NOVACLR_VM_TYPED_IO_READER_H

#include "vm/typed/bind_extension.h"
#include "vm/typed/char_span.h"
#include "vm/typed/strings.h"

namespace novaclr::vm::typed::io_record {

inline constexpr Type stream_type{Kind::IoRecord, 11};
inline constexpr Type memory_stream{Kind::IoRecord, 12};
inline constexpr Type stream_reader{Kind::IoRecord, 20};
inline constexpr Type stream_writer{Kind::IoRecord, 21};
inline constexpr Type binary_writer{Kind::IoRecord, 14};
inline constexpr Type reader{Kind::IoRecord, 7};
inline constexpr Type string_reader{Kind::IoRecord, 8};
inline constexpr Type writer{Kind::IoRecord, 9};
inline constexpr Type string_writer{Kind::IoRecord, 10};
enum ReaderOp : uint32_t {
    NullReader = 100, Peek, Read, Line, End, Buffer, SpanRead, Close, Sync
};

struct BadArgument {
    const char* type;
    std::u16string_view name;
};

inline bool bind_null_reader(const Module& module, uint32_t token, Call& result) {
    const auto& tables = module.tables;
    const auto row = token & 0xffffffu;
    if ((token >> 24) != 10 || !row || row > tables.count(10)) return false;
    const auto parent = tables.get(10, row, 0);
    if ((parent & 7u) != 1 || tables.string(tables.get(10, row, 1)) != "Null") return false;
    struct NullField { std::string_view name; Type owner; };
    constexpr NullField fields[] = {{"TextWriter", writer}, {"TextReader", reader},
                                    {"Stream", stream_type}, {"BinaryWriter", binary_writer},
                                    {"StreamReader", stream_reader}, {"StreamWriter", stream_writer}};
    for (const auto& field : fields) {
        if (!runtime_type(module, parent >> 3, field.name, "System.IO")) continue;
        Shape shape(module, tables.blob(tables.get(10, row, 2)));
        if (!shape.take({6, 0x12}) || !shape.runtime(field.name, "System.IO") || !shape.end()) return false;
        result = {{field.owner, {}, false}, {}, token, Builtin::IoRecord, NullReader};
        return true;
    }
    return false;
}

inline bool bind_reader(const BindingRequest& request, Type owner, Call& result) {
    constexpr Type number{Kind::I32}, text{Kind::String};
    auto s = request.shape;
    const auto name = request.name;
    const auto bind = [&](uint32_t op, Type output, std::vector<Type> parameters = {}) {
        result = {{output, parameters, true}, owner, request.token, Builtin::IoRecord, op};
        return true;
    };
    if (name == ".ctor") return owner == string_reader && s.end({0x20, 1, 1, 14}) && bind(0, {}, {text});
    if (name == "Synchronized" && owner == reader && s.take({0, 1, 0x12}) &&
        s.runtime("TextReader", "System.IO") && s.take({0x12}) && s.runtime("TextReader", "System.IO") && s.end()) {
        result = {{reader, {reader}, false}, {}, request.token, Builtin::IoRecord, Sync};
        return true;
    }
    if (name == "Close" || (name == "Dispose" && owner == reader))
        return s.end({0x20, 0, 1}) && bind(Close, {});
    if (name == "ReadLine" || name == "ReadToEnd")
        return s.end({0x20, 0, 14}) && bind(name == "ReadLine" ? Line : End, text);
    if (name == "Peek") return s.end({0x20, 0, 8}) && bind(Peek, number);
    if (name != "Read" && name != "ReadBlock") return false;
    if (name == "Read" && s.end({0x20, 0, 8})) return bind(Read, number);
    if ((name == "Read" || owner == reader || owner == stream_reader) && s.end({0x20, 3, 8, 0x1d, 3, 8, 8}))
        return bind(Buffer, number, {{Kind::CharArray}, number, number});
    return s.take({0x20, 1, 8, 0x15, 0x11}) && s.runtime("Span`1") &&
           s.end({1, 3}) && bind(SpanRead, number, {{Kind::CharSpan}});
}

// No reader escapes an invocation. A synchronized wrapper has its own identity
// and forwards reads and disposal to the underlying cursor.
class Readers {
    struct Cursor {
        uint32_t source = 0;
        uint32_t position = 0;
        uint32_t wraps = 0;
        bool closed = false;
        bool string_reader = false;
    };
    std::vector<Cursor> cursors_;
    uint32_t null_reader_ = 0;

    uint32_t append(Cursor cursor) {
        if (cursors_.size() >= 4096) throw StorageError{7, "reader limit"};
        cursors_.push_back(cursor);
        return static_cast<uint32_t>(cursors_.size());
    }

    Cursor& get(uint32_t id) {
        if (!id) throw StorageError{6, "System.NullReferenceException"};
        if (id > cursors_.size()) throw StorageError{3, "invalid reader"};
        return cursors_[id - 1];
    }

public:
    uint32_t null_reader() {
        if (!null_reader_) null_reader_ = append({});
        return null_reader_;
    }

    uint32_t create(uint32_t source) {
        if (!source) throw BadArgument{"System.ArgumentNullException", u"s"};
        return append({source, 0, 0, false, true});
    }

    uint32_t allocate_string_reader() {
        return append({0, 0, 0, false, true});
    }

    bool is_string_reader(uint32_t id) const {
        return id && id <= cursors_.size() && cursors_[id - 1].string_reader;
    }

    uint32_t source_field(uint32_t id) {
        auto& cursor = get(id);
        if (!cursor.string_reader) throw StorageError{3, "expected StringReader"};
        return cursor.source;
    }

    void set_source_field(uint32_t id, uint32_t source) {
        auto& cursor = get(id);
        if (!cursor.string_reader) throw StorageError{3, "expected StringReader"};
        cursor.source = source;
        cursor.closed = (source == 0);
    }

    int32_t pos_field(uint32_t id) {
        auto& cursor = get(id);
        if (!cursor.string_reader) throw StorageError{3, "expected StringReader"};
        return static_cast<int32_t>(cursor.position);
    }

    void set_pos_field(uint32_t id, int32_t pos) {
        auto& cursor = get(id);
        if (!cursor.string_reader) throw StorageError{3, "expected StringReader"};
        cursor.position = static_cast<uint32_t>(pos);
    }

    uint32_t retained_source(uint32_t id) const {
        if (!id || id > cursors_.size()) return 0;
        const auto wraps = cursors_[id - 1].wraps;
        const auto target = wraps ? wraps : id;
        if (!target || target > cursors_.size()) return 0;
        return cursors_[target - 1].source;
    }

    uint32_t sync(uint32_t id) {
        if (!id) throw BadArgument{"System.ArgumentNullException", u"reader"};
        return get(id).wraps ? id : append({0, 0, id});
    }

    uint32_t invoke(uint32_t id, uint32_t op, StringPool& strings, Chars& chars,
                    uint32_t buffer, uint32_t index, uint32_t count) {
        const auto wraps = get(id).wraps;
        auto& cursor = get(wraps ? wraps : id);
        if (op == Close) {
            if (cursor.string_reader || cursor.source) {
                cursor.closed = true;
                cursor.source = 0;
                cursor.position = 0;
            }
            return 0;
        }
        if ((cursor.string_reader || cursor.source) && op == Buffer) {
            if (!buffer) throw BadArgument{"System.ArgumentNullException", u"buffer"};
            if (index > INT32_MAX) throw BadArgument{"System.ArgumentOutOfRangeException", u"index"};
            if (count > INT32_MAX) throw BadArgument{"System.ArgumentOutOfRangeException", u"count"};
            const auto length = chars.size(buffer);
            if (index > length || count > length - index)
                throw BadArgument{"System.ArgumentException", {}};
        }
        if (cursor.closed) throw StorageError{6, "System.ObjectDisposedException"};
        const auto source = cursor.source ? std::u16string_view(strings.text(cursor.source)) : std::u16string_view{};
        auto& pos = cursor.position;
        if (op == Read || op == Peek) {
            if (pos == source.size()) return UINT32_MAX;
            const auto unit = source[pos];
            if (op == Read) ++pos;
            return unit;
        }
        if (op == Buffer || op == SpanRead) {
            const auto available = static_cast<uint32_t>(source.size()) - pos;
            const auto used = count < available ? count : available;
            if (used) chars.copy(buffer, index, source.substr(pos, used));
            pos += used;
            return used;
        }
        const auto start = pos;
        if (op == End) {
            pos = static_cast<uint32_t>(source.size());
            return !start && cursor.source ? cursor.source : strings.create(source.substr(start));
        }
        if (op != Line) throw StorageError{3, "invalid reader operation"};
        if (pos == source.size()) return 0;
        while (pos < source.size() && source[pos] != '\r' && source[pos] != '\n') ++pos;
        const auto line = source.substr(start, pos - start);
        if (pos < source.size() && source[pos++] == '\r' && pos < source.size() && source[pos] == '\n') ++pos;
        return strings.create(line);
    }
};

}  // namespace novaclr::vm::typed::io_record

#endif
