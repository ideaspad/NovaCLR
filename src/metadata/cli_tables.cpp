#include "cli_tables.h"

#include <cstring>
#include <iterator>

namespace novaclr::metadata {
namespace {

using U32 = std::uint32_t;
using U8 = std::uint8_t;

[[noreturn]] void bad(U32 offset, const char* reason, U32 token = 0) {
    throw Failure{Error::BadImage, reason, offset, unknown_offset, token};
}

void check_range(U32 offset, U32 size, U32 limit, U32 origin) {
    if (offset > limit || size > limit - offset) {
        bad(origin, "metadata range exceeds its container");
    }
}

// Only called on an already bounded directory, row or heap range.
U32 read16(const U8* bytes) {
    return bytes[0] | (U32{bytes[1]} << 8);
}

U32 read32(const U8* bytes) {
    return read16(bytes) | (read16(bytes + 2) << 16);
}

// ECMA-335 II.22, II.24.2.6. Values 0..44 name simple table indices.
// The list columns below are also simple indices, with separate end rules.
enum Kind : U8 {
    Word = 45, Dword, Str, Guid, Blob, TypeDefOrRef, HasConstant,
    HasCustomAttribute, HasFieldMarshal, HasDeclSecurity, MemberRefParent,
    HasSemantics, MethodDefOrRef, MemberForwarded, Implementation,
    CustomAttributeType, ResolutionScope, TypeOrMethodDef
};

struct Coding {
    U8 bits;
    U8 count;
    U8 targets[22];
};

constexpr Coding codings[] = {
    {2, 3, {2, 1, 27}},
    {2, 3, {4, 8, 23}},
    {5, 22, {6, 4, 1, 2, 8, 9, 10, 0, 14, 23, 20, 17, 26, 27, 32, 35, 38, 39, 40, 42, 44, 43}},
    {1, 2, {4, 8}},
    {2, 3, {2, 6, 32}},
    {3, 5, {2, 1, 26, 6, 27}},
    {1, 2, {20, 23}},
    {1, 2, {6, 10}},
    {1, 2, {4, 6}},
    {2, 3, {38, 35, 39}},
    {3, 4, {255, 255, 6, 10}}, // Only tags 2 and 3 are defined.
    {2, 4, {0, 26, 35, 1}},
    {1, 2, {2, 6}}
};

struct Schema {
    U8 count;
    U8 kinds[9];
};

constexpr Schema schemas[] = {
    {5, {Word, Str, Guid, Guid, Guid}},            // 00 Module
    {3, {ResolutionScope, Str, Str}},              // 01 TypeRef
    {6, {Dword, Str, Str, TypeDefOrRef, 4, 6}},    // 02 TypeDef
    {},                                           // 03 FieldPtr
    {3, {Word, Str, Blob}},                        // 04 Field
    {},                                           // 05 MethodPtr
    {6, {Dword, Word, Word, Str, Blob, 8}},        // 06 MethodDef
    {},                                           // 07 ParamPtr
    {3, {Word, Word, Str}},                        // 08 Param
    {2, {2, TypeDefOrRef}},                        // 09 InterfaceImpl
    {3, {MemberRefParent, Str, Blob}},             // 0a MemberRef
    {3, {Word, HasConstant, Blob}},                // 0b Constant
    {3, {HasCustomAttribute, CustomAttributeType, Blob}},
    {2, {HasFieldMarshal, Blob}},                  // 0d FieldMarshal
    {3, {Word, HasDeclSecurity, Blob}},            // 0e DeclSecurity
    {3, {Word, Dword, 2}},                         // 0f ClassLayout
    {2, {Dword, 4}},                               // 10 FieldLayout
    {1, {Blob}},                                   // 11 StandAloneSig
    {2, {2, 20}},                                  // 12 EventMap
    {},                                           // 13 EventPtr
    {3, {Word, Str, TypeDefOrRef}},                // 14 Event
    {2, {2, 23}},                                  // 15 PropertyMap
    {},                                           // 16 PropertyPtr
    {3, {Word, Str, Blob}},                        // 17 Property
    {3, {Word, 6, HasSemantics}},                  // 18 MethodSemantics
    {3, {2, MethodDefOrRef, MethodDefOrRef}},      // 19 MethodImpl
    {1, {Str}},                                    // 1a ModuleRef
    {1, {Blob}},                                   // 1b TypeSpec
    {4, {Word, MemberForwarded, Str, 26}},         // 1c ImplMap
    {2, {Dword, 4}},                               // 1d FieldRVA
    {}, {},                                       // 1e, 1f Edit and Continue
    {9, {Dword, Word, Word, Word, Word, Dword, Blob, Str, Str}}, // 20 Assembly
    {1, {Dword}},                                  // 21 AssemblyProcessor
    {3, {Dword, Dword, Dword}},                    // 22 AssemblyOS
    {9, {Word, Word, Word, Word, Dword, Blob, Str, Str, Blob}}, // 23 AssemblyRef
    {2, {Dword, 35}},                              // 24 AssemblyRefProcessor
    {4, {Dword, Dword, Dword, 35}},                // 25 AssemblyRefOS
    {3, {Dword, Str, Blob}},                       // 26 File
    {5, {Dword, Dword, Str, Str, Implementation}}, // 27 ExportedType
    {4, {Dword, Dword, Str, Implementation}},      // 28 ManifestResource
    {2, {2, 2}},                                   // 29 NestedClass
    {4, {Word, Word, TypeOrMethodDef, Str}},       // 2a GenericParam
    {2, {MethodDefOrRef, Blob}},                   // 2b MethodSpec
    {2, {42, TypeDefOrRef}}                        // 2c GenericParamConstraint
};
static_assert(std::size(schemas) == 45);
static_assert(std::size(codings) == TypeOrMethodDef - TypeDefOrRef + 1);

bool is_list(U32 table, U32 col) {
    return (table == 2 && col >= 4) || (table == 6 && col == 5) ||
           ((table == 18 || table == 21) && col == 1);
}

bool allows_null(U32 table, U32 col) {
    return (table == 1 && col == 0) || (table == 2 && col == 3) ||
           (table == 40 && col == 3);
}

bool optional_name(U32 table, U32 col) {
    return ((table == 1 || table == 2) && col == 2) || table == 8 ||
           (table == 32 && col == 8) || (table == 35 && col == 7) ||
           (table == 39 && col == 3);
}

// Return the length of one valid UTF-8 scalar. A heap index can refer to
// a suffix, but never to a continuation byte or an unterminated suffix.
U32 scalar_width(const U8* p, U32 remaining) {
    const U8 lead = p[0];
    if (lead < 0x80) return 1;
    if (lead < 0xc2 || lead > 0xf4) return 0;
    const U32 width = lead < 0xe0 ? 2 : lead < 0xf0 ? 3 : 4;
    if (width > remaining) return 0;
    for (U32 i = 1; i < width; ++i) {
        if ((p[i] & 0xc0) != 0x80) return 0;
    }
    if ((lead == 0xe0 && p[1] < 0xa0) || (lead == 0xed && p[1] >= 0xa0) ||
        (lead == 0xf0 && p[1] < 0x90) || (lead == 0xf4 && p[1] >= 0x90)) {
        return 0;
    }
    return width;
}

}  // namespace

CliTables::CliTables(Bytes metadata, U32 metadata_file_offset) : base_(metadata_file_offset) {
    if (!metadata.data || metadata.size > UINT32_MAX - base_) {
        bad(base_, "invalid metadata view");
    }
    parse_directory(metadata);
    parse_tables();
    validate_heaps();
    validate_indices();
}

void CliTables::parse_directory(Bytes metadata) {
    const auto* data = metadata.data;
    check_range(0, 16, metadata.size, base_);
    if (read32(data) != 0x424a5342) {
        bad(base_, "invalid metadata root");
    }
    // II.24.1 leaves fixed version/reserved fields to the writer. Determine
    // the actual layout from the bounded stream headers and the #~ schema.
    const U32 length = read32(data + 12);
    check_range(16, length, metadata.size, base_ + 12);
    if (!length || length > 256 || length % 4) {
        bad(base_ + 12, "invalid metadata version length");
    }
    U32 end = 0;
    while (end < length && data[16 + end]) {
        const U32 width = scalar_width(data + 16 + end, length - end);
        if (!width) bad(base_ + 16 + end, "invalid UTF-8 in metadata version");
        end += width;
    }
    if (end >= 255 || (end + 4) / 4 * 4 != length) {
        bad(base_ + 12, "invalid metadata version length");
    }
    U32 cursor = 16 + length;
    check_range(cursor, 4, metadata.size, base_ + cursor);
    const U32 count = read16(data + cursor + 2);
    cursor += 4;
    struct Stream {
        U32 origin;
        U32 start;
        U32 size;
        std::string_view name;
    };
    // The supported compressed format has five distinct stream kinds.
    std::array<Stream, 5> streams{};
    for (U32 i = 0; i < count; ++i) {
        if (i >= streams.size()) bad(base_ + cursor, "excess metadata streams");
        check_range(cursor, 8, metadata.size, base_ + cursor);
        const U32 origin = base_ + cursor;
        const U32 start = read32(data + cursor);
        const U32 size = read32(data + cursor + 4);
        check_range(start, size, metadata.size, origin);
        if ((start | size) & 3) bad(origin, "unaligned metadata stream");
        cursor += 8;
        U32 chars = 0;
        while (chars < 32 && chars < metadata.size - cursor && data[cursor + chars]) {
            if (data[cursor + chars] > 127) bad(base_ + cursor + chars, "non-ASCII stream name");
            ++chars;
        }
        if (!chars || chars == 32 || chars == metadata.size - cursor) {
            bad(base_ + cursor, "invalid metadata stream name");
        }
        const std::string_view name(reinterpret_cast<const char*>(data + cursor), chars);
        const U32 padded = (chars + 4) & ~3u;
        check_range(cursor, padded, metadata.size, base_ + cursor);
        for (U32 j = chars; j < padded; ++j) {
            if (data[cursor + j]) bad(base_ + cursor + j, "invalid stream name padding");
        }
        cursor += padded;
        for (U32 j = 0; j < i; ++j) {
            const auto& other = streams[j];
            if (name == other.name) bad(origin, "duplicate metadata stream");
            if (size && other.size && start < other.start + other.size && other.start < start + size) {
                bad(origin, "overlapping metadata streams");
            }
        }
        const Bytes bytes{data + start, size};
        if (name == "#~") {
            tables_ = bytes;
            tables_offset_ = base_ + start;
        } else if (name == "#Strings") {
            strings_ = {bytes, base_ + start};
        } else if (name == "#Blob") {
            blobs_ = {bytes, base_ + start};
        } else if (name == "#GUID") {
            guids_ = {bytes, base_ + start};
        } else if (name == "#US") {
            user_strings_ = {bytes, base_ + start};
        } else {
            throw Failure{Error::Unsupported, "unsupported metadata stream", origin};
        }
        streams[i] = {origin, start, size, name};
    }
    for (U32 i = 0; i < count; ++i) {
        if (streams[i].start < cursor) bad(streams[i].origin, "metadata stream overlaps directory");
    }
    if (!tables_.data) bad(base_, "missing metadata tables");
}

void CliTables::parse_tables() {
    const U32 origin = tables_offset_;
    const auto* data = tables_.data;
    check_range(0, 24, tables_.size, origin);
    if (read16(data + 4) != 2) {
        throw Failure{Error::Unsupported, "unsupported metadata table version", origin + 4};
    }
    const U32 flags = data[6];
    if (flags & ~7u) bad(origin + 6, "invalid heap width flags");
    // A two-byte index may address the last byte before 64 KiB. A stream
    // aligned up to precisely 64 KiB can still have a narrow logical heap.
    if ((strings_.bytes.size > 65536 && !(flags & 1)) ||
        (guids_.bytes.size > 65536 && !(flags & 2)) ||
        (blobs_.bytes.size > 65536 && !(flags & 4))) {
        bad(origin + 6, "heap exceeds declared index width");
    }
    const std::uint64_t present = read32(data + 8) | (std::uint64_t{read32(data + 12)} << 32);
    if (present >> layout_.size()) bad(origin + 8, "invalid metadata table mask");
    U32 cursor = 24;
    for (U32 id = 0; id < layout_.size(); ++id) {
        if (!(present & (std::uint64_t{1} << id))) continue;
        if (!schemas[id].count) bad(origin + 8, "unexpected table in compressed metadata");
        check_range(cursor, 4, tables_.size, origin + cursor);
        const U32 count = read32(data + cursor);
        if (count > 0x00ffffffu) bad(origin + cursor, "row count exceeds token width");
        layout_[id].count = count;
        cursor += 4;
    }

    const auto width = [&](U8 kind) -> U32 {
        if (kind < Word) return layout_[kind].count < 65536 ? 2 : 4;
        if (kind == Word) return 2;
        if (kind == Dword) return 4;
        if (kind < TypeDefOrRef) return (flags & (1u << (kind - Str))) ? 4 : 2;
        const auto& coding = codings[kind - TypeDefOrRef];
        const U32 limit = 1u << (16 - coding.bits);
        for (U32 i = 0; i < coding.count; ++i) {
            const U32 target = coding.targets[i];
            if (target != 255 && layout_[target].count >= limit) return 4;
        }
        return 2;
    };
    for (U32 id = 0; id < layout_.size(); ++id) {
        auto& table = layout_[id];
        const auto& schema = schemas[id];
        table.start = cursor;
        for (U32 col = 0; col < schema.count; ++col) {
            table.offsets[col + 1] = static_cast<U8>(table.offsets[col] + width(schema.kinds[col]));
        }
        table.stride = table.offsets[schema.count];
        // A row has at most 9 four-byte columns and the RID has at most 24 bits.
        const U32 size = table.stride * table.count;
        check_range(cursor, size, tables_.size, origin + cursor);
        cursor += size;
    }
    // Roslyn can emit a complete alignment word after the final table.
    if (tables_.size - cursor > 4) bad(origin + cursor, "excess table data");
    for (; cursor < tables_.size; ++cursor) {
        if (data[cursor]) bad(origin + cursor, "invalid metadata table padding");
    }
}

void CliTables::validate_heaps() {
    if (guids_.bytes.size % 16) bad(guids_.offset, "invalid GUID heap size");
    for (const auto* heap : {&strings_, &blobs_, &user_strings_}) {
        if (heap->bytes.size && heap->bytes.data[0]) bad(heap->offset, "invalid null heap entry");
    }
    // II.24.2.3 permits unreachable garbage and sharing of string suffixes.
    // Validate every possible suffix once, even when many rows share a name.
    const Bytes heap = strings_.bytes;
    valid_strings_.resize(heap.size);
    for (U32 end = heap.size; end > 0; --end) {
        const U32 index = end - 1;
        const U32 width = scalar_width(heap.data + index, heap.size - index);
        valid_strings_[index] = !heap.data[index] ||
            (width && index + width < heap.size && valid_strings_[index + width]);
    }
}

Bytes CliTables::record(const Heap& heap, U32 index, U32 origin, U32 token) const {
    if (index == 0 && !heap.bytes.size) return {};
    if (index >= heap.bytes.size) bad(origin, "invalid heap index", token);
    const U32 offset = heap.offset + index;
    const auto* p = heap.bytes.data + index;
    const U32 remaining = heap.bytes.size - index;
    const U32 prefix = p[0] < 0x80 ? 1 : p[0] < 0xc0 ? 2 : 4;
    if (p[0] >= 0xe0 || prefix > remaining) bad(offset, "invalid blob length", token);
    U32 length = p[0] & (prefix == 1 ? 0x7f : prefix == 2 ? 0x3f : 0x1f);
    for (U32 i = 1; i < prefix; ++i) length = (length << 8) | p[i];
    if ((prefix == 2 && length < 0x80) || (prefix == 4 && length < 0x4000)) {
        bad(offset, "noncanonical blob length", token);
    }
    if (length > remaining - prefix) bad(offset, "truncated heap payload", token);
    return {p + prefix, length};
}

U32 CliTables::read_cell(const Table& table, U32 row_start, U32 col) const {
    const U32 start = table.offsets[col];
    const auto* cell = tables_.data + row_start + start;
    return table.offsets[col + 1] - start == 2 ? read16(cell) : read32(cell);
}

void CliTables::validate_indices() const {
    for (U32 id = 0; id < layout_.size(); ++id) {
        const Table& table = layout_[id];
        const Schema& schema = schemas[id];
        U32 start = table.start;
        for (U32 row = 1; row <= table.count; ++row, start += table.stride) {
            const U32 token = (id << 24) | row;
            for (U32 col = 0; col < schema.count; ++col) {
                const U8 kind = schema.kinds[col];
                if (kind == Word || kind == Dword) continue;
                const U32 origin = tables_offset_ + start + table.offsets[col];
                const U32 value = read_cell(table, start, col);
                if (kind == Str) {
                    if (value && (value >= valid_strings_.size() || !valid_strings_[value])) {
                        bad(origin, "invalid string heap index or UTF-8", token);
                    }
                    if (!optional_name(id, col) && (!value || !strings_.bytes.data[value])) {
                        bad(origin, "missing metadata name", token);
                    }
                } else if (kind == Guid) {
                    if (value > guids_.bytes.size / 16 || (!value && id == 0 && col == 2)) {
                        bad(origin, "invalid GUID heap index", token);
                    }
                } else if (kind == Blob) {
                    record(blobs_, value, origin, token);
                } else if (is_list(id, col)) {
                    const U32 previous = row == 1 ? 1 : read_cell(table, start - table.stride, col);
                    if ((row == 1 && value != 1) || value < previous || value > layout_[kind].count + 1) {
                        bad(origin, "invalid metadata list start", token);
                    }
                } else if (kind < Word) {
                    if (!value || value > layout_[kind].count) bad(origin, "invalid table index", token);
                } else if (value || !allows_null(id, col)) {
                    const auto& coding = codings[kind - TypeDefOrRef];
                    const U32 tag = value & ((1u << coding.bits) - 1);
                    const U32 rid = value >> coding.bits;
                    if (tag >= coding.count || coding.targets[tag] == 255 || !rid ||
                        rid > layout_[coding.targets[tag]].count) {
                        bad(origin, "invalid coded index", token);
                    }
                }
            }
        }
    }
    if (((rows(4) || rows(6)) && !rows(2)) || (rows(8) && !rows(6)) ||
        (rows(20) && !rows(18)) || (rows(23) && !rows(21))) {
        bad(tables_offset_ + 8, "missing metadata list owner");
    }
}

U32 CliTables::rows(U32 table) const {
    if (table >= layout_.size()) bad(tables_offset_, "invalid table number");
    return layout_[table].count;
}

U32 CliTables::file_offset(U32 token, U32 col) const {
    const U32 id = token >> 24;
    const U32 row = token & 0x00ffffff;
    if (id >= layout_.size() || !row || row > layout_[id].count || col >= schemas[id].count) {
        bad(tables_offset_, "invalid metadata cell", token);
    }
    const auto& table = layout_[id];
    return tables_offset_ + table.start + (row - 1) * table.stride + table.offsets[col];
}

U32 CliTables::column(U32 token, U32 col) const {
    const U32 row = file_offset(token, col);
    const auto& table = layout_[token >> 24];
    return read_cell(table, row - tables_offset_ - table.offsets[col], col);
}

std::string_view CliTables::string(U32 index) const {
    if (!index) return {};
    if (index >= valid_strings_.size() || !valid_strings_[index]) {
        bad(strings_.offset, "invalid string index");
    }
    const auto* start = reinterpret_cast<const char*>(strings_.bytes.data + index);
    const auto* end = static_cast<const char*>(std::memchr(start, 0, strings_.bytes.size - index));
    return {start, static_cast<std::size_t>(end - start)};
}

Bytes CliTables::guid(U32 index) const {
    if (!index) return {};
    if (index > guids_.bytes.size / 16) bad(guids_.offset, "invalid GUID index");
    return {guids_.bytes.data + (index - 1) * 16, 16};
}

Bytes CliTables::blob(U32 index) const {
    return record(blobs_, index, blobs_.offset, 0);
}

U32 CliTables::blob_file_offset(U32 index) const {
    const Bytes value = blob(index);
    if (!value.data) return unknown_offset;
    return blobs_.offset + static_cast<U32>(value.data - blobs_.bytes.data);
}

Bytes CliTables::user_string(U32 index) const {
    if (!index) return {};
    const Bytes value = record(user_strings_, index, user_strings_.offset, 0);
    if (!(value.size & 1)) bad(user_strings_.offset + index, "invalid user string length");
    const U32 length = value.size - 1;
    const U8 hint = value.data[length];
    if (hint > 1) bad(user_strings_.offset + index, "invalid user string flag");
    // ECMA-335 II.24.2.4 specifies a derived flag, but shipped win-x64
    // CoreLib 10.0.14 has strings ending in U+0027 with a zero flag.
    // As in System.Reflection.Metadata.UserStringHeap.GetString, read the
    // UTF-16 code units by length. The trailing hint is never a character.
    // Only the explicit framework reader tolerates a noncanonical hint.
    if (framework_strings_) return {value.data, length};
    U8 flag = 0;
    for (U32 i = 0; i < length; i += 2) {
        const U8 low = value.data[i];
        if (value.data[i + 1] || (low >= 1 && low <= 8) || (low >= 14 && low <= 31) ||
            low == 39 || low == 45 || low >= 127) {
            flag = 1;
            break;
        }
    }
    if (hint != flag) bad(user_strings_.offset + index, "invalid user string flag");
    return {value.data, length};
}

}  // namespace novaclr::metadata
