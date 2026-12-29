#ifndef NOVACLR_VM_TYPED_RESOURCE_BINARY_H
#define NOVACLR_VM_TYPED_RESOURCE_BINARY_H

#include "bcl/net10/encoding/utf8.h"
#include "vm/typed/io_record.h"
#include "vm/typed/storage.h"

#include <map>
#include <utility>

namespace novaclr::vm::typed::io_record::resources {

// .resources version 2. Names are UTF-16LE, values are length-prefixed
// UTF-8, and the name directory is sorted by signed FastResourceComparer
// hash. Only the built-in resource codes below are decoded.
using Buffer = std::vector<uint8_t>;
inline constexpr size_t max_size = 8u << 20;
inline constexpr size_t max_entries = 4096;
inline constexpr uint32_t magic = 0xbeefcace;
inline constexpr std::string_view reader_name =
    "System.Resources.ResourceReader, mscorlib, Version=4.0.0.0, Culture=neutral, PublicKeyToken=b77a5c561934e089";
inline constexpr std::string_view set_name = "System.Resources.RuntimeResourceSet";
inline constexpr uint8_t null_code = 0, string_code = 1, int_code = 8, bytes_code = 32, stream_code = 33;

inline std::u16string_view type_name(uint8_t code) {
    switch (code) {
    case null_code: return u"ResourceTypeCode.Null";
    case string_code: return u"ResourceTypeCode.String";
    case int_code: return u"ResourceTypeCode.Int32";
    case bytes_code: return u"ResourceTypeCode.ByteArray";
    case stream_code: return u"ResourceTypeCode.Stream";
    default: throw StorageError{5, "unsupported resource type"};
    }
}
inline uint8_t type_code(std::u16string_view name) {
    for (const auto code : {null_code, string_code, int_code, bytes_code, stream_code}) {
        if (type_name(code) == name) return code;
    }
    throw StorageError{5, "unsupported resource data type"};
}

inline void require_room(size_t current, size_t next) {
    if (current > max_size || next > max_size - current)
        throw StorageError{7, "resource size budget exceeded"};
}

[[noreturn]] inline void malformed() {
    throw BadArgument{"System.BadImageFormatException", {}};
}

inline uint32_t name_hash(std::u16string_view name) {
    uint32_t hash = 5381;
    for (char16_t c : name) hash = (hash * 33u) ^ c;
    return hash;
}

inline void put(Buffer& data, uint32_t value) {
    require_room(data.size(), 4);
    for (int i = 0; i < 4; ++i) data.push_back(static_cast<uint8_t>(value >> (i * 8)));
}

inline void size7(Buffer& data, size_t value) {
    require_room(data.size(), 5);
    while (value >= 128) {
        data.push_back(static_cast<uint8_t>(value | 128));
        value >>= 7;
    }
    data.push_back(static_cast<uint8_t>(value));
}

inline void append(Buffer& data, const Buffer& extra) {
    require_room(data.size(), extra.size());
    data.insert(data.end(), extra.begin(), extra.end());
}

inline Buffer string_data(std::u16string_view value) {
    namespace enc = bcl::net10::encoding;
    require_room(0, value.size());
    Buffer text(value.size() * 3);
    const auto result = enc::Encoder(enc::Fallback::Replace).convert(
        value.data(), value.size(), text.data(), text.size(), true);
    if (!result.completed || result.status != enc::Status::Ok) malformed();
    text.resize(result.written);
    Buffer output;
    size7(output, text.size());
    append(output, text);
    return output;
}

struct Entry {
    uint8_t code = null_code;
    Buffer data;
    uint32_t end = 0;
    uint32_t source = 0;
    bool serialized = false;
    bool close = false;
};
struct FoldedLess {
    bool operator()(const std::u16string& a, const std::u16string& b) const {
        return compare_char_text(a, b, true) < 0;
    }
};
using Entries = std::map<std::u16string, Entry>;

// Equal resource hashes are legal. The offsets are observable in a
// generated stream, so match the signed-key median-of-three partition and
// small-range sort used by Array.Sort rather than imposing ordinal ties.
using Index = std::vector<std::pair<uint32_t, uint32_t>>;
inline void sort_index(Index::iterator first, Index::iterator end, unsigned depth) {
    const auto less = [](const auto& a, const auto& b) {
        return (a.first ^ 0x80000000u) < (b.first ^ 0x80000000u);
    };
    const auto order = [&](auto a, auto b) {
        if (less(*b, *a)) std::iter_swap(a, b);
    };
    while (end - first > 1) {
        const auto count = end - first;
        const auto last = end - 1;
        if (count <= 16) {
            if (count == 3) {
                order(first, first + 1);
                order(first, last);
                order(first + 1, last);
            } else {
                for (auto it = first + 1; it != end; ++it) {
                    auto item = *it;
                    auto place = it;
                    while (place > first && less(item, *(place - 1))) {
                        *place = *(place - 1);
                        --place;
                    }
                    *place = item;
                }
            }
            return;
        }
        if (!depth) {
            std::make_heap(first, end, less);
            std::sort_heap(first, end, less);
            return;
        }
        --depth;
        const auto mid = first + (count - 1) / 2;
        order(first, mid);
        order(first, last);
        order(mid, last);
        std::iter_swap(mid, last - 1);
        const auto pivot = *(last - 1);
        auto lower = first;
        auto upper = last - 1;
        for (;;) {
            do { ++lower; } while (less(*lower, pivot));
            do { --upper; } while (less(pivot, *upper));
            if (lower >= upper) break;
            std::iter_swap(lower, upper);
        }
        std::iter_swap(lower, last - 1);
        sort_index(lower + 1, end, depth);
        end = lower;
    }
}

inline Buffer generate(const Entries& entries) {
    Buffer output, names, data;
    put(output, magic);
    put(output, 1);
    put(output, static_cast<uint32_t>(reader_name.size() + set_name.size() + 2));
    for (auto type : {reader_name, set_name}) {
        size7(output, type.size());
        output.insert(output.end(), type.begin(), type.end());
    }
    put(output, 2);
    put(output, static_cast<uint32_t>(entries.size()));
    put(output, 0); // no user types
    for (size_t i = 0; output.size() % 8; ++i) output.push_back("PAD"[i % 3]);

    Index index;
    for (const auto& item : entries) {
        const auto& name = item.first;
        index.emplace_back(name_hash(name), static_cast<uint32_t>(names.size()));
        size7(names, name.size() * 2);
        require_room(names.size(), name.size() * 2);
        for (auto c : name) {
            names.push_back(static_cast<uint8_t>(c));
            names.push_back(static_cast<uint8_t>(c >> 8));
        }
        put(names, static_cast<uint32_t>(data.size()));
        data.push_back(item.second.code);
        append(data, item.second.data);
    }
    unsigned depth = 0;
    for (size_t n = index.size(); n; n >>= 1) depth += 2;
    sort_index(index.begin(), index.end(), depth);
    for (auto key : index) put(output, key.first);
    for (auto key : index) put(output, key.second);
    put(output, static_cast<uint32_t>(output.size() + names.size() + 4));
    append(output, names);
    append(output, data);
    return output;
}

struct Cursor {
    const Buffer& data;
    size_t position;
    size_t limit;

    size_t take(size_t count) {
        if (position > limit || count > limit - position) malformed();
        const auto start = position;
        position += count;
        return start;
    }
    uint32_t word() {
        const auto start = take(4);
        uint32_t value = 0;
        for (size_t i = 0; i < 4; ++i) value |= uint32_t{data[start + i]} << (i * 8);
        return value;
    }
    size_t length() {
        uint32_t value = 0;
        for (unsigned int shift = 0; shift < 28; shift += 7) {
            const auto b = data[take(1)];
            value |= (b & 127u) << shift;
            if (b < 128) return value;
        }
        malformed();
    }
    bool equals(std::string_view token) {
        const auto size = length();
        const auto start = take(size);
        return size == token.size() && std::equal(token.begin(), token.end(), data.begin() + start);
    }
};

inline std::u16string read_string(const Buffer& bytes) {
    namespace enc = bcl::net10::encoding;
    Cursor cursor{bytes, 0, bytes.size()};
    const auto n = cursor.length();
    const auto start = cursor.take(n);
    if (cursor.position != cursor.limit) malformed();
    std::u16string output(n, 0);
    const auto result = enc::Decoder(enc::Fallback::Replace).convert(
        bytes.data() + start, n, output.data(), n, true);
    if (!result.completed || result.status != enc::Status::Ok) malformed();
    output.resize(result.written);
    return output;
}

struct Table {
    Entries entries;
    uint32_t directory_end = 0;
    uint32_t last_end = 0;
};

inline Table parse(const Buffer& data) {
    Cursor input{data, 0, data.size()};
    if (input.word() != magic) throw BadArgument{"System.ArgumentException", {}};
    if (input.word() != 1) throw StorageError{5, "unsupported resource header version"};
    const auto header = input.word();
    const auto start = input.position;
    if (!input.equals(reader_name) || !input.equals(set_name))
        throw StorageError{5, "unsupported resource reader identity"};
    if (input.position - start != header) malformed();
    if (input.word() != 2) throw StorageError{5, "unsupported resource format"};
    const auto count = input.word();
    if (count > max_entries) throw StorageError{7, "resource directory limit"};
    if (input.word() != 0) throw StorageError{5, "user-defined resource types are unsupported"};
    input.take((8 - input.position % 8) % 8);
    std::vector<uint32_t> hashes(count), positions(count);
    for (auto& h : hashes) h = input.word();
    for (auto& p : positions) p = input.word();
    const auto payload = input.word();
    if (payload < input.position || payload > data.size()) malformed();
    Table table;
    table.directory_end = static_cast<uint32_t>(input.position);
    table.last_end = table.directory_end;
    std::map<size_t, Entry*> offsets;
    size_t name_bytes = 0;
    Entry* last = nullptr;
    for (size_t i = 0; i < count; ++i) {
        if (positions[i] > payload - input.position) malformed();
        Cursor name{data, input.position + positions[i], payload};
        const auto length = name.length();
        if (length % 2) malformed();
        require_room(name_bytes, length);
        name_bytes += length;
        const auto at = name.take(length);
        std::u16string text;
        text.reserve(length / 2);
        for (size_t j = 0; j < length; j += 2)
            text.push_back(static_cast<char16_t>(data[at + j] | (data[at + j + 1] << 8)));
        if (name_hash(text) != hashes[i]) malformed();
        auto entry = table.entries.try_emplace(std::move(text));
        if (!entry.second) malformed();
        last = &entry.first->second;
        const auto relative = name.word();
        if (relative >= data.size() - payload || !offsets.emplace(payload + relative, last).second)
            malformed();
    }
    size_t end = data.size();
    for (auto item = offsets.rbegin(); item != offsets.rend(); ++item) {
        auto& entry = *item->second;
        entry.end = static_cast<uint32_t>(end);
        entry.code = data[item->first];
        type_name(entry.code);
        entry.data.assign(data.begin() + item->first + 1, data.begin() + end);
        end = item->first;
    }
    if (last) table.last_end = last->end;
    return table;
}

} // namespace novaclr::vm::typed::io_record::resources
#endif
