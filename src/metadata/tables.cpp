#include "metadata/tables.h"
#include "metadata/table_layout.h"

#include "metadata/image.h"
#include "metadata/utf8.h"

#include <cstring>

namespace novaclr::metadata {
namespace {

// ECMA-335 II.24.2.6. A tag's position, not the table number, encodes
// the target. CustomAttributeType reserves two tags before MethodDef.
struct Coded {
    unsigned bits;
    size_t count;
    std::array<uint8_t, 22> tables;
};

constexpr uint8_t reserved = 0xff;
constexpr Coded type_def_or_ref{2, 3, {2, 1, 27}};
constexpr Coded has_constant{2, 3, {4, 8, 23}};
constexpr Coded has_attribute{5, 22, {6, 4, 1, 2, 8, 9, 10, 0, 14, 23, 20,
                                     17, 26, 27, 32, 35, 38, 39, 40, 42, 44, 43}};
constexpr Coded has_marshal{1, 2, {4, 8}};
constexpr Coded has_security{2, 3, {2, 6, 32}};
constexpr Coded member_parent{3, 5, {2, 1, 26, 6, 27}};
constexpr Coded has_semantics{1, 2, {20, 23}};
constexpr Coded method_def_or_ref{1, 2, {6, 10}};
constexpr Coded member_forwarded{1, 2, {4, 6}};
constexpr Coded implementation{2, 3, {38, 35, 39}};
constexpr Coded attribute_type{3, 4, {reserved, reserved, 6, 10}};
constexpr Coded resolution_scope{2, 4, {0, 26, 35, 1}};
constexpr Coded type_or_method{1, 2, {2, 6}};

enum class Kind {
    End, U16, U32, String, Blob, Guid, Row, List, Tagged
};

struct Column {
    Kind kind = Kind::End;
    size_t target = 0;
    const Coded* coded = nullptr;
    bool optional = false;
};

constexpr Column u16{Kind::U16};
constexpr Column u32{Kind::U32};
constexpr Column name{Kind::String};
constexpr Column text{Kind::String, 0, nullptr, true};
constexpr Column signature{Kind::Blob};
constexpr Column value{Kind::Blob, 0, nullptr, true};
constexpr Column mvid{Kind::Guid};
constexpr Column optional_guid{Kind::Guid, 0, nullptr, true};
constexpr Column row(size_t table) { return {Kind::Row, table}; }
constexpr Column list(size_t table) { return {Kind::List, table}; }
constexpr Column tag(const Coded& coded, bool optional = false) {
    return {Kind::Tagged, 0, &coded, optional};
}

// ECMA-335 II.22, in physical table order. Constant's type and padding
// occupy one 16-bit slot. Pointer and edit-and-continue tables are excluded.
constexpr Column schema[45][9] = {
    {u16, name, mvid, optional_guid, optional_guid},                    // 00 Module
    {tag(resolution_scope, true), name, text},                         // 01 TypeRef
    {u32, name, text, tag(type_def_or_ref, true), list(4), list(6)},   // 02 TypeDef
    {},
    {u16, name, signature},                                            // 04 Field
    {},
    {u32, u16, u16, name, signature, list(8)},                         // 06 MethodDef
    {},
    {u16, u16, text},                                                 // 08 Param
    {row(2), tag(type_def_or_ref)},                                    // 09 InterfaceImpl
    {tag(member_parent), name, signature},                             // 0A MemberRef
    {u16, tag(has_constant), value},                                   // 0B Constant
    {tag(has_attribute), tag(attribute_type), value},                  // 0C CustomAttribute
    {tag(has_marshal), signature},                                     // 0D FieldMarshal
    {u16, tag(has_security), signature},                               // 0E DeclSecurity
    {u16, u32, row(2)},                                                // 0F ClassLayout
    {u32, row(4)},                                                     // 10 FieldLayout
    {signature},                                                       // 11 StandAloneSig
    {row(2), list(20)},                                                // 12 EventMap
    {},
    {u16, name, tag(type_def_or_ref)},                                 // 14 Event
    {row(2), list(23)},                                                // 15 PropertyMap
    {},
    {u16, name, signature},                                            // 17 Property
    {u16, row(6), tag(has_semantics)},                                 // 18 MethodSemantics
    {row(2), tag(method_def_or_ref), tag(method_def_or_ref)},          // 19 MethodImpl
    {name},                                                            // 1A ModuleRef
    {signature},                                                       // 1B TypeSpec
    {u16, tag(member_forwarded), name, row(26)},                       // 1C ImplMap
    {u32, row(4)},                                                     // 1D FieldRVA
    {}, {},
    {u32, u16, u16, u16, u16, u32, value, name, text},                 // 20 Assembly
    {u32},                                                             // 21 AssemblyProcessor
    {u32, u32, u32},                                                   // 22 AssemblyOS
    {u16, u16, u16, u16, u32, value, name, text, value},               // 23 AssemblyRef
    {u32, row(35)},                                                    // 24 AssemblyRefProcessor
    {u32, u32, u32, row(35)},                                          // 25 AssemblyRefOS
    {u32, name, signature},                                            // 26 File
    {u32, u32, name, text, tag(implementation)},                       // 27 ExportedType
    {u32, u32, name, tag(implementation, true)},                       // 28 ManifestResource
    {row(2), row(2)},                                                  // 29 NestedClass
    {u16, u16, tag(type_or_method), name},                             // 2A GenericParam
    {tag(method_def_or_ref), signature},                               // 2B MethodSpec
    {row(42), tag(type_def_or_ref)}                                    // 2C GenericParamConstraint
};

size_t width(const Tables& tables, Column column, uint8_t flags) {
    switch (column.kind) {
    case Kind::U16: return 2;
    case Kind::U32: return 4;
    case Kind::String: return (flags & 1) ? 4 : 2;
    case Kind::Guid: return (flags & 2) ? 4 : 2;
    case Kind::Blob: return (flags & 4) ? 4 : 2;
    case Kind::Row:
    case Kind::List:
        return tables.count(column.target) < 65536 ? 2 : 4;
    case Kind::Tagged: {
        const Coded& coded = *column.coded;
        const uint32_t threshold = 65536u >> coded.bits;
        for (size_t i = 0; i < coded.count; ++i) {
            if (coded.tables[i] != reserved && tables.count(coded.tables[i]) >= threshold) {
                return 4;
            }
        }
        return 2;
    }
    case Kind::End: return 0;
    }
    return 0;
}

}  // namespace

TableLayout table_layout(const Tables& tables, uint32_t table, uint8_t flags) {
    if (table >= 56 || (table >= 45 && table < 48))
        throw ParseError{3, 0, "tables: invalid table layout"};
    TableLayout result;
    const auto add = [&](size_t bytes) {
        const auto i = result.columns++;
        result.offsets[i + 1] = static_cast<uint8_t>(result.offsets[i] + bytes);
    };
    const auto index_size = [&](size_t target) { return tables.count(target) < 65536 ? 2u : 4u; };
    // Absent pointer, edit-and-continue and portable PDB tables have a row
    // width even in ordinary compressed metadata. The parser still rejects
    // an unsupported table when actual rows are present.
    switch (table) {
    case 3: case 5: case 7: case 19: case 22: add(index_size(table + 1)); break;
    case 30: add(4); add(4); break;
    case 31: add(4); break;
    case 48: add(width(tables, value, flags)); add(width(tables, mvid, flags)); add(width(tables, value, flags)); add(width(tables, mvid, flags)); break;
    case 49: add(2); add(width(tables, value, flags)); break;
    case 50: add(index_size(6)); add(2); add(2); add(2); add(4); add(4); break;
    case 51: add(2); add(2); add(width(tables, name, flags)); break;
    case 52: add(width(tables, name, flags)); add(width(tables, value, flags)); break;
    case 53: add(2); add(width(tables, value, flags)); break;
    case 54: add(index_size(6)); add(index_size(6)); break;
    case 55: add(width(tables, tag(has_attribute), flags)); add(width(tables, mvid, flags)); add(width(tables, value, flags)); break;
    default:
        for (const auto& column : schema[table]) {
            if (column.kind == Kind::End) break;
            add(width(tables, column, flags));
        }
        break;
    }
    return result;
}

// A standalone PDB contains no ordinary metadata rows. Even if #Pdb
// references a large external table, its empty local tables use small
// table indices. Heap index widths still follow the stream flags.
TableLayout empty_table_layout(uint32_t table, uint8_t flags) {
    if (table >= 45) throw ParseError{3, 0, "tables: invalid empty layout"};
    TableLayout result;
    const auto add = [&](uint8_t bytes) {
        const auto i = result.columns++;
        result.offsets[i + 1] = static_cast<uint8_t>(result.offsets[i] + bytes);
    };
    if (table == 30 || table == 31) {
        add(4);
        if (table == 30) add(4);
    } else if (schema[table][0].kind == Kind::End) {
        add(2);
    } else {
        for (const auto& column : schema[table]) {
            if (column.kind == Kind::End) break;
            const bool wide = column.kind == Kind::U32 || (column.kind == Kind::String && (flags & 1)) ||
                              (column.kind == Kind::Guid && (flags & 2)) || (column.kind == Kind::Blob && (flags & 4));
            add(wide ? 4 : 2);
        }
    }
    return result;
}

Tables::Tables(const PeView& pe)
    : Tables(pe.bytes(), pe.stream("#~").size ? pe.stream("#~") : pe.stream("#-"),
             pe.stream("#Strings"), pe.stream("#Blob"), pe.stream("#GUID"),
             pe.stream("#~").size != 0) {}

Tables::Tables(const std::vector<uint8_t>& bytes, FileRange data, FileRange strings,
               FileRange blobs, FileRange guids, bool compressed)
    : bytes_(bytes), reader_(bytes, data), strings_(strings), blobs_(blobs), guids_(guids) {
    const ByteReader file(bytes);
    file.require(strings.offset, strings.size, "tables: invalid #Strings range");
    file.require(blobs.offset, blobs.size, "tables: invalid #Blob range");
    file.require(guids.offset, guids.size, "tables: invalid #GUID range");
    reader_.require(data.offset, 24, "tables: truncated header");
    if (reader_.read32(data.offset) != 0) {
        throw ParseError{3, data.offset, "tables: invalid header"};
    }
    if (reader_.read16(data.offset + 4) != 2) {
        throw ParseError{3, data.offset + 4, "tables: invalid version"};
    }
    const uint8_t flags = reader_.read8(data.offset + 6);
    if ((flags & ~0x47u) != 0) {
        throw ParseError{3, data.offset + 6, "tables: invalid heap flags"};
    }
    const uint64_t mask = reader_.read64(data.offset + 8);
    if ((mask >> layouts_.size()) != 0) {
        throw ParseError{3, data.offset + 8, "tables: unknown table"};
    }
    size_t cursor = data.offset + 24;
    for (size_t table = 0; table < layouts_.size(); ++table) {
        Layout& entry = layouts_[table];
        entry.count_offset = data.offset + 8;
        if ((mask & (uint64_t{1} << table)) == 0) {
            continue;
        }
        if (schema[table][0].kind == Kind::End) {
            throw ParseError{compressed ? 3 : 5, data.offset + 8, "tables: pointer or edit table"};
        }
        reader_.require(cursor, 4, "tables: missing row count");
        entry.count_offset = cursor;
        entry.rows = reader_.read32(cursor);
        if (entry.rows > 0x00ffffffu) {
            throw ParseError{3, cursor, "tables: row count exceeds token range"};
        }
        cursor += 4;
    }
    if (flags & 0x40) {
        reader_.require(cursor, 4, "tables: missing extra data");
        cursor += 4;
    }
    const size_t end = data.offset + data.size;
    for (size_t table = 0; table < layouts_.size(); ++table) {
        Layout& entry = layouts_[table];
        if (entry.rows == 0) {
            continue;
        }
        entry.start = cursor;
        size_t row_bytes = 0;
        for (const Column& column : schema[table]) {
            if (column.kind == Kind::End) {
                break;
            }
            row_bytes += width(*this, column, flags);
            entry.offsets[++entry.columns] = row_bytes;
        }
        if (entry.rows > (end - cursor) / row_bytes) {
            throw ParseError{3, entry.count_offset, "tables: rows exceed stream"};
        }
        cursor += entry.rows * row_bytes;
    }
    if (strings.size && bytes[strings.offset] != 0) {
        throw ParseError{3, strings.offset, "tables: invalid #Strings origin"};
    }
    if (blobs.size && bytes[blobs.offset] != 0) {
        throw ParseError{3, blobs.offset, "tables: invalid #Blob origin"};
    }
    if (guids.size % 16 != 0) {
        throw ParseError{3, guids.offset, "tables: partial GUID"};
    }
    validate_indices();
}

const Tables::Layout& Tables::layout(size_t table) const {
    if (table >= layouts_.size()) {
        throw ParseError{3, 0, "tables: invalid table number"};
    }
    return layouts_[table];
}

uint32_t Tables::count(size_t table) const { return layout(table).rows; }
size_t Tables::count_offset(size_t table) const { return layout(table).count_offset; }

size_t Tables::offset(size_t table, uint32_t rid, size_t column) const {
    const Layout& entry = layout(table);
    if (rid == 0 || rid > entry.rows || column >= entry.columns) {
        throw ParseError{3, entry.count_offset, "tables: invalid cell"};
    }
    return entry.start + (rid - 1) * entry.offsets[entry.columns] + entry.offsets[column];
}

uint32_t Tables::get(size_t table, uint32_t rid, size_t column) const {
    const size_t at = offset(table, rid, column);
    const auto& offsets = layouts_[table].offsets;
    return offsets[column + 1] - offsets[column] == 2 ? reader_.read16(at) : reader_.read32(at);
}

std::string_view Tables::string(uint32_t index) const {
    if (index == 0) {
        return {};
    }
    if (index >= strings_.size) {
        throw ParseError{3, strings_.offset, "tables: invalid string index"};
    }
    const size_t at = strings_.offset + index;
    const char* start = reinterpret_cast<const char*>(bytes_.data() + at);
    const char* end = static_cast<const char*>(std::memchr(start, 0, strings_.size - index));
    if (!end) {
        throw ParseError{3, at, "tables: unterminated string"};
    }
    const std::string_view result(start, static_cast<size_t>(end - start));
    if (!valid_utf8(result)) {
        throw ParseError{3, at, "tables: invalid UTF-8 string"};
    }
    return result;
}

FileRange Tables::guid(uint32_t index) const {
    if (index == 0) {
        return {};
    }
    if (index > guids_.size / 16) {
        throw ParseError{3, guids_.offset, "tables: invalid GUID index"};
    }
    return {guids_.offset + (index - 1) * size_t{16}, 16};
}

FileRange Tables::blob(uint32_t index) const {
    if (index == 0) {
        return {};
    }
    if (index >= blobs_.size) {
        throw ParseError{3, blobs_.offset, "tables: invalid blob index"};
    }
    const size_t at = blobs_.offset + index;
    const size_t remaining = blobs_.size - index;
    const uint8_t first = bytes_[at];
    const size_t prefix = first < 0x80 ? 1 : (first < 0xc0 ? 2 : 4);
    if (first >= 0xe0 || remaining < prefix) {
        throw ParseError{3, at, "tables: invalid blob length prefix"};
    }
    uint32_t length = first & (prefix == 1 ? 0x7fu : (prefix == 2 ? 0x3fu : 0x1fu));
    for (size_t i = 1; i < prefix; ++i) {
        length = (length << 8) | bytes_[at + i];
    }
    if ((prefix == 2 && length < 128) || (prefix == 4 && length < 16384) ||
        length > remaining - prefix) {
        throw ParseError{3, at, "tables: invalid blob length"};
    }
    return {at + prefix, length};
}

void Tables::validate_indices() const {
    // Different rows may share the same string or any UTF-8 suffix. Bound
    // repeated validation separately from the image's symbol expansion.
    size_t string_budget = 64 * 1024 * 1024;
    for (size_t table = 0; table < layouts_.size(); ++table) {
        const Layout& entry = layouts_[table];
        if (!entry.rows) {
            for (const Column& column : schema[table]) {
                if (column.kind == Kind::List && count(column.target)) {
                    throw ParseError{3, count_offset(column.target), "tables: orphan list entries"};
                }
            }
            continue;
        }
        for (uint32_t rid = 1; rid <= entry.rows; ++rid) {
            for (size_t i = 0; i < entry.columns; ++i) {
                const Column& column = schema[table][i];
                if (column.kind == Kind::U16 || column.kind == Kind::U32) {
                    continue;
                }
                const uint32_t index = get(table, rid, i);
                if (index == 0 && column.optional) {
                    continue;
                }
                const size_t at = offset(table, rid, i);
                switch (column.kind) {
                case Kind::String: {
                    if (index >= strings_.size || (!column.optional && bytes_[strings_.offset + index] == 0)) {
                        throw ParseError{3, at, "tables: invalid string index"};
                    }
                    const size_t length = string(index).size();
                    if (length > string_budget) {
                        throw ParseError{7, at, "tables: string validation limit"};
                    }
                    string_budget -= length;
                    break;
                }
                case Kind::Guid:
                    if (index == 0 || index > guids_.size / 16) {
                        throw ParseError{3, at, "tables: invalid GUID index"};
                    }
                    break;
                case Kind::Blob:
                    if (index >= blobs_.size || (blob(index).size == 0 && !column.optional)) {
                        throw ParseError{3, at, "tables: invalid blob index"};
                    }
                    break;
                case Kind::Row:
                    if (index == 0 || index > count(column.target)) {
                        throw ParseError{3, at, "tables: invalid row index"};
                    }
                    break;
                case Kind::List:
                    if (index == 0 || index > count(column.target) + 1 ||
                        (rid == 1 ? index != 1 : index < get(table, rid - 1, i))) {
                        throw ParseError{3, at, "tables: invalid list range"};
                    }
                    break;
                case Kind::Tagged: {
                    const Coded& coded = *column.coded;
                    const uint32_t selector = index & ((1u << coded.bits) - 1);
                    const uint32_t target = index >> coded.bits;
                    if (selector >= coded.count || coded.tables[selector] == reserved ||
                        target == 0 || target > count(coded.tables[selector])) {
                        throw ParseError{3, at, "tables: invalid coded index"};
                    }
                    break;
                }
                default: break;
                }
            }
        }
    }
}

}  // namespace novaclr::metadata
