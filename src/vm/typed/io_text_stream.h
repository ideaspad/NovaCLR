#ifndef NOVACLR_VM_TYPED_IO_TEXT_STREAM_H
#define NOVACLR_VM_TYPED_IO_TEXT_STREAM_H

#include "vm/typed/decimal_value.h"
#include "vm/typed/io_record.h"

namespace novaclr::vm::typed::io_record {

// StreamReader and StreamWriter share invocation-local MemoryStream handles.
// Buffer prefetch is visible through BaseStream.Position. Bytes at a split
// sequence stay on the reader until the next fill, never in a global codec.
class TextStreams {
    static constexpr uint32_t tag = 0x30000000u, wrapper = 0x08000000u;
    static constexpr uint32_t maximum = 1024u * 1024, budget = 8u * maximum;
public:
    struct LinkedState {
        uint32_t base = 0;
        uint32_t encoding = 0;
        uint32_t decoder_encoding = 0;
        uint32_t encoder_encoding = 0;
        uint32_t byte_buffer = 0;
        uint32_t char_buffer = 0;
        int32_t char_pos = 0;
        int32_t char_len = 0;
        int32_t byte_len = 0;
        int32_t byte_pos = 0;
        int32_t max_chars_per_buffer = 0;
        bool disposed = false;
        bool detect_encoding = false;
        bool check_preamble = false;
        bool is_blocked = false;
        bool closable = false;
        bool auto_flush = false;
        bool have_written_preamble = false;
        uint32_t core_new_line = 0;
        uint32_t core_new_line_str = 0;
    };
private:
    struct State {
        uint32_t base = 0, capacity = 0, offset = 0;
        bool writing = false, leave = false, detect = false, initial = true, automatic = false, discard = false;
        Writers::State format{};
        std::u16string text;
        std::vector<uint8_t> pending;
        LinkedState linked{};
        char16_t pending_surrogate = 0;
        bool linked_instance = false;
    };
    std::vector<State> states_;
    std::vector<uint32_t> wrappers_;
    uint32_t reader_null_ = 0, writer_null_ = 0, reserved_ = 0;

    State& get(uint32_t id) {
        if (!id) throw BadArgument{"System.NullReferenceException", {}};
        if (!is_text(id)) throw StorageError{3, "invalid text stream handle"};
        if (id & wrapper) {
            const auto i = id & ~(tag | wrapper);
            if (!i || i > wrappers_.size()) throw StorageError{3, "invalid text stream wrapper"};
            id = wrappers_[i - 1];
        }
        id ^= tag;
        if (!id || id > states_.size()) throw StorageError{3, "invalid text stream"};
        return states_[id - 1];
    }
    static void check_open(const State& s) {
        if (s.format.closed) throw BadArgument{"System.ObjectDisposedException", {}};
    }
    uint32_t make(MemoryStreams& streams, bool writing, uint32_t base, uint32_t encoding,
                  uint32_t capacity, bool leave, bool detect, bool discard = false) {
        if (!base) throw BadArgument{"System.ArgumentNullException", u"stream"};
        if (!MemoryStreams::is_stream(base))
            throw StorageError{5, "text I/O requires a memory-backed stream"};
        const auto& memory = streams.get(base);
        if (!memory.open || (writing ? !memory.writable : !memory.readable))
            throw BadArgument{"System.ArgumentException", {}};
        if (capacity == UINT32_MAX) capacity = 1024;
        if (!capacity || capacity > INT32_MAX) throw BadArgument{"System.ArgumentOutOfRangeException", u"bufferSize"};
        capacity = std::max(128u, capacity);
        if (states_.size() >= 4096 || capacity > maximum || capacity > budget - reserved_)
            throw StorageError{7, "text stream buffer limit"};
        State s;
        s.writing = writing;
        s.base = base;
        s.format.encoding = encoding ? encoding : writing ? stream_writer_encoding() : shared_utf8_encoding();
        s.capacity = capacity;
        s.leave = leave;
        s.detect = detect;
        s.discard = discard;
        s.initial = !writing || !memory.seekable || !memory.position;
        reserved_ += capacity;
        states_.push_back(std::move(s));
        return tag | static_cast<uint32_t>(states_.size());
    }
    // Async and redirected Console operations project onto the same instance
    // as the linked CoreLib methods. Borrow the live buffer for one operation
    // and publish its cursor before returning to IL (also on exceptional exit).
    static void import_buffer(State& s, Bytes& bytes, Chars& chars) {
        const auto& st = s.linked;
        s.base = st.base;
        s.leave = !st.closable;
        s.format.closed = st.disposed;
        s.format.encoding = st.encoding;
        s.format.newline = st.core_new_line_str;
        s.automatic = st.auto_flush;
        s.detect = st.detect_encoding;
        s.initial = s.writing ? !st.have_written_preamble : st.check_preamble || st.detect_encoding;
        if (st.disposed) return;
        if (!st.base || !st.char_buffer || (!s.writing && !st.byte_buffer))
            throw StorageError{3, "incomplete linked text stream"};
        const auto data = chars.array(st.char_buffer);
        s.capacity = s.writing ? chars.size(st.char_buffer) : bytes.size(st.byte_buffer);
        if (!s.capacity || s.capacity > maximum) throw StorageError{7, "text stream buffer limit"};
        if (st.char_pos < 0 || st.char_len < st.char_pos || static_cast<size_t>(st.char_len) > data.size())
            throw StorageError{3, "invalid linked text stream cursor"};
        s.offset = s.writing ? 0u : static_cast<uint32_t>(st.char_pos);
        const auto used = static_cast<size_t>(s.writing ? st.char_pos : st.char_len);
        s.text.assign(data.substr(0, used));
    }

    static void export_buffer(State& s, Chars& chars) {
        auto& st = s.linked;
        st.disposed = s.format.closed;
        if (st.disposed) return;
        if (s.text.size() > chars.size(st.char_buffer) || s.offset > s.text.size())
            throw StorageError{3, "invalid projected text stream cursor"};
        chars.copy(st.char_buffer, 0, s.text);
        st.char_pos = static_cast<int32_t>(s.writing ? s.text.size() : s.offset);
        if (s.writing) {
            st.have_written_preamble = !s.initial;
            st.auto_flush = s.automatic;
            st.core_new_line_str = s.format.newline;
        } else {
            st.char_len = static_cast<int32_t>(s.text.size());
            st.encoding = st.decoder_encoding = s.format.encoding;
            if (!s.initial) st.check_preamble = st.detect_encoding = false;
        }
        std::u16string{}.swap(s.text);
    }

    static bool fill(State& s, MemoryStreams& streams, Bytes& bytes) {
        check_open(s);
        if (s.offset < s.text.size()) return true;
        auto& src = streams.get(s.base);
        MemoryStreams::check_open(src);
        s.offset = 0;
        s.text.clear();
        do {
            const auto available = src.length > src.position ? src.length - src.position : 0u;
            const auto n = std::min(s.capacity, available);
            if (!n && s.pending.empty()) return false;
            auto chunk = std::move(s.pending);
            s.pending.clear();
            for (uint32_t i = 0; i < n; ++i) chunk.push_back(bytes.read(src.buffer, src.origin + src.position + i));
            src.position += n;
            if (s.initial) {
                stream_detect(s.format.encoding, s.detect, chunk);
                s.initial = false;
            }
            const auto suffix = n ? stream_pending(s.format.encoding, chunk) : 0u;
            s.pending.assign(chunk.end() - suffix, chunk.end());
            chunk.resize(chunk.size() - suffix);
            s.text = decode_io_text(s.format.encoding, chunk, true);
        } while (s.text.empty());
        return true;
    }
    static void emit(MemoryStreams& streams, Bytes& bytes, MemoryStreams::State& dest,
                     const std::vector<uint8_t>& data) {
        if (dest.discard || data.empty()) return;
        const auto n = static_cast<uint32_t>(data.size());
        streams.grow(dest, bytes, dest.position + n, dest.position > dest.length);
        for (uint32_t i = 0; i < n; ++i) bytes.write(dest.buffer, dest.origin + dest.position + i, data[i]);
        dest.position += n;
    }
    static void flush(State& s, MemoryStreams& streams, Bytes& bytes, bool final) {
        check_open(s);
        auto& dest = streams.get(s.base);
        MemoryStreams::check_open(dest);
        if (s.initial) {
            emit(streams, bytes, dest, stream_preamble(s.format.encoding));
            s.initial = false;
        }
        size_t count = s.text.size();
        if (!final && count && s.text.back() >= 0xd800 && s.text.back() < 0xdc00) --count;
        if (!count && !(final && s.pending_surrogate)) return;
        auto view = std::u16string_view(s.text).substr(0, count);
        std::u16string combined;
        if (s.pending_surrogate) {
            combined.push_back(s.pending_surrogate);
            combined.append(view);
            view = combined;
        }
        emit(streams, bytes, dest, encode_io_text(s.format.encoding, view));
        s.pending_surrogate = 0;
        s.text.erase(0, count);
    }
    static void write(State& s, MemoryStreams& streams, Bytes& bytes, std::u16string_view text) {
        while (!text.empty()) {
            if (s.text.size() >= s.capacity) flush(s, streams, bytes, false);
            const auto count = std::min(text.size(), s.capacity - s.text.size());
            s.text.append(text.substr(0, count));
            text.remove_prefix(count);
        }
    }
    static uint32_t read(State& s, MemoryStreams& streams, Bytes& bytes, StringPool& strings, Chars& chars,
                         uint32_t op, uint32_t array, uint32_t index, uint32_t count) {
        if (op == CurrentEncoding) return s.format.encoding;
        if (op == Discard) {
            s.text.clear();
            s.pending.clear();
            s.offset = 0;
            return 0;
        }
        if (op == EndOfStream) return !fill(s, streams, bytes);
        if (op == Read || op == Peek) {
            if (!fill(s, streams, bytes)) return UINT32_MAX;
            const auto unit = s.text[s.offset];
            if (op == Read) ++s.offset;
            return unit;
        }
        if (op == Buffer || op == SpanRead) {
            if (s.discard) return 0;
            if (op == Buffer) {
                if (!array) throw BadArgument{"System.ArgumentNullException", u"buffer"};
                if (index > INT32_MAX) throw BadArgument{"System.ArgumentOutOfRangeException", u"index"};
                if (count > INT32_MAX) throw BadArgument{"System.ArgumentOutOfRangeException", u"count"};
                const auto size = chars.size(array);
                if (index > size || count > size - index) throw BadArgument{"System.ArgumentException", {}};
            }
            check_open(s);
            uint32_t result = 0;
            while (result < count && fill(s, streams, bytes)) {
                const auto n = std::min(count - result, static_cast<uint32_t>(s.text.size()) - s.offset);
                chars.copy(array, index + result, std::u16string_view(s.text).substr(s.offset, n));
                s.offset += n;
                result += n;
            }
            return result;
        }
        if (op != Line && op != End) throw StorageError{3, "invalid text reader operation"};
        std::u16string output;
        while (fill(s, streams, bytes)) {
            const auto stop = op == Line ? s.text.find_first_of(u"\r\n", s.offset) : std::u16string::npos;
            const auto limit = stop == std::u16string::npos ? s.text.size() : stop;
            const auto n = limit - s.offset;
            if (n > budget - output.size()) throw StorageError{7, "text read limit"};
            output.append(s.text, s.offset, n);
            s.offset = static_cast<uint32_t>(limit);
            if (stop == std::u16string::npos) continue;
            if (s.text[s.offset++] == u'\r' && fill(s, streams, bytes) && s.text[s.offset] == u'\n') ++s.offset;
            return strings.create(output);
        }
        return op == Line && output.empty() ? 0 : strings.create(output);
    }

public:
    static bool is_text(uint32_t handle) { return (handle & ~(wrapper | 0xffffu)) == tag; }
    uint32_t allocate_linked(bool writing) {
        if (states_.size() >= 4096) throw StorageError{7, "text stream buffer limit"};
        State s;
        s.writing = writing;
        s.linked_instance = true;
        states_.push_back(std::move(s));
        return tag | static_cast<uint32_t>(states_.size());
    }
    void rollback_linked(uint32_t id) {
        if ((id & ~(wrapper | 0xffffu)) != tag || (id & wrapper)) return;
        const auto slot = id ^ tag;
        if (slot == states_.size() && !states_.empty()) states_.pop_back();
    }
    bool is_writer(uint32_t id) { return get(id).writing; }
    bool is_null_stream(uint32_t id) { return get(id).discard; }
    const LinkedState& read_linked(uint32_t id) { return get(id).linked; }
    LinkedState& write_linked(uint32_t id) {
        auto& s = get(id);
        return s.linked;
    }
    std::vector<uint8_t>& decoder_pending(uint32_t id) { return get(id).pending; }
    char16_t& encoder_surrogate(uint32_t id) { return get(id).pending_surrogate; }
    uint32_t source_stream(uint32_t id) {
        const auto& s = get(id);
        return s.linked.base ? s.linked.base : s.base;
    }
    uint32_t writer_description(uint32_t id, StringPool& strings) {
        if (!get(id).writing) throw StorageError{3, "expected stream writer"};
        if (id & wrapper) return strings.create(u"System.IO.TextWriter+SyncTextWriter");
        return strings.create(id == writer_null_ ? u"System.IO.StreamWriter+NullStreamWriter" :
                                                   u"System.IO.StreamWriter");
    }
    uint32_t null_stream(MemoryStreams& streams, bool writing) {
        auto& id = writing ? writer_null_ : reader_null_;
        if (!id) {
            uint32_t serial = 0;
            const auto encoding = writing ? stream_writer_encoding() : writer_encoding(serial, true);
            id = make(streams, writing, streams.null_stream(), encoding, 128, true, false, true);
            auto& s = get(id);
            s.linked.base = streams.null_stream();
            s.linked.encoding = encoding;
            s.linked.decoder_encoding = encoding;
            s.linked.encoder_encoding = encoding;
            s.linked.closable = false;
            s.linked.disposed = false;
            s.linked.have_written_preamble = true;
        }
        return id;
    }
    uint32_t sync(uint32_t id) {
        get(id);
        if (id & wrapper) return id;
        if (wrappers_.size() >= 4096) throw StorageError{7, "text wrapper limit"};
        wrappers_.push_back(id);
        return tag | wrapper | static_cast<uint32_t>(wrappers_.size());
    }
    void close(uint32_t id, MemoryStreams& streams, Bytes& bytes) {
        auto& s = get(id);
        if (s.format.closed || s.discard) return;
        const auto finish = [&]() {
            if (!s.leave) {
                auto& memory = streams.get(s.base);
                if (!memory.discard) memory.open = false;
            }
            if (!s.writing || !s.leave) {
                s.format.closed = true;
                std::u16string{}.swap(s.text);
                if (!s.linked_instance) reserved_ -= s.capacity;
            }
        };
        try {
            if (s.writing) flush(s, streams, bytes, true);
        } catch (const BadArgument& error) {
            finish();
            throw StorageError{6, error.type};
        } catch (const StorageError&) {
            finish();
            throw;
        }
        finish();
    }
    template<class Args>
    Number invoke(const Call& call, MemoryStreams& streams, Bytes& bytes, StringPool& strings, Builders& builders,
                  Chars& chars, DecimalValues& decimals, uint32_t id, const Args& args) {
        if (!call.id || !get(id).linked_instance)
            return invoke_projected(call, streams, bytes, strings, builders, chars, decimals, id, args);
        auto& s = get(id);
        import_buffer(s, bytes, chars);
        Number result{};
        try {
            result = invoke_projected(call, streams, bytes, strings, builders, chars, decimals, id, args);
        } catch (...) {
            export_buffer(s, chars);
            throw;
        }
        export_buffer(s, chars);
        return result;
    }

private:
    template<class Args>
    Number invoke_projected(const Call& call, MemoryStreams& streams, Bytes& bytes, StringPool& strings,
                            Builders& builders, Chars& chars, DecimalValues& decimals, uint32_t id, const Args& args) {
        const auto op = call.id;
        const auto result = [&](uint32_t n) { return Number{call.signature.result.kind, n}; };
        const auto arg = [&](size_t index) { return index < args.size() ? args[index].bits : 0u; };
        if (!op) {
            const bool writing = call.owner == stream_writer;
            const bool encoded = args.size() > 1 && call.signature.parameters[1].kind == Kind::Encoding;
            const size_t size_index = writing ? 2 : 3;
            const auto capacity = args.size() > size_index ? arg(size_index) : 1024u;
            const bool detect = args.size() <= 1 || (encoded && args.size() == 2) || arg(encoded ? 2 : 1);
            return {Kind::IoRecord, make(streams, writing, arg(0), encoded ? arg(1) : 0, capacity,
                                         arg(size_index + 1) != 0, detect)};
        }
        auto& s = get(id);
        if (op == TextBase) return result(s.base);
        if (op == WriterClose || op == Close) {
            close(id, streams, bytes);
            return result(0);
        }
        if (!s.writing) {
            const bool span = op == SpanRead;
            const auto start = span ? args.at(0).index : arg(1);
            const auto count = span ? args.at(0).count : arg(2);
            return result(read(s, streams, bytes, strings, chars, op, arg(0), start, count));
        }
        switch (op) {
        case WriterEncoding: return result(s.format.encoding);
        case WriterProvider: return result(1);
        case AutoFlush: return result(s.automatic);
        case SetAutoFlush:
            s.automatic = arg(0) != 0;
            if (s.automatic) flush(s, streams, bytes, false);
            return result(0);
        case WriterFlush: flush(s, streams, bytes, true); return result(0);
        case GetNewLine: return result(Writers::newline(s.format, strings));
        case SetNewLine: s.format.newline = arg(0); return result(0);
        default: break;
        }
        const auto kind = op & ~uint32_t{LineFlag};
        const auto decimal = kind == WriteDecimal ? decimals.format(arg(0)) : std::u16string{};
        const auto bits = args.empty() ? 0u : args[0].numeric().bits;
        const auto index = kind == WriteRange ? arg(1) : args.empty() ? 0u : args[0].index;
        const auto count = kind == WriteRange ? arg(2) : args.empty() ? 0u : args[0].count;
        Writers::render(s.format, op, builders, strings, chars, bits, index, count, decimal,
                        [&](std::u16string_view text) { write(s, streams, bytes, text); });
        if (s.automatic) flush(s, streams, bytes, false);
        return result(0);
    }
};

}  // namespace novaclr::vm::typed::io_record

#endif
