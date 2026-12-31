#include "cli_image.h"

#include "metadata/cli_signature.h"

namespace novaclr::metadata {
namespace {

constexpr std::uint32_t rid_mask = 0x00ffffff;
constexpr std::uint32_t type_def = 0x02000000;
constexpr std::uint32_t method_def = 0x06000000;
constexpr std::uint32_t assembly = 0x20000001;
constexpr std::uint32_t max_definitions = 1u << 20;
constexpr std::uint32_t max_eh_clauses = 1u << 20;
constexpr std::uint32_t bitness = 0x20002;
constexpr std::uint32_t static_method = 0x10;
constexpr std::uint32_t abstract_method = 0x400;
constexpr std::uint32_t pinvoke_method = 0x2000;
constexpr std::uint32_t synchronized_impl = 0x20;
constexpr std::uint32_t internal_call = 0x1000;
constexpr std::uint32_t code_type_and_unmanaged = 0x7;

std::vector<std::uint8_t> copy_file(Bytes input) {
    if (!input.data || input.size == 0) {
        throw Failure{Error::BadArgument, "Expected a non-empty PE byte range"};
    }
    return {input.data, input.data + input.size};
}

std::uint32_t argument_count(std::string_view text) {
    if (text.size() < 5 || text.substr(0, 4) != "i32(" || text.back() != ')') {
        throw Failure{Error::BadArgument, "Expected an i32 method signature"};
    }
    text.remove_prefix(4);
    text.remove_suffix(1);
    if (text.empty()) {
        return 0;
    }
    std::uint32_t count = 0;
    for (;;) {
        if (text.substr(0, 3) != "i32") {
            throw Failure{Error::BadArgument, "Expected an i32 parameter"};
        }
        text.remove_prefix(3);
        ++count;
        if (text.empty()) {
            return count;
        }
        if (text.front() != ',') {
            throw Failure{Error::BadArgument, "Expected a parameter separator"};
        }
        text.remove_prefix(1);
    }
}

struct ValueKind {
    std::string_view spelling;
    std::uint8_t element;
    std::uint32_t kind;
};

constexpr ValueKind value_kinds[] = {
    {"i32", 0x08, 1}, {"i64", 0x0a, 2}, {"f32", 0x0c, 3}, {"f64", 0x0d, 4}, {"object", 0x1c, 5}
};
constexpr std::uint32_t max_value_parameters = 1023;

std::uint32_t take_kind(std::string_view& text) {
    for (const auto& item : value_kinds) {
        if (text.substr(0, item.spelling.size()) == item.spelling) {
            text.remove_prefix(item.spelling.size());
            return item.kind;
        }
    }
    throw Failure{Error::BadArgument, "Expected a value type in the entry signature"};
}

std::vector<std::uint32_t> parse_values(std::string_view text) {
    std::vector<std::uint32_t> kinds{take_kind(text)};
    if (text.size() < 2 || text.front() != '(' || text.back() != ')') {
        throw Failure{Error::BadArgument, "Expected a parenthesized parameter list"};
    }
    text.remove_prefix(1);
    text.remove_suffix(1);
    while (!text.empty()) {
        if (kinds.size() > 1) {
            if (text.front() != ',') {
                throw Failure{Error::BadArgument, "Expected a parameter separator"};
            }
            text.remove_prefix(1);
        }
        const auto kind = take_kind(text);
        if (kinds.size() > max_value_parameters) {
            throw Failure{Error::LimitExceeded, "Too many entry parameters"};
        }
        kinds.push_back(kind);
    }
    return kinds;
}

// Signature identity precedes stack normalization. In particular, Boolean
// and UInt32 are not Int32, and a string is not an ELEMENT_TYPE_OBJECT.
bool value_signature(const MethodInfo& info, const std::vector<std::uint32_t>* kinds) {
    if (info.parameter_count > max_value_parameters) {
        return false;
    }
    const auto tree = parse_signature(info.signature, SignatureKind::MethodDef);
    if (tree.calling_convention || tree.generic_count || tree.sentinel != unknown_offset ||
        (kinds && tree.parameters.size() + 1 != kinds->size())) {
        return false;
    }
    const auto matches = [kinds](const TypeSignature& type, std::size_t index) {
        for (const auto& item : value_kinds) {
            if (type.element == item.element && !type.pinned && type.modifiers.empty()) {
                return !kinds || (*kinds)[index] == item.kind;
            }
        }
        return false;
    };
    if (!matches(tree.return_type, 0)) {
        return false;
    }
    for (std::size_t i = 0; i < tree.parameters.size(); ++i) {
        if (!matches(tree.parameters[i], i + 1)) {
            return false;
        }
    }
    return true;
}

bool valid_token(const CliTables& tables, std::uint32_t token, std::uint32_t table) {
    const auto row = token & rid_mask;
    return (token >> 24) == table && row && row <= tables.rows(table);
}

bool type_name_matches(std::string_view full, std::string_view ns, std::string_view name) {
    if (ns.empty()) {
        return full == name;
    }
    return full.size() > ns.size() && full[ns.size()] == '.' &&
           full.substr(0, ns.size()) == ns && full.substr(ns.size() + 1) == name;
}

// A type-equivalent declaration needs a TypeIdentifier attribute or an
// assembly-level type library opt-in. ComImport alone is insufficient.
// Unknown constructor parents withhold this proof without rejecting load.
bool possible_equivalence(const CliTables& rows, std::uint32_t attribute, bool assembly_level,
                          const std::vector<std::uint32_t>& owners, std::vector<std::uint32_t>& specifications) {
    const auto constructor = rows.column(attribute, 1);
    std::uint32_t type = 0;
    if ((constructor & 7u) == 2u) {
        type = owners.at(constructor >> 3);
    } else if ((constructor & 7u) == 3u) {
        const auto parent = rows.column(0x0a000000u | (constructor >> 3), 0);
        if ((parent & 7u) == 4u) {
            // Generic attributes may have a TypeSpec parent. The signature
            // was validated above. Inspect each distinct parent at most once.
            if (specifications.empty()) specifications.resize(rows.rows(27) + 1);
            auto& owner = specifications.at(parent >> 3);
            if (!owner) {
                const auto spec = 0x1b000000u | (parent >> 3);
                const auto tree = parse_signature(rows.blob(rows.column(spec, 0)), SignatureKind::TypeSpec);
                const auto tag = tree.return_type.token >> 24;
                if (tag != 1u && tag != 2u) return true;
                owner = tree.return_type.token;
            }
            type = owner;
        } else if ((parent & 7u) <= 1u) {
            type = ((parent & 7u) ? 0x01000000u : type_def) | (parent >> 3);
        } else {
            return true;
        }
    } else {
        return true;
    }
    if (rows.string(rows.column(type, 2)) != "System.Runtime.InteropServices") {
        return false;
    }
    const auto name = rows.string(rows.column(type, 1));
    return assembly_level
        ? name == "ImportedFromTypeLibAttribute" || name == "PrimaryInteropAssemblyAttribute"
        : name == "TypeIdentifierAttribute";
}

// Attribute recognition only restricts eligibility. It cannot grant service
// authority or turn an extern declaration into executable code.
bool has_attribute_name(const CliTables& tables, std::uint32_t attribute, std::string_view expected,
                        const std::vector<std::uint32_t>& owners, bool local_allowed) {
    const auto constructor = tables.column(attribute, 1);
    std::uint32_t type = 0;
    if ((constructor & 7u) == 2u && local_allowed) {
        const auto method = method_def | (constructor >> 3);
        if (tables.string(tables.column(method, 3)) != ".ctor") {
            return false;
        }
        type = owners[constructor >> 3];
    } else if ((constructor & 7u) == 3u) {  // CustomAttributeType.MemberRef
        const auto member = 0x0a000000u | (constructor >> 3);
        const auto parent = tables.column(member, 0);
        if ((parent & 7u) != 1u || tables.string(tables.column(member, 1)) != ".ctor") {
            return false;  // MemberRefParent.TypeRef
        }
        type = 0x01000000u | (parent >> 3);
    } else {
        return false;
    }
    return tables.string(tables.column(type, 1)) == expected &&
           tables.string(tables.column(type, 2)) == "System.Runtime.CompilerServices";
}

}  // namespace

CliImage::CliImage(Bytes input, PeMode mode) : CliImage(mode, copy_file(input)) {}

Bytes CliImage::file() const noexcept {
    return {storage_.data(), static_cast<std::uint32_t>(storage_.size())};
}

std::string_view CliImage::assembly_name() const {
    return tables_.string(tables_.column(assembly, 7));
}

void CliImage::check_target_x64() const {
    // An ordinary AnyCPU assembly is PE32/I386 even on a 64-bit runtime.
    // 32BITPREFERRED paired with 32BITREQUIRED only expresses a preference.
    const bool any_cpu = pe_.machine() == 0x14c && !pe_.pe32_plus();
    const bool amd64 = pe_.machine() == 0x8664 && pe_.pe32_plus();
    if ((!any_cpu && !amd64) || (pe_.flags() & bitness) == 2) {
        throw Failure{Error::Unsupported, "Image is incompatible with the x64 target"};
    }
}

void CliImage::check_target_wasm32() const {
    if (pe_.machine() != 0x14c || pe_.pe32_plus() || !(pe_.flags() & 1) ||
        (pe_.flags() & bitness) == 2) {
        throw Failure{Error::Unsupported, "Wasm32 requires an AnyCPU IL-only image"};
    }
}

std::uint32_t CliImage::method_end(std::uint32_t type_token) const {
    // List starts are one-based. Empty types may share their successor's
    // start, including the one-past-end value.
    return (type_token & rid_mask) == tables_.rows(2)
        ? tables_.rows(6) + 1 : tables_.column(type_token + 1, 5);
}

void CliImage::validate_directory(PeMode mode) {
    if (tables_.rows(0) != 1 || tables_.rows(2) == 0 || tables_.rows(32) > 1) {
        throw Failure{Error::BadImage, "Invalid module or assembly directory"};
    }
    if (tables_.rows(32) == 0) {
        throw Failure{Error::Unsupported, "Standalone netmodules are not supported"};
    }
    if (assembly_name().empty()) {
        throw Failure{Error::BadImage, "Missing assembly name", tables_.file_offset(assembly, 7)};
    }
    const auto entry = pe_.entry_point();
    if (entry && !valid_token(tables_, entry, 6)) {
        throw Failure{Error::BadImage, "Invalid managed entry point", pe_.entry_point_offset(),
                      unknown_offset, entry};
    }
    const auto type_count = tables_.rows(2);
    const auto method_count = tables_.rows(6);
    if (type_count + method_count > max_definitions) {
        throw Failure{Error::LimitExceeded, "Type and method directory limit exceeded"};
    }
    validate_signatures(tables_, file());
    generic_types_.resize(type_count + 1);
    for (std::uint32_t i = 1; i <= tables_.rows(42); ++i) {
        const auto owner = tables_.column(0x2a000000u | i, 2);
        if ((owner & 1) == 0) {
            generic_types_[owner >> 1] = true;
        }
    }
    method_owners_.resize(method_count + 1);
    for (std::uint32_t i = 1; i <= type_count; ++i) {
        const auto type = type_def | i;
        const auto start = tables_.column(type, 5);
        const auto end = method_end(type);
        if ((i == 1 && start != 1) || !start || start > end || end > method_count + 1) {
            throw Failure{Error::BadImage, "Invalid method list", tables_.file_offset(type, 5)};
        }
        for (auto row = start; row < end; ++row) {
            method_owners_[row] = type;
        }
    }
    // A reference pack can define its own ReferenceAssemblyAttribute. For
    // UnsafeAccessor, local constructors are limited to authenticated CoreLib.
    const bool local_allowed = mode == PeMode::FrameworkIL && assembly_name() == "System.Private.CoreLib";
    std::vector<bool> accessors(method_count + 1);
    std::vector<std::uint32_t> attribute_types;
    for (std::uint32_t i = 1; i <= tables_.rows(12); ++i) {
        const auto attribute = 0x0c000000u | i;
        const auto parent = tables_.column(attribute, 0);
        if (!equivalence_candidate_ && ((parent & 31u) == 3u || (parent & 31u) == 14u) &&
            possible_equivalence(tables_, attribute, (parent & 31u) == 14u, method_owners_, attribute_types)) {
            equivalence_candidate_ = attribute;
        }
        if (parent == ((1u << 5) | 14u) &&
            has_attribute_name(tables_, attribute, "ReferenceAssemblyAttribute", method_owners_, true)) {
            reference_assembly_ = true;
        }
        if ((parent & 31u) == 0 &&
            has_attribute_name(tables_, attribute, "UnsafeAccessorAttribute", method_owners_, local_allowed)) {
            accessors[parent >> 5] = true;
        }
    }
    std::uint32_t clause_count = 0;
    for (std::uint32_t i = 1; i <= method_count; ++i) {
        const auto token = method_def | i;
        const auto flags = tables_.column(token, 2);
        const auto impl = tables_.column(token, 1);
        const bool external = (flags & (abstract_method | pinvoke_method)) ||
                              (impl & internal_call) || (impl & 3) == 3;
        if (!tables_.column(token, 0)) {
            if (!external && !(accessors[i] && (flags & static_method))) {
                throw Failure{Error::BadImage, "Missing method body", tables_.file_offset(token),
                              unknown_offset, token};
            }
            continue;
        }
        if (flags & abstract_method) {
            throw Failure{Error::BadImage, "Abstract method has a body", tables_.file_offset(token),
                          unknown_offset, token};
        }
        const auto data = body(token);
        if (data.clauses.size() > max_eh_clauses - clause_count) {
            throw Failure{Error::LimitExceeded, "Exception directory limit exceeded",
                          tables_.file_offset(token), unknown_offset, token};
        }
        clause_count += static_cast<std::uint32_t>(data.clauses.size());
        validate_body(token, data);
    }
}

void CliImage::validate_body(std::uint32_t token, const MethodBody& data) const {
    if (data.local_signature) {
        const auto local = data.local_signature;
        const Bytes blob = valid_token(tables_, local, 17)
            ? tables_.blob(tables_.column(local, 0)) : Bytes{};
        if (!blob.size || blob.data[0] != 0x07) {
            const auto header = pe_.at_rva(tables_.column(token, 0), 12);
            const auto offset = static_cast<std::uint32_t>(header.data - storage_.data()) + 8;
            throw Failure{Error::BadImage, "Invalid local signature token", offset, unknown_offset, token};
        }
    }
    for (const auto& clause : data.clauses) {
        const auto type = clause.class_token_or_filter_offset;
        if (!clause.flags && !valid_token(tables_, type, 1) && !valid_token(tables_, type, 2) &&
            !valid_token(tables_, type, 27)) {
            throw Failure{Error::BadImage, "Invalid catch type", clause.file_offset, unknown_offset, token};
        }
    }
}

MethodInfo CliImage::method(std::uint32_t token) const {
    if (!valid_token(tables_, token, 6)) {
        throw Failure{Error::ResolutionFailed, "Invalid method definition", unknown_offset,
                      unknown_offset, token};
    }
    const auto blob = tables_.blob(tables_.column(token, 4));
    const auto signature = method_signature(blob);
    return {token, method_owners_[token & rid_mask], tables_.column(token, 0),
            tables_.column(token, 1), tables_.column(token, 2), tables_.string(tables_.column(token, 3)),
            blob, signature.parameter_count, signature.is_i32};
}

MethodBody CliImage::body(std::uint32_t token) const {
    if (!valid_token(tables_, token, 6)) {
        throw Failure{Error::ResolutionFailed, "Expected a MethodDef token", unknown_offset,
                      unknown_offset, token};
    }
    const auto rva = tables_.column(token, 0);
    if (!rva || (tables_.column(token, 1) & code_type_and_unmanaged) != 0) {
        throw Failure{Error::Unsupported, "Method has no managed IL body", tables_.file_offset(token),
                      unknown_offset, token};
    }
    try {
        return pe_.body(rva);
    } catch (Failure& failure) {
        if (failure.file_offset == unknown_offset) {
            failure.file_offset = tables_.file_offset(token);
        }
        failure.token = token;
        throw;
    }
}

std::uint32_t CliImage::resolve_i32(std::string_view type_name, std::string_view method_name,
                                    std::string_view signature) const {
    return resolve_public(type_name, method_name, argument_count(signature), nullptr);
}

std::uint32_t CliImage::resolve_values(std::string_view type_name, std::string_view method_name,
                                       std::string_view signature, std::vector<std::uint32_t>* kinds) const {
    if (type_name.empty() || method_name.empty()) {
        throw Failure{Error::BadArgument, "Expected a type and method name"};
    }
    auto parsed = parse_values(signature);
    const auto token = resolve_public(type_name, method_name,
                                      static_cast<std::uint32_t>(parsed.size() - 1), &parsed);
    if (kinds) {
        *kinds = std::move(parsed);
    }
    return token;
}

void CliImage::check_values_entry(std::uint32_t token) const {
    const auto info = method(token);
    if ((tables_.column(info.owner, 0) & 7) != 1 || generic_types_[info.owner & rid_mask] ||
        (info.flags & 0x17) != 0x16 || !value_signature(info, nullptr)) {
        throw Failure{Error::ResolutionFailed, "Expected a public static value entry",
                      tables_.file_offset(token), unknown_offset, token};
    }
}

std::uint32_t CliImage::resolve_public(std::string_view type_name, std::string_view method_name,
                                       std::uint32_t count, const std::vector<std::uint32_t>* kinds) const {
    std::uint32_t result = 0;
    for (std::uint32_t i = 1; i <= tables_.rows(2); ++i) {
        const auto type = type_def | i;
        if ((tables_.column(type, 0) & 7) != 1 || generic_types_[i] ||
            !type_name_matches(type_name, tables_.string(tables_.column(type, 2)),
                               tables_.string(tables_.column(type, 1)))) {
            continue;
        }
        const auto end = method_end(type);
        for (auto row = tables_.column(type, 5); row < end; ++row) {
            const auto token = method_def | row;
            if ((tables_.column(token, 2) & 0x17) != 0x16 ||
                tables_.string(tables_.column(token, 3)) != method_name) {
                continue;
            }
            const auto info = method(token);
            if (count != info.parameter_count || !(kinds ? value_signature(info, kinds) : info.is_i32)) {
                continue;
            }
            if (result) {
                throw Failure{Error::ResolutionFailed, "Ambiguous public static method",
                              tables_.file_offset(token), unknown_offset, token};
            }
            result = token;
        }
    }
    if (!result) {
        throw Failure{Error::ResolutionFailed, "No matching public static method"};
    }
    return result;
}

bool CliImage::has_initializer(std::uint32_t type_token) const {
    const auto end = method_end(type_token);
    for (auto row = tables_.column(type_token, 5); row < end; ++row) {
        if (tables_.string(tables_.column(method_def | row, 3)) == ".cctor") {
            return true;
        }
    }
    return false;
}

ScalarBody CliImage::scalar_body(std::uint32_t token) const {
    const auto info = method(token);
    if (reference_assembly_ || !info.is_i32 || !(info.flags & static_method) ||
        generic_types_[info.owner & rid_mask] || (info.flags & (abstract_method | pinvoke_method)) ||
        (info.impl_flags & (internal_call | synchronized_impl | code_type_and_unmanaged))) {
        throw Failure{Error::Unsupported, "Method requires a different execution path",
                      tables_.file_offset(token), unknown_offset, token};
    }
    if (has_initializer(type_def | 1) || has_initializer(info.owner)) {
        throw Failure{Error::Unsupported, "Method requires initialization support",
                      tables_.file_offset(token), unknown_offset, token};
    }
    const auto data = body(token);
    if (data.has_eh) {
        throw Failure{Error::Unsupported, "Method requires exception handling",
                      data.file_offset, unknown_offset, token};
    }
    std::uint32_t locals = 0;
    if (data.local_signature) {
        const auto index = tables_.column(data.local_signature, 0);
        try {
            locals = i32_locals(tables_.blob(index));
        } catch (Failure& failure) {
            failure.token = token;
            failure.file_offset = tables_.blob_file_offset(index);
            throw;
        }
    }
    return {data.il, info.parameter_count, locals, data.max_stack, data.init_locals, data.file_offset};
}

}  // namespace novaclr::metadata
