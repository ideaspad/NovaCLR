#include "metadata/linked_generic.h"

#include "metadata/assembly_refs.h"

#include <cstring>
#include <map>
#include <string_view>
#include <utility>

namespace novaclr::metadata {
namespace {

constexpr uint32_t mask = 0x00ffffff;

std::array<uint8_t, 16> mvid(const PeView& pe, const Tables& tables) {
    if (!tables.belongs_to(pe) || tables.count(0) != 1 || !tables.get(0, 1, 2)) {
        throw ParseError{3, 0, "invalid linked module identity"};
    }
    std::array<uint8_t, 16> result{};
    const auto guid = tables.guid(tables.get(0, 1, 2));
    std::memcpy(result.data(), pe.bytes().data() + guid.offset, result.size());
    return result;
}

LinkedGenericRef type_path(const Tables& tables, uint32_t token) {
    if (token >> 24 != 1) throw ParseError{5, 0, "expected external generic TypeRef"};
    auto path = read_reference_path(tables, token);
    if (!path.assembly_ref) {
        throw ParseError{5, tables.offset(1, token & mask, 0), "generic reference requires AssemblyRef"};
    }
    return path;
}

void validate_locals(const PeView& pe, const Tables& tables, const Method& method, uint32_t arity) {
    if (!method.local_signature) {
        if (method.local_count || !method.locals_i32) throw ParseError{3, method.body_offset, "missing locals"};
        return;
    }
    if (method.local_signature >> 24 != 17) throw ParseError{3, method.body_offset, "invalid locals token"};
    const auto blob = tables.blob(tables.get(17, method.local_signature & mask, 0));
    const auto* bytes = pe.bytes().data() + blob.offset;
    const auto locals = decode_local_signature(bytes, blob.size, blob.offset,
                                               {tables.count(2), tables.count(1), 0, arity});
    if (locals.count != method.local_count || locals.all_i32 != method.locals_i32) {
        throw ParseError{3, blob.offset, "inconsistent generic locals"};
    }
    if (locals.all_i32) return;
    // The decoder validated the count and canonical compressed indexes.
    // With at most eight method arguments every !!n index uses one byte.
    size_t pos = 1 + (locals.count < 128 ? 1u : locals.count < 16384 ? 2u : 4u);
    for (uint32_t i = 0; i < locals.count; ++i) {
        if (pos >= blob.size) throw ParseError{3, blob.offset + pos, "truncated generic locals"};
        const auto kind = static_cast<ElementType>(bytes[pos++]);
        if (kind == ElementType::I4 || kind == ElementType::U4) continue;
        if (kind != ElementType::MethodVar || pos >= blob.size || bytes[pos] >= arity) {
            throw ParseError{5, blob.offset + pos - 1, "expected closed Int32 local"};
        }
        ++pos;
    }
    if (pos != blob.size) throw ParseError{3, blob.offset + pos, "trailing generic locals"};
}

// The selected method and every referenced type in an argument must agree
// with the same binding decision. A forwarded TypeRef keeps its source scope.
class Link {
public:
    enum class Route { Static, StaticHierarchy, InstanceHierarchy };

    Link(const PeView& source, const Tables& from, const PeView& target, const Tables& to,
         const AssemblyCatalog* catalog, const MethodTypeResolver* resolver,
         const MethodHierarchyResolver* hierarchy = nullptr)
        : source_(source), from_(from), target_(target), to_(to), catalog_(catalog), resolver_(resolver),
          hierarchy_(hierarchy) {
        if (!from.belongs_to(source) || !to.belongs_to(target) || &source.bytes() == &target.bytes()) {
            throw ParseError{3, 0, "invalid generic linkage views"};
        }
        if (hierarchy_) {
            target_module_ = hierarchy_->target_module;
            register_module(hierarchy_->source_module, source_, from_);
            register_module(target_module_, target_, to_);
        } else if (resolver_) {
            target_module_ = resolver_->target_module;
        } else if (catalog_) {
            target_module_ = catalog_->bind(read_assembly_identity(target, to));
        }
    }

    ClosedMethodSpec bind(uint32_t token, const std::vector<TypeNode>& caller_types,
                          const std::vector<TypeNode>& caller_methods, Route route = Route::Static,
                          generic_detail::Forwarding* forwarding = nullptr) {
        auto pending = generic_detail::prepare_forwarded(source_, from_, token, caller_types, caller_methods,
                                                          true, forwarding);
        const GenericScope caller{static_cast<uint32_t>(caller_types.size()),
                                  static_cast<uint32_t>(caller_methods.size())};
        auto& call = pending.call;
        const auto at = call.origin.signature.offset;
        if (call.method_token >> 24 != 10 || call.declaring_type >> 24 != 1) {
            throw ParseError{5, at, "requires an external MemberRef"};
        }
        const auto member = call.method_token & mask;
        const auto sig = from_.blob(from_.get(10, member, 2));
        if (!sig.size) throw ParseError{3, sig.offset, "empty generic member signature"};
        const auto flags = source_.bytes()[sig.offset];
        const bool simple_reference = token >> 24 == 10 && !pending.head.type_token;
        const bool instance = route == Route::InstanceHierarchy;
        if (instance) {
            if (!pending.head.type_token || !(flags & 0x20))
                throw ParseError{5, sig.offset, "expected constructed instance reference"};
        } else {
            if (simple_reference && flags) throw ParseError{5, sig.offset, "expected ordinary static reference"};
            if (flags & 0x20) throw ParseError{5, sig.offset, "instance generic member"};
        }
        if (flags != ((instance ? 0x20 : 0) | (call.arguments.empty() ? 0 : 0x10))) {
            throw ParseError{3, sig.offset, "invalid generic call flags"};
        }
        const generic_detail::LinkedModules input{source_, from_,
            [this](const PeView& pe, const Tables& tables, uint32_t type, size_t offset) {
                return definition(pe, tables, type, offset);
            },
            [this](const PeView& pe, const Tables& tables, uint32_t type) {
                return check_standard(pe, tables, type);
            }, !resolver_ && !hierarchy_};
        if (route != Route::Static) return bind_path(pending, input, caller, simple_reference, instance, forwarding);
        // An unloaded scope may only label a signature slot. A bound target
        // and actual closed arguments are checked independently below.
        // A context resolver must follow its own explicit dependency edges.
        const auto binding = resolver_ ?
            resolve_method_identity(source_, from_, call.method_token, target_, to_, *resolver_, caller) :
            resolve_method_identity(source_, from_, call.method_token, target_, to_, catalog_, caller, true);
        const auto referenced = binding.referenced_type;
        if (referenced >> 24 != 2 || binding.declaring_type >> 24 != 2) {
            throw ParseError{3, at, "invalid linked generic owner"};
        }
        const bool inherited = referenced != binding.declaring_type;
        if (simple_reference && (!inherited || binding.declaring_arguments.empty())) {
            throw ParseError{5, at, "expected constructed generic declaration"};
        }
        visible(to_, referenced & mask, at);
        if (inherited) visible(to_, binding.declaring_type & mask, at);
        const auto method = binding.method_token & mask;
        if ((to_.get(6, method, 2) & 0x17) != 0x16) {
            throw ParseError{5, to_.offset(6, method, 2), "requires public static generic target"};
        }
        remapped_.emplace(call.declaring_type, referenced);
        call.referenced_type = referenced;
        call.declaring_type = binding.declaring_type;
        if (pending.head.type_token) pending.head.type_token = referenced;
        call.method_token = binding.method_token;
        call.target_mvid = binding.target_mvid;

        // A TypeDef local to the caller cannot be assigned a synthetic target
        // token. Keep the caller's original scope until base projection.
        const bool declaring_from_source = needs_source(call.declaring_arguments);
        const bool methods_from_source = needs_source(call.arguments);
        call.arguments_from_source = declaring_from_source || methods_from_source;
        if (!call.arguments_from_source) {
            relocate(call.declaring_arguments);
            relocate(call.arguments);
        }
        if (inherited) {
            if (!pending.head.type_token) {
                pending.head.kind = ElementType::Class;
                pending.head.type_token = referenced;
                pending.head.file_offset = at;
            }
            // The base method need not use every derived type argument.
            // Verify the complete original construction before projecting.
            generic_detail::validate_reference(target_, to_, pending, input);
            inherit(call, binding.declaring_arguments, methods_from_source);
            pending.head.kind = ElementType::Class;
            pending.head.type_token = call.declaring_type;
        }
        generic_detail::validate_target(target_, to_, pending, &input);
        call.target_assembly = read_assembly_identity(target_, to_);
        return std::move(call);
    }

private:
    void register_module(size_t key, const PeView& pe, const Tables& tables) {
        if (!tables.belongs_to(pe)) throw ParseError{3, 0, "invalid generic hierarchy view"};
        const auto by_table = modules_.emplace(&tables, key);
        const auto by_key = tables_.emplace(key, &tables);
        if (by_table.first->second != key || by_key.first->second != &tables) {
            throw ParseError{4, 0, "ambiguous generic hierarchy module"};
        }
    }

    void register_endpoints(size_t at) {
        const auto source = catalog_->find_source(source_, from_);
        if (!source) throw ParseError{4, at, "unregistered generic caller"};
        register_module(*source, source_, from_);
        register_module(target_module_, target_, to_);
    }

    generic_detail::GenericDefinition view(ResolvedType type, size_t at) {
        const auto read = [&](const PeView& pe, const Tables& tables) {
            register_module(type.module, pe, tables);
            visible(tables, type.type_rid, at);
            return generic_detail::GenericDefinition{pe, tables, type.type_rid};
        };
        if (hierarchy_) {
            const auto& reader = hierarchy_->reader(hierarchy_->user, type.module);
            return read(reader.pe(), reader.tables());
        }
        if (type.module == target_module_) return read(target_, to_);
        if (type.module == modules_.at(&from_)) return read(source_, from_);
        const auto& extra = catalog_->open(type.module);
        return read(extra.pe, extra.tables);
    }

    ClosedMethodSpec bind_path(generic_detail::PendingCall& pending, const generic_detail::LinkedModules& input,
                               GenericScope caller, bool simple_reference, bool instance,
                               generic_detail::Forwarding* forwarding) try {
        auto& call = pending.call;
        const auto at = call.origin.signature.offset;
        const auto binding = hierarchy_ ?
            resolve_method_hierarchy(call.method_token, *hierarchy_, caller) :
            resolve_method_hierarchy(MethodSignatureReader(source_, from_), call.method_token,
                                     MethodSignatureReader(target_, to_), *catalog_, caller);
        if (!hierarchy_) register_endpoints(at);
        if (binding.hierarchy.empty() || binding.referenced_module != target_module_ ||
            binding.hierarchy.front().module != target_module_ ||
            binding.hierarchy.back().module != binding.declaring_module ||
            binding.referenced_type != (0x02000000u | binding.hierarchy.front().type_rid) ||
            binding.declaring_type != (0x02000000u | binding.hierarchy.back().type_rid) ||
            binding.method_token >> 24 != 6) {
            throw ParseError{4, at, "wrong generic hierarchy endpoint"};
        }
        if (simple_reference) {
            bool constructed = false;
            for (const auto& edge : binding.base_arguments) {
                if (!edge.empty()) constructed = true;
            }
            if (!constructed) throw ParseError{5, at, "expected constructed generic hierarchy"};
        }
        std::vector<generic_detail::GenericDefinition> path;
        for (const auto& step : binding.hierarchy) path.push_back(view(step, at));
        const auto& actual = path.back();
        const auto method = binding.method_token & mask;
        if ((actual.tables.get(6, method, 2) & 0x17) != (instance ? 0x06u : 0x16u)) {
            throw ParseError{5, actual.tables.offset(6, method, 2),
                             instance ? "requires public instance generic target" :
                                        "requires public static generic target"};
        }
        if (instance && path.size() > 1 && actual.tables.string(actual.tables.get(6, method, 3)) == ".ctor") {
            throw ParseError{5, at, "inherited constructor"};
        }
        if (mvid(actual.pe, actual.tables) != binding.target_mvid) {
            throw ParseError{4, at, "wrong generic declaration module"};
        }
        call.referenced_module = binding.referenced_module;
        call.declaring_module = binding.declaring_module;
        call.hierarchy = binding.hierarchy;
        call.referenced_type = binding.referenced_type;
        call.declaring_type = binding.declaring_type;
        call.method_token = binding.method_token;
        call.target_mvid = binding.target_mvid;
        if (pending.head.type_token) pending.head.type_token = call.referenced_type;
        if (forwarding && (simple_reference || instance))
            throw ParseError{5, at, "unsupported forwarded generic hierarchy"};
        if (forwarding && path.size() == 1 && binding.base_arguments.empty()) {
            call.arguments_from_source = true;
            call.hierarchy_has_non_scalar = true;
            generic_detail::validate_forwarded(actual.pe, actual.tables, pending, &input, *forwarding);
        } else {
            generic_detail::project_hierarchy(pending, input, path, binding.base_arguments, forwarding);
        }
        call.target_assembly = read_assembly_identity(actual.pe, actual.tables);
        return std::move(call);
    } catch (const ParseError& error) {
        if (error.status != 4 || error.offset) throw;
        throw ParseError{4, pending.call.origin.signature.offset, error.reason};
    }

    void spend(size_t amount, size_t at) {
        if (amount > remaining_) throw ParseError{7, at, "generic linkage budget"};
        remaining_ -= amount;
    }

    void visible(const Tables& tables, uint32_t row, size_t at) {
        if (row <= 1 || row > tables.count(2)) throw ParseError{4, at, "invalid generic definition"};
        const auto entry = enclosing_.try_emplace(&tables);
        auto& enclosing = entry.first->second;
        if (entry.second) {
            for (uint32_t nested = 1; nested <= tables.count(41); ++nested) {
                spend(16, at);
                if (!enclosing.emplace(tables.get(41, nested, 0), tables.get(41, nested, 1)).second) {
                    throw ParseError{3, tables.offset(41, nested, 0), "multiple enclosing types"};
                }
            }
        }
        for (size_t depth = 0;; ++depth) {
            if (depth >= 64) throw ParseError{7, at, "nested generic definition limit"};
            const auto parent = enclosing.find(row);
            const auto expected = parent == enclosing.end() ? 1u : 2u;
            if ((tables.get(2, row, 0) & 7) != expected) {
                throw ParseError{5, tables.offset(2, row, 0), "inaccessible generic declaration"};
            }
            if (parent == enclosing.end()) break;
            row = parent->second;
        }
    }

    generic_detail::GenericDefinition definition(const PeView& pe, const Tables& tables,
                                                  uint32_t token, size_t at) try {
        auto& cache = definitions_[&tables];
        const auto found = cache.find(token);
        if (found != cache.end()) return found->second;
        const auto ref = read_reference_path(tables, token);
        if (hierarchy_) {
            spend(ref.type.size() + 1, at);
            const auto resolved = hierarchy_->resolve(hierarchy_->user, modules_.at(&tables),
                                                       ref.assembly_ref, ref.type);
            if (!resolved) throw ParseError{4, at, "missing generic dependency view"};
            const auto result = view(*resolved, at);
            cache.emplace(token, result);
            return result;
        }
        if (!ref.assembly_ref) {
            if (modules_.empty()) throw ParseError{5, at, "generic reference requires AssemblyRef"};
            const auto resolved = catalog_->resolve_scope(modules_.at(&tables), 0, ref.type);
            const auto result = view(resolved, at);
            cache.emplace(token, result);
            return result;
        }
        const auto identity = read_assembly_ref(pe, tables, ref.assembly_ref);
        spend(ref.type.size() + identity.size() + 1, at);
        if (!catalog_ && !resolver_) {
            target_module_ = direct_.add(target_, to_);
            catalog_ = &direct_;
        }
        const auto resolved = resolver_ ?
            resolver_->resolve(resolver_->user, &tables == &to_, ref.assembly_ref, ref.type) :
            catalog_->resolve(identity, ref.type);
        const auto remember = [&](const PeView& owner, const Tables& table) {
            if (!modules_.empty()) register_module(resolved.module, owner, table);
            visible(table, resolved.type_rid, at);
            const generic_detail::GenericDefinition result{owner, table, resolved.type_rid};
            cache.emplace(token, result);
            return result;
        };
        if (resolved.module == target_module_) return remember(target_, to_);
        if (resolver_) {
            if (resolved.module == resolver_->source_module) return remember(source_, from_);
            // The two-module callback supplies no readable views for other
            // load generations. Identical bytes cannot stand in for one.
            throw ParseError{4, at, "wrong generic argument module"};
        }
        if (catalog_->find_source(source_, from_) == resolved.module) return remember(source_, from_);
        const auto& view = catalog_->open(resolved.module);
        return remember(view.pe, view.tables);
    } catch (const ParseError& error) {
        // An absent catalog entry has no file position. Point to the
        // requesting argument, retaining any more specific forwarder error.
        if (error.status != 4 || error.offset) throw;
        throw ParseError{4, at ? at : tables.offset(1, token & mask, 0), error.reason};
    }

    bool check_standard(const PeView& pe, const Tables& tables, uint32_t type) const try {
        if (!hierarchy_ && !catalog_) return false;
        // A nested TypeRef names its enclosing TypeRef, not an AssemblyRef.
        // Only the root of the checked path identifies the assembly.
        const auto ref = type_path(tables, type);
        if (hierarchy_) {
            return hierarchy_->resolve(hierarchy_->user, modules_.at(&tables), ref.assembly_ref, ref.type)
                .has_value();
        }
        const auto name = tables.string(tables.get(35, ref.assembly_ref, 6));
        if (catalog_->has_simple_name(name)) {
            catalog_->resolve(read_assembly_ref(pe, tables, ref.assembly_ref), ref.type);
            return true;
        }
        return false;
    } catch (const ParseError& error) {
        if (error.status != 4 || error.offset) throw;
        throw ParseError{4, tables.offset(1, type & mask, 0), error.reason};
    }

    uint32_t framework_reference(const LinkedGenericRef& ref, std::string_view identity,
                                 uint32_t source_rid, size_t at) {
        // Compare complete scope and type name in the target's reference
        // table. A coincidentally equal source RID is never a binding.
        uint32_t match = 0;
        const auto simple = from_.string(from_.get(1, source_rid, 1));
        for (uint32_t row = 1; row <= to_.count(1); ++row) {
            spend(16, at);
            const auto scope = to_.get(1, row, 0);
            if ((scope & 3) != 2 && (scope & 3) != 3) continue;
            const auto name = to_.string(to_.get(1, row, 1));
            if (name != simple) continue;
            // The same leaf can occur under distinct generic and non-generic
            // enclosing types. Local module references cannot name this scope.
            const auto candidate = read_reference_path(to_, 0x01000000u | row);
            spend(candidate.type.size() + 1, at);
            if (!candidate.assembly_ref || candidate.type != ref.type ||
                token_reference_identity(target_, to_, candidate.assembly_ref) != identity) continue;
            if (match) throw ParseError{4, at, "ambiguous framework TypeRef"};
            match = 0x01000000u | row;
        }
        // Without a target TypeRef, keep the framework token in source scope.
        return match;
    }

    uint32_t map_reference(uint32_t token, size_t at) {
        const auto found = remapped_.find(token);
        if (found != remapped_.end()) return found->second;
        const auto ref = read_reference_path(from_, token);
        if (!ref.assembly_ref) {
            // Preserve the source TypeRef just as we preserve a source TypeDef.
            // Resolve it before retaining the source, including unused slots.
            if (!catalog_) throw ParseError{5, at, "generic reference requires AssemblyRef"};
            if (modules_.empty()) register_endpoints(at);
            (void)definition(source_, from_, token, at);
            remapped_.emplace(token, 0);
            return 0;
        }
        const auto identity = token_reference_identity(source_, from_, ref.assembly_ref);
        spend(ref.type.size() + identity.size() + 1, at);
        uint32_t mapped;
        if (generic_detail::standard_library(identity)) {
            mapped = framework_reference(ref, identity, token & mask, at);
            // Standard types have a bounded metadata model. Once the load
            // context has bound this scope, require that binding to agree on
            // both sides, including all actual type forwarders.
            if (resolver_) {
                const auto source = resolver_->resolve(resolver_->user, false, ref.assembly_ref, ref.type);
                if (source.type_rid <= 1) throw ParseError{4, at, "unresolved framework argument"};
                if (mapped) {
                    const auto target_ref = type_path(to_, mapped);
                    const auto target = resolver_->resolve(resolver_->user, true, target_ref.assembly_ref, ref.type);
                    if (source.module != target.module || source.type_rid != target.type_rid) {
                        throw ParseError{4, at, "different framework argument modules"};
                    }
                }
            } else check_standard(source_, from_, token);
        } else {
            const auto owner = definition(source_, from_, token, at);
            // A third-party RID cannot be encoded in the target module.
            // Preserve the original TypeRef and its full caller scope.
            mapped = &owner.tables == &to_ ? 0x02000000u | owner.rid : 0;
        }
        remapped_.emplace(token, mapped);
        return mapped;
    }

    void required_arguments(const std::vector<TypeNode>& expressions, std::vector<bool>& used,
                            bool& named, unsigned depth = 0) {
        for (const auto& node : expressions) {
            spend(1, node.file_offset);
            if (depth >= 64) throw ParseError{7, node.file_offset, "inherited generic expression depth"};
            if (node.kind == ElementType::Var) {
                if (node.variable >= used.size()) throw ParseError{3, node.file_offset, "unbound inherited variable"};
                used[node.variable] = true;
            }
            if (node.type_token) named = true;
            required_arguments(node.children, used, named, depth + 1);
        }
    }

    void inherit(ClosedMethodSpec& call, const std::vector<TypeNode>& expressions, bool methods_from_source) {
        auto& original = call.declaring_arguments;
        bool mixed = false;
        if (call.arguments_from_source) {
            std::vector<bool> used(original.size());
            bool target_named = false;
            required_arguments(expressions, used, target_named);
            bool keep_source = methods_from_source;
            for (size_t i = 0; i < used.size(); ++i) {
                if (used[i] && needs_source(original[i])) keep_source = true;
            }
            // A named constant belongs to the actual base's module. A
            // retained variable may carry its own source TypeDefs and refs.
            mixed = keep_source && target_named;
            if (!keep_source) {
                relocate(call.arguments);
                for (size_t i = 0; i < used.size(); ++i) {
                    if (used[i]) relocate(original[i]);
                }
                call.arguments_from_source = false;
            }
        }
        original = generic_detail::substitute_declaring(original, expressions,
                                                        mixed ? &call.declaring_origins : nullptr);
    }

    bool needs_source(const TypeNode& node) {
        const bool local = node.type_token &&
            (node.type_token >> 24 == 2 || !map_reference(node.type_token, node.file_offset));
        // A local token must not skip resolution of subsequent arguments.
        const bool nested = needs_source(node.children);
        return local || nested;
    }

    bool needs_source(const std::vector<TypeNode>& nodes) {
        bool source_required = false;
        for (const auto& node : nodes) {
            if (needs_source(node)) source_required = true;
        }
        return source_required;
    }

    void relocate(TypeNode& node) const {
        if (node.type_token) node.type_token = remapped_.at(node.type_token);
        relocate(node.children);
    }

    void relocate(std::vector<TypeNode>& nodes) const {
        for (auto& node : nodes) relocate(node);
    }

    const PeView& source_;
    const Tables& from_;
    const PeView& target_;
    const Tables& to_;
    const AssemblyCatalog* catalog_;
    const MethodTypeResolver* resolver_;
    const MethodHierarchyResolver* hierarchy_;
    std::map<const Tables*, size_t> modules_;
    std::map<size_t, const Tables*> tables_;
    AssemblyCatalog direct_;
    size_t target_module_ = 0;
    std::map<const Tables*, std::map<uint32_t, uint32_t>> enclosing_;
    std::map<const Tables*, std::map<uint32_t, generic_detail::GenericDefinition>> definitions_;
    std::map<uint32_t, uint32_t> remapped_;
    size_t remaining_ = 16 * 1024 * 1024;
};

}  // namespace

LinkedGenericRef read_linked_generic_ref(const PeView& source, const Tables& tables, uint32_t token) {
    if (!tables.belongs_to(source)) throw ParseError{3, 0, "invalid source metadata view"};
    // The caller supplies its actual type arguments during closure. This
    // lookup is for selecting the assembly only, without executing anything.
    constexpr GenericScope provisional{64, 64};
    if (token >> 24 == 43) token = read_method_spec(source, tables, token, provisional).method_token;
    if (token >> 24 != 10) throw ParseError{5, 0, "not an external member reference"};
    const uint32_t row = token & mask;
    const auto parent = tables.get(10, row, 0);
    if ((parent & 7) == 1) return type_path(tables, 0x01000000u | (parent >> 3));
    if ((parent & 7) == 4) {
        const auto spec = read_type_spec(source, tables, 0x1b000000u | (parent >> 3), provisional);
        if (spec.type.kind == ElementType::GenericInst) {
            return type_path(tables, spec.type.children.front().type_token);
        }
    }
    throw ParseError{5, tables.offset(10, row, 0), "not a linked generic parent"};
}

ClosedMethodSpec close_linked_method_spec(const PeView& source, const Tables& source_tables,
                                         uint32_t token, const PeView& target, const Tables& target_tables,
                                         const std::vector<TypeNode>& caller_type_arguments,
                                         const std::vector<TypeNode>& caller_method_arguments,
                                         const AssemblyCatalog* catalog) {
    return Link(source, source_tables, target, target_tables, catalog, nullptr)
        .bind(token, caller_type_arguments, caller_method_arguments);
}

ClosedMethodSpec close_linked_method_spec(const PeView& source, const Tables& source_tables,
                                         uint32_t token, const PeView& target, const Tables& target_tables,
                                         const std::vector<TypeNode>& caller_type_arguments,
                                         const std::vector<TypeNode>& caller_method_arguments,
                                         const MethodTypeResolver& resolver) {
    return Link(source, source_tables, target, target_tables, nullptr, &resolver)
        .bind(token, caller_type_arguments, caller_method_arguments);
}

ClosedMethodSpec close_method_hierarchy(const PeView& source, const Tables& source_tables,
                                       uint32_t token, const PeView& target, const Tables& target_tables,
                                       const std::vector<TypeNode>& caller_type_arguments,
                                       const std::vector<TypeNode>& caller_method_arguments,
                                       const AssemblyCatalog& catalog) {
    return Link(source, source_tables, target, target_tables, &catalog, nullptr)
        .bind(token, caller_type_arguments, caller_method_arguments, Link::Route::StaticHierarchy);
}

ClosedMethodSpec close_forwarded_method(const PeView& source, const Tables& source_tables,
                                        uint32_t token, const PeView& target, const Tables& target_tables,
                                        const std::vector<TypeNode>& caller_type_arguments,
                                        const std::vector<TypeNode>& caller_method_arguments,
                                        generic_detail::Forwarding& forwarding) {
    return Link(source, source_tables, target, target_tables, &forwarding.catalog, nullptr)
        .bind(token, caller_type_arguments, caller_method_arguments, Link::Route::StaticHierarchy, &forwarding);
}

ClosedMethodSpec close_instance_hierarchy(const PeView& source, const Tables& source_tables,
                                         uint32_t token, const PeView& target, const Tables& target_tables,
                                         const std::vector<TypeNode>& caller_type_arguments,
                                         const std::vector<TypeNode>& caller_method_arguments,
                                         const AssemblyCatalog& catalog) {
    return Link(source, source_tables, target, target_tables, &catalog, nullptr)
        .bind(token, caller_type_arguments, caller_method_arguments, Link::Route::InstanceHierarchy);
}

static Link context_link(const MethodHierarchyResolver& resolver) {
    if (!resolver.reader || !resolver.resolve) throw ParseError{3, 0, "incomplete generic hierarchy resolver"};
    const auto& source = resolver.reader(resolver.user, resolver.source_module);
    const auto& target = resolver.reader(resolver.user, resolver.target_module);
    return Link(source.pe(), source.tables(), target.pe(), target.tables(), nullptr, nullptr, &resolver);
}

ClosedMethodSpec close_method_hierarchy(uint32_t token,
                                       const std::vector<TypeNode>& caller_type_arguments,
                                       const std::vector<TypeNode>& caller_method_arguments,
                                       const MethodHierarchyResolver& resolver) {
    return context_link(resolver).bind(token, caller_type_arguments, caller_method_arguments,
                                       Link::Route::StaticHierarchy);
}

ClosedMethodSpec close_instance_hierarchy(uint32_t token,
                                         const std::vector<TypeNode>& caller_type_arguments,
                                         const std::vector<TypeNode>& caller_method_arguments,
                                         const MethodHierarchyResolver& resolver) {
    return context_link(resolver).bind(token, caller_type_arguments, caller_method_arguments,
                                       Link::Route::InstanceHierarchy);
}

uint32_t generic_i32_parameter_count(const PeView& target, const Tables& tables,
                                     const ClosedMethodSpec& closed) {
    if (mvid(target, tables) != closed.target_mvid ||
        read_assembly_identity(target, tables) != closed.target_assembly) {
        throw ParseError{4, 0, "wrong generic target module"};
    }
    if ((closed.origin.token >> 24) != 43 || (closed.method_token >> 24) != 6 ||
        (closed.declaring_type >> 24) != 2 || !closed.declaring_arguments.empty() ||
        closed.arguments_from_source || closed.hierarchy_has_non_scalar || !closed.declaring_origins.empty() ||
        closed.arguments.empty() || closed.arguments.size() > 8) {
        throw ParseError{5, 0, "expected 1..8 Int32 method arguments"};
    }
    const auto arity = static_cast<uint32_t>(closed.arguments.size());
    for (const auto& arg : closed.arguments) {
        if (arg.kind != ElementType::I4 || !arg.children.empty()) {
            throw ParseError{5, arg.file_offset, "expected Int32 method argument"};
        }
    }
    const auto row = closed.method_token & mask;
    const auto owner = closed.declaring_type & mask;
    const auto end = owner == tables.count(2) ? tables.count(6) + 1 : tables.get(2, owner + 1, 5);
    if (row < tables.get(2, owner, 5) || row >= end) throw ParseError{3, 0, "generic owner mismatch"};
    const auto visibility = tables.get(2, owner, 0) & 7;
    const auto sig = tables.blob(tables.get(6, row, 4));
    if (!sig.size) throw ParseError{3, sig.offset, "empty generic method signature"};
    if ((visibility != 1 && visibility != 2) || (tables.get(6, row, 2) & 0x17) != 0x16 ||
        target.bytes()[sig.offset] != 0x10) {
        throw ParseError{5, sig.offset, "expected public static generic method"};
    }
    validate_generic_method_constraints(target, tables, closed.method_token, {}, closed.arguments);
    const auto slots = generic_detail::slots(target, sig, {tables.count(2), tables.count(1), 0, arity}, true);
    for (const auto& slot : slots.children) {
        if (slot.kind != ElementType::I4 && !(slot.kind == ElementType::MethodVar && slot.variable < arity)) {
            throw ParseError{5, slot.file_offset, "expected closed Int32 slot"};
        }
    }
    return static_cast<uint32_t>(slots.children.size() - 1);
}

int32_t validate_linked_i32(const Image& target, const ClosedMethodSpec& closed,
                            const Method*& method, uint32_t& arity) noexcept try {
    const PeView pe(target.bytes);
    const Tables tables(pe);
    const auto count = generic_i32_parameter_count(pe, tables, closed);
    const auto row = closed.method_token & mask;
    if (row > target.methods.size() || target.mvid != closed.target_mvid) return 3;
    const auto& definition = target.methods[row - 1];
    const auto sig = tables.blob(tables.get(6, row, 4));
    if (definition.token != closed.method_token || definition.parameter_count != count ||
        definition.signature_offset != sig.offset || definition.signature_size != sig.size ||
        definition.flags != tables.get(6, row, 2) || definition.calling_convention != 0x10) return 3;
    validate_locals(pe, tables, definition, static_cast<uint32_t>(closed.arguments.size()));
    method = &definition;
    arity = count;
    return 0;
} catch (const ParseError& error) {
    return error.status;
} catch (...) {
    return 7;
}

}  // namespace novaclr::metadata
