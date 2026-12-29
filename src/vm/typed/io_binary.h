#ifndef NOVACLR_VM_TYPED_IO_BINARY_H
#define NOVACLR_VM_TYPED_IO_BINARY_H

#include "vm/typed/decimal_value.h"
#include "vm/typed/io_record.h"
#include "vm/typed/rune.h"

#include <algorithm>
#include <array>
#include <vector>

namespace novaclr::vm::typed::io_record {

// BinaryReader and BinaryWriter retain stream IDs, never array addresses.
// The tagged handle lets a using block dispatch IDisposable without exposing
// arbitrary IoRecord values as disposable objects.
class BinaryStreams {
    using Op = BinaryIO;
    using Stream = MemoryStreams::State;
    // Header collections also use Kind::IoRecord and occupy 0x20/0x21.
    // GC must identify the reader without a method signature to disambiguate it.
    static constexpr uint32_t binary_tag = 0x25000000u;
    static constexpr uint32_t text_limit = 1024 * 1024;

    struct State {
        uint32_t stream = 0;
        uint32_t encoding = 0;
        bool output = false;
        bool leave_open = false;
        bool closed = false;
        std::vector<uint8_t> pending;
        uint32_t decoder = 0;
        uint32_t char_buffer = 0;
        int32_t max_chars_size = 0;
        bool two_bytes_per_char = false;
        bool is_memory_stream = false;
        bool use_fast_utf8 = false;
    };
    std::vector<State> states_;
    uint32_t empty_chars_ = 0;
    uint32_t null_ = 0;

    State& get(uint32_t handle) {
        if (!handle) throw BadArgument{"System.NullReferenceException", {}};
        const auto id = handle ^ binary_tag;
        if (!id || id > states_.size()) throw StorageError{3, "invalid binary I/O handle"};
        return states_[id - 1];
    }

    uint32_t create(MemoryStreams& streams, bool output, uint32_t stream, uint32_t encoding, bool leave_open) {
        if (!stream) throw BadArgument{"System.ArgumentNullException", output ? u"output" : u"input"};
        if (!encoding) throw BadArgument{"System.ArgumentNullException", u"encoding"};
        const auto& s = streams.get(stream);
        if (!s.open || (output ? !s.writable : !s.readable)) throw BadArgument{"System.ArgumentException", {}};
        if (states_.size() == 4096) throw StorageError{7, "binary I/O object limit"};
        State state;
        state.stream = stream;
        state.encoding = encoding;
        state.output = output;
        state.leave_open = leave_open;
        state.is_memory_stream = !s.discard && s.memory_instance;
        state.use_fast_utf8 = output && codec_format(encoding) == CodecFormat::Utf8;
        states_.push_back(std::move(state));
        return binary_tag | static_cast<uint32_t>(states_.size());
    }

    static uint32_t available(const Stream& s) {
        MemoryStreams::check_open(s);
        return s.position < s.length ? s.length - s.position : 0;
    }
    static uint32_t consume(Stream& s, uint32_t n) {
        const auto left = available(s);
        const auto start = s.origin + s.position;
        s.position += std::min(left, n);
        if (n > left) throw BadArgument{"System.IO.EndOfStreamException", {}};
        return start;
    }
    static uint32_t reserve(MemoryStreams& streams, Stream& s, Bytes& bytes, uint32_t n) {
        MemoryStreams::check_open(s);
        MemoryStreams::require(s.writable);
        const auto start = s.origin + s.position;
        streams.grow(s, bytes, s.position + n, s.position > s.length);
        s.position += n;
        return start;
    }

    // Primitive records have little-endian wire order on every host. Check
    // the full fixed-width operation before changing a fixed-size backing array.
    static uint64_t scalar(MemoryStreams& streams, Stream& s, Bytes& bytes, bool output,
                           uint32_t width, uint64_t value) {
        if (output && s.discard) return 0;
        const auto start = output ? reserve(streams, s, bytes, width) : consume(s, width);
        uint64_t result = 0;
        for (uint32_t i = 0; i < width; ++i) {
            if (output) bytes.write(s.buffer, start + i, static_cast<uint8_t>(value >> (i * 8)));
            else result |= uint64_t{bytes.read(s.buffer, start + i)} << (i * 8);
        }
        return result;
    }
    static uint64_t decimal(MemoryStreams& streams, Stream& s, Bytes& bytes, DecimalValues& values,
                            bool output, uint64_t value) {
        if (output && s.discard) return 0;
        const auto start = output ? reserve(streams, s, bytes, 16) : consume(s, 16);
        auto words = output ? values.get(value) : DecimalValues::Bits{};
        for (uint32_t i = 0; i < 16; ++i) {
            const auto shift = (i % 4) * 8;
            if (output) bytes.write(s.buffer, start + i, static_cast<uint8_t>(words[i / 4] >> shift));
            else words[i / 4] |= uint32_t{bytes.read(s.buffer, start + i)} << shift;
        }
        if (output) return 0;
        if ((words[3] & 0x7f00ffffu) || ((words[3] >> 16) & 255) > 28)
            throw BadArgument{"System.IO.IOException", {}};
        return values.from_bits(words).bits;
    }
    static void put_varint(MemoryStreams& streams, Stream& s, Bytes& bytes, uint64_t value) {
        while (value >= 128) {
            scalar(streams, s, bytes, true, 1, value | 128);
            value >>= 7;
        }
        scalar(streams, s, bytes, true, 1, value);
    }
    static uint64_t get_varint(Stream& s, Bytes& bytes, bool wide) {
        uint64_t value = 0;
        const auto last = wide ? 63u : 28u;
        for (uint32_t shift = 0; shift <= last; shift += 7) {
            const auto next = bytes.read(s.buffer, consume(s, 1));
            if (shift == last && next > (wide ? 1 : 15)) break;
            value |= uint64_t{next & 127u} << shift;
            if (next < 128) return value;
        }
        throw BadArgument{"System.FormatException", {}};
    }

    static void write_text(MemoryStreams& streams, Stream& s, Bytes& bytes, uint32_t encoding,
                           std::u16string_view text, bool prefixed) {
        if (text.size() > text_limit) throw StorageError{7, "binary text limit"};
        const auto data = encode_io_text(encoding, text);
        const auto size = static_cast<uint32_t>(data.size());
        if (s.discard) return;
        if (prefixed) put_varint(streams, s, bytes, size);
        const auto start = reserve(streams, s, bytes, size);
        for (uint32_t j = 0; j < size; ++j) bytes.write(s.buffer, start + j, data[j]);
    }
    static uint32_t read_string(Stream& s, Bytes& bytes, uint32_t encoding, StringPool& strings) {
        const auto size = static_cast<uint32_t>(get_varint(s, bytes, false));
        if (size > INT32_MAX) throw BadArgument{"System.IO.IOException", {}};
        if (size > available(s)) throw_short(s);
        if (size > text_limit * 4) throw StorageError{7, "binary text limit"};
        const auto start = consume(s, size);
        std::vector<uint8_t> data(size);
        for (uint32_t j = 0; j < size; ++j) data[j] = bytes.read(s.buffer, start + j);
        return strings.create(decode_io_text(encoding, data, true));
    }
    [[noreturn]] static void throw_short(Stream& s) {
        s.position += available(s);
        throw BadArgument{"System.IO.EndOfStreamException", {}};
    }

    // Read a single encoded character at a time. Do not prefetch a byte from
    // a following binary record. Incomplete decoder input survives short reads.
    static std::u16string read_units(State& state, Stream& s, Bytes& bytes, uint32_t count) {
        std::u16string text;
        if (count > text_limit) throw StorageError{7, "binary character limit"};
        while (text.size() < count && available(s)) {
            auto& prefix = state.pending;
            if (prefix.size() >= 4) throw StorageError{3, "invalid binary decoder state"};
            prefix.push_back(bytes.read(s.buffer, s.origin + s.position++));
            auto unit = decode_io_text(state.encoding, prefix, false);
            if (unit.empty()) continue;
            prefix.clear();
            if (unit.size() > count - text.size()) throw BadArgument{"System.ArgumentException", u"chars"};
            text.append(unit);
        }
        return text;
    }
    static uint32_t character(State& state, Stream& s, Bytes& bytes, Op op) {
        const auto position = s.position;
        std::u16string units;
        try {
            units = read_units(state, s, bytes, 1);
        } catch (...) {
            s.position = position;
            state.pending.clear();
            throw;
        }
        if (op == Op::Peek) s.position = position;
        if (!units.empty()) return units.front();
        if (op == Op::Peek || op == Op::Next) return UINT32_MAX;
        throw BadArgument{"System.IO.EndOfStreamException", {}};
    }

    static void validate_range(bool output, bool byte_array, uint32_t size, uint32_t start, uint32_t count) {
        const auto index = output && byte_array ? u"offset" : u"index";
        if (start > INT32_MAX) throw BadArgument{"System.ArgumentOutOfRangeException", index};
        if (count > INT32_MAX) throw BadArgument{"System.ArgumentOutOfRangeException", u"count"};
        if (start <= size && count <= size - start) return;
        if (output && !byte_array) throw BadArgument{"System.ArgumentOutOfRangeException", index};
        throw BadArgument{"System.ArgumentException", {}};
    }

public:
    static bool is_binary(uint32_t handle) { return (handle & 0xffff0000u) == binary_tag; }
    uint32_t source_stream(uint32_t id) { return get(id).stream; }

    struct LinkedFields {
        uint32_t stream = 0;
        uint32_t encoding = 0;
        uint32_t decoder = 0;
        uint32_t char_buffer = 0;
        int32_t max_chars_size = 0;
        bool output = false;
        bool two_bytes_per_char = false;
        bool is_memory_stream = false;
        bool leave_open = false;
        bool disposed = false;
        bool use_fast_utf8 = false;
    };

    uint32_t allocate_linked(bool output) {
        if (states_.size() >= 4096) throw StorageError{7, "binary I/O object limit"};
        State state;
        state.output = output;
        states_.push_back(std::move(state));
        return binary_tag | static_cast<uint32_t>(states_.size());
    }

    void rollback_linked(uint32_t handle) {
        const auto id = handle ^ binary_tag;
        if (id && id == states_.size()) states_.pop_back();
    }

    bool is_writer(uint32_t handle) { return get(handle).output; }

    LinkedFields read_linked(uint32_t handle) {
        const auto& s = get(handle);
        return {s.stream, s.encoding, s.decoder, s.char_buffer, s.max_chars_size,
                s.output, s.two_bytes_per_char, s.is_memory_stream, s.leave_open,
                s.closed, s.use_fast_utf8};
    }

    void write_linked(uint32_t handle, const LinkedFields& f) {
        auto& s = get(handle);
        if (s.output != f.output) throw StorageError{3, "wrong binary I/O receiver"};
        s.stream = f.stream;
        s.encoding = f.encoding;
        s.decoder = f.decoder;
        s.char_buffer = f.char_buffer;
        s.max_chars_size = f.max_chars_size;
        s.two_bytes_per_char = f.two_bytes_per_char;
        s.is_memory_stream = f.is_memory_stream;
        s.leave_open = f.leave_open;
        s.closed = f.disposed;
        s.use_fast_utf8 = f.use_fast_utf8;
    }

    std::vector<uint8_t>& decoder_pending(uint32_t handle) { return get(handle).pending; }

    uint32_t null_writer(MemoryStreams& streams) {
        if (!null_) null_ = create(streams, true, streams.null_stream(), shared_utf8_encoding(), true);
        return null_;
    }

    void close(MemoryStreams& streams, uint32_t handle) {
        auto& state = get(handle);
        auto& stream = streams.get(state.stream);
        if (!state.leave_open && !stream.discard) stream.open = false;
        state.closed = true;
    }

    template<class Args>
    Number invoke(MemoryStreams& streams, Bytes& bytes, Chars& chars, StringPool& strings, DecimalValues& decimals,
                  const Call& call, uint32_t handle, const Args& args) {
        const bool output = call.owner == binary_writer;
        const auto first = args.empty() ? 0u : args[0].bits;
        if (!call.id) {
            const auto encoding = args.size() > 1 ? args[1].bits : shared_utf8_encoding();
            return {Kind::IoRecord, create(streams, output, first, encoding, args.size() == 3 && args[2].bits)};
        }
        auto& state = get(handle);
        if (output != state.output) throw StorageError{3, "wrong binary I/O receiver"};
        auto& s = streams.get(state.stream);
        const auto op = static_cast<Op>(call.id);
        const auto result = [&](uint64_t bits) { return Number{call.signature.result.kind, bits}; };
        if (op == Op::Base) return result(state.stream);
        if (op == Op::Close) {
            close(streams, handle);
            return result(0);
        }
        if (op == Op::Flush) return result(streams.invoke(bytes, state.stream, StreamOp::Flush, 0, 0, 0));
        if (op == Op::Seek) {
            const auto offset = first & 0x80000000u ? (UINT64_C(0xffffffff00000000) | first) : uint64_t{first};
            return result(streams.invoke(bytes, state.stream, StreamOp::Seek, offset, args.at(1).bits, 0));
        }
        const auto value = args.empty() ? uint64_t{0} : args[0].numeric().bits;
        if (op == Op::Half) return result(scalar(streams, s, bytes, output, 2, value));
        if (op == Op::Decimal) return result(decimal(streams, s, bytes, decimals, output, value));
        if (op >= Op::Scalar) {
            const auto index = call.id - static_cast<uint32_t>(Op::Scalar);
            if (index >= std::size(binary_scalars)) throw StorageError{3, "invalid binary scalar"};
            const auto& item = binary_scalars[index];
            // Multi-byte primitive reads on MemoryStream use its internal
            // fixed-width path even after closing a leave-open BinaryReader.
            if (item.size > 1) {
                const auto bits = scalar(streams, s, bytes, output, item.size, value);
                return result(item.tag == 6 && (bits & 0x8000) ? bits | 0xffff0000u : bits);
            }
        }
        if (op == Op::ReadBytes || op == Op::ReadChars)
            MemoryStreams::range(first > INT32_MAX, u"count");
        if (!output && state.closed) throw BadArgument{"System.ObjectDisposedException", {}};
        if (op >= Op::Scalar) {
            const auto& item = binary_scalars[call.id - static_cast<uint32_t>(Op::Scalar)];
            if (item.tag == 3) {
                if (!output) return result(character(state, s, bytes, op));
                const auto unit = static_cast<char16_t>(first);
                if (unit >= 0xd800 && unit <= 0xdfff) throw BadArgument{"System.ArgumentException", {}};
                write_text(streams, s, bytes, state.encoding, {&unit, 1}, false);
                return result(0);
            }
            auto bits = scalar(streams, s, bytes, output, 1, item.tag == 2 ? static_cast<uint64_t>(first != 0) : value);
            if (item.tag == 2) bits = bits != 0;
            if (item.tag == 4 && (bits & 0x80)) bits |= 0xffffff00u;
            return result(bits);
        }
        if (op == Op::Var32 || op == Op::Var64) {
            if (!output) return result(get_varint(s, bytes, op == Op::Var64));
            put_varint(streams, s, bytes, op == Op::Var32 ? first : value);
            return result(0);
        }
        if (op == Op::String) {
            if (!output) return result(read_string(s, bytes, state.encoding, strings));
            if (!first) throw BadArgument{"System.ArgumentNullException", u"value"};
            write_text(streams, s, bytes, state.encoding, strings.text(first), true);
            return result(0);
        }
        if (op == Op::Peek && !s.seekable) return result(UINT32_MAX);
        if (op == Op::Peek || op == Op::Next) return result(character(state, s, bytes, op));
        if (op == Op::ReadBytes) {
            const auto n = std::min(first, available(s));
            const auto target = streams.allocate(bytes, n);
            MemoryStreams::copy(bytes, s.buffer, s.origin + s.position, target, 0, n);
            s.position += n;
            return result(target);
        }
        if (op == Op::ReadChars) {
            if (!first) {
                if (!empty_chars_) empty_chars_ = chars.create(0);
                return result(empty_chars_);
            }
            return result(chars.create(read_units(state, s, bytes, first)));
        }

        const bool byte_array = op == Op::Bytes || op == Op::ByteRange || op == Op::ByteSpan || op == Op::Exact;
        const auto& view = args.at(0);
        uint32_t start = 0, count = 0;
        if (op == Op::ByteSpan || op == Op::CharSpan || op == Op::Exact) {
            if (view.stack_backed || view.frame || (!output && view.read_only))
                throw StorageError{5, "binary I/O requires an array-backed span"};
            start = view.index;
            count = view.count;
        } else {
            if (!first) throw BadArgument{"System.ArgumentNullException", output && !byte_array ? u"chars" : u"buffer"};
            const auto size = byte_array ? bytes.size(first) : chars.size(first);
            if (op == Op::Bytes || op == Op::Chars) count = size;
            else {
                start = args.at(1).bits;
                count = args.at(2).bits;
                validate_range(output, byte_array, size, start, count);
            }
        }
        if (byte_array) {
            const auto action = output ? StreamOp::WriteSpan : op == Op::Exact ? StreamOp::ExactSpan : StreamOp::ReadSpan;
            return result(streams.span_io(bytes, state.stream, action, first, start, count, 0, true));
        }
        if (output) {
            write_text(streams, s, bytes, state.encoding, chars.view(first, start, count, strings), false);
            return result(0);
        }
        const auto units = read_units(state, s, bytes, count);
        if (!units.empty()) chars.copy(first, start, units);
        return result(units.size());
    }
};

}  // namespace novaclr::vm::typed::io_record

#endif
