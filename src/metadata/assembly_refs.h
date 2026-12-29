#ifndef NOVACLR_METADATA_ASSEMBLY_REFS_H
#define NOVACLR_METADATA_ASSEMBLY_REFS_H

#include "metadata/image.h"
#include "metadata/tables.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace novaclr::metadata {
namespace assembly_detail {

// The text is also used by MemberIdentity. Reject names that need escaping
// instead of conflating distinct metadata rows in that representation.
inline std::string identity(const PeView& pe, const Tables& tables, uint32_t rid,
                            bool reference, std::string_view token = {}) {
    const size_t table = reference ? 35 : 32;
    if (!tables.belongs_to(pe)) {
        throw ParseError{3, tables.count_offset(table), "assembly: mismatched metadata views"};
    }
    const size_t start = reference ? 0 : 1;
    const auto field = [&](size_t column) { return tables.get(table, rid, start + column); };
    const auto name = tables.string(field(6));
    const auto culture = tables.string(field(7));
    if (name.find(',') != name.npos || culture.find(',') != culture.npos || culture == "neutral") {
        throw ParseError{5, tables.offset(table, rid, start + 6), "assembly: ambiguous name or culture"};
    }
    const uint32_t flags = field(4);
    const bool full_key = (flags & 1u) != 0;
    const FileRange key = tables.blob(field(5));
    const size_t at = tables.offset(table, rid, start + 5);
    if (full_key && key.size == 0) {
        throw ParseError{3, at, "assembly: missing public key"};
    }
    if (!full_key && key.size != 0 && (!reference || key.size != 8)) {
        throw ParseError{3, at, "assembly: invalid public key token"};
    }
    if (name.size() > 1024 || culture.size() > 1024 || key.size > 16384) {
        throw ParseError{7, at, "assembly: identity size limit"};
    }
    ByteReader(pe.bytes()).require(key.offset, key.size, "assembly: key outside image");
    std::string result(name);
    result += ", Version=";
    for (size_t i = 0; i < 4; ++i) {
        if (i) {
            result += '.';
        }
        result += std::to_string(field(i));
    }
    result += ", Culture=";
    result += culture.empty() ? "neutral" : culture;
    result += (!token.empty() || (reference && !full_key)) ? ", PublicKeyToken=" : ", PublicKey=";
    if (!token.empty()) {
        result += token;
    } else if (key.size == 0) {
        result += "null";
    } else {
        constexpr char hex[] = "0123456789abcdef";
        for (size_t i = 0; i < key.size; ++i) {
            const uint8_t byte = pe.bytes()[key.offset + i];
            result += hex[byte >> 4];
            result += hex[byte & 15];
        }
    }
    result += ", Flags=" + std::to_string(token.empty() ? flags : flags & ~1u);
    return result;
}

}  // namespace assembly_detail

// The table view and PE must describe the same immutable bytes.
inline std::string read_assembly_ref(const PeView& pe, const Tables& tables, uint32_t rid) {
    return assembly_detail::identity(pe, tables, rid, true);
}

inline std::string read_assembly_identity(const PeView& pe, const Tables& tables) {
    if (tables.count(32) != 1) {
        throw ParseError{3, tables.count_offset(32), "assembly: expected one Assembly definition"};
    }
    return assembly_detail::identity(pe, tables, 1, false);
}

struct ResolvedType {
    size_t module;  // Stable index returned by AssemblyCatalog::add.
    uint32_t type_rid;
};

// Canonical AssemblyRef spelling for a definition, including unsigned images.
std::string token_identity(const PeView& pe, const Tables& tables);
// Same canonical spelling for an AssemblyRef containing a full public key.
// Token-only references retain the original checked identity.
std::string token_reference_identity(const PeView& pe, const Tables& tables, uint32_t rid);

// A read-only view keeps its module owner alive when copied. It contains
// metadata only; the caller still needs a checked executable binding.
class AssemblyView {
public:
    const PeView& pe;
    const Tables& tables;

private:
    friend class AssemblyCatalog;
    AssemblyView(const PeView& source, const Tables& rows, const std::shared_ptr<const void>& owner)
        : pe(source), tables(rows), owner_(owner) {}
    std::shared_ptr<const void> owner_;
};

// Caller-supplied images only. No probing, implicit version roll-forward,
// assembly execution or signature verification. Throws ParseError on failure.
class AssemblyCatalog {
public:
    static constexpr size_t max_snapshot_bytes = 64u * 1024 * 1024;
    AssemblyCatalog() = default;
    explicit AssemblyCatalog(size_t snapshot_limit) noexcept
        : snapshot_limit_(snapshot_limit < max_snapshot_bytes ? snapshot_limit : max_snapshot_bytes) {}

    // The optional image must be the immutable parse_image owner of pe.
    // Index-only registration never retains pointers to these arguments.
    size_t add(const PeView& pe, const Tables& tables, const Image* loaded = nullptr);
    // Temporary-input form: retain a bounded independent copy of the image.
    size_t add_view(const PeView& pe, const Tables& tables);
    // Registry form: retain the module containing the two stable views. Its
    // immutable image must remain valid for the lifetime of that module.
    template<class Owner>
    size_t add_view(const std::shared_ptr<Owner>& owner, const Image* loaded = nullptr) {
        static_assert(std::is_same_v<std::remove_cv_t<decltype(owner->pe)>, PeView>);
        static_assert(std::is_same_v<std::remove_cv_t<decltype(owner->tables)>, Tables>);
        if (!owner || !owner.use_count()) {
            throw ParseError{3, 0, "assembly: missing view owner"};
        }
        return register_view(owner->pe, owner->tables, owner, loaded);
    }
    // References remain valid across appends. Copy a view to retain it
    // beyond the catalog's lifetime, within its owning registry generation.
    const AssemblyView& open(size_t module) const;
    // A name alone cannot authorize use of the catalog's TypeDef numbers.
    // Return nullopt for an absent image; ambiguity and stale content fail.
    std::optional<size_t> find(const PeView& pe, const Tables& tables) const;
    // Only a caller already known by its registered backing image may bypass
    // name lookup. Copies, including byte-identical snapshots, still need an
    // unambiguous catalog match. Never use this to resolve an AssemblyRef.
    std::optional<size_t> find_source(const PeView& pe, const Tables& tables) const {
        std::optional<size_t> source;
        for (size_t i = 0; i < modules_.size(); ++i) {
            const auto& view = modules_[i].view;
            if (!view || &view->pe.bytes() != &pe.bytes()) continue;
            if (source) return find(pe, tables);
            source = i;
        }
        if (!source) return find(pe, tables);
        const auto& module = modules_[*source];
        if (read_assembly_identity(pe, tables) != module.identity || content(pe) != module.digest)
            throw ParseError{4, tables.offset(32, 1, 7), "assembly: catalog image mismatch"};
        return source;
    }
    // Only for detecting an occupied name before any symbolic fallback.
    // Neither version nor case is relaxed by the actual bind operation.
    bool has_simple_name(std::string_view name) const noexcept;
    size_t bind(std::string_view assembly, size_t reference_offset = 0) const;
    ResolvedType resolve(std::string_view assembly, std::string_view type) const;
    ResolvedType resolve(size_t source, uint32_t assembly_ref, std::string_view type) const;
    // A checked TypeRef path uses zero for Module. Its definition belongs
    // to this exact registration. Only AssemblyRefs may cross a forwarder.
    ResolvedType resolve_scope(size_t source, uint32_t assembly_ref, std::string_view type) const {
        if (assembly_ref) return resolve(source, assembly_ref, type);
        if (source >= modules_.size()) throw ParseError{3, 0, "assembly: invalid module"};
        const auto& types = modules_[source].types;
        const auto entry = types.find(type);
        if (entry == types.end()) throw ParseError{4, 0, "assembly: missing local type"};
        if (!entry->second.definition)
            throw ParseError{4, entry->second.offset, "assembly: forwarded local type"};
        return {source, entry->second.definition};
    }

private:
    size_t register_view(const PeView& pe, const Tables& tables, const std::shared_ptr<const void>& owner,
                         const Image* loaded);
    static const std::array<uint8_t, 32>& content(const PeView& pe, const Image* loaded = nullptr);
    std::optional<size_t> lookup(std::string_view assembly, size_t reference_offset) const;
    struct Entry {
        uint32_t definition;
        uint32_t reference;
        size_t offset;
    };
    struct Module {
        std::string identity;
        std::string token_identity;
        std::array<uint8_t, 32> digest;
        std::shared_ptr<const AssemblyView> view;
        std::vector<std::string> references;
        std::map<std::string, Entry, std::less<>> types;
    };
    std::vector<Module> modules_;
    size_t snapshot_limit_ = max_snapshot_bytes;
    size_t snapshot_bytes_ = 0;
};

}  // namespace novaclr::metadata

#endif
