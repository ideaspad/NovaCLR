#ifndef NOVACLR_VM_TYPED_IO_DEFLATE_H
#define NOVACLR_VM_TYPED_IO_DEFLATE_H

#include "vm/typed/storage.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace novaclr::vm::typed::io_record::deflate {

// RFC 1950, 1951 and 1952. Inputs come only from a checked in-memory stream.
// Bounds apply to both the initial input and the total expanded size, including
// all concatenated gzip members. Do not reserve based on untrusted ISIZE.
using Buffer = std::vector<uint8_t>;
enum class Format { Raw, Gzip, Zlib };
inline constexpr uint32_t max_size = 4u * 1024 * 1024;

[[noreturn]] inline void invalid() { throw StorageError{6, "System.IO.InvalidDataException"}; }
[[noreturn]] inline void limit() { throw StorageError{7, "compression buffer budget"}; }

inline uint32_t crc32(const Buffer& data, size_t start, size_t end) {
    static constexpr auto table = []() {
        std::array<uint32_t, 256> values{};
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t value = i;
            for (unsigned j = 0; j < 8; ++j) value = (value >> 1) ^ ((value & 1) ? 0xedb88320u : 0u);
            values[i] = value;
        }
        return values;
    }();
    uint32_t crc = UINT32_MAX;
    for (size_t i = start; i < end; ++i) crc = (crc >> 8) ^ table[(crc ^ data[i]) & 255];
    return ~crc;
}

inline uint32_t adler32(const Buffer& data) {
    uint32_t a = 1, b = 0;
    for (uint8_t byte : data) {
        a = (a + byte) % 65521u;
        b = (b + a) % 65521u;
    }
    return (b << 16) | a;
}

inline constexpr uint16_t length_base[] = {
    3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
    35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258
};
inline constexpr uint16_t distance_base[] = {
    1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129,
    193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145,
    8193, 12289, 16385, 24577
};
inline uint32_t length_bits(uint32_t slot) {
    return slot < 8 || slot == 28 ? 0 : slot / 4 - 1;
}
inline uint32_t distance_bits(uint32_t slot) {
    return slot < 4 ? 0 : slot / 2 - 1;
}

struct EndOfInput {};

class Input {
    const Buffer& data_;
    size_t bits_ = 0;
public:
    explicit Input(const Buffer& data) : data_(data) {}
    size_t position() const { return bits_ / 8; }
    void align() { bits_ = (bits_ + 7) & ~size_t{7}; }

    uint32_t read(uint32_t count) {
        if (count > 32) invalid();
        if (count > data_.size() * 8 - bits_) throw EndOfInput{};
        uint32_t value = 0;
        for (uint32_t shift = 0; shift < count;) {
            const auto offset = static_cast<uint32_t>(bits_ % 8);
            const auto take = std::min(8u - offset, count - shift);
            const uint32_t low = (data_[position()] >> offset) & ((1u << take) - 1);
            value |= low << shift;
            shift += take;
            bits_ += take;
        }
        return value;
    }
};

// Canonical codes of the same width are contiguous and sorted by symbol.
// DEFLATE transmits codes most-significant bit first, unlike the extra bits.
class Codes {
    uint32_t counts_[16]{};
    uint16_t symbols_[288]{};
    uint32_t longest_ = 0;
public:
    Codes(const uint8_t* sizes, uint32_t n, bool code_lengths = false) {
        if (n > 288) invalid();
        for (uint32_t j = 0; j < n; ++j) {
            if (sizes[j] > 15) invalid();
            if (sizes[j]) ++counts_[sizes[j]];
        }
        uint32_t free = 1, cursor = 0;
        uint32_t offsets[16]{};
        for (uint32_t width = 1; width <= 15; ++width) {
            free *= 2;
            if (counts_[width] > free) invalid();
            if (counts_[width]) longest_ = width;
            free -= counts_[width];
            offsets[width] = cursor;
            cursor += counts_[width];
        }
        if (free && (code_lengths || longest_ > 1)) invalid();
        for (uint32_t j = 0; j < n; ++j) {
            if (sizes[j]) symbols_[offsets[sizes[j]]++] = static_cast<uint16_t>(j);
        }
    }
    uint32_t next(Input& in) const {
        uint32_t code = 0, start = 0;
        for (uint32_t i = 1; i <= longest_; ++i) {
            code = code * 2 + in.read(1);
            if (code < counts_[i]) return symbols_[start + code];
            code -= counts_[i];
            start += counts_[i];
        }
        invalid();
    }
};

class Inflater {
    Input in_;
    const Buffer& source_;
    Buffer& out_;
    size_t member_ = 0;
    size_t budget_;
    uint32_t blocks_ = 0;
    uint32_t window_ = 32768;

    void symbols(const Codes& literals, const Codes& distances) {
        for (;;) {
            const auto code = literals.next(in_);
            if (code == 256) return;
            if (code < 256) {
                if (out_.size() == budget_) limit();
                out_.push_back(static_cast<uint8_t>(code));
                continue;
            }
            if (code > 285) invalid();
            const auto length_slot = code - 257;
            const uint32_t length = length_base[length_slot] + in_.read(length_bits(length_slot));
            const auto distance_slot = distances.next(in_);
            if (distance_slot >= 30) invalid();
            const uint32_t distance = distance_base[distance_slot] + in_.read(distance_bits(distance_slot));
            if (distance > window_ || distance > out_.size() - member_) invalid();
            if (length > budget_ - out_.size()) limit();
            // Backreferences may overlap, including runs with distance one.
            for (uint32_t j = 0; j < length; ++j) {
                const auto byte = out_[out_.size() - distance];
                out_.push_back(byte);
            }
        }
    }
    void fixed() {
        static const Codes literals = []() {
            uint8_t sizes[288]{};
            for (uint32_t j = 0; j < 288; ++j)
                sizes[j] = j < 144 ? 8 : j < 256 ? 9 : j < 280 ? 7 : 8;
            return Codes(sizes, 288);
        }();
        static const Codes distances = []() {
            uint8_t sizes[32]{};
            for (auto& size : sizes) size = 5;
            return Codes(sizes, 32);
        }();
        symbols(literals, distances);
    }
    void dynamic() {
        const auto literals = in_.read(5) + 257;
        const auto distances = in_.read(5) + 1;
        const auto lengths = in_.read(4) + 4;
        if (literals > 286 || distances > 30) invalid();
        constexpr uint8_t order[] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
        uint8_t widths[19]{};
        for (uint32_t j = 0; j < lengths; ++j) widths[order[j]] = static_cast<uint8_t>(in_.read(3));
        const Codes codes(widths, 19, true);
        uint8_t sizes[316]{};
        const auto total = literals + distances;
        uint32_t pos = 0;
        while (pos < total) {
            const auto width = codes.next(in_);
            if (width < 16) {
                sizes[pos++] = static_cast<uint8_t>(width);
                continue;
            }
            if (width == 16 && !pos) invalid();
            const auto repeat = width == 16 ? 3 + in_.read(2) :
                                width == 17 ? 3 + in_.read(3) : 11 + in_.read(7);
            if (repeat > total - pos) invalid();
            const uint8_t previous = width == 16 ? sizes[pos - 1] : 0;
            for (uint32_t j = 0; j < repeat; ++j) sizes[pos++] = previous;
        }
        if (!sizes[256]) invalid();
        symbols(Codes(sizes, literals), Codes(sizes + literals, distances));
    }
    void body() {
        bool final_block;
        do {
            if (++blocks_ > 65536) limit();
            final_block = in_.read(1) != 0;
            const auto kind = in_.read(2);
            if (!kind) {
                in_.align();
                const auto size = in_.read(16);
                if ((size ^ in_.read(16)) != 65535) invalid();
                if (size > budget_ - out_.size()) limit();
                for (uint32_t j = 0; j < size; ++j) out_.push_back(static_cast<uint8_t>(in_.read(8)));
            } else if (kind == 1) fixed();
            else if (kind == 2) dynamic();
            else invalid();
        } while (!final_block);
        in_.align();
    }
    void gzip() {
        const auto start = in_.position();
        if (in_.read(16) != 0x8b1f || in_.read(8) != 8) invalid();
        const auto flags = in_.read(8);
        if (flags & 0xe0) invalid();
        in_.read(32);
        in_.read(16);
        if (flags & 4) {
            const auto size = in_.read(16);
            for (uint32_t j = 0; j < size; ++j) in_.read(8);
        }
        if (flags & 8) while (in_.read(8)) {}
        if (flags & 16) while (in_.read(8)) {}
        if (flags & 2) {
            const auto crc = crc32(source_, start, in_.position());
            if (in_.read(16) != (crc & 65535)) invalid();
        }
        member_ = out_.size();
        body();
        if (in_.read(32) != crc32(out_, member_, out_.size()) ||
            in_.read(32) != out_.size() - member_) invalid();
    }
    void zlib() {
        const auto cmf = in_.read(8);
        const auto flags = in_.read(8);
        if ((cmf & 15) != 8 || (cmf >> 4) > 7 || (flags & 32) || ((cmf << 8) + flags) % 31) invalid();
        window_ = 256u << (cmf >> 4);
        body();
        const auto sum = adler32(out_);
        for (int shift = 24; shift >= 0; shift -= 8) {
            if (in_.read(8) != ((sum >> shift) & 255)) invalid();
        }
    }

public:
    Inflater(const Buffer& source, Buffer& out, uint32_t budget = max_size)
        : in_(source), source_(source), out_(out), budget_(std::min(max_size, budget)) {
        if (source.size() > max_size || !out.empty()) limit();
    }
    uint32_t read(Format format) {
        try {
            if (format == Format::Gzip) {
                do {
                    gzip();
                } while (source_.size() - in_.position() >= 2 && source_[in_.position()] == 0x1f &&
                         source_[in_.position() + 1] == 0x8b);
            } else if (format == Format::Zlib) zlib();
            else body();
            return static_cast<uint32_t>(in_.position());
        } catch (const EndOfInput&) {
            // Stream reads stop on a short underlying source. Already decoded
            // bytes remain available; malformed symbols and checksums still fail.
            return static_cast<uint32_t>(source_.size());
        }
    }
};

class Output {
    Buffer bytes_;
    unsigned used_ = 0;

public:
    void write(uint32_t value, uint32_t count) {
        while (count) {
            if (!used_) bytes_.push_back(0);
            const auto n = std::min(8u - used_, count);
            bytes_.back() |= static_cast<uint8_t>((value & ((1u << n) - 1)) << used_);
            used_ = (used_ + n) % 8;
            value >>= n;
            count -= n;
        }
    }
    void code(uint32_t value, uint32_t count) {
        while (count) write(value >> --count, 1);
    }
    void literal(uint32_t value) {
        if (value <= 143) code(value + 48, 8);
        else if (value <= 255) code(value - 144 + 400, 9);
        else if (value <= 279) code(value - 256, 7);
        else code(value - 280 + 192, 8);
    }
    void match(uint32_t length, uint32_t distance) {
        uint32_t l = 0, d = 0;
        while (l < 28 && length_base[l + 1] <= length) ++l;
        while (d < 29 && distance_base[d + 1] <= distance) ++d;
        literal(257 + l);
        write(length - length_base[l], length_bits(l));
        code(d, 5);
        write(distance - distance_base[d], distance_bits(d));
    }

    void stored(const Buffer& data, size_t start, bool final_block) {
        do {
            const auto n = static_cast<uint32_t>(std::min<size_t>(65535, data.size() - start));
            write(final_block && start + n == data.size() ? 1u : 0u, 3);
            used_ = 0;
            write(n, 16);
            write(n ^ 65535u, 16);
            bytes_.insert(bytes_.end(), data.begin() + start, data.begin() + start + n);
            start += n;
        } while (start < data.size());
    }

    // Fixed codes with a bounded LZ77 hash chain. Increasing compression
    // levels increase the match search effort, never the 32 KiB window.
    void fixed(const Buffer& data, uint32_t start, bool final_block, uint32_t level, uint32_t strategy) {
        write(final_block ? 3u : 2u, 3);
        const uint32_t size = static_cast<uint32_t>(data.size());
        const uint32_t depth = level <= 1 ? 1 : level < 6 ? 4 : level < 9 ? 12 : 32;
        const bool search = strategy != 2 && strategy != 3 && size - start >= 3;
        const uint32_t slots = size - start < 256 ? 256 : 32768;
        std::vector<uint32_t> heads(search ? slots : 0, UINT32_MAX);
        std::vector<uint32_t> prior(search ? slots : 0, UINT32_MAX);
        const auto link = [&](uint32_t pos) {
            const auto key = ((data[pos] * 251u + data[pos + 1]) * 251u + data[pos + 2]) % slots;
            const auto last = heads[key];
            prior[pos % slots] = last;
            heads[key] = pos;
            return last;
        };
        uint32_t pos = start;
        while (pos < size) {
            const auto maximum = std::min(258u, size - pos);
            uint32_t best = 0, distance = 0;
            if (maximum >= 3 && strategy != 2) {
                uint32_t candidate = search ? link(pos) : pos == start ? UINT32_MAX : pos - 1;
                for (uint32_t j = 0; j < depth && candidate < pos && pos - candidate <= 32768; ++j) {
                    uint32_t length = 0;
                    while (length < maximum && data[candidate + length] == data[pos + length]) ++length;
                    if (length > best) {
                        best = length;
                        distance = pos - candidate;
                    }
                    if (best == maximum || !search || pos - candidate == 32768) break;
                    candidate = prior[candidate % slots];
                }
            }
            if (best >= (strategy == 1 ? 6u : 3u)) {
                match(best, distance);
                if (search) {
                    for (uint32_t j = 1; j < best && pos + j + 2 < size; ++j) link(pos + j);
                }
                pos += best;
            } else {
                literal(data[pos++]);
            }
        }
        literal(256);
    }
    Buffer finish(const Buffer& data, bool final_block) {
        // A non-final flush terminates on a byte boundary with an empty
        // stored block, so a later call can append an independent block.
        if (!final_block) stored(data, data.size(), false);
        return std::move(bytes_);
    }
};

inline Buffer header(Format format, uint32_t level) {
    if (format == Format::Gzip) {
        const uint8_t flags = level == 9 ? 2 : level <= 1 ? 4 : 0;
        return {31, 139, 8, 0, 0, 0, 0, 0, flags,
#if defined(_WIN32)
                10
#else
                3
#endif
        };
    }
    if (format == Format::Zlib) {
        const uint8_t flags = level <= 1 ? 1 : level < 6 ? 94 : level == 6 ? 156 : 218;
        return {120, flags};
    }
    return {};
}

inline Buffer encode(Format format, const Buffer& data, uint32_t start, bool final_block,
                     uint32_t level, uint32_t strategy) {
    if (data.size() > max_size || start > data.size()) limit();
    Output block;
    if (!level) block.stored(data, start, final_block);
    else block.fixed(data, start, final_block, level, strategy);
    auto result = block.finish(data, final_block);
    if (level && result.size() > data.size() - start + 5) {
        Output raw;
        raw.stored(data, start, final_block);
        result = raw.finish(data, final_block);
    }
    if (final_block && format == Format::Gzip) {
        const auto crc = crc32(data, 0, data.size());
        for (unsigned i = 0; i < 32; i += 8) result.push_back(static_cast<uint8_t>(crc >> i));
        for (unsigned i = 0; i < 32; i += 8) result.push_back(static_cast<uint8_t>(data.size() >> i));
    }
    if (final_block && format == Format::Zlib) {
        const auto sum = adler32(data);
        for (int shift = 24; shift >= 0; shift -= 8) result.push_back(static_cast<uint8_t>(sum >> shift));
    }
    return result;
}

}  // namespace novaclr::vm::typed::io_record::deflate

#endif
