#include "metadata/image.h"

#include "base/sha256.h"
#include "metadata/pe.h"
#include "metadata/signature.h"
#include "metadata/tables.h"
#include "metadata/type_spec.h"
#include "metadata/unsafe_accessor.h"

#include <algorithm>
#include <utility>

namespace novaclr::metadata {
namespace {

// ECMA-335 II.22. Tables validates the physical rows and all references before
// we follow them. Keep RID zero unused in every auxiliary index.
constexpr size_t module_table = 0;
constexpr size_t type_ref = 1;
constexpr size_t type_def = 2;
constexpr size_t method_def = 6;
constexpr size_t standalone_sig = 17;
constexpr size_t type_spec = 27;
constexpr size_t assembly_table = 32;
constexpr size_t nested_class = 41;
constexpr size_t generic_param = 42;
constexpr uint32_t max_definitions = 262144;
constexpr size_t max_image_bytes = 64 * 1024 * 1024;

// Repeated references to one heap item or a long chain of nested types can
// otherwise cost far more than the file size, even with fully valid indexes.
struct ExpansionBudget {
    size_t remaining = 64 * 1024 * 1024;

    void consume(size_t size, size_t offset) {
        if (size > remaining) {
            throw ParseError{7, offset, "metadata expansion limit"};
        }
        remaining -= size;
    }
};

void read_identity(Image& image, const Tables& tables, ExpansionBudget& budget) {
    if (tables.count(module_table) != 1) {
        throw ParseError{3, tables.count_offset(module_table), "expected one Module row"};
    }
    if (tables.count(assembly_table) != 1) {
        throw ParseError{3, tables.count_offset(assembly_table), "expected one Assembly row"};
    }
    image.module_name = tables.string(tables.get(module_table, 1, 1));
    const FileRange guid = tables.guid(tables.get(module_table, 1, 2));
    if (guid.size != image.mvid.size()) {
        throw ParseError{3, tables.offset(module_table, 1, 2), "missing Module MVID"};
    }
    std::copy_n(image.bytes.data() + guid.offset, guid.size, image.mvid.begin());
    if (std::all_of(image.mvid.begin(), image.mvid.end(), [](uint8_t value) { return value == 0; })) {
        throw ParseError{3, guid.offset, "empty Module MVID"};
    }

    image.assembly_name = tables.string(tables.get(assembly_table, 1, 7));
    const auto culture = tables.string(tables.get(assembly_table, 1, 8));
    const FileRange key = tables.blob(tables.get(assembly_table, 1, 6));
    const uint32_t flags = tables.get(assembly_table, 1, 5);
    if (((flags & 1u) != 0) != (key.size != 0)) {
        throw ParseError{3, tables.offset(assembly_table, 1, 6), "Assembly public key flag mismatch"};
    }
    budget.consume(image.module_name.size(), tables.offset(module_table, 1, 1));
    budget.consume(image.assembly_name.size(), tables.offset(assembly_table, 1, 7));
    budget.consume(culture.size(), tables.offset(assembly_table, 1, 8));
    budget.consume(key.size * 2, key.offset);
    auto& identity = image.assembly_identity;
    identity = image.assembly_name + ", Version=";
    for (size_t column = 1; column <= 4; ++column) {
        if (column != 1) {
            identity += '.';
        }
        identity += std::to_string(tables.get(assembly_table, 1, column));
    }
    identity += ", Culture=";
    identity += culture.empty() ? "neutral" : culture;
    identity += ", PublicKey=";
    if (key.size == 0) {
        identity += "null";
    }
    constexpr char digits[] = "0123456789abcdef";
    for (size_t i = 0; i < key.size; ++i) {
        const uint8_t value = image.bytes[key.offset + i];
        identity += digits[value >> 4];
        identity += digits[value & 15];
    }
    identity += ", Flags=" + std::to_string(flags);
}

struct TypeInfo {
    uint32_t parent = 0;
    uint32_t arity = 0;
    bool visiting = false;
    std::string name;
};

void read_type_names(const Tables& tables, std::vector<TypeInfo>& types, ExpansionBudget& budget) {
    for (uint32_t row = 1; row <= tables.count(nested_class); ++row) {
        const uint32_t child = tables.get(nested_class, row, 0);
        if (types[child].parent != 0) {
            throw ParseError{3, tables.offset(nested_class, row, 0), "duplicate NestedClass child"};
        }
        types[child].parent = tables.get(nested_class, row, 1);
    }

    // Resolve parents iteratively. Neither row order nor native recursion
    // depth should determine whether a well-formed nested path is accepted.
    std::vector<uint32_t> chain;
    for (uint32_t row = 1; row <= tables.count(type_def); ++row) {
        uint32_t rid = row;
        while (rid != 0 && types[rid].name.empty()) {
            TypeInfo& type = types[rid];
            if (type.visiting) {
                throw ParseError{3, tables.offset(type_def, rid, 0), "NestedClass cycle"};
            }
            const bool nested = (tables.get(type_def, rid, 0) & 7u) >= 2;
            if (nested != (type.parent != 0)) {
                throw ParseError{3, tables.offset(type_def, rid, 0), "TypeDef nesting flag mismatch"};
            }
            type.visiting = true;
            chain.push_back(rid);
            rid = type.parent;
        }
        while (!chain.empty()) {
            rid = chain.back();
            chain.pop_back();
            TypeInfo& type = types[rid];
            const auto name = tables.string(tables.get(type_def, rid, 1));
            const auto ns = tables.string(tables.get(type_def, rid, 2));
            const std::string_view prefix = type.parent == 0 ? ns : std::string_view(types[type.parent].name);
            const size_t offset = tables.offset(type_def, rid, 1);
            if (!prefix.empty()) {
                budget.consume(prefix.size() + 1, offset);
                type.name = prefix;
                type.name += type.parent == 0 ? '.' : '+';
            }
            budget.consume(name.size(), offset);
            type.name += name;
            type.visiting = false;
        }
    }
}

void read_arities(const Tables& tables, std::vector<TypeInfo>& types,
                  std::vector<uint32_t>& method_arities) {
    for (uint32_t rid = 1; rid <= tables.count(generic_param); ++rid) {
        const uint32_t owner = tables.get(generic_param, rid, 2); // TypeOrMethodDef
        uint32_t& arity = (owner & 1u) ? method_arities[owner >> 1] : types[owner >> 1].arity;
        if (tables.get(generic_param, rid, 0) != arity) {
            throw ParseError{3, tables.offset(generic_param, rid, 0), "invalid GenericParam number"};
        }
        ++arity;
    }
}

void read_body(Method& method, size_t rva_offset, const PeView& pe, const Tables& tables,
               SignatureContext context, ExpansionBudget& budget, bool accessor) {
    constexpr uint16_t abstract_or_pinvoke = 0x0400 | 0x2000;
    constexpr uint16_t forward_ref_or_internal_call = 0x0010 | 0x1000;
    const uint16_t code_type = method.impl_flags & 3u;
    const bool external = accessor || (method.flags & abstract_or_pinvoke) != 0 ||
                          (method.impl_flags & forward_ref_or_internal_call) != 0 || code_type == 3;
    if (external != (method.rva == 0)) {
        throw ParseError{3, rva_offset, "MethodDef RVA inconsistent with method flags"};
    }
    if (external) {
        method.supported = false;
        return;
    }
    if (code_type != 0 || (method.impl_flags & 4u) != 0) {
        pe.map_rva(method.rva, rva_offset, "unmapped non-IL method");
        method.supported = false;
        return;
    }
    const MethodBody body = pe.method_body(method.rva, rva_offset,
        {tables.count(type_ref), tables.count(type_def), tables.count(type_spec)});
    method.body_offset = body.body.offset;
    method.body_size = body.body.size;
    method.il_offset = body.il.offset;
    method.il_size = body.il.size;
    method.max_stack = body.max_stack;
    method.init_locals = body.init_locals;
    method.has_sections = body.has_sections;
    method.local_signature = body.local_signature;
    if (body.local_signature != 0) {
        const uint32_t rid = body.local_signature & 0x00ffffffu;
        if (rid == 0 || rid > tables.count(standalone_sig)) {
            throw ParseError{3, body.body.offset + 8, "invalid local StandAloneSig RID"};
        }
        const FileRange blob = tables.blob(tables.get(standalone_sig, rid, 0));
        budget.consume(blob.size, blob.offset);
        const LocalSignature locals = decode_local_signature(pe.bytes().data() + blob.offset,
                                                            blob.size, blob.offset, context);
        method.local_count = locals.count;
        method.locals_i32 = locals.all_i32;
    }
}

// The signature reader already validated the complete payload and canonical
// count. Require exactly one unmodified primitive byte per parameter/result.
bool narrow_signature(const uint8_t* bytes, size_t size, uint32_t count) {
    const size_t start = 1 + (count < 128 ? 1u : count < 16384 ? 2u : 4u);
    if (size != start + 1 + count || bytes[0] != 0) return false;
    // U4 also travels in an I4 register. Its signature still requires the
    // internal path, even if there is no 8- or 16-bit type in this method.
    bool internal = false;
    for (size_t i = start; i < size; ++i) {
        switch (static_cast<ElementType>(bytes[i])) {
        case ElementType::Boolean: case ElementType::Char:
        case ElementType::I1: case ElementType::U1:
        case ElementType::I2: case ElementType::U2:
        case ElementType::U4: internal = true; break;
        case ElementType::I4: break;
        default: return false;
        }
    }
    return internal;
}

Method read_method(const PeView& pe, const Tables& tables, const TypeInfo& type, uint32_t rid,
                   uint32_t method_arity, ExpansionBudget& budget, bool accessor) {
    Method method;
    method.token = 0x06000000u | rid;
    method.rva = tables.get(method_def, rid, 0);
    method.impl_flags = static_cast<uint16_t>(tables.get(method_def, rid, 1));
    method.flags = static_cast<uint16_t>(tables.get(method_def, rid, 2));
    const auto name = tables.string(tables.get(method_def, rid, 3));
    budget.consume(type.name.size() + name.size(), tables.offset(method_def, rid, 3));
    method.type = type.name;
    method.name = name;
    const FileRange blob = tables.blob(tables.get(method_def, rid, 4));
    method.signature_offset = blob.offset;
    method.signature_size = blob.size;
    budget.consume(blob.size, blob.offset);
    const SignatureContext context{tables.count(type_def), tables.count(type_ref), type.arity, method_arity};
    const bool is_static = (method.flags & 0x0010u) != 0;
    MethodSignature signature = decode_method_signature(pe.bytes().data() + blob.offset, blob.size,
                                                       blob.offset, context, is_static);
    budget.consume(signature.text.size(), blob.offset);
    method.signature = std::move(signature.text);
    method.calling_convention = signature.calling_convention;
    method.parameter_count = signature.parameter_count;
    method.supported = signature.supported && type.arity == 0 && method_arity == 0 && is_static;
    read_body(method, tables.offset(method_def, rid, 0), pe, tables, context, budget, accessor);
    method.narrow_scalar = !method.supported && is_static && !type.arity && !method_arity &&
                           method.il_size && !method.has_sections &&
                           narrow_signature(pe.bytes().data() + blob.offset, blob.size, method.parameter_count);
    return method;
}

}  // namespace

Image parse_image(const uint8_t* data, size_t size) {
    if (data == nullptr || size == 0) {
        throw ParseError{2, 0, "empty image input"};
    }
    if (size > max_image_bytes) {
        throw ParseError{7, 0, "image size limit"};
    }
    Image image;
    image.bytes.assign(data, data + size);
    const PeView pe(image.bytes);
    const Tables tables(pe);
    ExpansionBudget budget;
    read_identity(image, tables, budget);
    const uint32_t type_count = tables.count(type_def);
    const uint32_t method_count = tables.count(method_def);
    if (type_count == 0) {
        throw ParseError{3, tables.count_offset(type_def), "missing TypeDef"};
    }
    if (type_count > max_definitions || method_count > max_definitions) {
        const size_t table = type_count > max_definitions ? type_def : method_def;
        throw ParseError{7, tables.count_offset(table), "metadata definition limit"};
    }
    std::vector<TypeInfo> types(type_count + 1);
    std::vector<uint32_t> method_arities(method_count + 1);
    read_type_names(tables, types, budget);
    read_arities(tables, types, method_arities);
    const auto accessors = accessor::declarations(pe, tables, image);
    image.methods.reserve(method_count);
    // Tables has checked first RID, monotonicity and the one-past-end sentinel.
    for (uint32_t row = 1; row <= type_count; ++row) {
        const uint32_t first = tables.get(type_def, row, 5);
        const uint32_t end = row == type_count ? method_count + 1 : tables.get(type_def, row + 1, 5);
        for (uint32_t rid = first; rid < end; ++rid) {
            image.methods.push_back(read_method(pe, tables, types[row], rid, method_arities[rid],
                                                budget, accessors[rid]));
        }
    }
    image.sha256 = base::sha256(image.bytes.data(), image.bytes.size());
    return image;
}

int32_t resolve_method(const Image& image, std::string_view type, std::string_view name,
                       std::string_view signature, const Method*& result) noexcept {
    const Method* match = nullptr;
    bool generic_candidate = false;
    for (const Method& method : image.methods) {
        if (method.type != type || method.name != name || method.signature != signature || signature.empty()) {
            continue;
        }
        // M<T>(int) may coexist with M(int). ABI v1 can request only the latter.
        if ((method.calling_convention & 0x10u) != 0) {
            generic_candidate = true;
            continue;
        }
        if (match != nullptr) {
            return 4;
        }
        match = &method;
    }
    if (match == nullptr) {
        return generic_candidate ? 5 : 4;
    }
    if (!match->supported) {
        return 5;
    }
    result = match;
    return 0;
}

}  // namespace novaclr::metadata
