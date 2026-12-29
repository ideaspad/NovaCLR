#include "metadata/field_data.h"

#include "metadata/assembly_refs.h"
#include "metadata/image.h"
#include "metadata/type_spec.h"

#include <cstddef>
#include <string_view>

namespace novaclr::metadata {
namespace {

constexpr size_t type_ref = 1;
constexpr size_t type_def = 2;
constexpr size_t field = 4;
constexpr size_t class_layout = 15;
constexpr size_t field_rva = 29;
constexpr size_t assembly = 32;
constexpr size_t nested_class = 41;
constexpr size_t generic_param = 42;
constexpr size_t max_data_bytes = 1024 * 1024;

enum class DataKind { Octets, I32, CoreU16, CoreU32, CoreOctets, CoreU64 };

bool core_data(DataKind kind) {
    return kind == DataKind::CoreU16 || kind == DataKind::CoreU32 || kind == DataKind::CoreOctets || kind == DataKind::CoreU64;
}

bool byte_data(DataKind kind) {
    return kind == DataKind::Octets || kind == DataKind::CoreOctets;
}

// A valid table index alone does not ensure a unique owner row. Do not
// rely on the sorted-table mask when checking an image supplied by the host.
uint32_t find_unique(const Tables& tables, size_t table, size_t column, uint32_t owner) {
    uint32_t found = 0;
    for (uint32_t row = 1; row <= tables.count(table); ++row) {
        if (tables.get(table, row, column) == owner) {
            if (found) {
                throw ParseError{3, tables.offset(table, row, column), "duplicate field data row"};
            }
            found = row;
        }
    }
    return found;
}

// External initializers refer to System.ValueType through the facade.
void check_external_base(const PeView& pe, const Tables& tables, uint32_t type) {
    const auto base = tables.get(type_def, type, 3);
    const auto parent = base >> 2;
    constexpr auto runtime =
        "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    if ((base & 3) != 1 || tables.string(tables.get(type_ref, parent, 1)) != "ValueType" ||
        tables.string(tables.get(type_ref, parent, 2)) != "System") {
        throw ParseError{3, tables.offset(type_def, type, 3), "invalid field data value type"};
    }
    const auto scope = tables.get(type_ref, parent, 0);
    if ((scope & 3) != 2 || read_assembly_ref(pe, tables, scope >> 2) != runtime) {
        throw ParseError{5, tables.offset(type_ref, parent, 0), "unsupported ValueType scope"};
    }
}

// CoreLib uses a local TypeDef instead of the facade's TypeRef. Verify both
// links of its hierarchy, including the root's identity and visibility.
uint32_t core_base(const Tables& tables, uint32_t type, std::string_view name, uint32_t shape) {
    const auto base = tables.get(type_def, type, 3);
    const auto parent = base >> 2;
    if ((base & 3u) != 0 || !parent || parent > tables.count(type_def) ||
        tables.string(tables.get(type_def, parent, 1)) != name ||
        tables.string(tables.get(type_def, parent, 2)) != "System") {
        throw ParseError{3, tables.offset(type_def, type, 3), "invalid CoreLib storage base"};
    }
    constexpr uint32_t class_mask = 0x1bfu; // Visibility, layout, interface, abstract, sealed.
    if ((tables.get(type_def, parent, 0) & class_mask) != shape ||
        find_unique(tables, nested_class, 0, parent) ||
        find_unique(tables, generic_param, 2, parent << 1)) {
        throw ParseError{3, tables.offset(type_def, parent, 0), "invalid CoreLib storage base shape"};
    }
    for (uint32_t row = 1; row <= tables.count(type_def); ++row) {
        if (row != parent && tables.string(tables.get(type_def, row, 1)) == name &&
            tables.string(tables.get(type_def, row, 2)) == "System") {
            throw ParseError{3, tables.offset(type_def, row, 1), "ambiguous CoreLib storage base"};
        }
    }
    return parent;
}

void check_storage_type(const PeView& pe, const Tables& tables, uint32_t type, DataKind kind) {
    const auto flags = tables.get(type_def, type, 0);
    // A sealed, non-abstract value type with an explicit size and no fields.
    constexpr uint32_t layout_mask = 0x18;
    constexpr uint32_t explicit_layout = 0x10;
    constexpr uint32_t interface_abstract_sealed = 0x20 | 0x80 | 0x100;
    if ((flags & layout_mask) != explicit_layout || (flags & interface_abstract_sealed) != 0x100) {
        throw ParseError{5, tables.offset(type_def, type, 0), "unsupported field data layout"};
    }
    if (core_data(kind)) {
        const auto value = core_base(tables, type, "ValueType", 0x81u); // public abstract
        const auto object = core_base(tables, value, "Object", 0x01u); // public
        if (tables.get(type_def, object, 3)) {
            throw ParseError{3, tables.offset(type_def, object, 3), "invalid CoreLib Object base"};
        }
    } else {
        check_external_base(pe, tables, type);
    }
    const auto end = type < tables.count(type_def) ? tables.get(type_def, type + 1, 4)
                                                   : tables.count(field) + 1;
    if (tables.get(type_def, type, 4) != end) {
        throw ParseError{5, tables.offset(type_def, type, 4), "field data type contains fields"};
    }
    for (uint32_t row = 1; row <= tables.count(generic_param); ++row) {
        if (tables.get(generic_param, row, 2) == (type << 1)) {
            throw ParseError{3, tables.offset(generic_param, row, 2), "open field data type"};
        }
    }
}

size_t storage_size(const PeView& pe, const Tables& tables, uint32_t rid, DataKind kind) {
    const FileRange signature = tables.blob(tables.get(field, rid, 2));
    if (signature.size < 2 || pe.bytes()[signature.offset] != 0x06) {
        throw ParseError{3, signature.offset, "invalid FIELD signature"};
    }
    // Small byte sequences can be packed into a primitive integer FieldDef.
    // Its width is explicit in the signature, independent of the host ABI.
    if (byte_data(kind) && signature.size == 2) {
        switch (pe.bytes()[signature.offset + 1]) {
        case 4: case 5: return 1;
        case 6: case 7: return 2;
        case 8: case 9: return 4;
        case 10: case 11: return 8;
        default: break;
        }
    }
    const auto node = decode_type_spec(pe.bytes().data() + signature.offset + 1,
        signature.size - 1, signature.offset + 1,
        {tables.count(type_def), tables.count(type_ref), 0, 0});
    if (node.kind != ElementType::ValueType || (node.type_token >> 24) != type_def) {
        throw ParseError{5, node.file_offset, "unsupported field data signature"};
    }
    const auto type = node.type_token & 0x00ffffffu;
    check_storage_type(pe, tables, type, kind);
    const uint32_t layout = find_unique(tables, class_layout, 2, type);
    if (!layout) {
        throw ParseError{3, node.file_offset, "missing field data ClassLayout"};
    }
    const auto pack = tables.get(class_layout, layout, 0);
    // Roslyn uses Pack=1 for InitializeArray byte blobs, Pack=2/4/8 for
    // CreateSpan<T> primitive blobs (short/char, int/float, long/double).
    // The fieldless value type has no member offsets to reinterpret.
    // Validate the actual RVA and byte count below.
    if (kind == DataKind::CoreU64 ? pack != 8
        : kind == DataKind::CoreU16 ? pack != 2
        : kind == DataKind::Octets ? (pack != 1 && pack != 2 && pack != 4 && pack != 8)
        : (pack != 1 && pack != 4)) {
        const bool valid = pack <= 128 && (pack & (pack - 1)) == 0;
        throw ParseError{valid ? 5 : 3, tables.offset(class_layout, layout, 0), "field data packing"};
    }
    const size_t size = tables.get(class_layout, layout, 1);
    const size_t at = tables.offset(class_layout, layout, 1);
    if (!size || (!byte_data(kind) && size % (kind == DataKind::CoreU64 ? 8 : kind == DataKind::CoreU16 ? 2 : 4) != 0)) {
        throw ParseError{3, at, "invalid field data size"};
    }
    if (size > max_data_bytes) {
        throw ParseError{7, at, "field data limit"};
    }
    return size;
}

FileRange data_extent(const PeView& pe, const Tables& tables, uint32_t field_token, DataKind kind) {
    const uint32_t rid = field_token & 0x00ffffffu;
    if (!tables.belongs_to(pe) || (field_token >> 24) != field || !rid || rid > tables.count(field)) {
        throw ParseError{3, tables.count_offset(field), "invalid field data token or image"};
    }
    if (core_data(kind) && token_identity(pe, tables) !=
        "System.Private.CoreLib, Version=10.0.0.0, Culture=neutral, PublicKeyToken=7cec85d7bea7798e, Flags=0") {
        throw ParseError{5, tables.offset(assembly, 1, 7), "expected CoreLib field data"};
    }
    const auto flags = tables.get(field, rid, 0);
    const auto at = tables.offset(field, rid, 0);
    const auto row = find_unique(tables, field_rva, 1, rid);
    constexpr uint32_t has_rva = 0x100;
    constexpr uint32_t is_static = 0x10;
    constexpr uint32_t init_only = 0x20;
    constexpr uint32_t literal = 0x40;
    if (((flags & has_rva) != 0) != (row != 0) ||
        (row && (!(flags & is_static) || (flags & literal)))) {
        throw ParseError{3, at, "inconsistent FieldRVA attributes"};
    }
    if (!row || !(flags & init_only)) {
        throw ParseError{5, at, "expected static readonly field data"};
    }
    const size_t size = storage_size(pe, tables, rid, kind);
    const size_t offset = tables.offset(field_rva, row, 0);
    const auto rva = tables.get(field_rva, row, 0);
    const auto mapped = pe.map_payload_rva(rva, offset, "invalid FieldRVA");
    const auto alignment = kind == DataKind::CoreU64 ? 8u : kind == DataKind::CoreU16 ? 2u : byte_data(kind) ? 1u : 4u;
    if (rva % alignment || size > mapped.size) {
        throw ParseError{3, offset, "misaligned or truncated field data"};
    }
    // ClassSize is the only byte count for an initializer. In the supported
    // layout it cannot consume another initializer in the same PE section.
    for (uint32_t other = 1; other <= tables.count(field_rva); ++other) {
        const auto start = tables.get(field_rva, other, 0);
        if (other != row && start >= rva && start - rva < size) {
            throw ParseError{3, tables.offset(field_rva, other, 0), "overlapping FieldRVA data"};
        }
    }
    return {mapped.offset, size};
}

}  // namespace

std::vector<uint8_t> read_core_u64_bytes(const PeView& pe, const Tables& tables,
                                        uint32_t field_token, uint32_t element_count) {
    const auto range = data_extent(pe, tables, field_token, DataKind::CoreU64);
    if (range.size != uint64_t{element_count} * 8) {
        throw ParseError{3, tables.offset(field, field_token & 0x00ffffffu, 2), "CoreLib Int64 extent mismatch"};
    }
    const auto* start = pe.bytes().data() + range.offset;
    return {start, start + range.size};
}

std::vector<uint8_t> read_core_byte_data(const PeView& pe, const Tables& tables,
                                         uint32_t field_token, uint32_t byte_count) {
    const auto range = data_extent(pe, tables, field_token, DataKind::CoreOctets);
    if (range.size != byte_count) {
        throw ParseError{3, tables.offset(field, field_token & 0x00ffffffu, 2), "CoreLib byte extent mismatch"};
    }
    const auto* start = pe.bytes().data() + range.offset;
    return {start, start + range.size};
}

std::vector<uint8_t> read_byte_data(const PeView& pe, const Tables& tables, uint32_t field_token) {
    const auto range = data_extent(pe, tables, field_token, DataKind::Octets);
    const auto* start = pe.bytes().data() + range.offset;
    return {start, start + range.size};
}

std::vector<int32_t> read_i32_data(const PeView& pe, const Tables& tables, uint32_t field_token) {
    const auto mapped = data_extent(pe, tables, field_token, DataKind::I32);
    const auto size = mapped.size;
    const ByteReader reader(pe.bytes(), mapped);
    std::vector<int32_t> result(size / 4);
    for (size_t i = 0; i < result.size(); ++i) {
        const auto bits = reader.read32(mapped.offset + i * 4);
        // Avoid implementation-defined conversion of out-of-range unsigned values.
        result[i] = bits <= INT32_MAX ? static_cast<int32_t>(bits)
                                      : -1 - static_cast<int32_t>(~bits);
    }
    return result;
}

std::vector<uint16_t> read_core_u16_data(const PeView& pe, const Tables& tables, uint32_t field_token) {
    const auto mapped = data_extent(pe, tables, field_token, DataKind::CoreU16);
    const ByteReader reader(pe.bytes(), mapped);
    std::vector<uint16_t> result(mapped.size / 2);
    for (size_t i = 0; i < result.size(); ++i) {
        result[i] = reader.read16(mapped.offset + i * 2);
    }
    return result;
}

std::vector<uint32_t> read_core_u32_data(const PeView& pe, const Tables& tables, uint32_t field_token) {
    const auto mapped = data_extent(pe, tables, field_token, DataKind::CoreU32);
    const ByteReader reader(pe.bytes(), mapped);
    std::vector<uint32_t> result(mapped.size / 4);
    for (size_t i = 0; i < result.size(); ++i) {
        result[i] = reader.read32(mapped.offset + i * 4);
    }
    return result;
}

}  // namespace novaclr::metadata
