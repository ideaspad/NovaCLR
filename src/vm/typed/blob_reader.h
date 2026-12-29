#ifndef NOVACLR_VM_TYPED_BLOB_READER_H
#define NOVACLR_VM_TYPED_BLOB_READER_H

#include "vm/typed/blocks.h"
#include "vm/typed/symbol_value.h"

namespace novaclr::vm::typed::symbols {

[[noreturn]] inline void bad_image() { throw StorageError{6, "System.BadImageFormatException"}; }

// Only local frame blocks are accepted. An immutable descriptor holds a
// checked block ID and slice. Each copy of the value owns its own offset.
class Readers final {
    struct Slice { uint32_t block, start, length; };
    std::vector<Slice> slices_;

    class Cursor {
        FrameBlocks& blocks_;
        const Slice part_;
        uint64_t& self_;
        const uint32_t id_;
        uint32_t position_;

        uint32_t peek(uint32_t offset) const {
            return low(blocks_.read(part_.block, uint64_t{part_.start} + offset, 1));
        }

        void append_utf8(std::u16string& characters, uint32_t i, uint32_t end) const {
            while (i < end) {
                const auto lead = peek(i++);
                if (lead < 0x80) {
                    characters.push_back(static_cast<char16_t>(lead));
                    continue;
                }
                if (lead < 0xc2 || lead > 0xf4) {
                    characters.push_back(0xfffd);
                    continue;
                }
                const auto needed = lead < 0xe0 ? 1u : lead < 0xf0 ? 2u : 3u;
                uint32_t code = lead & (0x3fu >> needed);
                for (unsigned n = 0; n < needed; ++n) {
                    const auto next = i < end ? peek(i) : 0;
                    if ((next & 0xc0u) != 0x80u ||
                        (n == 0 && ((lead == 0xe0 && next < 0xa0) || (lead == 0xed && next >= 0xa0) ||
                                    (lead == 0xf0 && next < 0x90) || (lead == 0xf4 && next >= 0x90)))) {
                        code = 0xfffd;
                        break;
                    }
                    code = (code << 6) | (next & 63u);
                    ++i;
                }
                if (code >= 0x10000) {
                    code -= 0x10000;
                    characters.push_back(static_cast<char16_t>(0xd800u + (code >> 10)));
                    code = 0xdc00u + (code & 1023u);
                }
                characters.push_back(static_cast<char16_t>(code));
            }
        }

    public:
        Cursor(FrameBlocks& blocks, Slice part, uint64_t& self)
            : blocks_(blocks), part_(part), self_(self), id_(low(self)), position_(high(self)) {
            if (position_ > part_.length) bad_image();
        }
        uint32_t length() const { return part_.length; }
        uint32_t position() const { return position_; }
        uint32_t remaining() const { return part_.length - position_; }
        void move(uint32_t target) {
            if (target > part_.length) bad_image();
            position_ = target;
            self_ = pair(id_, target);
        }
        uint32_t advance(uint32_t size) {
            if (size > remaining()) bad_image();
            const auto start = position_;
            move(position_ + size);
            return start;
        }
        uint64_t read(uint32_t width) {
            const auto start = advance(width);
            return blocks_.read(part_.block, uint64_t{part_.start} + start, width);
        }
        uint32_t index(uint32_t byte) const {
            for (auto i = position_; i < part_.length; ++i) if (peek(i) == byte) return i - position_;
            return UINT32_MAX;
        }
        uint32_t copy(Bytes& bytes, uint32_t size, bool allocate, uint32_t array_id, uint32_t offset) {
            const auto start = advance(size);
            if (allocate) array_id = bytes.create(static_cast<int32_t>(size));
            if (!array_id) null_error();
            check_slice(bytes.size(array_id), offset, size);
            for (uint32_t i = 0; i < size; ++i) bytes.write(array_id, offset + i, static_cast<uint8_t>(peek(start + i)));
            return array_id;
        }
        uint32_t read_string(StringPool& strings, uint32_t size, bool wide) {
            const auto start = advance(size);
            // The UTF-8 decoder requires a non-null source even for an
            // empty input. The UTF-16 string constructor permits zero bytes.
            if (!wide && !part_.block) null_error();
            std::u16string content;
            if (wide) {
                content.reserve(size / 2u);
                for (uint32_t i = 0; i + 1 < size; i += 2)
                    content.push_back(static_cast<char16_t>(blocks_.read(part_.block, uint64_t{part_.start} + start + i, 2)));
            } else {
                append_utf8(content, start, start + size);
            }
            return strings.create(content);
        }
        bool compressed_value(bool sign, uint32_t& result) {
            result = INT32_MAX;
            if (!remaining()) return false;
            const auto first = peek(position_);
            const auto size = first < 0x80 ? 1u : first < 0xc0 ? 2u : 4u;
            if (first >= 0xe0 || size > remaining()) return false;
            uint32_t value = first & (size == 1 ? 0x7fu : size == 2 ? 0x3fu : 0x1fu);
            for (uint32_t i = 1; i < size; ++i) value = (value << 8) | peek(position_ + i);
            advance(size);
            if (sign) {
                const auto mask = size == 1 ? 0xffffffc0u : size == 2 ? 0xffffe000u : 0xf0000000u;
                value = (value >> 1) | (value & 1u ? mask : 0u);
            }
            result = value;
            return true;
        }
        Number constant_value(uint32_t code, Storage& storage, StringPool& strings) {
            if (code == 14) return {Kind::String, read_string(strings, remaining(), true)};
            if (code == 18) {
                if (read(4)) bad_image();
                return {Kind::Null, 0};
            }
            if (code < 2 || code > 13) range_error();
            constexpr Kind kinds[]{Kind::Boolean, Kind::Character, Kind::I8, Kind::U8, Kind::I16, Kind::U16,
                                   Kind::I32, Kind::U32, Kind::I64, Kind::U64, Kind::F32, Kind::F64};
            constexpr uint32_t widths[]{1, 2, 1, 1, 2, 2, 4, 4, 8, 8, 4, 8};
            const auto kind = kinds[code - 2];
            const auto bits = read(widths[code - 2]);
            if (code >= 10) return {Kind::Object, storage.box_i64(bits, kind)};
            auto value = low(bits);
            if (code == 2) value = value != 0;
            if (code == 4 && value >= 128) value |= 0xffffff00u;
            if (code == 6 && value >= 32768) value |= 0xffff0000u;
            return {Kind::Object, storage.box(static_cast<int32_t>(value), kind)};
        }
    };

public:
    static uint32_t decode(FrameBlocks& blocks, StringPool& strings, uint32_t block, uint32_t start,
                           uint32_t length, bool wide) {
        uint64_t self = 0;
        Cursor cursor(blocks, {block, start, length}, self);
        return cursor.read_string(strings, length, wide);
    }

    uint32_t create(const FrameBlocks& blocks, uint32_t block, uint32_t start, uint32_t count) {
        if (count > INT32_MAX) range_error();
        const auto size = block ? blocks.size(block) : 0;
        if (start > size || count > size - start)
            throw StorageError{3, "blob reader outside frame block"};
        if (slices_.size() >= 65536) exhausted();
        slices_.push_back({block, start, count});
        return static_cast<uint32_t>(slices_.size());
    }

    Number invoke(const Call& call, uint64_t& self, const Number* input, uint32_t& output,
                  FrameBlocks& blocks, Bytes& bytes, StringPool& strings, GuidValues& guids,
                  DecimalValues& decimals, Storage& storage) {
        const auto id = low(self);
        Cursor cursor(blocks, id ? slices_.at(id - 1) : Slice{}, self);
        const auto a = low(input[0].bits), b = low(input[1].bits), c = low(input[2].bits);
        const auto op = static_cast<ReadOp>(call.id);
        const auto result = call.signature.result.kind;
        switch (op) {
        case ReadOp::SignatureHeader: return {result, cursor.read(1)};
        case ReadOp::BlobHandle:
            if (!cursor.compressed_value(false, output)) bad_image();
            return {result, output};
        case ReadOp::TypeHandle: {
            if (!cursor.compressed_value(false, output) || (output & 3u) == 3u) return {result, 0};
            constexpr uint32_t tables[]{2, 1, 27};
            return {result, (tables[output & 3u] << 24) | (output >> 2)};
        }
        case ReadOp::Length: return {result, cursor.length()};
        case ReadOp::Remaining: return {result, cursor.remaining()};
        case ReadOp::Offset: return {result, cursor.position()};
        case ReadOp::SetOffset: cursor.move(a); return {};
        case ReadOp::Reset: cursor.move(0); return {};
        case ReadOp::Align: {
            const auto mask = (a & 0xffu) - 1;
            cursor.move((cursor.position() + mask) & ~mask);
            return {};
        }
        case ReadOp::Index: return {result, cursor.index(a & 255u)};
        case ReadOp::Boolean: return {result, cursor.read(1) != 0};
        case ReadOp::U8: return {result, cursor.read(1)};
        case ReadOp::I8: {
            const auto n = low(cursor.read(1));
            return {result, n >= 128 ? n | 0xffffff00u : n};
        }
        case ReadOp::I16: {
            const auto n = low(cursor.read(2));
            return {result, n >= 32768 ? n | 0xffff0000u : n};
        }
        case ReadOp::U16: case ReadOp::Char: return {result, cursor.read(2)};
        case ReadOp::U32: case ReadOp::I32: case ReadOp::Single: return {result, cursor.read(4)};
        case ReadOp::U64: case ReadOp::I64: case ReadOp::Double: return {result, cursor.read(8)};
        case ReadOp::Date: {
            const auto ticks = cursor.read(8);
            if (ticks > 3155378975999999999ull) range_error();
            return {result, ticks};
        }
        case ReadOp::Guid: {
            if (cursor.remaining() < 16) bad_image();
            GuidValues::Guid::Bytes raw{};
            for (auto& unit : raw) unit = static_cast<uint8_t>(cursor.read(1));
            std::reverse(raw.begin(), raw.begin() + 4);
            std::swap(raw[4], raw[5]);
            std::swap(raw[6], raw[7]);
            return {result, guids.restore(raw)};
        }
        case ReadOp::Decimal: {
            if (cursor.remaining() < 13) bad_image();
            const auto flags = low(cursor.read(1));
            const auto lo = low(cursor.read(4)), mid = low(cursor.read(4)), hi = low(cursor.read(4));
            if ((flags & 127u) > 28) bad_image();
            return decimals.from_parts(lo, mid, hi, (flags & 128u) != 0, static_cast<uint8_t>(flags & 127u));
        }
        case ReadOp::Array: return {result, cursor.copy(bytes, a, true, 0, 0)};
        case ReadOp::Copy: cursor.copy(bytes, a, false, b, c); return {};
        case ReadOp::Utf8: case ReadOp::Utf16:
            return {result, cursor.read_string(strings, a, op == ReadOp::Utf16)};
        case ReadOp::Serialized: {
            uint32_t size;
            if (cursor.compressed_value(false, size)) return {result, cursor.read_string(strings, size, false)};
            if (cursor.read(1) != 255) bad_image();
            return {Kind::Null, 0};
        }
        case ReadOp::TrySigned: case ReadOp::TryUnsigned:
            return {result, cursor.compressed_value(op == ReadOp::TrySigned, output)};
        case ReadOp::Signed: case ReadOp::Unsigned:
            if (!cursor.compressed_value(op == ReadOp::Signed, output)) bad_image();
            return {result, output};
        case ReadOp::SignatureCode: case ReadOp::SerializationCode:
            if (!cursor.compressed_value(false, output) || output > 255) return {result, 0};
            if (op == ReadOp::SignatureCode && (output == 17 || output == 18)) return {result, 0x40};
            return {result, output};
        case ReadOp::Constant: return cursor.constant_value(a & 0xffu, storage, strings);
        default: throw StorageError{3, "invalid blob reader operation"};
        }
    }
};

}  // namespace novaclr::vm::typed::symbols
#endif
