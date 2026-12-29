#include "metadata/method_identity.h"

#include <algorithm>
#include <map>
#include <optional>
#include <tuple>
#include <utility>
#include <variant>

namespace novaclr::metadata {
namespace {

constexpr uint32_t rid_mask = 0x00ffffffu;
constexpr uint32_t type_ref = 0x01000000u;
constexpr uint32_t type_def = 0x02000000u;
constexpr uint32_t method_def = 0x06000000u;

// References in two unloaded external scopes can be compared symbolically
// only in direct mode. They never compare equal to a bound definition.
using Definition = std::pair<size_t, uint32_t>;
using External = std::pair<std::string, std::string>;
using TypeKey = std::variant<Definition, External>;

// Module keys in the catalog are local to this lookup. Nothing referencing
// PE bytes or a live context escapes in the returned MethodBinding.
class Lookup {
public:
    Lookup(const MethodSignatureReader& source, const MethodSignatureReader& target,
           const AssemblyCatalog* catalog, const MethodTypeResolver* context, bool symbolic_unloaded = false,
           const MethodHierarchyResolver* hierarchy = nullptr)
        : source_(source), target_(target), current_(&target), catalog_(catalog), context_(context),
          hierarchy_(hierarchy), symbolic_unloaded_(symbolic_unloaded) {
        if (hierarchy_) {
            source_module_ = hierarchy_->source_module;
            target_module_ = hierarchy_->target_module;
        } else if (context_) {
            if (!context_->resolve) {
                throw ParseError{3, 0, "missing method type resolver"};
            }
            target_module_ = context_->target_module;
        } else if (catalog_) {
            // Validate the selected bytes before interpreting a catalog RID
            // in another PE. A caller can be outside the target closure, but
            // must match its registered image if one was supplied.
            const auto selected = catalog_->find(target.pe(), target.tables());
            if (!selected) {
                throw ParseError{4, target.tables().offset(32, 1, 7), "unregistered method target"};
            }
            target_module_ = *selected;
            source_module_ = catalog_->find_source(source.pe(), source.tables());
        } else {
            if (&source.pe().bytes() != &target.pe().bytes()) {
                source_module_ = direct_.add(source.pe(), source.tables());
            }
            direct_.add(target.pe(), target.tables());
            target_module_ = direct_.bind(read_assembly_identity(target.pe(), target.tables()));
            if (!source_module_) {
                source_module_ = target_module_;
            }
        }
        current_module_ = target_module_;
    }

    MethodBinding bind(uint32_t token, GenericScope caller) {
        const auto& from = source_.tables();
        if (token >> 24 == 43) {
            token = read_method_spec(source_.pe(), from, token, caller).method_token;
            if (token >> 24 == 6) {
                throw ParseError{5, 0, "local MethodSpec requires local closure"};
            }
        }
        if (token >> 24 != 10) {
            throw ParseError{3, 0, "expected MemberRef or MethodSpec"};
        }
        const auto row = token & rid_mask;
        const auto at = from.offset(10, row, 0);
        const auto parent = from.get(10, row, 0);
        const auto owner = declaring_type(parent, caller, at);
        const auto name = from.string(from.get(10, row, 1));
        const auto expected = source_.read(token, {target_.type_arity(owner), 0});
        can_cross_ = (expected.signature.calling_convention & 15u) == 0;
        const bool vararg_parent = (parent & 7u) == 3;
        if (vararg_parent && (expected.signature.calling_convention & 15u) != 5) {
            throw ParseError{3, at, "non-vararg MethodDef parent"};
        }
        // The parent names the start of lookup. Only the nearest matching
        // level participates in overload selection. A failed closure must
        // never cause a second search on a more distant base.
        MethodBinding result{token, owner, 0, {}, owner, {}, target_module_, target_module_};
        std::array<Definition, 64> visited{};
        size_t count = 0;
        size_t edge = at;
        do {
            const Definition step{current_module_, result.declaring_type & rid_mask};
            if (std::find(visited.begin(), visited.begin() + count, step) != visited.begin() + count) {
                throw ParseError{3, edge, "cyclic method declaring hierarchy"};
            }
            if (count == visited.size()) {
                throw ParseError{7, edge, "method declaring hierarchy limit"};
            }
            visited[count++] = step;
            if (hierarchy_) result.hierarchy.push_back({step.first, step.second});
            search(result, name, expected, vararg_parent ? parent >> 3 : 0);
            if (result.method_token) return result;
            if (vararg_parent || name == ".ctor" || name == ".cctor") break;
        } while (advance(result, edge));
        throw ParseError{4, expected.origin.signature.offset, "missing managed method signature"};
    }

private:
    void search(MethodBinding& result, std::string_view name, const MethodSignatureTree& expected,
                uint32_t exact_method) {
        const auto& to = current_->tables();
        const uint32_t rid = result.declaring_type & rid_mask;
        const auto end = rid == to.count(2) ? to.count(6) + 1 : to.get(2, rid + 1, 5);
        for (auto i = to.get(2, rid, 5); i < end; ++i) {
            const auto candidate = to.string(to.get(6, i, 3));
            spend(candidate.size() + 1, to.offset(6, i, 3));
            if (candidate != name || (exact_method && i != exact_method)) {
                continue;
            }
            const auto blob = to.blob(to.get(6, i, 4));
            spend(blob.size, blob.offset);
            if (!blob.size) {
                throw ParseError{3, blob.offset, "empty method signature"};
            }
            if (current_->pe().bytes()[blob.offset] != expected.signature.calling_convention) {
                continue;
            }
            const auto declaration = current_->read(method_def | i);
            if (declaration.generic_arity != expected.generic_arity ||
                !matches(expected.signature, declaration.signature, result, true)) {
                continue;
            }
            if (result.method_token) {
                throw ParseError{4, expected.origin.signature.offset, "ambiguous method identity"};
            }
            result.method_token = declaration.origin.token;
            result.target_mvid = declaration.origin.mvid;
        }
    }

    struct Projection {
        std::vector<TypeNode> arguments;
        std::vector<MethodProjectionOrigin> origins;
        std::vector<size_t> first_origin;
        uint32_t count = 0;
    };

    // Substitute once per edge. While copying a previous argument, its VARs
    // already refer to the original owner and every token retains its scope.
    // Charge every node and dimension, including repeated substitutions.
    TypeNode project(const TypeNode& node, const MethodBinding& previous, Projection& out,
                     unsigned depth, size_t* copied = nullptr) {
        if (!copied && node.kind == ElementType::Var && !previous.declaring_arguments.empty()) {
            size_t cursor = hierarchy_ ? first_origin_.at(node.variable) : 0;
            return project(previous.declaring_arguments.at(node.variable), previous, out, depth, &cursor);
        }
        if (depth >= 64 || !projection_nodes_ || node.rank > projection_dimensions_) {
            throw ParseError{7, node.file_offset, "inherited method projection limit"};
        }
        --projection_nodes_;
        projection_dimensions_ -= node.rank;
        if (hierarchy_ && node.type_token) {
            const auto scope = copied ? previous.declaring_origins.at((*copied)++).module : current_module_;
            out.origins.push_back({out.count, node.type_token, scope});
        }
        ++out.count;
        TypeNode result{node.kind, node.file_offset, node.type_token, node.variable, node.rank,
                        node.sizes, node.lower_bounds, node.calling_convention, node.required_parameter_count, {}};
        for (const auto& child : node.children) {
            result.children.push_back(project(child, previous, out, depth + 1, copied));
        }
        return result;
    }

    bool advance(MethodBinding& result, size_t& edge) {
        const auto& to = current_->tables();
        const auto rid = result.declaring_type & rid_mask;
        edge = to.offset(2, rid, 3);
        const auto base = to.get(2, rid, 3);
        if (!base) return false;
        if (to.get(2, rid, 0) & 0x20u) {
            throw ParseError{3, edge, "interface with a class base"};
        }
        const auto row = base >> 2;
        uint32_t token;
        Projection projection;
        std::vector<TypeNode> raw_arguments;
        switch (base & 3u) {
        case 0: token = type_def | row; break;
        case 1: token = type_ref | row; break;
        case 2: {
            const GenericScope scope{current_->type_arity(result.declaring_type), 0};
            auto spec = read_type_spec(current_->pe(), to, 0x1b000000u | row, scope);
            auto& type = spec.type;
            if (type.kind != ElementType::GenericInst || type.children.front().kind != ElementType::Class) {
                throw ParseError{3, type.file_offset, "invalid method declaring base"};
            }
            token = type.children.front().type_token;
            for (size_t i = 1; i < type.children.size(); ++i) {
                if (hierarchy_) projection.first_origin.push_back(projection.origins.size());
                projection.arguments.push_back(project(type.children[i], result, projection, 0));
                if (hierarchy_) raw_arguments.push_back(std::move(type.children[i]));
            }
            break;
        }
        default: throw ParseError{3, edge, "invalid method declaring base token"};
        }
        ResolvedType next{current_module_, token & rid_mask};
        if (token >> 24 == 1) {
            const auto path = read_reference_path(to, token);
            spend(path.type.size() + 1, edge);
            if (path.assembly_ref) {
                // Only an explicit graph can cross an AssemblyRef. An unloaded
                // platform leaf ends the search without authorizing a load.
                if (!hierarchy_) return false;
                const auto bound = hierarchy_->resolve(hierarchy_->user, current_module_,
                                                       path.assembly_ref, path.type);
                if (!bound) return false;
                next = *bound;
            } else {
                const auto* local = std::get_if<Definition>(&key(true, token, edge));
                if (!local || local->first != current_module_) return false;
                next.type_rid = local->second;
            }
        }
        if (next.module != current_module_) {
            if (!can_cross_) throw ParseError{5, edge, "cross-module method calling convention"};
            current_ = &hierarchy_->reader(hierarchy_->user, next.module);
            current_module_ = next.module;
        }
        if (next.type_rid <= 1 || next.type_rid > rid_mask || next.type_rid > current_->tables().count(2)) {
            throw ParseError{4, edge, "invalid resolved method base"};
        }
        const auto owner = type_def | next.type_rid;
        if ((current_->tables().get(2, next.type_rid, 0) & 0x120u) ||
            current_->type_arity(owner) != projection.arguments.size()) {
            throw ParseError{3, edge, "invalid method declaring base type"};
        }
        result.declaring_module = current_module_;
        result.declaring_type = owner;
        result.declaring_arguments = std::move(projection.arguments);
        if (hierarchy_) {
            result.base_arguments.push_back(std::move(raw_arguments));
            result.declaring_origins = std::move(projection.origins);
            first_origin_ = std::move(projection.first_origin);
        }
        return true;
    }

    void spend(size_t amount, size_t at) {
        if (amount > budget_) {
            throw ParseError{7, at, "method identity traversal limit"};
        }
        budget_ -= amount;
    }

    size_t source_module() const {
        if (context_) {
            return context_->source_module;
        }
        if (!source_module_) {
            throw ParseError{4, source_.tables().offset(32, 1, 7), "unregistered method source"};
        }
        return *source_module_;
    }

    TypeKey resolve(bool target, uint32_t token, size_t at, size_t scope) {
        // A projected constant can originate in any earlier base edge.
        // Only the explicit hierarchy entry points can supply such a scope.
        const auto& reader = !target ? source_ : scope == current_module_ ? *current_ :
                             hierarchy_->reader(hierarchy_->user, scope);
        const auto& tables = reader.tables();
        if (token >> 24 == 2) {
            return Definition{target ? scope : source_module(), token & rid_mask};
        }
        auto ref = read_reference_path(tables, token);
        spend(ref.type.size() + 1, at);
        ResolvedType actual{};
        if (hierarchy_) {
            if (!target) scope = source_module();
            const auto bound = hierarchy_->resolve(hierarchy_->user, scope, ref.assembly_ref, ref.type);
            if (!bound) throw ParseError{5, at, "method type has no loaded image"};
            if (!ref.assembly_ref && bound->module != scope) {
                throw ParseError{4, at, "local method type outside declaring module"};
            }
            actual = *bound;
        } else if (context_) {
            actual = context_->resolve(context_->user, target, ref.assembly_ref, ref.type);
        } else if (!ref.assembly_ref) {
            const auto& directory = catalog_ ? *catalog_ : direct_;
            actual = directory.resolve_scope(target ? scope : source_module(), 0, ref.type);
        } else {
            auto assembly = read_assembly_ref(reader.pe(), tables, ref.assembly_ref);
            spend(assembly.size() + 1, at);
            // A failed bind for an occupied name (including a missing
            // forwarder destination) must never turn into a symbolic match.
            const auto simple = std::string_view(assembly).substr(0, assembly.find(','));
            const auto& directory = catalog_ ? *catalog_ : direct_;
            if ((!catalog_ || symbolic_unloaded_) && !directory.has_simple_name(simple)) {
                return External{std::move(assembly), std::move(ref.type)};
            }
            actual = directory.resolve(assembly, ref.type);
        }
        if (!actual.type_rid || actual.type_rid > rid_mask ||
            (actual.module == current_module_ && actual.type_rid > current_->tables().count(2))) {
            throw ParseError{4, at, "invalid resolved method type"};
        }
        return Definition{actual.module, actual.type_rid};
    }

    const TypeKey& key(bool target, uint32_t token, size_t at, std::optional<size_t> origin = {}) {
        const auto scope = target ? origin.value_or(current_module_) : 0;
        const auto index = std::make_tuple(target, scope, token);
        const auto entry = types_.find(index);
        if (entry != types_.end()) {
            return entry->second;
        }
        spend(64, at);
        return types_.emplace(index, resolve(target, token, at, scope)).first->second;
    }

    uint32_t declaring_type(uint32_t parent, GenericScope caller, size_t at) {
        const auto row = parent >> 3;
        uint32_t owner = 0;
        uint32_t arguments = 0;
        switch (parent & 7u) {
        case 0: owner = type_def | row; break;
        case 1: owner = type_ref | row; break;
        case 3: {
            // A MemberRef with a MethodDef parent describes a local vararg
            // call site. The method-list starts are monotonic in Tables.
            const auto& from = source_.tables();
            uint32_t lo = 1;
            uint32_t hi = from.count(2) + 1;
            while (lo + 1 < hi) {
                const auto mid = lo + (hi - lo) / 2;
                if (from.get(2, mid, 5) <= row) {
                    lo = mid;
                } else {
                    hi = mid;
                }
            }
            owner = type_def | lo;
            break;
        }
        case 4: {
            const auto spec = read_type_spec(source_.pe(), source_.tables(), 0x1b000000u | row, caller);
            if (spec.type.kind != ElementType::GenericInst) {
                throw ParseError{5, spec.type.file_offset, "expected constructed declaring type"};
            }
            owner = spec.type.children.front().type_token;
            arguments = static_cast<uint32_t>(spec.type.children.size() - 1);
            break;
        }
        default: throw ParseError{5, at, "unsupported method parent"};
        }
        const auto* definition = std::get_if<Definition>(&key(false, owner, at));
        if (!definition || definition->first != target_module_) {
            throw ParseError{4, at, "wrong method target assembly"};
        }
        const auto token = type_def | definition->second;
        if (arguments && arguments != target_.type_arity(token)) {
            throw ParseError{4, at, "wrong declaring type arity"};
        }
        return token;
    }

    bool matches(const TypeNode& expected, const TypeNode& actual, const MethodBinding& binding,
                 bool method = false, size_t* projected = nullptr) {
        if (!projected && actual.kind == ElementType::Var && !binding.declaring_arguments.empty()) {
            // The projected node is already in the original parent's scope.
            // Method variables retain their independent numbering.
            size_t cursor = hierarchy_ ? first_origin_.at(actual.variable) : 0;
            return matches(expected, binding.declaring_arguments.at(actual.variable), binding, false, &cursor);
        }
        if (expected.kind != actual.kind || expected.variable != actual.variable ||
            expected.rank != actual.rank || expected.sizes != actual.sizes ||
            expected.lower_bounds != actual.lower_bounds ||
            expected.calling_convention != actual.calling_convention ||
            expected.required_parameter_count != actual.required_parameter_count) {
            return false;
        }
        // Only the outer VARARG call-site may append optional parameters.
        // A nested function pointer must retain the entire signature.
        const auto count = method && (expected.calling_convention & 15u) == 5
                               ? static_cast<size_t>(expected.required_parameter_count) + 1
                               : expected.children.size();
        if (count != actual.children.size() || count > expected.children.size()) {
            return false;
        }
        if (expected.type_token) {
            const auto scope = projected && hierarchy_ ? binding.declaring_origins.at((*projected)++).module
                                                       : current_module_;
            if (key(false, expected.type_token, expected.file_offset) !=
                key(true, actual.type_token, actual.file_offset, scope)) return false;
        }
        for (size_t i = 0; i < count; ++i) {
            if (!matches(expected.children[i], actual.children[i], binding, false, projected)) {
                return false;
            }
        }
        return true;
    }

    const MethodSignatureReader& source_;
    const MethodSignatureReader& target_;
    const MethodSignatureReader* current_;
    const AssemblyCatalog* catalog_;
    const MethodTypeResolver* context_;
    const MethodHierarchyResolver* hierarchy_;
    const bool symbolic_unloaded_;
    AssemblyCatalog direct_;
    size_t target_module_;
    size_t current_module_;
    std::optional<size_t> source_module_;
    std::map<std::tuple<bool, size_t, uint32_t>, TypeKey> types_;
    bool can_cross_ = false;
    std::vector<size_t> first_origin_;
    uint32_t projection_nodes_ = 4096;
    uint32_t projection_dimensions_ = 4096;
    size_t budget_ = 16 * 1024 * 1024;
};

}  // namespace

ReferencePath read_reference_path(const Tables& tables, uint32_t token) {
    if (token >> 24 != 1) {
        throw ParseError{5, 0, "expected TypeRef"};
    }
    uint32_t row = token & rid_mask;
    std::array<uint32_t, 64> seen{};
    std::array<std::string_view, 64> parts{};
    size_t length = 0;
    for (size_t depth = 0;; ++depth) {
        const auto at = tables.offset(1, row, 0);
        if (std::find(seen.begin(), seen.begin() + depth, row) != seen.begin() + depth) {
            throw ParseError{3, at, "recursive TypeRef scope"};
        }
        if (depth == parts.size()) {
            throw ParseError{7, at, "nested TypeRef limit"};
        }
        seen[depth] = row;
        const auto scope = tables.get(1, row, 0);
        const auto simple = tables.string(tables.get(1, row, 1));
        const auto ns = tables.string(tables.get(1, row, 2));
        if (simple.find_first_of(".+") != simple.npos || ns.find('+') != ns.npos ||
            ((scope & 3u) == 3 && !ns.empty())) {
            throw ParseError{5, at, "unsupported qualified TypeRef name"};
        }
        if (length + simple.size() + ns.size() + 2 > 16384) {
            throw ParseError{7, at, "TypeRef name limit"};
        }
        parts[depth] = simple;
        length += simple.size() + 1;
        if ((scope & 3u) == 3) {
            row = scope >> 2;
            continue;
        }
        if ((scope & 3u) != 2 && scope != 4) {
            throw ParseError{5, at, "expected AssemblyRef or local Module scope"};
        }
        std::string name;
        name.reserve(length + ns.size());
        if (!ns.empty()) {
            name += ns;
            name += '.';
        }
        name += parts[depth];
        while (depth) {
            name += '+';
            name += parts[--depth];
        }
        return {scope == 4 ? 0u : scope >> 2, std::move(name)};
    }
}

MethodBinding resolve_method_identity(const PeView& source, const Tables& from, uint32_t token,
                                      const PeView& target, const Tables& to,
                                      const AssemblyCatalog* catalog, GenericScope caller, bool symbolic_unloaded) {
    const MethodSignatureReader input(source, from);
    const MethodSignatureReader output(target, to);
    return Lookup(input, output, catalog, nullptr, symbolic_unloaded).bind(token, caller);
}

MethodBinding resolve_method_identity(const MethodSignatureReader& source, uint32_t token,
                                      const MethodSignatureReader& target,
                                      const AssemblyCatalog& catalog, GenericScope caller) {
    return Lookup(source, target, &catalog, nullptr).bind(token, caller);
}

MethodBinding resolve_method_identity(const PeView& source, const Tables& from, uint32_t token,
                                      const PeView& target, const Tables& to,
                                      const MethodTypeResolver& resolver, GenericScope caller) {
    const MethodSignatureReader input(source, from);
    const MethodSignatureReader output(target, to);
    return resolve_method_identity(input, token, output, resolver, caller);
}

MethodBinding resolve_method_identity(const MethodSignatureReader& source, uint32_t token,
                                      const MethodSignatureReader& target,
                                      const MethodTypeResolver& resolver, GenericScope caller) {
    return Lookup(source, target, nullptr, &resolver).bind(token, caller);
}

MethodBinding resolve_method_hierarchy(uint32_t token, const MethodHierarchyResolver& resolver,
                                       GenericScope caller) {
    if (!resolver.reader || !resolver.resolve) {
        throw ParseError{3, 0, "incomplete method hierarchy resolver"};
    }
    const auto& source = resolver.reader(resolver.user, resolver.source_module);
    const auto& target = resolver.reader(resolver.user, resolver.target_module);
    return Lookup(source, target, nullptr, nullptr, false, &resolver).bind(token, caller);
}

MethodBinding resolve_method_hierarchy(const MethodSignatureReader& source, uint32_t token,
                                       const MethodSignatureReader& target,
                                       const AssemblyCatalog& catalog, GenericScope caller) {
    const auto from = catalog.find_source(source.pe(), source.tables());
    const auto to = catalog.find(target.pe(), target.tables());
    if (!from || !to) throw ParseError{4, 0, "unregistered method hierarchy endpoints"};
    struct Readers {
        const AssemblyCatalog& catalog;
        const MethodSignatureReader& source;
        const MethodSignatureReader& target;
        size_t from;
        size_t to;
        std::map<size_t, MethodSignatureReader> others;

        static const MethodSignatureReader& read(void* user, size_t module) {
            auto& self = *static_cast<Readers*>(user);
            if (module == self.from) return self.source;
            if (module == self.to) return self.target;
            const auto& view = self.catalog.open(module);
            return self.others.try_emplace(module, view.pe, view.tables).first->second;
        }

        static std::optional<ResolvedType> resolve(void* user, size_t module, uint32_t ref, std::string_view type) {
            const auto& self = *static_cast<const Readers*>(user);
            return self.catalog.resolve_scope(module, ref, type);
        }
    } readers{catalog, source, target, *from, *to, {}};
    const MethodHierarchyResolver resolver{&readers, *from, *to, Readers::read, Readers::resolve};
    return resolve_method_hierarchy(token, resolver, caller);
}

}  // namespace novaclr::metadata
