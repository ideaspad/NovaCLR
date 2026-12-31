#include "binding.h"

#include "loader/framework_input.h"
#include "metadata/cli_signature.h"

#include <algorithm>
#include <cstring>
#include <set>
#include <utility>

namespace novaclr::types {
namespace {

using metadata::CliTables;
using metadata::SignatureKind;
using metadata::TypeSignature;

constexpr std::uint32_t row_mask = 0x00ffffff;
constexpr std::uint32_t type_ref = 0x01000000;
constexpr std::uint32_t type_def = 0x02000000;
constexpr std::uint32_t method_def = 0x06000000;
constexpr std::uint32_t member_ref = 0x0a000000;
constexpr std::uint32_t type_spec = 0x1b000000;
constexpr std::uint32_t assembly_def = 0x20000001;
constexpr std::uint32_t assembly_ref = 0x23000000;
constexpr std::uint32_t exported_type = 0x27000000;
constexpr std::uint32_t nested_class = 0x29000000;
constexpr std::uint32_t max_chain = 256;
constexpr std::uint32_t max_modifier_depth = 64;

[[noreturn]] void fail(std::uint32_t image, const CliTables& tables, std::uint32_t token, Error error,
                       const char* reason, std::uint32_t column = 0) {
    throw Failure{error, reason, tables.file_offset(token, column), unknown_offset, token, 0, image};
}

void require_row(const CliTables& tables, std::uint32_t token, std::uint32_t kind) {
    const auto row = token & row_mask;
    if ((token & ~row_mask) != kind || !row || row > tables.rows(kind >> 24)) {
        throw Failure{Error::BadImage, "Invalid binding token", unknown_offset, unknown_offset, token};
    }
}

// Assembly starts with HashAlgId, AssemblyRef starts with MajorVersion.
// AssemblyRef.HashValue is not an assembly identity component.
bool matches(std::uint32_t image, const CliTables& source, std::uint32_t token, const CliTables& target,
             const loader::FrameworkInput* approved = nullptr,
             const loader::FrameworkInput* requester = nullptr) {
    const std::uint32_t start = token == assembly_def ? 1 : 0;
    for (auto column : {6u, 7u}) {
        if (source.string(source.column(token, start + column)) !=
            target.string(target.column(assembly_def, column + 1))) {
            return false;
        }
    }
    for (std::uint32_t i = 0; i < 4; ++i) {
        if (source.column(token, start + i) != target.column(assembly_def, i + 1)) {
            if (!requester || !approved || !requester->permits_redirect(token, *approved)) {
                return false;
            }
            break;
        }
    }
    const auto flags = source.column(token, start + 4);
    const auto target_flags = target.column(assembly_def, 5);
    if ((flags | target_flags) & 0x0f00u) {
        fail(image, source, token, Error::Unsupported, "Retargetable or non-default assembly identity", start + 4);
    }
    const auto requested = source.blob(source.column(token, start + 5));
    const auto actual = target.blob(target.column(assembly_def, 6));
    if (requested.size && !(flags & 1u) && actual.size) {
        // Only the image whose full content and assembly key were verified
        // by the loader can supply the corresponding short token.
        if (!approved) {
            fail(image, source, token, Error::Unsupported, "Public key token mapping required", start + 5);
        }
        const auto expected = approved->token();
        return requested.size == expected.size() &&
               std::equal(expected.begin(), expected.end(), requested.data);
    }
    return requested.size == actual.size && (flags & 1u) == (target_flags & 1u) &&
           (!actual.size || std::memcmp(requested.data, actual.data, actual.size) == 0);
}

void index_nesting(std::uint32_t id, const CliTables& tables, std::vector<std::uint32_t>& owners) {
    for (std::uint32_t i = 1; i <= tables.rows(41); ++i) {
        const auto token = nested_class | i;
        const auto inner = tables.column(token, 0);
        const auto outer = tables.column(token, 1);
        if (!inner || !outer || inner >= owners.size() || outer >= owners.size() || owners[inner]) {
            fail(id, tables, token, Error::BadImage, "Invalid or duplicate enclosing type");
        }
        owners[inner] = outer;
    }
    // Finish every parent chain once. An active row belongs to this walk.
    std::vector<std::uint8_t> state(owners.size());
    for (std::uint32_t i = 1; i < owners.size(); ++i) {
        auto row = i;
        while (row && !state[row]) {
            state[row] = 1;
            row = owners[row];
        }
        if (state[row] == 1) {
            fail(id, tables, type_def | row, Error::BadImage, "Nested type cycle");
        }
        for (row = i; row && state[row] == 1; row = owners[row]) {
            state[row] = 2;
        }
    }
}

// Signature trees are already depth-bounded by the metadata reader.
// Raw coded indices (including modifier types) are module-relative.
bool same_type(const BindingScope& scope, std::uint32_t from, const TypeSignature& a,
               std::uint32_t to, const TypeSignature& b, std::uint32_t depth = 0);

bool same_modifier_token(const BindingScope& scope, std::uint32_t from, std::uint32_t a,
                         std::uint32_t to, std::uint32_t b, std::uint32_t depth) {
    const bool a_spec = (a & ~row_mask) == type_spec;
    const bool b_spec = (b & ~row_mask) == type_spec;
    if (!a_spec && !b_spec) {
        return scope.type(from, a) == scope.type(to, b);
    }
    if (depth >= max_modifier_depth) {
        throw Failure{Error::LimitExceeded, "CLI modifier comparison depth exceeded"};
    }
    const auto decode = [&](std::uint32_t image, std::uint32_t token) {
        const auto& tables = scope.image(image).tables();
        return metadata::parse_signature(tables.blob(tables.column(token, 0)),
                                         SignatureKind::TypeSpec).return_type;
    };
    if (a_spec && b_spec) {
        return same_type(scope, from, decode(from, a), to, decode(to, b), depth + 1);
    }
    const auto spec = a_spec ? decode(from, a) : decode(to, b);
    const auto spec_image = a_spec ? from : to;
    const auto other_image = a_spec ? to : from;
    const auto other_token = a_spec ? b : a;
    return spec.modifiers.empty() && !spec.pinned &&
           (spec.element == 0x11 || spec.element == 0x12) &&
           scope.type(spec_image, spec.token) == scope.type(other_image, other_token);
}

bool same_type(const BindingScope& scope, std::uint32_t from, const TypeSignature& a,
               std::uint32_t to, const TypeSignature& b, std::uint32_t depth) {
    if (a.element != b.element || a.generic_kind != b.generic_kind || a.index != b.index ||
        a.pinned != b.pinned || a.rank != b.rank || a.sizes != b.sizes ||
        a.lower_bounds != b.lower_bounds || a.calling_convention != b.calling_convention ||
        a.generic_count != b.generic_count || a.sentinel != b.sentinel ||
        a.children.size() != b.children.size() || a.modifiers.size() != b.modifiers.size()) {
        return false;
    }
    if (a.token || b.token) {
        if (!a.token || !b.token || scope.type(from, a.token) != scope.type(to, b.token)) {
            return false;
        }
    }
    for (std::size_t i = 0; i < a.modifiers.size(); ++i) {
        if (a.modifiers[i].required != b.modifiers[i].required ||
            !same_modifier_token(scope, from, a.modifiers[i].token, to, b.modifiers[i].token, depth)) {
            return false;
        }
    }
    for (std::size_t i = 0; i < a.children.size(); ++i) {
        if (!same_type(scope, from, a.children[i], to, b.children[i], depth)) {
            return false;
        }
    }
    return true;
}

bool same_signature(const BindingScope& scope, std::uint32_t from, const metadata::SignatureTree& a,
                    std::uint32_t to, const metadata::SignatureTree& b) {
    if (a.calling_convention != b.calling_convention || a.generic_count != b.generic_count ||
        a.sentinel != b.sentinel || a.parameters.size() != b.parameters.size() ||
        !same_type(scope, from, a.return_type, to, b.return_type)) {
        return false;
    }
    for (std::size_t i = 0; i < a.parameters.size(); ++i) {
        if (!same_type(scope, from, a.parameters[i], to, b.parameters[i])) {
            return false;
        }
    }
    return true;
}

}  // namespace

BindingScope::BindingScope(std::vector<const metadata::CliImage*> images)
    : BindingScope(std::move(images), {}) {}

BindingScope::BindingScope(std::vector<const metadata::CliImage*> images,
                           const std::vector<const loader::FrameworkInput*>& framework)
    : images_(std::move(images)), framework_(images_.size()), owners_(images_.size()), types_(images_.size()) {
    if (images_.empty() || images_.size() > UINT32_MAX) {
        throw Failure{Error::BadArgument, "Invalid binding directory size"};
    }
    // Roles describe uses, not identities. Multiple distinct approved
    // assemblies can serve the Additional role in the same directory.
    std::set<std::string_view> digests;
    for (const auto* entry : framework) {
        if (!entry || !digests.insert(entry->digest()).second) {
            throw Failure{Error::BadArgument, "Missing or duplicate framework grant"};
        }
        const auto it = std::find(images_.begin(), images_.end(), &entry->image());
        if (it == images_.end()) {
            throw Failure{Error::BadArgument, "Framework grant does not own a directory image"};
        }
        const auto id = static_cast<std::uint32_t>(it - images_.begin());
        framework_[id] = entry;
        if (entry->role() == loader::FrameworkRole::CoreLib) {
            core_ = id;
        }
    }
    std::multimap<std::string_view, const CliTables*> assemblies;
    for (std::uint32_t id = 0; id < images_.size(); ++id) {
        const auto& module = image(id);
        const auto& tables = module.tables();
        const auto key = tables.blob(tables.column(assembly_def, 6));
        if (bool(tables.column(assembly_def, 5) & 1u) != bool(key.size)) {
            fail(id, tables, assembly_def, Error::BadImage, "Inconsistent assembly public key", 6);
        }
        const auto range = assemblies.equal_range(module.assembly_name());
        for (auto it = range.first; it != range.second; ++it) {
            if (matches(id, tables, assembly_def, *it->second)) {
                fail(id, tables, assembly_def, Error::ResolutionFailed, "Duplicate assembly identity");
            }
        }
        assemblies.emplace(module.assembly_name(), &tables);
        auto& owners = owners_[id];
        owners.resize(tables.rows(2) + 1);
        index_nesting(id, tables, owners);
        auto insert = [&](std::uint32_t token, std::uint32_t owner, std::uint32_t column) {
            const auto name = tables.string(tables.column(token, column));
            const auto ns = tables.string(tables.column(token, column + 1));
            if (name.empty() || !types_[id].emplace(TypeKey{owner, ns, name}, token).second) {
                fail(id, tables, token, Error::BadImage, "Empty or duplicate type declaration", column);
            }
        };
        for (std::uint32_t row = 1; row < owners.size(); ++row) {
            const auto token = type_def | row;
            const bool nested = (tables.column(token, 0) & 7u) >= 2;
            if (nested != (owners[row] != 0)) {
                fail(id, tables, token, Error::BadImage, "Type nesting and visibility disagree");
            }
            insert(token, owners[row], 1);
        }
        const auto export_count = tables.rows(39);
        std::vector<std::uint32_t> export_owners(export_count + 1);
        std::set<TypeKey> nested_exports;
        for (std::uint32_t row = 1; row <= export_count; ++row) {
            const auto token = exported_type | row;
            const auto implementation = tables.column(token, 4);
            // Nested exports follow the forwarded outer type at lookup time,
            // but their names, enclosing links, and acyclicity are still checked.
            if ((implementation & 3u) != 2u) {
                insert(token, 0, 2);
            } else {
                const auto enclosing = implementation >> 2;
                const auto name = tables.string(tables.column(token, 2));
                const auto ns = tables.string(tables.column(token, 3));
                if (!enclosing || enclosing > export_count || name.empty() ||
                    !nested_exports.emplace(enclosing, ns, name).second) {
                    fail(id, tables, token, Error::BadImage, "Invalid or duplicate nested export", 4);
                }
                export_owners[row] = enclosing;
            }
        }
        std::vector<std::uint8_t> export_state(export_count + 1);
        for (std::uint32_t i = 1; i <= export_count; ++i) {
            auto row = i;
            while (row && !export_state[row]) {
                export_state[row] = 1;
                row = export_owners[row];
            }
            if (export_state[row] == 1) {
                fail(id, tables, exported_type | row, Error::BadImage, "Nested export cycle", 4);
            }
            for (row = i; row && export_state[row] == 1; row = export_owners[row]) {
                export_state[row] = 2;
            }
        }
    }
}

const metadata::CliImage& BindingScope::image(std::uint32_t index) const {
    if (index >= images_.size() || !images_[index]) {
        throw Failure{Error::BadArgument, "Unknown image in binding scope"};
    }
    return *images_[index];
}

bool BindingScope::is_framework(std::uint32_t index) const {
    image(index);
    return framework_[index] != nullptr;
}

std::uint32_t BindingScope::enclosing(Definition type) const {
    require_row(image(type.image).tables(), type.token, type_def);
    const auto row = owners_[type.image][type.token & row_mask];
    return row ? type_def | row : 0;
}

std::uint32_t BindingScope::assembly(std::uint32_t source, std::uint32_t token) const {
    const auto target = lookup_assembly(source, token);
    if (!target) {
        fail(source, image(source).tables(), token, Error::ResolutionFailed, "Assembly identity not found", 6);
    }
    return *target;
}

std::optional<std::uint32_t> BindingScope::lookup_assembly(std::uint32_t source, std::uint32_t token) const {
    const auto& tables = image(source).tables();
    require_row(tables, token, assembly_ref);
    const auto key = tables.blob(tables.column(token, 5));
    const auto flags = tables.column(token, 4);
    if (flags & 0x0f00u) {
        fail(source, tables, token, Error::Unsupported, "Retargetable or non-default assembly identity", 4);
    }
    if ((flags & 1u) ? !key.size : key.size != 0 && key.size != 8) {
        fail(source, tables, token, Error::BadImage, "Invalid assembly reference key", 5);
    }
    const auto name = tables.string(tables.column(token, 6));
    bool present = false;
    std::optional<std::uint32_t> target;
    for (std::uint32_t id = 0; id < images_.size(); ++id) {
        if (images_[id]->assembly_name() != name) {
            continue;
        }
        present = true;
        if (matches(source, tables, token, images_[id]->tables(), framework_[id], framework_[source])) {
            if (framework_[source] && !framework_[id]) {
                fail(source, tables, token, Error::Unsupported, "Unverified framework dependency", 6);
            }
            if (target) {
                fail(source, tables, token, Error::ResolutionFailed, "Ambiguous assembly reference", 6);
            }
            target = id;
        }
    }
    if (!target && present) {
        fail(source, tables, token, Error::ResolutionFailed, "Assembly identity not found", 6);
    }
    return target;
}

Definition BindingScope::find_type(std::uint32_t id, std::string_view ns, std::string_view name) const {
    std::set<std::uint32_t> visited;
    Definition previous{};
    for (;;) {
        const auto& tables = image(id).tables();
        const auto it = types_[id].find(TypeKey{0, ns, name});
        if (it == types_[id].end()) {
            if (previous.token) {
                fail(previous.image, image(previous.image).tables(), previous.token,
                     Error::ResolutionFailed, "Forwarded declaration not found", 4);
            }
            throw Failure{Error::ResolutionFailed, "Top-level declaration not found"};
        }
        const auto token = it->second;
        if ((token & ~row_mask) == type_def) {
            return {id, token};
        }
        // The name and namespace are invariant for this entire walk.
        if (!visited.insert(id).second) {
            fail(id, tables, token, Error::BadImage, "Type forwarding cycle", 4);
        }
        if (visited.size() > max_chain) {
            fail(id, tables, token, Error::LimitExceeded, "Type forwarding depth exceeded", 4);
        }
        const auto implementation = tables.column(token, 4);
        if ((implementation & 3u) != 1u) {
            fail(id, tables, token, Error::Unsupported, "Multi-module export", 4);
        }
        if (!(tables.column(token, 0) & 0x00200000u)) {
            fail(id, tables, token, Error::BadImage, "Missing type forwarder flag");
        }
        previous = {id, token};
        id = assembly(id, assembly_ref | (implementation >> 2));
    }
}

Definition BindingScope::type(std::uint32_t source, std::uint32_t token) const {
    const auto& tables = image(source).tables();
    if ((token & ~row_mask) == type_def) {
        require_row(tables, token, type_def);
        return {source, token};
    }
    if ((token & ~row_mask) == type_spec) {
        fail(source, tables, token, Error::Unsupported, "TypeSpec needs an instantiation context");
    }
    std::vector<std::uint32_t> nested;
    auto target = source;
    auto text = [&](std::uint32_t column) { return tables.string(tables.column(token, column)); };
    for (;;) {
        require_row(tables, token, type_ref);
        const auto scope = tables.column(token, 0);
        if ((scope & 3u) == 3u) {
            if (std::find(nested.begin(), nested.end(), token) != nested.end()) {
                fail(source, tables, token, Error::BadImage, "Nested reference cycle");
            }
            if (nested.size() >= max_chain) {
                fail(source, tables, token, Error::LimitExceeded, "Nested reference depth exceeded");
            }
            nested.push_back(token);
            token = type_ref | (scope >> 2);
            continue;
        }
        if ((scope & 3u) == 2u) {
            target = assembly(source, assembly_ref | (scope >> 2));
        } else if (!scope) {
            // ECMA-335 II.22.38: nil names an export of this assembly, never
            // a local TypeDef or a search across the supplied assemblies.
            if (!nested.empty()) {
                fail(source, tables, token, Error::Unsupported, "Nested reference through unscoped export");
            }
            const auto& index = types_[source];
            const auto entry = index.find(TypeKey{0, text(2), text(1)});
            if (entry == index.end() || (entry->second & ~row_mask) != exported_type) {
                fail(source, tables, token, Error::BadImage, "Missing export for unscoped TypeRef");
            }
        } else if (scope != 4u) {  // Module row 1
            fail(source, tables, token, Error::Unsupported, "External or unspecified module scope");
        }
        break;
    }
    Definition owner{};
    try {
        owner = find_type(target, text(2), text(1));
    } catch (Failure& failure) {
        if (!failure.token) {
            failure.image_index = source;
            failure.token = token;
            failure.file_offset = tables.file_offset(token, 1);
        }
        throw;
    }
    while (!nested.empty()) {
        token = nested.back();
        nested.pop_back();
        const auto& index = types_[owner.image];
        const auto it = index.find(TypeKey{owner.token & row_mask, text(2), text(1)});
        if (it == index.end()) {
            fail(source, tables, token, Error::ResolutionFailed, "Nested declaration not found", 1);
        }
        owner.token = it->second;
    }
    return owner;
}

Definition BindingScope::method(std::uint32_t source, std::uint32_t token) const {
    const auto& tables = image(source).tables();
    if ((token & ~row_mask) == method_def) {
        require_row(tables, token, method_def);
        return {source, token};
    }
    if ((token & ~row_mask) == 0x2b000000u) {
        fail(source, tables, token, Error::Unsupported, "MethodSpec needs an instantiation context");
    }
    require_row(tables, token, member_ref);
    const auto parent = tables.column(token, 0);
    if ((parent & 7u) > 1u) {
        fail(source, tables, token, Error::Unsupported, "Expected a TypeDef or TypeRef member parent");
    }
    const auto owner = type(source, ((parent & 1u) ? type_ref : type_def) | (parent >> 3));
    return {owner.image, find_declaration(source, token, owner, false)};
}

std::uint32_t BindingScope::find_declaration(std::uint32_t source, std::uint32_t token,
                                             Definition owner, bool field) const {
    const auto& tables = image(source).tables();
    require_row(tables, token, member_ref);
    const auto name = tables.string(tables.column(token, 1));
    const auto sig = metadata::parse_signature(tables.blob(tables.column(token, 2)), SignatureKind::MemberRef);
    if ((sig.kind == SignatureKind::Field) != field) {
        fail(source, tables, token, Error::BadImage, "MemberRef kind mismatch", 2);
    }
    if (!field && (sig.calling_convention & 15u) == 5u) {
        fail(source, tables, token, Error::Unsupported, "Vararg method reference", 2);
    }
    const auto& defs = image(owner.image).tables();
    require_row(defs, owner.token, type_def);
    const auto list = field ? 4u : 5u;
    const auto tag = field ? 0x04000000u : method_def;
    const auto kind = field ? SignatureKind::Field : SignatureKind::MethodDef;
    const auto end = (owner.token & row_mask) == defs.rows(2)
        ? defs.rows(tag >> 24) + 1 : defs.column(owner.token + 1, list);
    std::uint32_t match = 0;
    for (auto row = defs.column(owner.token, list); row < end; ++row) {
        const auto candidate = tag | row;
        if (defs.string(defs.column(candidate, field ? 1 : 3)) != name) {
            continue;
        }
        const auto blob = defs.blob(defs.column(candidate, field ? 2 : 4));
        const auto declared = metadata::parse_signature(blob, kind);
        if (same_signature(*this, source, sig, owner.image, declared)) {
            if (match) {
                fail(source, tables, token, Error::ResolutionFailed, "Ambiguous member declaration");
            }
            match = candidate;
        }
    }
    if (!match) {
        fail(source, tables, token, Error::ResolutionFailed, "Member declaration not found");
    }
    return match;
}

void BindingScope::validate_bases(Definition current) const {
    walk_bases(current, false);
}

std::optional<MissingBase> BindingScope::validate_static_bases(Definition current) const {
    return walk_bases(current, true);
}

std::optional<MissingBase> BindingScope::walk_bases(Definition current, bool allow_missing) const {
    std::set<std::pair<std::uint32_t, std::uint32_t>> seen;
    for (;;) {
        const auto& tables = image(current.image).tables();
        require_row(tables, current.token, type_def);
        if (!seen.emplace(current.image, current.token).second) {
            fail(current.image, tables, current.token, Error::BadImage, "Base type cycle", 3);
        }
        if (seen.size() > max_chain) {
            fail(current.image, tables, current.token, Error::LimitExceeded, "Base type depth exceeded", 3);
        }
        const auto base = tables.column(current.token, 3);
        if (!base) {
            return std::nullopt;
        }
        std::uint32_t token;
        if ((base & 3u) == 2u) {
            const auto blob = tables.blob(tables.column(type_spec | (base >> 2), 0));
            const auto spec = metadata::parse_signature(blob, SignatureKind::TypeSpec);
            if (spec.return_type.element != 0x15 || spec.return_type.generic_kind != 0x12 ||
                !spec.return_type.modifiers.empty()) {
                fail(current.image, tables, current.token, Error::BadImage, "Invalid base type specification", 3);
            }
            token = spec.return_type.token;
        } else {
            token = ((base & 1u) ? type_ref : type_def) | (base >> 2);
        }
        if (allow_missing && (token & ~row_mask) == type_ref) {
            // Only a direct, absent AssemblyRef is a deferred edge. A broken
            // nested/forwarded reference in a supplied image fails closed.
            const auto scope = tables.column(token, 0);
            if ((scope & 3u) == 2u && !lookup_assembly(current.image, assembly_ref | (scope >> 2))) {
                return MissingBase{current.image, token};
            }
        }
        current = type(current.image, token);
    }
}

}  // namespace novaclr::types
