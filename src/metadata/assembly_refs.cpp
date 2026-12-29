#include "metadata/assembly_refs.h"

#include "base/sha256.h"

#include <array>
#include <memory>
#include <mutex>
#include <utility>

namespace novaclr::metadata {
namespace {

uint32_t rotate(uint32_t x, unsigned bits) {
    return (x << bits) | (x >> (32 - bits));
}

// AssemblyRef uses the low 64 bits of SHA-1 in reverse byte order.
// Only for converting an already bounded full public key to its CLI name.
std::string key_token(const PeView& pe, FileRange key) {
    if (key.size == 0) {
        return "null";
    }
    const auto* bytes = pe.bytes().data() + key.offset;
    std::vector<uint8_t> padded(bytes, bytes + key.size);
    padded.push_back(0x80);
    while (padded.size() % 64 != 56) {
        padded.push_back(0);
    }
    const uint64_t bits = key.size * uint64_t{8};
    for (int i = 7; i >= 0; --i) {
        padded.push_back(static_cast<uint8_t>(bits >> (8 * i)));
    }
    std::array<uint32_t, 5> state{0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0xc3d2e1f0};
    for (size_t block = 0; block < padded.size(); block += 64) {
        uint32_t words[80]{};
        for (size_t i = 0; i < 64; ++i) {
            words[i / 4] = (words[i / 4] << 8) | padded[block + i];
        }
        for (size_t i = 16; i < 80; ++i) {
            words[i] = rotate(words[i - 3] ^ words[i - 8] ^ words[i - 14] ^ words[i - 16], 1);
        }
        auto [a, b, c, d, e] = state;
        for (size_t i = 0; i < 80; ++i) {
            uint32_t f = 0;
            if (i < 20) {
                f = ((b & c) | (~b & d)) + 0x5a827999u;
            } else if (i < 40) {
                f = (b ^ c ^ d) + 0x6ed9eba1u;
            } else if (i < 60) {
                f = ((b & c) | (c & d) | (b & d)) + 0x8f1bbcdcu;
            } else {
                f = (b ^ c ^ d) + 0xca62c1d6u;
            }
            const uint32_t next = rotate(a, 5) + f + e + words[i];
            e = d;
            d = c;
            c = rotate(b, 30);
            b = a;
            a = next;
        }
        state[0] += a;
        state[1] += b;
        state[2] += c;
        state[3] += d;
        state[4] += e;
    }
    constexpr char hex[] = "0123456789abcdef";
    std::string result;
    for (size_t i = 0; i < 8; ++i) {
        const uint8_t byte = static_cast<uint8_t>(state[4 - i / 4] >> ((i % 4) * 8));
        result += hex[byte >> 4];
        result += hex[byte & 15];
    }
    return result;
}

struct Name {
    std::string text;
    uint32_t parent = 0;
    uint32_t reference = 0;
    bool visiting = false;
};

struct Snapshot {
    explicit Snapshot(const std::vector<uint8_t>& input) : bytes(input), pe(bytes), tables(pe) {}
    const std::vector<uint8_t> bytes;
    const PeView pe;
    const Tables tables;
};

void charge(size_t& budget, size_t size, size_t offset) {
    if (size > budget) {
        throw ParseError{7, offset, "assembly: expanded names exceed limit"};
    }
    budget -= size;
}

// The two name trees have different parent encodings. Resolve each row once,
// iteratively, including children emitted before their parents.
std::vector<Name> names(const Tables& tables, size_t table, size_t& budget) {
    const bool exported = table == 39;
    const size_t column = exported ? 2 : 1;
    std::vector<Name> rows(tables.count(table) + 1);
    if (!exported) {
        for (uint32_t i = 1; i <= tables.count(41); ++i) {
            auto& row = rows[tables.get(41, i, 0)];
            if (row.parent != 0) {
                throw ParseError{3, tables.offset(41, i, 0), "assembly: duplicate nested type"};
            }
            row.parent = tables.get(41, i, 1);
        }
    } else {
        for (uint32_t i = 1; i < rows.size(); ++i) {
            const uint32_t impl = tables.get(39, i, 4);
            const bool forwarder = (tables.get(39, i, 0) & 0x00200000) != 0;
            if ((impl & 3) == 0) {
                throw ParseError{5, tables.offset(39, i, 4), "assembly: multi-module export"};
            }
            if (((impl & 3) == 1) != forwarder || tables.get(39, i, 1) != 0) {
                throw ParseError{3, tables.offset(39, i, 0), "assembly: invalid forwarder"};
            }
            if (forwarder) {
                rows[i].reference = impl >> 2;
            } else {
                rows[i].parent = impl >> 2;
            }
        }
    }
    std::vector<uint32_t> chain;
    for (uint32_t i = 1; i < rows.size(); ++i) {
        uint32_t rid = i;
        while (rid && rows[rid].text.empty()) {
            if (rows[rid].visiting) {
                throw ParseError{3, tables.offset(table, rid, column), "assembly: circular enclosing type"};
            }
            rows[rid].visiting = true;
            chain.push_back(rid);
            rid = rows[rid].parent;
        }
        while (!chain.empty()) {
            rid = chain.back();
            chain.pop_back();
            Name& row = rows[rid];
            const size_t at = tables.offset(table, rid, column);
            const auto simple = tables.string(tables.get(table, rid, column));
            const auto ns = tables.string(tables.get(table, rid, column + 1));
            if (simple.find_first_of(".+") != simple.npos || ns.find('+') != ns.npos ||
                (row.parent && !ns.empty())) {
                throw ParseError{5, at, "assembly: type name requires escaping"};
            }
            const std::string_view prefix = row.parent ? std::string_view(rows[row.parent].text) : ns;
            charge(budget, prefix.size() + 1 + simple.size(), at);
            if (!prefix.empty()) {
                row.text = prefix;
                row.text += row.parent ? '+' : '.';
            }
            row.text += simple;
            if (row.parent) {
                row.reference = rows[row.parent].reference;
            }
            row.visiting = false;
        }
    }
    return rows;
}

}  // namespace

std::string token_identity(const PeView& pe, const Tables& tables) {
    (void)read_assembly_identity(pe, tables); // Validate the full key before deriving its token.
    return assembly_detail::identity(pe, tables, 1, false, key_token(pe, tables.blob(tables.get(32, 1, 6))));
}

std::string token_reference_identity(const PeView& pe, const Tables& tables, uint32_t rid) {
    auto original = read_assembly_ref(pe, tables, rid);
    if (!(tables.get(35, rid, 4) & 1u)) {
        return original;
    }
    const auto key = tables.blob(tables.get(35, rid, 5));
    return assembly_detail::identity(pe, tables, rid, true, key_token(pe, key));
}

const std::array<uint8_t, 32>& AssemblyCatalog::content(const PeView& pe, const Image* loaded) {
    if (loaded && &loaded->bytes != &pe.bytes()) {
        throw ParseError{3, 0, "assembly: unrelated image owner"};
    }
    auto& key = pe.content_key_;
    std::call_once(key.once, [&] {
        key.digest = loaded ? loaded->sha256 : base::sha256(pe.bytes().data(), pe.bytes().size());
    });
    if (loaded && loaded->sha256 != key.digest) {
        throw ParseError{3, 0, "assembly: inconsistent image owner"};
    }
    return key.digest;
}

size_t AssemblyCatalog::add(const PeView& pe, const Tables& tables, const Image* loaded) {
    if (modules_.size() >= 1024 || tables.count(2) > 262144 || tables.count(39) > 262144 ||
        tables.count(35) > 262144) {
        throw ParseError{7, tables.count_offset(32), "assembly: catalog limit"};
    }
    Module module;
    module.identity = read_assembly_identity(pe, tables);
    module.digest = content(pe, loaded);
    const auto token = key_token(pe, tables.blob(tables.get(32, 1, 6)));
    module.token_identity = assembly_detail::identity(pe, tables, 1, false, token);
    size_t budget = 64 * 1024 * 1024;
    module.references.emplace_back();
    for (uint32_t i = 1; i <= tables.count(35); ++i) {
        auto reference = read_assembly_ref(pe, tables, i);
        charge(budget, reference.size(), tables.offset(35, i, 6));
        module.references.push_back(std::move(reference));
    }
    for (size_t table : {2u, 39u}) {
        auto rows = names(tables, table, budget);
        for (uint32_t i = 1; i < rows.size(); ++i) {
            const Entry candidate{table == 2 ? i : 0u, rows[i].reference, tables.offset(table, i, 0)};
            if (!module.types.emplace(std::move(rows[i].text), candidate).second) {
                throw ParseError{4, candidate.offset, "assembly: ambiguous type"};
            }
        }
    }
    modules_.push_back(std::move(module));
    return modules_.size() - 1;
}

size_t AssemblyCatalog::register_view(const PeView& pe, const Tables& tables,
                                      const std::shared_ptr<const void>& owner, const Image* loaded) {
    // Allocate before publishing the index. The final shared_ptr move cannot
    // throw, so an unsuccessful registration never leaves a partial entry.
    auto view = std::make_shared<const AssemblyView>(AssemblyView(pe, tables, owner));
    const auto index = add(pe, tables, loaded);
    modules_[index].view = std::move(view);
    return index;
}

size_t AssemblyCatalog::add_view(const PeView& pe, const Tables& tables) {
    if (!tables.belongs_to(pe)) {
        throw ParseError{3, tables.count_offset(32), "assembly: mismatched snapshot views"};
    }
    const size_t size = pe.bytes().size();
    if (modules_.size() >= 1024 || size > snapshot_limit_ - snapshot_bytes_) {
        throw ParseError{7, tables.count_offset(32), "assembly: snapshot limit"};
    }
    const auto index = add_view(std::make_shared<const Snapshot>(pe.bytes()));
    snapshot_bytes_ += size;
    return index;
}

const AssemblyView& AssemblyCatalog::open(size_t module) const {
    if (module >= modules_.size() || !modules_[module].view) {
        throw ParseError{4, 0, "assembly: no registered metadata view"};
    }
    return *modules_[module].view;
}

ResolvedType AssemblyCatalog::resolve(size_t source, uint32_t assembly_ref, std::string_view type) const {
    if (source >= modules_.size() || assembly_ref == 0 ||
        assembly_ref >= modules_[source].references.size()) {
        throw ParseError{3, 0, "assembly: invalid reference"};
    }
    return resolve(modules_[source].references[assembly_ref], type);
}

std::optional<size_t> AssemblyCatalog::lookup(std::string_view assembly, size_t reference_offset) const {
    std::optional<size_t> match;
    for (size_t i = 0; i < modules_.size(); ++i) {
        if (modules_[i].identity != assembly && modules_[i].token_identity != assembly) {
            continue;
        }
        if (match) {
            throw ParseError{4, reference_offset, "assembly: ambiguous identity"};
        }
        match = i;
    }
    return match;
}

std::optional<size_t> AssemblyCatalog::find(const PeView& pe, const Tables& tables) const {
    const auto identity = read_assembly_identity(pe, tables);
    const auto at = tables.offset(32, 1, 7);
    const auto match = lookup(identity, at);
    if (match && modules_[*match].digest != content(pe)) {
        throw ParseError{4, at, "assembly: catalog image mismatch"};
    }
    return match;
}

bool AssemblyCatalog::has_simple_name(std::string_view name) const noexcept {
    const auto fold = [](char c) { return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c; };
    for (const auto& module : modules_) {
        if (module.identity.find(',') != name.size()) {
            continue;
        }
        size_t i = 0;
        while (i < name.size() && fold(name[i]) == fold(module.identity[i])) {
            ++i;
        }
        if (i == name.size()) {
            return true;
        }
    }
    return false;
}

size_t AssemblyCatalog::bind(std::string_view assembly, size_t reference_offset) const {
    const auto match = lookup(assembly, reference_offset);
    if (!match) {
        throw ParseError{4, reference_offset, "assembly: missing identity"};
    }
    return *match;
}

ResolvedType AssemblyCatalog::resolve(std::string_view assembly, std::string_view type) const {
    std::vector<bool> seen(modules_.size());
    size_t offset = 0;
    for (;;) {
        const size_t match = bind(assembly, offset);
        if (seen[match]) {
            throw ParseError{4, offset, "assembly: forwarding cycle"};
        }
        seen[match] = true;
        const auto& module = modules_[match];
        const auto found = module.types.find(type);
        if (found == module.types.end()) {
            throw ParseError{4, offset, "assembly: missing type"};
        }
        const auto& entry = found->second;
        if (entry.definition) {
            return {match, entry.definition};
        }
        offset = entry.offset;
        assembly = module.references[entry.reference];
    }
}

}  // namespace novaclr::metadata
