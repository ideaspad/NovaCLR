#ifndef NOVACLR_VM_TYPED_IO_BUFFERED_STREAM_H
#define NOVACLR_VM_TYPED_IO_BUFFERED_STREAM_H

#include "vm/typed/io_record.h"

namespace novaclr::vm::typed::io_record {

// Stream.Position is the logical position. Prefetch advances the underlying
// stream past that position, while pending writes leave it behind.
class BufferedStreams {
    using Data = std::vector<uint8_t>;
    using Memory = MemoryStreams::State;
    using Op = StreamOp;
    static constexpr uint32_t tag = 0x70000000u, wrapper = 0x08000000u;
    static constexpr uint32_t maximum = 4 * 1024 * 1024;
    struct State {
        uint32_t base = 0, capacity = 0, consumed = 0;
        bool writing = false;
        Data buffer;

        uint32_t pending() const { return static_cast<uint32_t>(buffer.size()) - consumed; }
        void reset() {
            consumed = 0;
            writing = false;
            buffer.clear();
        }
    };
    std::vector<State> states_;
    std::vector<uint32_t> wrappers_;
    uint32_t reserved_ = 0;

    State& get(uint32_t id) {
        if (!id) throw BadArgument{"System.NullReferenceException", {}};
        if (!is_buffered(id)) throw StorageError{3, "invalid buffered stream handle"};
        if (id & wrapper) {
            const auto i = id & ~(tag | wrapper);
            if (!i || i > wrappers_.size()) throw StorageError{3, "invalid buffered stream wrapper"};
            id = wrappers_[i - 1];
        }
        id ^= tag;
        if (!id || id > states_.size()) throw StorageError{3, "invalid buffered stream"};
        return states_[id - 1];
    }
    uint32_t create(MemoryStreams& streams, uint32_t base, uint32_t capacity) {
        if (!base) throw BadArgument{"System.ArgumentNullException", u"stream"};
        if (!capacity || capacity > INT32_MAX) throw BadArgument{"System.ArgumentOutOfRangeException", u"bufferSize"};
        if (!MemoryStreams::is_stream(base)) throw StorageError{5, "buffering requires a memory-backed stream"};
        auto& memory = streams.get(base);
        MemoryStreams::check_open(memory);
        if (states_.size() >= 4096 || capacity > maximum || capacity > 4 * maximum - reserved_)
            throw StorageError{7, "buffered stream limit"};
        reserved_ += capacity;
        states_.push_back({base, capacity, 0, false, {}});
        return tag | static_cast<uint32_t>(states_.size());
    }
    static Memory& checked(State& s, MemoryStreams& streams) {
        if (!s.base) throw BadArgument{"System.ObjectDisposedException", {}};
        auto& memory = streams.get(s.base);
        MemoryStreams::check_open(memory);
        return memory;
    }
    static uint32_t position(const State& s, const Memory& m) {
        if (s.writing) return m.position + s.pending();
        if (s.pending() > m.position) throw BadArgument{"System.IO.IOException", {}};
        return m.position - s.pending();
    }
    static void send(MemoryStreams& streams, Bytes& bytes, Memory& m, const Data& data) {
        if (data.empty() || m.discard) return;
        MemoryStreams::require(m.writable);
        const auto n = static_cast<uint32_t>(data.size());
        streams.grow(m, bytes, m.position + n, m.position > m.length);
        for (uint32_t i = 0; i < n; ++i) bytes.write(m.buffer, m.origin + m.position + i, data[i]);
        m.position += n;
    }
    static void flush(State& s, MemoryStreams& streams, Bytes& bytes, bool switching = false) {
        auto& m = checked(s, streams);
        if (s.writing) {
            send(streams, bytes, m, s.buffer);
        } else if (s.pending()) {
            if (!m.seekable && !switching) return;
            MemoryStreams::require(m.seekable);
            m.position = position(s, m);
        }
        s.reset();
    }
    static void fetch(Data& dst, Memory& m, Bytes& bytes, uint32_t n) {
        n = std::min(n, m.length > m.position ? m.length - m.position : 0u);
        if (n > maximum - dst.size()) throw StorageError{7, "buffered read limit"};
        for (uint32_t i = 0; i < n; ++i) dst.push_back(bytes.read(m.buffer, m.origin + m.position + i));
        m.position += n;
    }
    static Data read(State& s, MemoryStreams& streams, Bytes& bytes, uint32_t n) {
        auto& m = checked(s, streams);
        MemoryStreams::require(m.readable);
        if (s.writing) flush(s, streams, bytes);
        Data result;
        const auto take = [&]() {
            const auto amount = std::min(n, s.pending());
            result.insert(result.end(), s.buffer.begin() + s.consumed, s.buffer.begin() + s.consumed + amount);
            s.consumed += amount;
            n -= amount;
            if (!s.pending()) s.reset();
        };
        take();
        if (n >= s.capacity) {
            fetch(result, m, bytes, n);
        } else if (n) {
            fetch(s.buffer, m, bytes, s.capacity);
            take();
        }
        return result;
    }
    static void write(State& s, MemoryStreams& streams, Bytes& bytes, const Data& data, bool single = false) {
        auto& m = checked(s, streams);
        MemoryStreams::require(m.writable);
        if (!s.writing && s.pending()) flush(s, streams, bytes, true);
        if (single) {
            if (s.buffer.size() >= s.capacity - 1) flush(s, streams, bytes);
            s.writing = true;
            s.buffer.push_back(data[0]);
            return;
        }
        const auto n = static_cast<uint32_t>(data.size());
        if (n * 2 + s.pending() >= s.capacity * 2) {
            if (s.writing) flush(s, streams, bytes);
            send(streams, bytes, m, data);
            return;
        }
        s.writing = true;
        const auto part = std::min(n, s.capacity - s.pending());
        s.buffer.insert(s.buffer.end(), data.begin(), data.begin() + part);
        if (s.pending() == s.capacity) {
            flush(s, streams, bytes);
            s.buffer.insert(s.buffer.end(), data.begin() + part, data.end());
            s.writing = !s.buffer.empty();
        }
    }
    static uint32_t seek(State& s, MemoryStreams& streams, Bytes& bytes, uint64_t value, uint32_t origin) {
        auto& m = checked(s, streams);
        MemoryStreams::require(m.seekable);
        if (s.writing) flush(s, streams, bytes);
        const auto old = m.position;
        if (origin == 1) value -= s.pending();
        const auto next = streams.invoke(bytes, s.base, Op::Seek, value, origin, 0);
        if (!s.buffer.empty() && next < old && old - next <= s.buffer.size()) {
            s.consumed = static_cast<uint32_t>(s.buffer.size()) - (old - next);
            m.position = old;
        } else s.reset();
        return next;
    }
    void transfer(MemoryStreams& streams, Bytes& bytes, uint32_t source, uint32_t target,
                  Op op, uint32_t buffer_size) {
        if (!target) throw BadArgument{"System.ArgumentNullException", op == Op::WriteTo ? u"stream" : u"destination"};
        if (op == Op::BufferedCopy && (!buffer_size || buffer_size > INT32_MAX))
            throw BadArgument{"System.ArgumentOutOfRangeException", u"bufferSize"};
        if ((!is_buffered(source) && !MemoryStreams::is_stream(source)) ||
            (!is_buffered(target) && !MemoryStreams::is_stream(target)))
            throw StorageError{5, "buffered copy requires memory-backed endpoints"};
        auto& dest = is_buffered(target) ? checked(get(target), streams) : streams.get(target);
        MemoryStreams::check_open(dest);
        MemoryStreams::require(dest.writable);
        Data data;
        if (is_buffered(source)) {
            auto& s = get(source);
            auto& m = checked(s, streams);
            if (s.writing) flush(s, streams, bytes);
            const auto remaining = (m.length > m.position ? m.length - m.position : 0u) + s.pending();
            if (remaining > maximum) throw StorageError{7, "buffered copy limit"};
            data = read(s, streams, bytes, remaining);
        } else {
            auto& m = streams.get(source);
            MemoryStreams::check_open(m);
            MemoryStreams::require(m.readable);
            const auto pos = m.position;
            if (op == Op::WriteTo) m.position = 0;
            fetch(data, m, bytes, m.length);
            if (op == Op::WriteTo) m.position = pos;
        }
        if (is_buffered(target)) write(get(target), streams, bytes, data);
        else send(streams, bytes, dest, data);
    }

public:
    static bool is_buffered(uint32_t handle) { return (handle & ~(wrapper | 0xffffu)) == tag; }
    uint32_t source_stream(uint32_t id) { return get(id).base; }
    bool is_synchronized(uint32_t id) {
        get(id);
        return (id & wrapper) != 0;
    }
    uint32_t allocate_linked() {
        if (states_.size() >= 4096) throw StorageError{7, "buffered stream limit"};
        states_.push_back({0, 0, 0, false, {}});
        return tag | static_cast<uint32_t>(states_.size());
    }
    uint32_t unwrap_sync(uint32_t id) const {
        if ((id & wrapper) == 0) return id;
        const auto i = id & ~(tag | wrapper);
        if (!i || i > wrappers_.size()) throw StorageError{3, "invalid buffered stream wrapper"};
        return wrappers_[i - 1];
    }
    uint32_t allocate_wrapper() { return StreamWrapperSlots::allocate(wrappers_, tag | wrapper); }
    void store_wrapper(uint32_t self, uint32_t inner) {
        if (is_synchronized(inner)) throw StorageError{3, "nested buffered stream wrapper"};
        StreamWrapperSlots::store(wrappers_, tag | wrapper, self, inner);
    }
    void close(uint32_t id, MemoryStreams& streams, Bytes& bytes) {
        auto& s = get(id);
        if (!s.base) return;
        const auto finish = [&]() {
            auto& m = streams.get(s.base);
            if (!m.discard) m.open = false;
            s.base = 0;
            reserved_ -= s.capacity;
            Data{}.swap(s.buffer);
        };
        try {
            flush(s, streams, bytes);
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
    Number invoke(const Call& call, MemoryStreams& streams, Bytes& bytes, uint32_t id, const Args& args) {
        const auto op = static_cast<Op>(call.id);
        const auto result = [&](uint64_t n) { return Number{call.signature.result.kind, n}; };
        const auto arg = [&](size_t index) { return index < args.size() ? args[index].bits : 0u; };
        if (!call.id) return {Kind::IoRecord, create(streams, arg(0), args.size() == 1 ? 4096 : arg(1))};
        if (op == Op::CopyTo || op == Op::BufferedCopy || op == Op::WriteTo) {
            transfer(streams, bytes, id, arg(0), op, arg(1));
            return result(0);
        }
        auto& s = get(id);
        if (call.id == BufferSize) return result(s.capacity);
        if (call.id == UnderlyingStream) return result(s.base);
        switch (op) {
        case Op::Close: close(id, streams, bytes); return result(0);
        case Op::CanTimeout: return result(0);
        case Op::Timeout: throw BadArgument{"System.InvalidOperationException", {}};
        case Op::CanRead: case Op::CanSeek: case Op::CanWrite:
            return result(s.base && streams.invoke(bytes, s.base, op, 0, 0, 0));
        case Op::Flush: flush(s, streams, bytes); return result(0);
        case Op::Length:
            if (s.writing) flush(s, streams, bytes);
            checked(s, streams);
            return result(streams.invoke(bytes, s.base, op, 0, 0, 0));
        case Op::Position: {
            const auto& m = checked(s, streams);
            MemoryStreams::require(m.seekable);
            return result(position(s, m));
        }
        case Op::Move: case Op::Seek: case Op::SetLength: {
            const auto value = args.at(0).numeric().bits;
            if (op == Op::Seek) return result(seek(s, streams, bytes, value, arg(1)));
            if (value > INT32_MAX) throw BadArgument{"System.ArgumentOutOfRangeException", u"value"};
            if (op == Op::Move) seek(s, streams, bytes, value, 0);
            else {
                flush(s, streams, bytes);
                streams.invoke(bytes, s.base, op, value, 0, 0);
            }
            return result(0);
        }
        case Op::ReadByte: {
            const auto data = read(s, streams, bytes, 1);
            return result(data.empty() ? UINT32_MAX : data[0]);
        }
        case Op::WriteByte: write(s, streams, bytes, {static_cast<uint8_t>(arg(0))}, true); return result(0);
        case Op::Read: case Op::Write: case Op::Exact: case Op::ReadSpan: case Op::WriteSpan:
        case Op::AtLeast: case Op::ExactSpan: break;
        default: throw StorageError{3, "invalid buffered stream operation"};
        }
        const bool span = op != Op::Read && op != Op::Write && op != Op::Exact;
        const bool writing = op == Op::Write || op == Op::WriteSpan;
        const auto& view = args.at(0);
        if (span && (view.stack_backed || view.frame || (!writing && view.read_only)))
            throw StorageError{5, "buffered streams require array-backed byte spans"};
        const auto start = span ? view.index : arg(1);
        const auto count = span ? view.count : arg(2);
        if (!span && !arg(0)) throw BadArgument{"System.ArgumentNullException", u"buffer"};
        if (start > INT32_MAX) throw BadArgument{"System.ArgumentOutOfRangeException", u"offset"};
        if (count > INT32_MAX) throw BadArgument{"System.ArgumentOutOfRangeException", u"count"};
        const auto size = arg(0) ? bytes.size(arg(0)) : 0u;
        if (start > size || count > size - start) throw BadArgument{"System.ArgumentException", {}};
        if (count > maximum) throw StorageError{7, "buffered I/O limit"};
        if (writing) {
            Data data(count);
            for (uint32_t i = 0; i < count; ++i) data[i] = bytes.read(arg(0), start + i);
            write(s, streams, bytes, data);
            return result(0);
        }
        const bool exact = op == Op::Exact || op == Op::ExactSpan;
        const auto minimum = op == Op::AtLeast ? arg(1) : exact ? count : 0u;
        if (minimum > count) throw BadArgument{"System.ArgumentOutOfRangeException", u"minimumBytes"};
        if ((op == Op::AtLeast || exact) && !minimum) return result(0);
        const auto data = read(s, streams, bytes, count);
        for (uint32_t i = 0; i < data.size(); ++i) bytes.write(arg(0), start + i, data[i]);
        if (data.size() < minimum && (exact || arg(2))) throw BadArgument{"System.IO.EndOfStreamException", {}};
        return result(data.size());
    }
};

}  // namespace novaclr::vm::typed::io_record

#endif
