#ifndef NOVACLR_VM_TYPED_IO_COMPRESSION_H
#define NOVACLR_VM_TYPED_IO_COMPRESSION_H

#include "vm/typed/io_deflate.h"
#include "vm/typed/io_record.h"

namespace novaclr::vm::typed::io_record {

// A compression wrapper can only own an invocation-local MemoryStream or
// Stream.Null. Its input is decoded lazily on first read. The in-memory
// backend does not escape into files, OS codecs or host-owned buffers.
class CompressionStreams {
    using Format = deflate::Format;
    using Buffer = deflate::Buffer;
    using Op = StreamOp;
    using Memory = MemoryStreams::State;
    static constexpr uint32_t tag = 0x40000000u;
    static constexpr uint32_t wrapper = 0x08000000u;
    static constexpr uint32_t pool_limit = 16u * 1024 * 1024;
    struct State {
        uint32_t base = 0;
        Format format = Format::Raw;
        bool writing = false, leave_open = false, closed = false;
        bool started = false, decoded = false;
        uint32_t level = 6, strategy = 0, cursor = 0;
        Buffer data;
    };
    std::vector<State> states_;
    std::vector<uint32_t> wrappers_;
    uint32_t used_ = 0;

    State& get(uint32_t handle) {
        if (!handle) throw BadArgument{"System.NullReferenceException", {}};
        if (!is_compressed(handle)) throw StorageError{3, "invalid compression handle"};
        if (handle & wrapper) {
            const uint32_t slot = handle & ~(tag | wrapper);
            if (!slot || slot > wrappers_.size()) throw StorageError{3, "invalid compression wrapper"};
            handle = wrappers_[slot - 1];
        }
        const uint32_t id = handle ^ tag;
        if (!id || id > states_.size()) throw StorageError{3, "invalid compression stream"};
        return states_[id - 1];
    }
    static void open(const State& s) {
        if (s.closed) throw BadArgument{"System.ObjectDisposedException", {}};
    }
    static void mode(const State& s, bool writing) {
        if (s.writing != writing) throw BadArgument{"System.InvalidOperationException", {}};
        open(s);
    }
    static Format format(Type owner) {
        if (owner == raw_stream) return Format::Raw;
        if (owner == gzip_stream) return Format::Gzip;
        if (owner == zlib_stream) return Format::Zlib;
        throw StorageError{3, "invalid compression type"};
    }

    uint32_t create(const Call& call, MemoryStreams& streams, Records& records,
                    uint32_t base, uint32_t option, bool leave) {
        if (!base) throw BadArgument{"System.ArgumentNullException", u"stream"};
        if (!MemoryStreams::is_stream(base)) throw StorageError{5, "nested compression requires a stream adapter"};
        auto& memory = streams.get(base);
        State s;
        s.base = base;
        s.format = format(call.owner);
        s.leave_open = leave;
        const auto op = static_cast<CompressionOp>(call.id);
        if (op == CompressionOp::Mode) {
            if (option > 1) throw BadArgument{"System.ArgumentException", u"mode"};
            s.writing = option == 1;
        } else {
            s.writing = true;
            if (op == CompressionOp::Options) {
                if (!option) throw BadArgument{"System.ArgumentNullException", u"compressionOptions"};
                const auto settings = records.compression_options(option);
                s.level = settings[0] == UINT32_MAX ? 6 : settings[0];
                s.strategy = settings[1];
            } else {
                constexpr uint32_t levels[] = {6, 1, 0, 9};
                if (option >= std::size(levels))
                    throw BadArgument{"System.ArgumentOutOfRangeException", u"compressionLevel"};
                s.level = levels[option];
            }
        }
        if (!memory.open || (s.writing ? !memory.writable : !memory.readable))
            throw BadArgument{"System.ArgumentException", u"stream"};
        if (states_.size() >= 1024) throw StorageError{7, "compression stream limit"};
        states_.push_back(std::move(s));
        return tag | static_cast<uint32_t>(states_.size());
    }

    static void emit(MemoryStreams& streams, Bytes& bytes, Memory& dst, const Buffer& block) {
        if (dst.discard || block.empty()) return;
        MemoryStreams::check_open(dst);
        MemoryStreams::require(dst.writable);
        const auto size = static_cast<uint32_t>(block.size());
        streams.grow(dst, bytes, dst.position + size, dst.position > dst.length);
        for (uint32_t i = 0; i < size; ++i)
            bytes.write(dst.buffer, dst.origin + dst.position + i, block[i]);
        dst.position += size;
    }
    void write(State& s, MemoryStreams& streams, Bytes& bytes, uint32_t count,
               uint32_t array, uint32_t start, uint8_t byte = 0) {
        mode(s, true);
        if (count > deflate::max_size - s.data.size() || count > pool_limit - used_) deflate::limit();
        if (!count) return;
        if (!s.started) {
            emit(streams, bytes, streams.get(s.base), deflate::header(s.format, s.level));
            s.started = true;
        }
        if (array) {
            for (uint32_t j = 0; j < count; ++j) s.data.push_back(bytes.read(array, start + j));
        } else if (count == 1) {
            s.data.push_back(byte);
        } else {
            throw StorageError{3, "missing compression input"};
        }
        used_ += count;
    }
    static void flush(State& s, MemoryStreams& streams, Bytes& bytes, bool final_block) {
        open(s);
        if (!s.writing || !s.started || (!final_block && s.cursor == s.data.size())) return;
        const auto block = deflate::encode(s.format, s.data, s.cursor, final_block, s.level, s.strategy);
        emit(streams, bytes, streams.get(s.base), block);
        s.cursor = static_cast<uint32_t>(s.data.size());
    }
    void release(State& s, MemoryStreams& streams) {
        if (!s.leave_open) {
            auto& base = streams.get(s.base);
            if (!base.discard) base.open = false;
        }
        // The wrapper drops its reference even when leaveOpen keeps the base usable.
        s.base = 0;
        s.closed = true;
        used_ -= static_cast<uint32_t>(s.data.size());
        Buffer{}.swap(s.data);
    }
    void decode(State& s, MemoryStreams& streams, Bytes& bytes) {
        mode(s, false);
        if (s.decoded) return;
        auto& base = streams.get(s.base);
        MemoryStreams::check_open(base);
        const auto n = base.length > base.position ? base.length - base.position : 0u;
        if (n > deflate::max_size) deflate::limit();
        Buffer source(n);
        for (uint32_t i = 0; i < n; ++i) source[i] = bytes.read(base.buffer, base.origin + base.position + i);
        Buffer result;
        const auto consumed = deflate::Inflater(source, result, pool_limit - used_).read(s.format);
        base.position += consumed;
        used_ += static_cast<uint32_t>(result.size());
        s.data = std::move(result);
        s.decoded = true;
    }
    static uint32_t remaining(const State& s) {
        return static_cast<uint32_t>(s.data.size()) - s.cursor;
    }
    static void validate_buffer(Bytes& bytes, uint32_t array, uint32_t start, uint32_t count, bool span) {
        if (!span && !array) throw BadArgument{"System.ArgumentNullException", u"buffer"};
        if (start > INT32_MAX) throw BadArgument{"System.ArgumentOutOfRangeException", u"offset"};
        if (count > INT32_MAX) throw BadArgument{"System.ArgumentOutOfRangeException", u"count"};
        const auto size = array ? bytes.size(array) : 0u;
        if (start > size || count > size - start) {
            if (span) throw StorageError{3, "invalid compression span"};
            throw BadArgument{"System.ArgumentException", {}};
        }
    }
    void transfer(MemoryStreams& streams, Bytes& bytes, uint32_t source, uint32_t target,
                  Op op, uint32_t buffer_size) {
        if (!target) throw BadArgument{"System.ArgumentNullException", op == Op::WriteTo ? u"stream" : u"destination"};
        if (op == Op::BufferedCopy && (!buffer_size || buffer_size > INT32_MAX))
            throw BadArgument{"System.ArgumentOutOfRangeException", u"bufferSize"};
        if (!is_compressed(source)) {
            auto& src = streams.get(source);
            auto& dst = get(target);
            MemoryStreams::check_open(src);
            MemoryStreams::require(src.readable);
            open(dst);
            if (!dst.writing && op != Op::WriteTo) throw BadArgument{"System.NotSupportedException", {}};
            const auto start = op == Op::WriteTo ? 0u : src.position;
            const auto n = src.length > start ? src.length - start : 0u;
            if (op != Op::WriteTo) src.position += n;
            write(dst, streams, bytes, n, src.buffer, src.origin + start);
            return;
        }
        auto& src = get(source);
        if (is_compressed(target)) {
            auto& dst = get(target);
            open(dst);
            if (!dst.writing) throw BadArgument{"System.NotSupportedException", {}};
            decode(src, streams, bytes);
            const auto n = remaining(src);
            if (n > deflate::max_size - dst.data.size() || n > pool_limit - used_) deflate::limit();
            if (n && !dst.started) {
                emit(streams, bytes, streams.get(dst.base), deflate::header(dst.format, dst.level));
                dst.started = true;
            }
            dst.data.insert(dst.data.end(), src.data.begin() + src.cursor, src.data.end());
            used_ += n;
            src.cursor += n;
        } else {
            auto& dst = streams.get(target);
            MemoryStreams::check_open(dst);
            MemoryStreams::require(dst.writable);
            decode(src, streams, bytes);
            if (!dst.discard) {
                const auto n = remaining(src);
                if (n) streams.grow(dst, bytes, dst.position + n, dst.position > dst.length);
                for (uint32_t i = 0; i < n; ++i)
                    bytes.write(dst.buffer, dst.origin + dst.position + i, src.data[src.cursor + i]);
                dst.position += n;
            }
            src.cursor = static_cast<uint32_t>(src.data.size());
        }
    }

public:
    static bool is_compressed(uint32_t handle) { return (handle & 0xf0000000u) == tag; }
    uint32_t source_stream(uint32_t handle) { return get(handle).base; }
    bool is_synchronized(uint32_t handle) {
        get(handle);
        return (handle & wrapper) != 0;
    }
    uint32_t allocate_wrapper() { return StreamWrapperSlots::allocate(wrappers_, tag | wrapper); }
    void store_wrapper(uint32_t self, uint32_t inner) {
        if (is_synchronized(inner)) throw StorageError{3, "nested compressed stream wrapper"};
        StreamWrapperSlots::store(wrappers_, tag | wrapper, self, inner);
    }
    void close(MemoryStreams& streams, Bytes& bytes, uint32_t handle) {
        auto& s = get(handle);
        if (s.closed) return;
        try {
            flush(s, streams, bytes, true);
        } catch (const BadArgument& error) {
            release(s, streams);
            throw StorageError{6, error.type};
        }
        release(s, streams);
    }

    template<class Args>
    Number invoke(const Call& call, MemoryStreams& streams, Bytes& bytes, Records& records,
                  uint32_t handle, const Args& args) {
        const auto result = [&](uint32_t n) { return Number{call.signature.result.kind, n}; };
        if (record_constructor(call))
            return {Kind::IoRecord, create(call, streams, records, args.at(0).bits, args.at(1).bits,
                                           args.size() == 3 && args[2].bits)};
        const auto op = static_cast<Op>(call.id);
        const auto first = args.empty() ? 0u : args[0].bits;
        if (op == Op::CopyTo || op == Op::BufferedCopy || op == Op::WriteTo) {
            transfer(streams, bytes, handle, first, op, args.size() > 1 ? args[1].bits : 0);
            return result(0);
        }
        auto& s = get(handle);
        if (compression_type(call.owner) && format(call.owner) != s.format)
            throw StorageError{3, "compression type mismatch"};
        if (call.id == static_cast<uint32_t>(CompressionOp::Base)) return result(s.base);
        switch (op) {
        case Op::Close: close(streams, bytes, handle); return result(0);
        case Op::Flush: flush(s, streams, bytes, false); return result(0);
        case Op::CanRead:
            return result(!s.closed && !s.writing && streams.get(s.base).open);
        case Op::CanWrite:
            return result(!s.closed && s.writing && streams.get(s.base).open);
        case Op::CanTimeout: case Op::CanSeek: return result(0);
        case Op::Timeout: throw BadArgument{"System.InvalidOperationException", {}};
        case Op::Length: case Op::Position: case Op::Move: case Op::Seek: case Op::SetLength:
            throw BadArgument{"System.NotSupportedException", {}};
        case Op::ReadByte:
            decode(s, streams, bytes);
            return result(remaining(s) ? s.data[s.cursor++] : UINT32_MAX);
        case Op::WriteByte:
            write(s, streams, bytes, 1, 0, 0, static_cast<uint8_t>(first));
            return result(0);
        case Op::Read: case Op::Write: case Op::Exact: case Op::ReadSpan: case Op::WriteSpan:
        case Op::AtLeast: case Op::ExactSpan:
            break;
        default: throw StorageError{3, "invalid compression operation"};
        }
        const bool span = op != Op::Read && op != Op::Write && op != Op::Exact;
        const bool writing = op == Op::Write || op == Op::WriteSpan;
        const auto& view = args.at(0);
        if (span && (view.stack_backed || view.frame || (!writing && view.read_only)))
            throw StorageError{5, "compression requires an array-backed byte span"};
        const auto start = span ? view.index : args.at(1).bits;
        const auto count = span ? view.count : args.at(2).bits;
        validate_buffer(bytes, first, start, count, span);
        if (writing) {
            write(s, streams, bytes, count, first, start);
            return result(0);
        }
        const bool exact = op == Op::Exact || op == Op::ExactSpan;
        const auto minimum = op == Op::AtLeast ? args.at(1).bits : exact ? count : 0u;
        if (minimum > count) throw BadArgument{"System.ArgumentOutOfRangeException", u"minimumBytes"};
        if ((op == Op::AtLeast || exact) && !minimum) return result(0);
        decode(s, streams, bytes);
        const auto n = std::min(remaining(s), count);
        for (uint32_t i = 0; i < n; ++i) bytes.write(first, start + i, s.data[s.cursor + i]);
        s.cursor += n;
        if (n < minimum && (exact || args.at(2).bits))
            throw BadArgument{"System.IO.EndOfStreamException", {}};
        return result(n);
    }
};

}  // namespace novaclr::vm::typed::io_record

#endif
