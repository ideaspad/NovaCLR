#include "vm/reflection/catalog.h"

#include "metadata/member_ref.h"
#include "metadata/utf8.h"

#include <algorithm>
#include <map>
#include <set>
#include <utility>

namespace novaclr::vm::reflection {
namespace {

using metadata::ElementType;
using metadata::FileRange;
using metadata::ParseError;
using metadata::Tables;
constexpr uint32_t mask = 0xffffff;
constexpr uint32_t attribute = 0x0c000000;
constexpr size_t max_blob = 4 * 1024 * 1024;
constexpr std::string_view runtime =
    "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";

AttributeRef reference(const Tables& tables, uint32_t row) {
    // ECMA-335 II.24.2.6. Tables has validated the coded tags and RIDs.
    constexpr uint32_t targets[] = {6, 4, 1, 2, 8, 9, 10, 0, 14, 23, 20, 17, 26, 27,
                                    32, 35, 38, 39, 40, 42, 44, 43};
    const auto parent = tables.get(12, row, 0);
    const auto ctor = tables.get(12, row, 1);
    return {attribute | row, (targets[parent & 31] << 24) | (parent >> 5),
            ((ctor & 7) == 2 ? 0x06000000u : 0x0a000000u) | (ctor >> 3)};
}

bool system_type(const metadata::PeView& pe, const Tables& tables,
                 uint32_t token, std::string_view name) {
    if ((token >> 24) != 1) {
        return false;
    }
    const auto ref = token & mask;
    const auto scope = tables.get(1, ref, 0);
    return (scope & 3) == 2 && tables.string(tables.get(1, ref, 2)) == "System" &&
           tables.string(tables.get(1, ref, 1)) == name &&
           metadata::read_assembly_ref(pe, tables, scope >> 2) == runtime;
}

// Per record, so large Object[] values do not rescan the full type and
// field tables for every occurrence of an enum.
class Resolution {
public:
    Resolution(const Catalog& catalog, const metadata::PeView& pe, const Tables& tables)
        : catalog_(catalog), pe_(pe), tables_(tables) {}

    uint32_t local(std::string_view name, size_t at) {
        if (name.empty() || name.find('\0') != name.npos) {
            throw ParseError{3, at, "attribute: invalid type name"};
        }
        if (names_.empty()) {
            for (const auto& type : catalog_.types()) {
                auto entry = names_.emplace(type.full_name, type.token);
                if (!entry.second) {
                    entry.first->second = 0;
                }
            }
        }
        const auto found = names_.find(name);
        if (found == names_.end() || !found->second) {
            throw ParseError{5, at, "attribute: unresolved or ambiguous local type"};
        }
        return found->second;
    }

    void type_value(AttributeValue& value, size_t at) {
        if (!value.text) {
            return;
        }
        std::string_view name(*value.text);
        const auto comma = name.find(',');
        const auto full = name.substr(0, comma);
        name = full;
        if (name.size() >= 2 && name.substr(name.size() - 2) == "[]") {
            name.remove_suffix(2);
        }
        if (comma == name.npos) {
            value.type_token = local(name, at);
            return;
        }
        // Only the exact .NET 10 contract assembly is accepted. This is a
        // metadata projection and must never probe the filesystem for types.
        constexpr auto identity = runtime.substr(0, runtime.find(", Flags="));
        constexpr std::string_view known[] = {
            "System.Boolean", "System.Char", "System.SByte", "System.Byte",
            "System.Int16", "System.UInt16", "System.Int32", "System.UInt32",
            "System.Int64", "System.UInt64", "System.Single", "System.Double",
            "System.String", "System.Object", "System.Type", "System.Void"
        };
        const auto suffix = std::string_view(*value.text).substr(comma);
        if (suffix.substr(0, 2) != ", " || suffix.substr(2) != identity ||
            std::find(std::begin(known), std::end(known), name) == std::end(known)) {
            throw ParseError{5, at, "attribute: unsupported type or assembly"};
        }
        value.text->resize(full.size());
    }

    void declared(AttributeArgument& arg, uint32_t coded, size_t at) {
        constexpr uint32_t tags[] = {2, 1, 27};
        const auto row = coded >> 2;
        const auto tag = coded & 3;
        if (tag == 3 || !row || row > mask || row > tables_.count(tags[tag])) {
            throw ParseError{3, at, "attribute: invalid TypeDefOrRef"};
        }
        const auto type = (tags[tag] << 24) | row;
        if (arg.element == ElementType::Class) {
            if (!system_type(pe_, tables_, type, "Type")) {
                throw ParseError{5, at, "attribute: expected System.Type"};
            }
        } else {
            enumeration(arg, type, at);
        }
    }

    void enumeration(AttributeArgument& arg, uint32_t token, size_t at) {
        if ((token >> 24) != 2 || (token & mask) < 2) {
            throw ParseError{5, at, "attribute: expected local enum"};
        }
        arg.enum_token = token;
        auto entry = enums_.find(token);
        if (entry == enums_.end()) {
            const auto& type = catalog_.types().at((token & mask) - 2);
            if (!system_type(pe_, tables_, type.base_token, "Enum")) {
                throw ParseError{5, at, "attribute: not a System.Enum"};
            }
            const auto fields = catalog_.members(token, Kind::Field, DeclaredOnly | Instance | Public | NonPublic);
            if (fields.size() != 1 || fields[0].name != "value__" ||
                (fields[0].attributes & 0x600) != 0x600 ||
                fields[0].signature.size() != 2 || fields[0].signature[0] != 6) {
                throw ParseError{3, at, "attribute: invalid enum storage"};
            }
            const auto kind = static_cast<ElementType>(fields[0].signature[1]);
            if (kind < ElementType::I1 || kind > ElementType::U8) {
                throw ParseError{3, at, "attribute: expected integral enum storage"};
            }
            entry = enums_.emplace(token, kind).first;
        }
        arg.underlying = entry->second;
    }

private:
    const Catalog& catalog_;
    const metadata::PeView& pe_;
    const Tables& tables_;
    std::map<std::string_view, uint32_t> names_;
    std::map<uint32_t, ElementType> enums_;
};

// Each cursor is bounded by the individual blob, not just the image.
class Cursor {
public:
    Cursor(const std::vector<uint8_t>& bytes, FileRange range, Resolution& types)
        : bytes_(bytes), reader_(bytes, range), position_(range.offset), end_(range.offset + range.size),
          types_(types) {}

    size_t position() const { return position_; }
    void finish() const {
        if (position_ != end_) {
            throw ParseError{3, position_, "attribute: trailing bytes"};
        }
    }
    uint8_t byte() {
        const auto v = reader_.read8(position_);
        ++position_;
        return v;
    }
    uint16_t word() {
        const auto v = reader_.read16(position_);
        position_ += 2;
        return v;
    }
    uint32_t dword() {
        const auto v = reader_.read32(position_);
        position_ += 4;
        return v;
    }
    uint32_t compressed() {
        const size_t at = position_;
        const auto lead = byte();
        if (lead < 0x80) {
            return lead;
        }
        if (lead >= 0xe0) {
            throw ParseError{3, at, "attribute: invalid length prefix"};
        }
        const bool wide = lead >= 0xc0;
        uint32_t size = lead & (wide ? 0x1f : 0x3f);
        for (int i = 0; i < (wide ? 3 : 1); ++i) {
            size = (size << 8) | byte();
        }
        if (size < (wide ? 16384u : 128u)) {
            throw ParseError{3, at, "attribute: overlong length prefix"};
        }
        return size;
    }
    std::optional<std::string> string() {
        if (reader_.read8(position_) == 0xff) {
            ++position_;
            return std::nullopt;
        }
        const auto size = compressed();
        reader_.require(position_, size, "attribute: truncated SerString");
        std::string_view value(reinterpret_cast<const char*>(bytes_.data() + position_), size);
        if (!metadata::valid_utf8(value)) {
            throw ParseError{3, position_, "attribute: invalid UTF-8"};
        }
        position_ += size;
        return std::string(value);
    }

    enum class Grammar { Signature, Serialized };

    AttributeArgument shape(Grammar grammar) {
        AttributeArgument arg{};
        auto tag = byte();
        if (tag == static_cast<uint8_t>(ElementType::SzArray)) {
            arg.array = true;
            tag = byte();
        }
        arg.element = static_cast<ElementType>(tag);
        if (arg.element >= ElementType::Boolean && arg.element <= ElementType::String) {
            return arg;
        }
        const auto at = position_;
        if (grammar == Grammar::Signature) {
            if (arg.element == ElementType::Class || arg.element == ElementType::ValueType) {
                types_.declared(arg, compressed(), at);
            } else if (arg.element != ElementType::Object) {
                throw ParseError{5, at - 1, "attribute: unsupported argument type"};
            }
        } else if (tag == 0x50) {
            arg.element = ElementType::Class;
        } else if (tag == 0x51) {
            arg.element = ElementType::Object;
        } else if (tag == 0x55) {
            arg.element = ElementType::ValueType;
            const auto name = string();
            if (!name) {
                throw ParseError{3, at, "attribute: absent enum name"};
            }
            types_.enumeration(arg, types_.local(*name, at), at);
        } else {
            throw ParseError{3, at - 1, "attribute: invalid serialized type"};
        }
        return arg;
    }

    bool matches(const AttributeArgument& value, std::optional<FileRange> signature) {
        // The two built-in ObsoleteAttribute destinations have synthetic
        // String signatures. All other signatures refer to this image.
        if (!signature) {
            return value.element == ElementType::String && !value.array;
        }
        Cursor declaration(bytes_, *signature, types_);
        const auto declared = declaration.shape(Grammar::Signature);
        declaration.finish();
        return declared.element == value.element && declared.array == value.array &&
               declared.enum_token == value.enum_token;
    }

    void read_values(AttributeArgument& arg, unsigned depth = 0) {
        if (depth > 8) {
            throw ParseError{7, position_, "attribute: boxed value nesting limit"};
        }
        const auto count = arg.array ? dword() : 1;
        if (count == UINT32_MAX) {
            arg.null_array = true;
            return;
        }
        if (count > remaining_values_) {
            throw ParseError{7, position_, "attribute: value count limit"};
        }
        remaining_values_ -= count;
        for (uint32_t i = 0; i < count; ++i) {
            if (arg.element == ElementType::Object) {
                const auto at = position_;
                auto item = shape(Grammar::Serialized);
                if (item.element == ElementType::Object && !item.array) {
                    throw ParseError{3, at, "attribute: nested object tag"};
                }
                read_values(item, depth + 1);
                arg.boxed.push_back(std::move(item));
                continue;
            }
            auto& value = arg.values.emplace_back();
            switch (arg.enum_token ? arg.underlying : arg.element) {
            case ElementType::Boolean:
                value.bits = byte();
                if (value.bits > 1) {
                    throw ParseError{3, position_ - 1, "attribute: invalid boolean"};
                }
                break;
            case ElementType::I1: case ElementType::U1: value.bits = byte(); break;
            case ElementType::Char: case ElementType::I2: case ElementType::U2: value.bits = word(); break;
            case ElementType::I4: case ElementType::U4: case ElementType::R4: value.bits = dword(); break;
            case ElementType::I8: case ElementType::U8: case ElementType::R8:
                value.bits = reader_.read64(position_);
                position_ += 8;
                break;
            case ElementType::String: value.text = string(); break;
            case ElementType::Class: {
                const auto at = position_;
                value.text = string();
                types_.type_value(value, at);
                break;
            }
            default: throw ParseError{5, position_, "attribute: unsupported value"};
            }
        }
    }

private:
    const std::vector<uint8_t>& bytes_;
    metadata::ByteReader reader_;
    size_t position_;
    size_t end_;
    Resolution& types_;
    uint32_t remaining_values_ = 65536;
};

bool built_in(const metadata::MemberIdentity& id) {
    if (id.assembly != runtime || id.name != ".ctor") {
        return false;
    }
    using Signature = std::vector<uint8_t>;
    const auto& sig = id.signature;
    if (id.type == "System.Reflection.AssemblyMetadataAttribute") {
        return sig == Signature{0x20, 2, 1, 0x0e, 0x0e};
    }
    return id.type == "System.ObsoleteAttribute" &&
           (sig == Signature{0x20, 0, 1} || sig == Signature{0x20, 1, 1, 0x0e} ||
            sig == Signature{0x20, 2, 1, 0x0e, 2});
}

void check_base(const Catalog& catalog, const metadata::PeView& pe, const Tables& tables,
                uint32_t type, size_t at) {
    // Catalog construction rejected local inheritance cycles. Only the
    // verified System.Runtime reference can terminate this local chain.
    while ((type >> 24) == 2) {
        type = catalog.types().at((type & mask) - 2).base_token;
    }
    if (!system_type(pe, tables, type, "Attribute")) {
        throw ParseError{5, at, "attribute: unsupported base or assembly identity"};
    }
}

using Name = std::pair<Kind, std::string>;
using Destinations = std::map<Name, std::optional<FileRange>>;

Destinations destinations(const Catalog& catalog, const metadata::Image& image,
                          const Tables& tables, uint32_t type) {
    Destinations result;
    const auto signature_tail = [&](uint32_t token, size_t skip) {
        const auto blob = tables.blob(tables.get(token >> 24, token & mask, 2));
        return FileRange{blob.offset + skip, blob.size - skip};
    };
    constexpr auto flags = Instance | Public;
    for (const auto& f : catalog.members(type, Kind::Field, flags)) {
        if (!(f.attributes & 0x60) && f.signature.size() > 1 && f.signature[0] == 6) {
            result.emplace(Name{Kind::Field, f.name}, signature_tail(f.token, 1));
        }
    }
    for (const auto& p : catalog.members(type, Kind::Property, flags)) {
        if (!p.setter || p.signature.size() <= 2 || p.signature[0] != 0x28 || p.signature[1] != 0) {
            continue;
        }
        const auto& setter = image.methods[(p.setter & mask) - 1];
        const auto bytes = reinterpret_cast<const char*>(image.bytes.data() + setter.signature_offset);
        const std::string_view signature(bytes, setter.signature_size);
        // Require an ordinary public instance setter, void(T). In particular
        // do not accept a private setter on the strength of a public getter.
        if ((setter.flags & 7) == 6 && signature.substr(0, 3) == "\x20\x01\x01" &&
            signature.substr(3) == p.signature.substr(2)) {
            result.emplace(Name{Kind::Property, p.name}, signature_tail(p.token, 2));
        }
    }
    return result;
}

void named_arguments(Cursor& blob, AttributeData& data, const Destinations& allowed, uint16_t count) {
    std::set<Name> assigned;
    for (unsigned i = 0; i < count; ++i) {
        const size_t at = blob.position();
        const auto tag = blob.byte();
        if (tag != 0x53 && tag != 0x54) {
            throw ParseError{3, at, "attribute: invalid field or property tag"};
        }
        const auto kind = tag == 0x53 ? Kind::Field : Kind::Property;
        auto value = blob.shape(Cursor::Grammar::Serialized);
        const auto name = blob.string();
        if (!name || name->empty() || !assigned.emplace(kind, *name).second) {
            throw ParseError{3, at, "attribute: invalid or duplicate named argument"};
        }
        const auto entry = allowed.find({kind, *name});
        if (entry == allowed.end() || !blob.matches(value, entry->second)) {
            throw ParseError{3, at, "attribute: unknown or mismatched named argument"};
        }
        blob.read_values(value);
        data.named.push_back({kind, *name, std::move(value)});
    }
    blob.finish();
}

}  // namespace

std::vector<AttributeRef> Catalog::attribute_rows() const {
    const auto count = tables_.count(12);
    if (count > 262144) {
        throw ParseError{7, tables_.count_offset(12), "attribute: row limit"};
    }
    std::vector<AttributeRef> rows;
    rows.reserve(count);
    for (uint32_t row = 1; row <= count; ++row) {
        rows.push_back(reference(tables_, row));
    }
    return rows;
}

AttributeData Catalog::attribute_data(uint32_t token) const {
    const auto row = token & mask;
    if ((token & ~mask) != attribute || !row || row > tables_.count(12)) {
        throw ParseError{3, 0, "attribute: invalid CustomAttribute token"};
    }
    AttributeData data;
    data.reference = reference(tables_, row);
    const auto ctor = data.reference.constructor;
    const auto at = tables_.offset(12, row, 1);
    const auto local = (ctor >> 24) == 6;
    const auto signature = tables_.blob(tables_.get(ctor >> 24, ctor & mask, local ? 4 : 2));
    const auto payload = tables_.blob(tables_.get(12, row, 2));
    if (payload.size > max_blob || signature.size > 4096) {
        throw ParseError{7, at, "attribute: blob limit"};
    }
    if (payload.size == 0) {
        throw ParseError{3, tables_.offset(12, row, 2), "attribute: absent value blob"};
    }
    uint32_t owner = 0;
    if (local) {
        const auto& method = image_.methods[(ctor & mask) - 1];
        if (method.name != ".ctor" || (method.flags & 0x1810) != 0x1800) {
            throw ParseError{3, at, "attribute: expected instance constructor"};
        }
        data.type_name = method.type;
        owner = find_type(method.type).token;
        check_base(*this, pe_, tables_, owner, at);
    } else {
        metadata::MemberIdentity id;
        if (metadata::read_member_identity(pe_, tables_, ctor, id) || !built_in(id)) {
            throw ParseError{5, at, "attribute: unsupported constructor identity"};
        }
        data.type_name = id.type;
    }
    Resolution types(*this, pe_, tables_);
    Cursor sig(image_.bytes, signature, types);
    Cursor blob(image_.bytes, payload, types);
    if (sig.byte() != 0x20) {
        throw ParseError{3, signature.offset, "attribute: expected HASTHIS"};
    }
    const auto fixed = sig.compressed();
    if (sig.byte() != 1) {
        throw ParseError{3, sig.position() - 1, "attribute: non-void constructor"};
    }
    if (blob.word() != 1) {
        throw ParseError{3, payload.offset, "attribute: invalid prolog"};
    }
    for (uint32_t i = 0; i < fixed; ++i) {
        auto item = sig.shape(Cursor::Grammar::Signature);
        blob.read_values(item);
        data.fixed.push_back(std::move(item));
    }
    sig.finish();
    const auto count = blob.word();
    if (count > 1024) {
        throw ParseError{7, blob.position() - 2, "attribute: named argument limit"};
    }
    Destinations allowed;
    if (count && local) {
        allowed = destinations(*this, image_, tables_, owner);
    } else if (count && data.type_name == "System.ObsoleteAttribute") {
        allowed.emplace(Name{Kind::Property, "DiagnosticId"}, std::nullopt);
        allowed.emplace(Name{Kind::Property, "UrlFormat"}, std::nullopt);
    }
    named_arguments(blob, data, allowed, count);
    return data;
}

}  // namespace novaclr::vm::reflection
