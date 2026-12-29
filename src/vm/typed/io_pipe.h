#ifndef NOVACLR_VM_TYPED_IO_PIPE_H
#define NOVACLR_VM_TYPED_IO_PIPE_H

#include "vm/typed/io_record.h"
#include "vm/typed/numbers.h"

namespace novaclr::vm::typed::io_record::pipe_io {

// Only in-memory streams and synchronous writes. Scheduler handles describe
// PipeOptions identities and cannot start a thread or schedule a callback.
class State {
    struct Segment {
        uint32_t buffer, used;
    };
    struct Entry {
        uint32_t owner = 0;
        uint32_t pool = 1, reader = 2, writer = 2;
        uint64_t pause = 65536, resume = 32768;
        uint32_t minimum = 4096, min_read = 1024;
        bool sync = true, leave = false, zero = false, complete = false;
        uint32_t stream = 0;
        uint32_t count = 0;
        std::vector<Segment> segments;
    };
    std::vector<Entry> records_;
    uint32_t defaults_ = 0;
    uint32_t buffers_ = 0;

    uint32_t add(Entry entry) {
        if (records_.size() >= 4096) throw StorageError{7, "pipe record limit"};
        records_.push_back(std::move(entry));
        return static_cast<uint32_t>(records_.size());
    }
    Entry& get(uint32_t id, uint32_t owner) {
        if (!id) throw BadArgument{"System.NullReferenceException", {}};
        if (id > records_.size() || records_[id - 1].owner != owner) throw StorageError{3, "invalid pipe handle"};
        return records_[id - 1];
    }
    static uint32_t size(uint32_t n, uint32_t fallback, std::u16string_view label) {
        if (n == UINT32_MAX) return fallback;
        if (!n || n > INT32_MAX) throw BadArgument{"System.ArgumentOutOfRangeException", label};
        return n;
    }
    static void reset(Entry& entry) {
        entry.complete = false;
        entry.segments.clear();
        entry.count = 0;
    }
    uint32_t create(const Call& call, const std::array<uint64_t, 7>& args) {
        Entry item;
        item.owner = call.owner.token;
        const auto a = static_cast<uint32_t>(args[0]);
        const auto b = static_cast<uint32_t>(args[1]);
        const auto c = static_cast<uint32_t>(args[2]);
        switch (item.owner) {
        case Options:
            if (a) item.pool = a;
            if (b) item.reader = b;
            if (c) item.writer = c;
            if (args[3] != UINT64_MAX) item.pause = args[3];
            if (args[4] != UINT64_MAX) item.resume = args[4];
            if (item.pause > INT64_MAX)
                throw BadArgument{"System.ArgumentOutOfRangeException", u"pauseWriterThreshold"};
            if (item.resume > INT64_MAX || (item.pause && item.resume > item.pause))
                throw BadArgument{"System.ArgumentOutOfRangeException", u"resumeWriterThreshold"};
            if (!item.resume) item.resume = 1;
            if (static_cast<uint32_t>(args[5]) != UINT32_MAX) item.minimum = static_cast<uint32_t>(args[5]);
            item.sync = args[6] != 0;
            break;
        case ReadOptions:
            if (a) item.pool = a;
            item.minimum = size(b, 4096, u"bufferSize");
            item.min_read = size(c, 1024, u"minimumReadSize");
            item.leave = args[3] != 0;
            item.zero = args[4] != 0;
            break;
        case WriteOptions:
            if (a) item.pool = a;
            item.minimum = size(b, 4096, u"minimumBufferSize");
            item.leave = c != 0;
            break;
        case Pair: {
            if (!a && !call.signature.parameters.empty()) throw BadArgument{"System.ArgumentNullException", u"options"};
            Entry input, output;
            input.owner = Input;
            output.owner = Output;
            if (a) output.minimum = get(a, Options).minimum;
            item.reader = add(std::move(input));
            item.writer = add(std::move(output));
            break;
        }
        case Input:
        case Output:
            if (!a) throw BadArgument{"System.ArgumentNullException",
                                      item.owner == Input ? u"readingStream" : u"writingStream"};
            item.stream = a;
            if (b) {
                const auto& options = get(b, item.owner == Input ? ReadOptions : WriteOptions);
                item.leave = options.leave;
                item.minimum = options.minimum;
            }
            break;
        default: throw StorageError{3, "invalid pipe constructor"};
        }
        return add(std::move(item));
    }

public:
    struct Result {
        Number result;
        uint32_t start = 0;
        uint32_t size = 0;
    };
    Result invoke(const Call& call, uint32_t receiver, const std::array<uint64_t, 7>& args,
                  Bytes& bytes, MemoryStreams& streams) {
        const auto op = static_cast<Op>(call.id);
        const auto value = [&](uint64_t bits) { return Result{{call.signature.result.kind, bits}}; };
        if (op == Op::New || op == Op::FromStream) return {{Kind::IoRecord, create(call, args)}};
        if (op == Op::Default) {
            if (!defaults_) {
                Entry item;
                item.owner = Options;
                defaults_ = add(std::move(item));
            }
            return value(defaults_);
        }
        if (op == Op::Inline || op == Op::ThreadPool) return value(op == Op::Inline ? 1 : 2);
        auto& item = get(receiver, call.owner.token);
        const auto n = static_cast<uint32_t>(args[0]);
        switch (op) {
        case Op::PoolRef: return value(item.pool);
        case Op::Segment:
        case Op::Buffer:
        case Op::WriteSize: return value(item.minimum);
        case Op::Pause: return value(item.pause);
        case Op::Resume: return value(item.resume);
        case Op::ReaderScheduler:
        case Op::Reader: return value(item.reader);
        case Op::WriterScheduler:
        case Op::Writer: return value(item.writer);
        case Op::Sync: return value(item.sync);
        case Op::ReadSize: return value(item.min_read);
        case Op::Open: return value(item.leave);
        case Op::Zero: return value(item.zero);
        case Op::CanCount: return value(true);
        case Op::Count: return value(item.count);
        case Op::Complete:
            if (item.complete) return {};
            if (item.stream) {
                if (!n && item.owner == Output) {
                    for (const auto& block : item.segments)
                        if (block.used) streams.invoke(bytes, item.stream, StreamOp::Write, block.buffer, 0, block.used);
                }
                if (!item.leave) streams.invoke(bytes, item.stream, StreamOp::Close, 0, 0, 0);
                reset(item);
            }
            item.count = 0;
            item.complete = true;
            return {};
        case Op::Reset: {
            auto& input = get(item.reader, Input);
            auto& output = get(item.writer, Output);
            if (!input.complete || !output.complete) throw BadArgument{"System.InvalidOperationException", {}};
            reset(input);
            reset(output);
            return {};
        }
        case Op::Allocate: {
            if (item.complete) throw BadArgument{"System.InvalidOperationException", {}};
            if (n > INT32_MAX) throw BadArgument{"System.ArgumentOutOfRangeException", u"sizeHint"};
            const auto needed = std::max(1u, n);
            if (item.segments.empty() ||
                bytes.size(item.segments.back().buffer) - item.segments.back().used < needed) {
                if (buffers_ >= 4096 || needed > 1048576 || item.minimum > 1048576)
                    throw StorageError{7, "pipe buffer limit"};
                uint32_t capacity = 16;
                while (capacity < needed || capacity < item.minimum) capacity *= 2;
                item.segments.push_back({bytes.create(static_cast<int32_t>(capacity)), 0});
                ++buffers_;
            }
            const auto& segment = item.segments.back();
            return {{call.signature.result.kind, segment.buffer}, segment.used, bytes.size(segment.buffer) - segment.used};
        }
        case Op::Advance:
            if (!n) return {};
            if (item.complete || item.segments.empty() ||
                n > bytes.size(item.segments.back().buffer) - item.segments.back().used)
                throw BadArgument{"System.ArgumentOutOfRangeException", u"bytes"};
            if (n > 1048576 - item.count) throw StorageError{7, "pipe data limit"};
            item.segments.back().used += n;
            item.count += n;
            return {};
        default: throw StorageError{3, "invalid pipe operation"};
        }
    }
};
}  // namespace novaclr::vm::typed::io_record::pipe_io

#endif
