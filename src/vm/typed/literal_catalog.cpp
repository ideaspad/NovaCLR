#include "vm/typed/literal_catalog.h"

#include "vm/typed/bind_extension.h"

#include <algorithm>
#include <iterator>
#include <string>
#include <utility>

namespace novaclr::vm::typed {
namespace {

struct CatalogOwner {
    uint16_t assembly;
    std::string_view name;
    LiteralKind kind;
    uint32_t first;
    uint32_t count;
};
struct CatalogValue {
    std::string_view name;
    uint64_t bits;
};

struct CatalogText {
    std::string_view name;
    LiteralKind kind;
    std::u16string_view text;
};

struct PrimitiveField {
    std::string_view assembly;
    std::string_view owner;
    std::string_view name;
    LiteralKind kind;
    uint64_t bits;
    std::string_view enum_name{};
};
using IntegralField = PrimitiveField;

#include "vm/typed/literal_catalog.inc"
#include "vm/typed/literal_catalog_integral.inc"
#include "vm/typed/literal_catalog_primitive.inc"
#include "vm/typed/literal_catalog_text.inc"
#include "vm/typed/literal_catalog_enum.inc"
#include "vm/typed/literal_catalog_wide.inc"

struct PrimitiveRange {
    const PrimitiveField* first = nullptr;
    const PrimitiveField* last = nullptr;
};

struct Owners {
    const CatalogOwner* scalar = nullptr;
    const CatalogOwner* text = nullptr;
    const CatalogValue* data = values;
    PrimitiveRange integral{};
    PrimitiveRange primitive{};
};

template<size_t Size>
PrimitiveRange primitive_range(const PrimitiveField (&table)[Size],
                               std::string_view identity, std::string_view type) {
    const auto key = std::make_pair(identity, type);
    const auto first = std::lower_bound(std::begin(table), std::end(table), key,
        [](const PrimitiveField& field, const auto& target) {
            return std::make_pair(field.assembly, field.owner) < target;
        });
    auto last = first;
    while (last != std::end(table) && last->assembly == identity && last->owner == type) ++last;
    return first == last ? PrimitiveRange{} : PrimitiveRange{first, last};
}

template<size_t Size, size_t Names>
const CatalogOwner* find_owner(const CatalogOwner (&table)[Size], const std::string_view (&names)[Names],
                               std::string_view identity, std::string_view type) {
    const auto found = std::lower_bound(std::begin(names), std::end(names), identity);
    if (found == std::end(names) || *found != identity) return nullptr;
    const auto assembly = static_cast<uint16_t>(found - std::begin(names));
    const auto key = std::make_pair(assembly, type);
    const auto it = std::lower_bound(std::begin(table), std::end(table), key,
        [](const CatalogOwner& item, const auto& target) {
            return std::make_pair(item.assembly, item.name) < target;
        });
    if (it == std::end(table) || it->assembly != assembly || it->name != type) return nullptr;
    return it;
}

// Preserve namespace and nesting boundaries. An unqualified name with a
// literal dot or plus must not impersonate a qualified or nested TypeRef.
Owners owner_of(const Module& module, uint32_t token) {
    if (token >> 24 != 1) return {};
    const auto& t = module.tables;
    uint32_t row = token & 0xffffffu;
    std::string qualified;
    for (uint32_t depth = 0; depth < 32; ++depth) {
        if (!row || row > t.count(1)) return {};
        const auto name = t.string(t.get(1, row, 1));
        const auto ns = t.string(t.get(1, row, 2));
        if (name.empty() || name.size() > 1024 || ns.size() > 1024 ||
            name.find_first_of(".+") != name.npos || ns.find('+') != ns.npos) return {};
        if (!qualified.empty()) qualified.insert(0, 1, '+');
        qualified.insert(0, name);
        const auto scope = t.get(1, row, 0);
        if ((scope & 3u) == 3) {
            if (!ns.empty()) return {};
            row = scope >> 2;
            continue;
        }
        const auto ref = scope >> 2;
        if ((scope & 3u) != 2 || !ref || ref > t.count(35)) return {};
        if (!ns.empty()) {
            qualified.insert(0, 1, '.');
            qualified.insert(0, ns);
        }
        const auto identity = metadata::read_assembly_ref(module.pe, t, ref);
        const auto scalar = find_owner(owners, assemblies, identity, qualified);
        // Enum owners cannot also declare string literals. Keep the common
        // Int32 case on one static binary search, with no startup indexing.
        if (scalar && scalar->kind == LiteralKind::Int32Enum) return {scalar};
        Owners result{scalar};
        if (!scalar) {
            const auto extra = find_owner(enum_owners, enum_assemblies, identity, qualified);
            if (extra) return {extra, nullptr, enum_values};
            const auto wide = find_owner(wide_owners, wide_assemblies, identity, qualified);
            if (wide) result = {wide, nullptr, wide_values};
        }
        result.text = find_owner(text_owners, text_assemblies, identity, qualified);
        result.integral = primitive_range(integral_fields, identity, qualified);
        result.primitive = primitive_range(primitive_fields, identity, qualified);
        return result;
    }
    return {};
}

// Keep an enum's identity independent of the type which happens to
// declare a constant of that enum. These internal IDs are not IL tokens.
uint32_t enum_identity(const CatalogOwner* owner) {
    if (!owner) return 0;
    switch (owner->kind) {
    case LiteralKind::Int32Enum:
        return 0xf8000001u + static_cast<uint32_t>(owner - owners);
    case LiteralKind::Int16Enum: case LiteralKind::UInt16Enum:
    case LiteralKind::SByteEnum: case LiteralKind::ByteEnum: case LiteralKind::UInt32Enum:
        return 0xf8000001u + static_cast<uint32_t>(std::size(owners)) +
               static_cast<uint32_t>(owner - enum_owners);
    default: return 0;
    }
}

LiteralField primitive_field(const PrimitiveField& field, uint32_t token) {
    LiteralField result{field.bits, field.kind, token, field.name};
    if (field.enum_name.empty()) return result;
    const auto type = field.kind == LiteralKind::Int32Enum
        ? find_owner(owners, assemblies, field.assembly, field.enum_name)
        : find_owner(enum_owners, enum_assemblies, field.assembly, field.enum_name);
    result.enum_identity = enum_identity(type);
    if (!result.enum_identity || type->kind != field.kind) {
        throw metadata::ParseError{3, 0, "invalid catalog enum type"};
    }
    result.enum_name = field.enum_name;
    return result;
}

bool find_field(Owners entry, uint32_t token, std::string_view name, LiteralField& result) {
    const auto before = [](const auto& field, std::string_view key) { return field.name < key; };
    for (const auto range : {entry.integral, entry.primitive}) {
        if (!range.first) continue;
        const auto it = std::lower_bound(range.first, range.last, name, before);
        if (it != range.last && it->name == name) {
            result = primitive_field(*it, token);
            return true;
        }
    }
    if (entry.scalar) {
        const auto first = entry.data + entry.scalar->first;
        const auto last = first + entry.scalar->count;
        const auto it = std::lower_bound(first, last, name, before);
        if (it != last && it->name == name) {
            result = {it->bits, entry.scalar->kind, token, it->name};
            return true;
        }
    }
    if (entry.text) {
        const auto first = text_values + entry.text->first;
        const auto last = first + entry.text->count;
        const auto it = std::lower_bound(first, last, name, before);
        if (it != last && it->name == name) {
            result = {0, it->kind, token, it->name, it->text};
            return true;
        }
    }
    return false;
}

}  // namespace

std::string_view literal_owner_name(const Module& module, uint32_t token) {
    const auto entry = owner_of(module, token);
    if (entry.scalar) return entry.scalar->name;
    if (entry.text) return entry.text->name;
    if (entry.integral.first) return entry.integral.first->owner;
    if (entry.primitive.first) return entry.primitive.first->owner;
    return {};
}

bool literal_type(const Module& module, uint32_t token) {
    return !literal_owner_name(module, token).empty();
}

bool literal_enum_type(const Module& module, uint32_t token) {
    const auto owner = owner_of(module, token).scalar;
    return owner && owner->kind == LiteralKind::Int32Enum;
}

uint32_t literal_enum_identity(const Module& module, uint32_t token) {
    return enum_identity(owner_of(module, token).scalar);
}

bool literal_enum_kind(const Module& module, uint32_t token, LiteralKind& result) {
    const auto owner = owner_of(module, token).scalar;
    if (!owner || owner->kind == LiteralKind::Character || owner->kind == LiteralKind::Int64 ||
        owner->kind == LiteralKind::UInt64) return false;
    result = owner->kind;
    return true;
}

bool lookup_literal_field(const Module& module, uint32_t token,
                          std::string_view name, LiteralField& result) {
    return find_field(owner_of(module, token), token, name, result);
}

bool literal_fields(const Module& module, uint32_t token, std::vector<LiteralField>& result) {
    result.clear();
    const auto entry = owner_of(module, token);
    for (const auto range : {entry.integral, entry.primitive}) {
        for (auto it = range.first; it != range.last; ++it) {
            result.push_back(primitive_field(*it, token));
        }
    }
    if (entry.scalar) {
        for (uint32_t i = 0; i < entry.scalar->count; ++i) {
            const auto& value = entry.data[entry.scalar->first + i];
            result.push_back({value.bits, entry.scalar->kind, token, value.name});
        }
    }
    if (entry.text) {
        for (uint32_t i = 0; i < entry.text->count; ++i) {
            const auto& value = text_values[entry.text->first + i];
            result.push_back({0, value.kind, token, value.name, value.text});
        }
    }
    if ((entry.scalar && entry.text) || (entry.integral.first && entry.primitive.first) ||
        ((entry.integral.first || entry.primitive.first) && (entry.scalar || entry.text))) {
        std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) { return a.name < b.name; });
    }
    return !result.empty();
}

static uint8_t primitive_tag(LiteralKind kind) {
    switch (kind) {
    case LiteralKind::Boolean: return 2;
    case LiteralKind::Character: return 3;
    case LiteralKind::SByte: return 4;
    case LiteralKind::Byte: return 5;
    case LiteralKind::Int16: return 6;
    case LiteralKind::UInt16: return 7;
    case LiteralKind::Int32: return 8;
    case LiteralKind::UInt32: return 9;
    case LiteralKind::Int64: return 10;
    case LiteralKind::UInt64: return 11;
    case LiteralKind::Single: return 12;
    case LiteralKind::Double: return 13;
    case LiteralKind::String: case LiteralKind::Null: return 14;
    default: return 0;
    }
}

static bool named_literal(const Module& module, uint32_t token, LiteralField& field) {
    const auto& t = module.tables;
    const auto row = token & 0xffffffu;
    if (token >> 24 != 10 || !row || row > t.count(10)) return false;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7u) != 1) return false;
    const auto type = 0x01000000u | (parent >> 3);
    return lookup_literal_field(module, type, t.string(t.get(10, row, 1)), field);
}

static bool exact_signature(const Module& module, const LiteralField& field, Shape signature) {
    const auto type = field.type_token;
    if (const auto tag = primitive_tag(field.kind)) {
        if (!signature.end({6, tag})) return false;
    } else {
        uint32_t named = 0;
        if (!signature.take({6, 0x11}) || !signature.type_ref(named) || !signature.end()) return false;
        // Duplicate TypeRef rows can denote the same type. A matching
        // underlying integer representation alone does not identify an enum.
        if (field.enum_identity) {
            if (literal_enum_identity(module, named) != field.enum_identity) return false;
        } else if (named != type && owner_of(module, named).scalar != owner_of(module, type).scalar) return false;
    }
    return true;
}

bool resolve_literal_field(const Module& module, uint32_t token, LiteralField& result) {
    LiteralField field;
    if (!named_literal(module, token, field)) return false;
    const auto& t = module.tables;
    if (!exact_signature(module, field, Shape(module, t.blob(t.get(10, token & 0xffffffu, 2))))) return false;
    result = field;
    return true;
}

bool bind_literal_access(const Module& module, const Instruction& ins, Call& result, LiteralKind& kind) {
    if (((ins.op < 0x7e || ins.op > 0x80) && ins.op != 0xd0) || ins.is_volatile || ins.alignment) return false;
    const auto token = ins.operand;
    LiteralField field;
    if (!named_literal(module, token, field)) return false;
    const auto& t = module.tables;
    Shape signature(module, t.blob(t.get(10, token & 0xffffffu, 2)));
    uint32_t declared = 0;
    kind = field.kind;
    if (!exact_signature(module, field, signature)) {
        // Never access the field or reuse its actual type. Only a read with
        // a closed primitive signature or a known enum is eligible. Retain the
        // exact referenced type for verification even for two I4 enums.
        if (ins.op != 0x7e) return false;
        if (signature.take({6, 0x11})) {
            if (!signature.type_ref(declared) || !signature.end() ||
                !literal_enum_kind(module, declared, kind)) return false;
        } else {
            Shape primitive(module, t.blob(t.get(10, token & 0xffffffu, 2)));
            for (const auto candidate : {LiteralKind::Boolean, LiteralKind::Character,
                     LiteralKind::SByte, LiteralKind::Byte,
                     LiteralKind::Int16, LiteralKind::UInt16, LiteralKind::Int32, LiteralKind::UInt32,
                     LiteralKind::Int64, LiteralKind::UInt64, LiteralKind::Single, LiteralKind::Double,
                     LiteralKind::String}) {
                const auto tag = primitive_tag(candidate);
                if (!primitive.end({6, tag})) continue;
                kind = candidate;
                declared = tag;
                break;
            }
            if (!declared) return false;
        }
    }
    result = {{literal_result(kind), {}, false}, {Kind::LiteralOwner, field.type_token},
              token, Builtin::LiteralLoad, declared};
    return true;
}

}  // namespace novaclr::vm::typed
