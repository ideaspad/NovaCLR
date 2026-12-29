#include "vm/reflection/catalog.h"

#include "metadata/tables.h"

#include <algorithm>
#include <set>
#include <utility>

namespace novaclr::vm::reflection {
namespace {

using metadata::ParseError;
using metadata::Tables;
constexpr uint32_t type_def = 0x02000000;
constexpr uint32_t field_def = 0x04000000;
constexpr uint32_t method_def = 0x06000000;
constexpr uint32_t property_def = 0x17000000;
constexpr uint32_t rid_mask = 0x00ffffff;
constexpr uint32_t access_mask = 7;
constexpr uint32_t public_access = 6;
constexpr uint32_t static_member = 0x10;
constexpr uint32_t virtual_method = 0x40;
constexpr uint32_t new_slot = 0x100;

void charge(size_t& budget, size_t size, size_t offset) {
    if (size > budget) {
        throw ParseError{7, offset, "reflection: expanded metadata limit"};
    }
    budget -= size;
}

bool equal(std::string_view left, std::string_view right, bool ignore_case) {
    if (!ignore_case) {
        return left == right;
    }
    auto fold = [](char c) {
        if (static_cast<unsigned char>(c) >= 128) {
            throw ParseError{5, 0, "reflection: non-ASCII case folding"};
        }
        return c >= 'a' && c <= 'z' ? c - 'a' + 'A' : static_cast<int>(c);
    };
    return std::equal(left.begin(), left.end(), right.begin(), right.end(),
                      [&](char a, char b) { return fold(a) == fold(b); });
}

std::vector<Type> read_types(const Tables& tables, size_t& budget) {
    const uint32_t count = tables.count(2);
    if (count == 0 || tables.string(tables.get(2, 1, 1)) != "<Module>") {
        throw ParseError{3, tables.count_offset(2), "reflection: missing module type"};
    }
    std::vector<Type> types(count - 1);
    for (uint32_t row = 1; row <= tables.count(41); ++row) {
        const uint32_t child = tables.get(41, row, 0);
        const uint32_t parent = tables.get(41, row, 1);
        if (child < 2 || parent < 2) {
            throw ParseError{3, tables.offset(41, row, 0), "reflection: nested module type"};
        }
        types[child - 2].declaring_type = type_def | parent;
    }
    // parse_image checked nesting flags and cycles. Do not assume a parent's
    // RID precedes its children or use native recursion for untrusted depth.
    std::vector<uint32_t> pending;
    for (uint32_t row = 2; row <= count; ++row) {
        uint32_t rid = row;
        while (rid && types[rid - 2].full_name.empty()) {
            if (pending.size() >= types.size()) {
                throw ParseError{3, tables.offset(2, rid, 0), "reflection: cyclic nesting"};
            }
            pending.push_back(rid);
            rid = types[rid - 2].declaring_type & rid_mask;
        }
        while (!pending.empty()) {
            rid = pending.back();
            pending.pop_back();
            auto& type = types[rid - 2];
            type.token = type_def | rid;
            const uint32_t parent = type.declaring_type & rid_mask;
            const uint32_t visibility = tables.get(2, rid, 0) & access_mask;
            type.visible = parent ? visibility == 2 && types[parent - 2].visible : visibility == 1;
            const auto name = tables.string(tables.get(2, rid, 1));
            const auto ns = tables.string(tables.get(2, rid, 2));
            const size_t at = tables.offset(2, rid, 1);
            if (name.find_first_of(".+[],*&\\") != name.npos || ns.find_first_of("+[],*&\\") != ns.npos
                || (parent && !ns.empty())) {
                throw ParseError{5, at, "reflection: escaped type name"};
            }
            const auto prefix = parent ? std::string_view(types[parent - 2].full_name) : ns;
            charge(budget, prefix.size() + 1 + name.size(), at);
            if (!prefix.empty()) {
                type.full_name = prefix;
                type.full_name += parent ? '+' : '.';
            }
            type.full_name += name;
            const uint32_t base = tables.get(2, rid, 3);
            constexpr uint32_t tags[] = {type_def, 0x01000000, 0x1b000000};
            type.base_token = base ? tags[base & 3] | (base >> 2) : 0;
        }
    }
    // Check the inheritance graph once, before any member query expands it.
    std::vector<uint8_t> marks(count + 1);
    for (uint32_t row = 2; row <= count; ++row) {
        uint32_t current = type_def | row;
        while ((current & ~rid_mask) == type_def) {
            const auto rid = current & rid_mask;
            if (rid < 2 || marks[rid] == 1) {
                throw ParseError{3, tables.offset(2, row, 3), "reflection: invalid base chain"};
            }
            if (marks[rid] == 2) {
                break;
            }
            marks[rid] = 1;
            pending.push_back(rid);
            current = types[rid - 2].base_token;
        }
        for (auto rid : pending) {
            marks[rid] = 2;
        }
        pending.clear();
    }
    return types;
}

struct Accessors {
    uint32_t getter = 0;
    uint32_t setter = 0;
};

std::vector<Accessors> read_accessors(const Tables& tables) {
    std::vector<Accessors> accessors(tables.count(23) + 1);
    for (uint32_t row = 1; row <= tables.count(24); ++row) {
        const uint32_t association = tables.get(24, row, 2);
        if (!(association & 1)) {
            continue;  // Event.
        }
        const uint32_t role = tables.get(24, row, 0);
        if (role != 1 && role != 2) {
            throw ParseError{5, tables.offset(24, row, 0), "reflection: unsupported property role"};
        }
        auto& item = accessors[association >> 1];
        auto& slot = role == 1 ? item.setter : item.getter;
        if (slot) {
            throw ParseError{3, tables.offset(24, row, 1), "reflection: duplicate property accessor"};
        }
        slot = method_def | tables.get(24, row, 1);
    }
    return accessors;
}

uint32_t end_row(const Tables& tables, size_t owner, uint32_t row, size_t column, size_t target) {
    return row == tables.count(owner) ? tables.count(target) + 1 : tables.get(owner, row + 1, column);
}

void validate_property(const Tables& tables, const metadata::Image& image,
                       const Member& member, size_t offset) {
    const uint32_t owner = member.declaring_type & rid_mask;
    const auto signature = member.signature;
    if (member.getter == member.setter || signature.size() < 3 ||
        (signature[0] != 8 && signature[0] != 0x28)) {
        throw ParseError{3, offset, "reflection: invalid property"};
    }
    for (auto token : {member.getter, member.setter}) {
        if (!token) {
            continue;
        }
        const uint32_t rid = token & rid_mask;
        if (rid < tables.get(2, owner, 5) || rid >= end_row(tables, 2, owner, 5, 6)) {
            throw ParseError{3, offset, "reflection: foreign property accessor"};
        }
        const auto& method = image.methods[rid - 1];
        if (method.calling_convention != (signature[0] & 0x20)) {
            throw ParseError{3, offset, "reflection: property accessor scope mismatch"};
        }
        if (token == member.getter) {
            const std::string_view getter(
                reinterpret_cast<const char*>(image.bytes.data() + method.signature_offset),
                method.signature_size);
            if (getter.substr(1) != signature.substr(1)) {
                throw ParseError{3, offset, "reflection: getter signature mismatch"};
            }
        } else if (!method.parameter_count || (member.getter && method.parameter_count !=
                   image.methods[(member.getter & rid_mask) - 1].parameter_count + 1)) {
            throw ParseError{3, offset, "reflection: setter parameter count mismatch"};
        }
    }
}

// An inherited property excludes private accessors. Its remaining accessors
// collectively determine visibility, even for a public getter/private setter.
uint32_t effective_flags(const metadata::Image& image, Member& property, bool inherited) {
    uint32_t flags = 0;
    for (auto* token : {&property.getter, &property.setter}) {
        if (!*token) {
            continue;
        }
        const auto access = image.methods[(*token & rid_mask) - 1].flags;
        if (inherited && (access & access_mask) <= 1) {
            *token = 0;
        } else {
            flags = std::max(flags, static_cast<uint32_t>(access & (static_member | access_mask)));
        }
    }
    return flags;
}

}  // namespace

Catalog::Catalog(const metadata::Image& image) : image_(image), pe_(image.bytes), tables_(pe_) {
    const auto& tables = tables_;
    if (tables.count(6) != image.methods.size()) {
        throw ParseError{3, tables.count_offset(6), "reflection: mismatched method index"};
    }
    for (size_t number : {2, 4, 6, 23, 24}) {
        if (tables.count(number) > 262144) {
            throw ParseError{7, tables.count_offset(number), "reflection: definition limit"};
        }
    }
    size_t budget = 64 * 1024 * 1024;
    types_ = read_types(tables, budget);
    declared_.resize(tables.count(2) + 1);
    const auto blob = [&](uint32_t index) {
        auto range = tables.blob(index);
        charge(budget, range.size, range.offset);
        return std::string_view(reinterpret_cast<const char*>(image.bytes.data() + range.offset), range.size);
    };
    for (const auto& type : types_) {
        const auto owner = type.token & rid_mask;
        auto& items = declared_[owner];
        const auto fields_end = end_row(tables, 2, owner, 4, 4);
        for (auto row = tables.get(2, owner, 4); row < fields_end; ++row) {
            items.push_back({field_def | row, type.token, tables.string(tables.get(4, row, 1)),
                             blob(tables.get(4, row, 2)), tables.get(4, row, 0)});
        }
        const auto methods_end = end_row(tables, 2, owner, 5, 6);
        for (auto row = tables.get(2, owner, 5); row < methods_end; ++row) {
            const auto& method = image.methods[row - 1];
            if (method.name != ".ctor" && method.name != ".cctor") {
                items.push_back({method.token, type.token, method.name, blob(tables.get(6, row, 4)),
                                 method.flags});
            }
        }
    }
    const auto accessors = read_accessors(tables);
    std::vector<bool> mapped(declared_.size());
    for (uint32_t map = 1; map <= tables.count(21); ++map) {
        const auto owner = tables.get(21, map, 0);
        if (owner < 2 || mapped[owner]) {
            throw ParseError{3, tables.offset(21, map, 0), "reflection: invalid PropertyMap owner"};
        }
        mapped[owner] = true;
        const auto end = end_row(tables, 21, map, 1, 23);
        for (auto row = tables.get(21, map, 1); row < end; ++row) {
            Member item{property_def | row, type_def | owner, tables.string(tables.get(23, row, 1)),
                        blob(tables.get(23, row, 2)), tables.get(23, row, 0),
                        accessors[row].getter, accessors[row].setter};
            validate_property(tables, image, item, tables.offset(23, row, 2));
            declared_[owner].push_back(item);
        }
    }
}

Match Catalog::find_type(std::string_view full_name, bool ignore_case) const {
    Match result;
    for (auto& type : types_) {
        if (equal(type.full_name, full_name, ignore_case)) {
            if (result.token) {
                return {0, true};
            }
            result.token = type.token;
        }
    }
    return result;
}

std::vector<Member> Catalog::members(uint32_t type, Kind kind, uint32_t flags) const {
    if (flags & ~127u) {
        throw ParseError{5, 0, "reflection: unsupported binding flags"};
    }
    const uint32_t tag = kind == Kind::Field ? field_def :
                         kind == Kind::Method ? method_def : property_def;
    std::vector<Member> result;
    std::set<std::pair<std::string_view, std::string_view>> hidden;
    uint32_t current = type;
    for (;;) {
        const uint32_t rid = current & rid_mask;
        if ((current & ~rid_mask) != type_def || rid < 2 || rid >= declared_.size()) {
            throw ParseError{3, 0, "reflection: invalid TypeDef token"};
        }
        const bool inherited = current != type;
        for (auto item : declared_[rid]) {
            if ((item.token & ~rid_mask) != tag) {
                continue;
            }
            const uint32_t attr = kind == Kind::Property ?
                effective_flags(image_, item, inherited) : item.attributes;
            const uint32_t access = attr & access_mask;
            if (inherited && access <= 1) {
                continue;
            }
            const auto identity = std::make_pair(item.name, item.signature);
            if (kind == Kind::Property && !hidden.insert(identity).second) {
                continue;
            }
            if (kind == Kind::Method && (attr & virtual_method)) {
                // ReuseSlot hides exactly the next slot, stopping at NewSlot.
                const bool overridden = hidden.erase(identity) != 0;
                if (!(attr & new_slot)) {
                    hidden.insert(identity);
                }
                if (overridden) {
                    continue;
                }
            }
            const bool is_static = (attr & static_member) != 0;
            if (!(flags & (is_static ? Static : Instance)) ||
                !(flags & (access == public_access ? Public : NonPublic)) ||
                (inherited && is_static && !(flags & FlattenHierarchy))) {
                continue;
            }
            result.push_back(item);
        }
        current = types_[rid - 2].base_token;
        if (!current || (flags & DeclaredOnly) || (current >> 24) == 1) {
            break;
        }
        if ((current >> 24) == 27) {
            throw ParseError{5, 0, "reflection: constructed base type"};
        }
    }
    return result;
}

Match Catalog::find(uint32_t type, Kind kind, uint32_t flags, std::string_view name) const {
    Member first{};
    for (auto item : members(type, kind, flags)) {
        if (!equal(item.name, name, (flags & IgnoreCase) != 0)) {
            continue;
        }
        if (!first.token) {
            first = item;
        } else if (kind == Kind::Property || first.declaring_type == item.declaring_type) {
            return {0, true};
        } else if (kind == Kind::Method && first.signature != item.signature) {
            // Name-only GetMethod compares parameters, not the return type.
            const auto& a = image_.methods[(first.token & rid_mask) - 1];
            const auto& b = image_.methods[(item.token & rid_mask) - 1];
            const auto start = a.signature.find('(');
            const auto other = b.signature.find('(');
            if (start == std::string::npos || other == std::string::npos ||
                a.signature.compare(start, std::string::npos, b.signature, other) != 0) {
                return {0, true};
            }
        }
    }
    return {first.token, false};
}

Match Catalog::find_scalar(uint32_t type, uint32_t flags, std::string_view name,
                           std::string_view signature) const {
    Match match;
    uint32_t owner = 0;
    for (const auto& item : members(type, Kind::Method, flags)) {
        const auto& method = image_.methods[(item.token & rid_mask) - 1];
        if (!method.supported || method.signature != signature ||
            !equal(item.name, name, (flags & IgnoreCase) != 0)) {
            continue;
        }
        if (owner == item.declaring_type) {
            return {0, true};
        }
        if (!match.token) {
            match.token = item.token;
            owner = item.declaring_type;
        }
    }
    return match;
}

const metadata::Method& Catalog::scalar_method(uint32_t token) const {
    const auto rid = token & rid_mask;
    if ((token & ~rid_mask) != method_def || rid == 0 || rid > image_.methods.size()) {
        throw ParseError{3, 0, "reflection: invalid MethodDef token"};
    }
    const auto& entry = image_.methods[rid - 1];
    const metadata::Method* resolved = nullptr;
    if (!entry.supported || metadata::resolve_method(image_, entry.type, entry.name,
            entry.signature, resolved) != 0 || resolved != &entry) {
        throw ParseError{5, entry.signature_offset, "reflection: no exact scalar binding"};
    }
    return entry;
}

}  // namespace novaclr::vm::reflection
