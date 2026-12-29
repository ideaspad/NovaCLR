#ifndef NOVACLR_VM_LOADING_RESOURCE_READER_H
#define NOVACLR_VM_LOADING_RESOURCE_READER_H

#include "metadata/pe.h"
#include "metadata/utf8.h"
#include "vm/loading/load_context.h"

#include <algorithm>
#include <cstring>
#include <set>
#include <utility>

namespace novaclr::vm::loading::detail {

// Private reader for the version-2 binary format emitted by ResourceWriter.
// It receives only the ManifestResource payload. All offsets in this class
// are relative to that payload, including the data section pointer.
class ResourceReader {
public:
    explicit ResourceReader(const std::vector<uint8_t>& bytes)
        : bytes_(bytes), reader_(bytes), end_(bytes.size()) {}

    std::optional<ResourceValue> lookup(std::u16string_view key) {
        if (word() != 0xbeefcaceu) {
            throw metadata::ParseError{3, 0, "resources: invalid magic"};
        }
        if (word() != 1) {
            throw metadata::ParseError{5, 4, "resources: unsupported manager header"};
        }
        const size_t header_size = word();
        require(header_size);
        const size_t header_end = pos_ + header_size;
        const auto reader = text();
        const auto set = text();
        if (pos_ != header_end) {
            invalid("resources: header extent");
        }
        if (reader.substr(0, reader.find(',')) != "System.Resources.ResourceReader" ||
            set != "System.Resources.RuntimeResourceSet" || word() != 2) {
            throw metadata::ParseError{5, header_end, "resources: unsupported reader or version"};
        }
        const size_t count = word();
        if (count > 65536) {
            throw metadata::ParseError{7, pos_ - 4, "resources: entry count limit"};
        }
        if (word() != 0) {
            throw metadata::ParseError{5, pos_ - 4, "resources: custom resource types"};
        }
        const size_t padding = (8 - (pos_ % 8)) % 8;
        require(padding + count * 8 + 4);
        pos_ += padding;
        const size_t hashes = pos_;
        pos_ += count * 4;
        std::vector<Name> names;
        names.reserve(count);
        for (size_t i = 0; i < count; ++i) {
            const uint32_t hash = reader_.read32(hashes + 4 * i);
            // ResourceWriter sorts signed 32-bit hashes. Equal hashes must
            // still be distinguished by the complete ordinal key.
            if (i && (hash ^ 0x80000000u) < (names.back().hash ^ 0x80000000u)) {
                invalid("resources: unordered hashes");
            }
            names.push_back({word(), hash});
        }
        const size_t data = word();
        if (data < pos_ || data > bytes_.size()) {
            invalid("resources: invalid data section");
        }
        // Visit names in physical order to reject repeated/overlapping offsets
        // without scanning the same untrusted UTF-16 string multiple times.
        std::sort(names.begin(), names.end(), [](const Name& a, const Name& b) {
            return a.offset < b.offset;
        });
        const size_t start = pos_;
        end_ = data;
        std::set<std::u16string> keys;
        std::vector<size_t> values;
        values.reserve(count);
        std::optional<size_t> selected;
        for (const auto& name : names) {
            if (name.offset != pos_ - start) {
                invalid("resources: invalid name offset");
            }
            const size_t length = compressed();
            require(length);
            if (length % 2) {
                invalid("resources: odd UTF-16 byte count");
            }
            std::u16string spelling;
            spelling.reserve(length / 2);
            uint32_t hash = 5381;
            for (size_t j = 0; j < length; j += 2) {
                const auto unit = reader_.read16(pos_ + j);
                spelling.push_back(static_cast<char16_t>(unit));
                hash = (hash * 33u) ^ unit;
            }
            pos_ += length;
            const size_t offset = word();
            if (hash != name.hash || offset >= bytes_.size() - data) {
                invalid("resources: name hash or value offset");
            }
            if (spelling == key) {
                selected = data + offset;
            }
            if (!keys.emplace(std::move(spelling)).second) {
                invalid("resources: duplicate key");
            }
            values.push_back(data + offset);
        }
        std::sort(values.begin(), values.end());
        if (pos_ != data || (!values.empty() && values.front() != data) ||
            std::adjacent_find(values.begin(), values.end()) != values.end()) {
            invalid("resources: invalid name or data extent");
        }
        if (!selected) {
            return std::nullopt;
        }
        pos_ = *selected;
        const auto next = std::upper_bound(values.begin(), values.end(), pos_);
        end_ = next == values.end() ? bytes_.size() : *next;
        auto result = value();
        if (pos_ != end_) {
            invalid("resources: value length mismatch");
        }
        return result;
    }

private:
    struct Name {
        uint32_t offset;
        uint32_t hash;
    };

    [[noreturn]] void invalid(const char* reason) const {
        throw metadata::ParseError{3, pos_, reason};
    }
    void require(size_t size) const {
        if (size > end_ - pos_) {
            invalid("resources: truncated field");
        }
    }
    uint32_t word() {
        require(4);
        const auto result = reader_.read32(pos_);
        pos_ += 4;
        return result;
    }

    // BinaryWriter's unsigned seven-bit groups, unlike CLI compressed integers.
    uint32_t compressed() {
        uint32_t value = 0;
        for (unsigned shift = 0; shift < 32; shift += 7) {
            require(1);
            const uint8_t byte = bytes_[pos_++];
            if ((shift == 28 && byte > 7) || (shift && byte == 0)) {
                invalid("resources: invalid seven-bit integer");
            }
            value |= (byte & 127u) << shift;
            if (!(byte & 128u)) {
                return value;
            }
        }
        invalid("resources: invalid seven-bit integer");
    }
    std::string_view text() {
        const size_t length = compressed();
        require(length);
        const std::string_view result(reinterpret_cast<const char*>(bytes_.data() + pos_), length);
        if (!metadata::valid_utf8(result)) {
            invalid("resources: invalid UTF-8 string");
        }
        pos_ += length;
        return result;
    }
    template<class T, class Bits>
    T primitive() {
        static_assert(sizeof(T) == sizeof(Bits));
        require(sizeof(T));
        Bits bits = 0;
        for (size_t i = 0; i < sizeof(T); ++i) {
            bits = static_cast<Bits>((bits << 8) | bytes_[pos_ + sizeof(T) - i - 1]);
        }
        pos_ += sizeof(T);
        T result;
        std::memcpy(&result, &bits, sizeof(T));
        return result;
    }
    std::optional<ResourceValue> value() {
        const auto kind = compressed();
        switch (kind) {
        case 0: return std::nullopt;
        case 1: return std::string(text());
        case 2: {
            const auto flag = primitive<uint8_t, uint8_t>();
            if (flag > 1) {
                invalid("resources: invalid Boolean");
            }
            return flag != 0;
        }
        case 3: return primitive<char16_t, uint16_t>();
        case 4: return primitive<uint8_t, uint8_t>();
        case 5: return primitive<int8_t, uint8_t>();
        case 6: return primitive<int16_t, uint16_t>();
        case 7: return primitive<uint16_t, uint16_t>();
        case 8: return primitive<int32_t, uint32_t>();
        case 9: return word();
        case 10: return primitive<int64_t, uint64_t>();
        case 11: return primitive<uint64_t, uint64_t>();
        case 12: return primitive<float, uint32_t>();
        case 13: return primitive<double, uint64_t>();
        case 14: {
            const ResourceDecimal number{{word(), word(), word(), word()}};
            const uint32_t flags = number.bits[3];
            if ((flags & 0x7f00ffffu) || ((flags >> 16) & 0xffu) > 28) {
                invalid("resources: invalid Decimal flags");
            }
            return number;
        }
        case 15: {
            const uint64_t binary = primitive<uint64_t, uint64_t>();
            const auto kind_bits = binary >> 62;
            if (kind_bits >= 2) {
                throw metadata::ParseError{5, pos_ - 8, "resources: local DateTime requires time zone"};
            }
            const auto ticks = static_cast<int64_t>(binary & ((uint64_t{1} << 62) - 1));
            if (ticks > 3155378975999999999LL) {
                invalid("resources: invalid DateTime ticks");
            }
            return ResourceDateTime{ticks, kind_bits == 1};
        }
        case 16: return ResourceTimeSpan{primitive<int64_t, uint64_t>()};
        case 32:
        case 33: {
            const size_t length = word();
            require(length);
            const auto* data = bytes_.data() + pos_;
            pos_ += length;
            if (kind == 33) {
                return ResourceStream{{data, data + length}};
            }
            return std::vector<uint8_t>(data, data + length);
        }
        default: throw metadata::ParseError{5, pos_, "resources: unsupported value type"};
        }
    }

    const std::vector<uint8_t>& bytes_;
    metadata::ByteReader reader_;
    size_t pos_ = 0;
    size_t end_;
};

}  // namespace novaclr::vm::loading::detail

#endif
