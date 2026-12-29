#include "vm/loading/load_context.h"

#include "interp/execute.h"
#include "metadata/assembly_refs.h"
#include "metadata/linked_generic.h"
#include "metadata/member_ref.h"
#include "metadata/method_identity.h"
#include "metadata/public_type_access.h"
#include "vm/loading/resource_reader.h"

#include <algorithm>
#include <array>
#include <iterator>
#include <map>
#include <new>
#include <set>
#include <utility>

namespace novaclr::vm::loading {

namespace {

char fold_ascii(char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

bool same_ascii(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(),
        [](char x, char y) { return fold_ascii(x) == fold_ascii(y); });
}

}  // namespace

struct LoadedState {
    // Preserve the original metadata spelling for raw byte queries while
    // indexing a single satellite per culture, independent of ASCII case.
    struct CultureLess {
        using is_transparent = void;
        bool operator()(std::string_view a, std::string_view b) const {
            return std::lexicographical_compare(a.begin(), a.end(), b.begin(), b.end(),
                [](char x, char y) { return fold_ascii(x) < fold_ascii(y); });
        }
    };

    struct Payload {
        size_t offset;
        std::vector<uint8_t> data;
    };
    struct Resources {
        std::map<std::string, Payload, std::less<>> entries;
        // A satellite may arrive after its defining assembly is shared. Keep
        // the identities with the resource group, independent of the owner.
        std::set<std::string, std::less<>> platform;
    };
    struct TypeState {
        const metadata::Method* initializer;
        uint32_t first_field;
        interp::Initialization cell;
    };
    struct Methods {
        // Zero-based method boundaries, with a final one-past-end sentinel.
        std::vector<uint32_t> starts;
        std::vector<bool> callable;
        std::vector<bool> generic_i32;
        std::map<uint32_t, TypeState> initializers;
    };
    // Each generation owns its reachable definitions. A module stores
    // AssemblyRef RIDs, never pointers into another generation's slot table.
    // Thus cycles do not retain themselves and borrowing a dependency does
    // not retain unrelated assemblies or the provider's callbacks.
    struct Module {
        metadata::Image image;
        metadata::AssemblyCatalog catalog;
        Methods methods;
        std::map<std::string, uint32_t, std::less<>> references;
        std::map<std::string, uint32_t, std::less<>> forwarding;
        std::map<std::string, Resources, CultureLess> resources;
        size_t satellite_bytes = 0;
        size_t satellite_references = 0;
        bool executing = false;
    };
    explicit LoadedState(std::shared_ptr<const uint8_t> thread) : owner(std::move(thread)) {}
    const std::shared_ptr<const uint8_t> owner;
    bool busy = false;
    // A foreign thread can briefly lock a weak handle before failing its owner
    // check. That temporary reference must not extend an unloaded grant.
    bool retired = false;
    std::vector<std::shared_ptr<Module>> modules;
    std::map<const metadata::Image*, size_t> slots;
    std::vector<bool> imported;
    std::vector<std::vector<size_t>> edges;  // Indexed by AssemblyRef RID minus one.
    // Exact references redirected by the opt-in policy. Preserve the actual
    // metadata identities on both sides of every binding.
    std::map<std::string, size_t, std::less<>> redirects;
    std::set<std::string, std::less<>> platform;
    struct Limits {
        size_t modules = 1024;
        size_t bytes = 64 * 1024 * 1024;
        size_t resources = 65536;
        size_t references = 65536;
        size_t binding_bytes = 64 * 1024 * 1024;
    } remaining;

    size_t append(std::shared_ptr<Module> definition, bool shared) {
        const auto slot = modules.size();
        slots.emplace(&definition->image, slot);
        modules.push_back(std::move(definition));
        imported.push_back(shared);
        edges.emplace_back();
        return slot;
    }

    // Linker and interpreter callbacks always receive an image selected
    // from this verified closure. The image itself has a stable address.
    size_t index(const metadata::Image& image) const noexcept {
        return slots.find(&image)->second;
    }
};

namespace {

using metadata::ParseError;
using metadata::Image;
using metadata::Method;

struct LinkSession {
    LoadedState& state;
    const LoadEvents& events;
    size_t remaining_projections = 256;
    size_t remaining_bytes = 128 * 1024 * 1024;
    struct Reader {
        explicit Reader(const Image& image) : pe(image.bytes), tables(pe), signatures(pe, tables) {}
        metadata::PeView pe;
        metadata::Tables tables;
        metadata::MethodSignatureReader signatures;
        metadata::PublicTypeAccess access{tables};
    };
    std::map<size_t, Reader> readers{};
    const Reader& reader(size_t slot) {
        return readers.try_emplace(slot, state.modules[slot]->image).first->second;
    }
    void charge_image(size_t slot) {
        const auto bytes = state.modules[slot]->image.bytes.size();
        if (bytes > remaining_bytes) throw ParseError{7, 0, "loading: generic image budget"};
        remaining_bytes -= bytes;
    }
    void begin_projection(size_t source, size_t target) {
        if (!remaining_projections) throw ParseError{7, 0, "loading: generic projection budget"};
        --remaining_projections;
        charge_image(source);
        charge_image(target);
    }
};
// An old context keeps its token alive if the owning thread exits. Reuse of
// a system thread ID can therefore never transfer ownership.
thread_local std::shared_ptr<const uint8_t> thread_token;

std::shared_ptr<const uint8_t> current_owner() {
    if (!thread_token) {
        thread_token = std::make_shared<const uint8_t>(uint8_t{0});
    }
    return thread_token;
}

bool index_initializer(const Image& image, const metadata::Tables& tables, uint32_t type,
                       const std::set<uint32_t>& attributed, LoadedState::Methods& index) {
    const Method* init = nullptr;
    for (uint32_t i = index.starts[type - 1]; i < index.starts[type]; ++i) {
        const auto& method = image.methods[i];
        if (method.name == ".cctor") {
            if (init || (method.flags != 0x1891u && method.flags != 0x1811u)) {
                return false;
            }
            init = &method;
        }
    }
    if (!init) {
        return false;
    }
    const auto first = tables.get(2, type, 4);
    const auto end = type == tables.count(2) ? tables.count(4) + 1 : tables.get(2, type + 1, 4);
    if (!first || end < first || end - first > 65536) {
        return false;
    }
    for (uint32_t rid = first; rid < end; ++rid) {
        const auto flags = tables.get(4, rid, 0);
        const auto sig = tables.blob(tables.get(4, rid, 2));
        // Exclude literal, RVA, thread-static and other attributed storage.
        if ((flags != 0x31u && flags != 0x36u) || attributed.count(rid) ||
            sig.size != 2 || image.bytes[sig.offset] != 6 || image.bytes[sig.offset + 1] != 8) {
            return false;
        }
    }
    LoadedState::TypeState state{init, first, {}};
    state.cell.before_field_init = type != 1 && (tables.get(2, type, 0) & 0x00100000u) != 0;
    state.cell.fields.resize(end - first);
    index.initializers.emplace(type, std::move(state));
    return true;
}

LoadedState::Methods index_methods(const Image& image, const metadata::Tables& tables,
                                   InitializationPolicy policy) {
    LoadedState::Methods index;
    index.callable.resize(image.methods.size());
    index.generic_i32.resize(image.methods.size());
    const uint32_t types = tables.count(2);
    for (uint32_t rid = 1; rid <= types; ++rid) {
        index.starts.push_back(tables.get(2, rid, 5) - 1);
    }
    index.starts.push_back(static_cast<uint32_t>(image.methods.size()));
    const auto has_initializer = [&](uint32_t rid) {
        for (uint32_t j = index.starts[rid - 1]; j < index.starts[rid]; ++j) {
            if (image.methods[j].name == ".cctor") {
                return true;
            }
        }
        return false;
    };
    std::set<uint32_t> attributed;
    std::set<uint32_t> generic;
    if (policy == InitializationPolicy::ExplicitI32) {
        for (uint32_t rid = 1; rid <= tables.count(12); ++rid) {
            const auto parent = tables.get(12, rid, 0);
            if ((parent & 31u) == 1) {
                attributed.insert(parent >> 5);
            }
        }
        for (uint32_t rid = 1; rid <= tables.count(42); ++rid) {
            const auto parent = tables.get(42, rid, 2);
            if ((parent & 1u) == 0) {
                generic.insert(parent >> 1);
            }
        }
    }
    const bool module_init = has_initializer(1);
    if (module_init && (policy != InitializationPolicy::ExplicitI32 ||
                        !index_initializer(image, tables, 1, attributed, index))) {
        return index;
    }
    const metadata::PublicTypeAccess access(tables);
    for (uint32_t rid = 2; rid <= types; ++rid) {
        const bool nested = (tables.get(2, rid, 0) & 7u) >= 2;
        if (!access.visible(rid) || generic.count(rid) || (nested && (tables.get(2, rid, 0) & 0x20u))) {
            continue;
        }
        if (has_initializer(rid) && (policy != InitializationPolicy::ExplicitI32 ||
            !index_initializer(image, tables, rid, attributed, index))) {
            continue;
        }
        for (uint32_t j = index.starts[rid - 1]; j < index.starts[rid]; ++j) {
            const auto& method = image.methods[j];
            // Only a verified module .cctor can enqueue a public void()
            // helper. Ordinary calls and entry resolution still require i32.
            const bool helper = module_init && method.signature_size == 3 &&
                image.bytes[method.signature_offset] == 0 && image.bytes[method.signature_offset + 1] == 0 &&
                image.bytes[method.signature_offset + 2] == 1;
            const bool visible = (method.flags & 0x17u) == 0x16u;
            index.callable[j] = (method.supported || (helper && !nested)) && visible;
            index.generic_i32[j] = !nested && visible && method.calling_convention == 0x10;
        }
    }
    return index;
}

LoadedState::TypeState* type_state(void* user, const Image& image, const Method& method) noexcept {
    auto& state = static_cast<LinkSession*>(user)->state;
    auto& index = state.modules[state.index(image)]->methods;
    const uint32_t row = (method.token & 0xffffffu) - 1;
    const auto end = std::upper_bound(index.starts.begin(), index.starts.end(), row);
    const auto rid = static_cast<uint32_t>(end - index.starts.begin());
    const auto found = index.initializers.find(rid);
    return found == index.initializers.end() ? nullptr : &found->second;
}

const Method* initializer(void* user, const Image& image, const Method& method) {
    const auto* state = type_state(user, image, method);
    return state ? state->initializer : nullptr;
}

const Method* module_initializer(void* user, const Image& image) {
    auto& state = static_cast<LinkSession*>(user)->state;
    const auto& types = state.modules[state.index(image)]->methods.initializers;
    const auto found = types.find(1);
    return found == types.end() ? nullptr : found->second.initializer;
}

int32_t static_field(void* user, const Image& image, const Method& method, uint32_t token, uint32_t& slot) {
    const auto* state = type_state(user, image, method);
    if (!state || (token >> 24) != 4) {
        return 5;
    }
    const uint32_t rid = token & 0xffffffu;
    if (rid < state->first_field || rid - state->first_field >= state->cell.fields.size()) {
        return 5;
    }
    slot = rid - state->first_field;
    return 0;
}

interp::Initialization* initialization_cell(void* user, const ir::Function& function) noexcept {
    auto* state = type_state(user, *function.image, *function.method);
    return state ? &state->cell : nullptr;
}

constexpr size_t external = SIZE_MAX;

std::optional<metadata::ResolvedType> follow_forwarders(const LoadedState& state, size_t module,
                                                       std::string_view name) {
    // A borrowed closure may contain its own copy of an assembly with the
    // same identity as a local definition. Follow the declaring module's
    // bound edges, then resolve the actual TypeDef only in that module.
    for (size_t hops = 0; module != external && hops < state.modules.size(); ++hops) {
        const auto& definition = *state.modules[module];
        const auto entry = definition.forwarding.find(name);
        if (entry == definition.forwarding.end()) {
            const auto type = definition.catalog.resolve(definition.image.assembly_identity, name);
            return metadata::ResolvedType{module, type.type_rid};
        }
        module = state.edges[module][entry->second - 1];
    }
    if (module == external) return std::nullopt;
    throw ParseError{4, 0, "loading: cyclic type forwarder"};
}

metadata::ResolvedType bound_type(const LoadedState& state, size_t module, std::string_view name) {
    const auto type = follow_forwarders(state, module, name);
    if (!type) throw ParseError{4, 0, "loading: external type forwarder"};
    return *type;
}

// A base TypeRef's AssemblyRef always belongs to its declaring module,
// including when that module was imported from a different generation.
std::optional<metadata::ResolvedType> method_scope(const LoadedState& state, size_t module,
                                                   uint32_t ref, std::string_view name) {
    if (module >= state.modules.size()) throw ParseError{4, 0, "loading: unknown method scope"};
    if (ref) {
        const auto& edges = state.edges[module];
        if (ref > edges.size()) throw ParseError{3, 0, "loading: invalid base scope"};
        module = edges[ref - 1];
        if (module == external) return std::nullopt;
    }
    return bound_type(state, module, name);
}

metadata::ResolvedType method_parent(const LoadedState& state, size_t source,
                                     const metadata::ReferencePath& request) {
    const auto type = method_scope(state, source, request.assembly_ref, request.type);
    if (!type) throw ParseError{5, 0, "loading: method scope has no loaded image"};
    return *type;
}

metadata::MethodHierarchyResolver hierarchy(LinkSession& session, size_t source, size_t target) {
    return {&session, source, target,
        [](void* user, size_t module) -> const metadata::MethodSignatureReader& {
            auto& lookup = *static_cast<LinkSession*>(user);
            if (module >= lookup.state.modules.size()) throw ParseError{4, 0, "loading: unknown method scope"};
            return lookup.reader(module).signatures;
        },
        [](void* user, size_t module, uint32_t ref, std::string_view name) {
            return method_scope(static_cast<LinkSession*>(user)->state, module, ref, name);
        }};
}

metadata::ClosedMethodSpec close_member(LinkSession& session, size_t origin, uint32_t token,
                                        metadata::ResolvedType start,
                                        const std::vector<metadata::TypeNode>& arguments) {
    session.begin_projection(origin, start.module);
    const auto& state = session.state;
    auto closed = metadata::close_method_hierarchy(token, {}, arguments, hierarchy(session, origin, start.module));
    if (!closed.declaring_origins.empty() || closed.hierarchy_has_non_scalar ||
        !closed.declaring_arguments.empty())
        throw ParseError{5, 0, "loading: unsupported generic owner"};
    if (closed.origin.token != token || closed.origin.mvid != state.modules[origin]->image.mvid ||
        closed.referenced_module != start.module || closed.referenced_type != (0x02000000u | start.type_rid) ||
        closed.declaring_module >= state.modules.size() || closed.hierarchy.empty() ||
        closed.hierarchy.front().module != start.module || closed.hierarchy.front().type_rid != start.type_rid ||
        closed.hierarchy.back().module != closed.declaring_module ||
        (0x02000000u | closed.hierarchy.back().type_rid) != closed.declaring_type)
        throw ParseError{4, 0, "loading: mismatched generic path"};
    const auto& destination = state.modules[closed.declaring_module]->image;
    if (closed.target_mvid != destination.mvid || closed.target_assembly != destination.assembly_identity)
        throw ParseError{4, 0, "loading: mismatched generic image"};
    std::set<size_t> charged{start.module};
    for (const auto& step : closed.hierarchy) {
        if (step.module >= state.modules.size()) throw ParseError{4, 0, "loading: unknown base scope"};
        if (charged.insert(step.module).second) session.charge_image(step.module);
        if ((session.reader(step.module).tables.get(2, step.type_rid, 0) & 0x27u) != 1)
            throw ParseError{5, 0, "loading: inaccessible generic base"};
    }
    return closed;
}

// Validate the resolved MethodDef against this exact module's immutable
// TypeDef boundaries, independently of the MemberRef's lookup start.
const Method* declared_method(const LoadedState::Module& module, uint32_t owner, uint32_t token) {
    const auto& starts = module.methods.starts;
    const auto rid = owner & 0xffffffu;
    const auto row = (token & 0xffffffu) - 1;
    if (owner >> 24 != 2 || token >> 24 != 6 || !rid || rid >= starts.size() ||
        row < starts[rid - 1] || row >= starts[rid] || module.image.methods[row].token != token) {
        throw ParseError{4, 0, "loading: mismatched declared method"};
    }
    return &module.image.methods[row];
}

// compile_linked decodes the reference in the caller's own tables. Only a
// platform reference may defer to the exact intrinsic table in this context.
int32_t link_member(void* user, const Image& caller, uint32_t token, uint32_t caller_arity,
                    const metadata::MemberIdentity* member, ir::MemberDeclaration& result) {
    auto& session = *static_cast<LinkSession*>(user);
    const auto& state = session.state;
    const auto origin = state.index(caller);
    try {
        metadata::ResolvedType type{};
        if (member) {
            const auto& refs = state.modules[origin]->references;
            const auto found = refs.find(member->assembly);
            if (found == refs.end()) return 4;
            const auto module = state.edges[origin][found->second - 1];
            if (module == external) return 0;
            type = bound_type(state, module, member->type);
        } else {
            const auto& from = session.reader(origin);
            const auto request = metadata::read_linked_generic_ref(from.pe, from.tables, token);
            if (!request.assembly_ref || request.type.find('+') != std::string::npos) return 5;
            type = method_parent(state, origin, request);
        }
        const auto& image = state.modules[type.module]->image;
        const auto& to = session.reader(type.module);
        const auto referenced = 0x02000000u | type.type_rid;
        if (!to.access.public_class(type.type_rid)) return 5;
        uint32_t owner = 0;
        uint32_t method = 0;
        size_t declaring = type.module;
        bool projected = !member;
        if (member) {
            if (to.signatures.type_arity(referenced)) return 5;
            const auto binding = metadata::resolve_method_hierarchy(token, hierarchy(session, origin, type.module));
            declaring = binding.declaring_module;
            if (binding.referenced_module != type.module || binding.referenced_type != referenced ||
                declaring >= state.modules.size() || binding.target_mvid != state.modules[declaring]->image.mvid ||
                binding.hierarchy.empty()) return 4;
            if (!binding.declaring_arguments.empty()) return 5;
            for (const auto& step : binding.hierarchy) {
                if (step.module >= state.modules.size()) return 4;
                const auto& base = session.reader(step.module);
                if (!base.access.public_class(step.type_rid)) return 5;
                if (base.signatures.type_arity(0x02000000u | step.type_rid)) projected = true;
            }
            owner = binding.declaring_type;
            method = binding.method_token;
        }
        if (projected) {
            if (caller_arity > 8) return 5;
            std::vector<metadata::TypeNode> args(caller_arity);
            for (auto& arg : args) arg.kind = metadata::ElementType::I4;
            const auto closed = close_member(session, origin, token, type, args);
            if (member && (closed.declaring_module != declaring || closed.declaring_type != owner ||
                           closed.method_token != method)) return 4;
            if (closed.hierarchy.size() < 2 || !closed.arguments.empty()) return 5;
            declaring = closed.declaring_module;
            owner = closed.declaring_type;
            method = closed.method_token;
        }
        const auto rid = owner & 0xffffffu;
        const auto row = (method & 0xffffffu) - 1;
        const auto& actual = *state.modules[declaring];
        const auto& view = session.reader(declaring);
        const auto* selected = declared_method(actual, owner, method);
        if (rid <= 1 || !actual.methods.callable[row] || view.signatures.type_arity(owner) ||
            !view.access.public_class(rid)) return 5;
        result = {&actual.image, selected, &image, referenced, owner};
        return 0;
    } catch (const ParseError& error) {
        return error.status;
    }
}

int32_t link_generic_i32(void* user, const Image& caller, uint32_t token, uint32_t caller_arity,
                         const Image*& target, const Method*& method, uint32_t& arity) {
    auto& session = *static_cast<LinkSession*>(user);
    const auto& state = session.state;
    try {
        const size_t origin = state.index(caller);
        const auto& view = session.reader(origin);
        const auto& source = view.pe;
        const auto& from = view.tables;
        if ((token >> 24) != 43 || !(token & 0xffffffu) || (token & 0xffffffu) > from.count(43)) {
            return 3;
        }
        // The low bit of MethodDefOrRef selects the table. A direct
        // MethodDef always belongs to this caller, even when reached by
        // following a MemberRef in another module with the same token.
        const bool local = (from.get(43, token & 0xffffffu, 0) & 1u) == 0;
        size_t module = origin;
        if (caller_arity > 8) {
            return 5;
        }
        std::vector<metadata::TypeNode> arguments(caller_arity);
        for (auto& argument : arguments) {
            argument.kind = metadata::ElementType::I4;
        }
        metadata::ClosedMethodSpec closed{};
        if (local) {
            session.begin_projection(origin, origin);
            closed = metadata::close_method_spec(source, from, token, {}, arguments);
            closed.target_mvid = closed.origin.mvid;
            closed.target_assembly = metadata::read_assembly_identity(source, from);
        } else {
            const auto request = metadata::read_linked_generic_ref(source, from, token);
            if (!request.assembly_ref || request.type.find('+') != std::string::npos) return 5;
            closed = close_member(session, origin, token, method_parent(state, origin, request), arguments);
            module = closed.declaring_module;
        }
        const auto& image = state.modules[module]->image;
        const Method* resolved = nullptr;
        uint32_t count = 0;
        const auto status = metadata::validate_linked_i32(image, closed, resolved, count);
        if (status) {
            return status;
        }
        if (resolved != declared_method(*state.modules[module], closed.declaring_type, closed.method_token)) return 4;
        if (count > 8 ||
            !state.modules[module]->methods.generic_i32[(resolved->token & 0xffffffu) - 1]) {
            return 5;
        }
        target = &image;
        method = resolved;
        arity = count;
        return 0;
    } catch (const ParseError& error) {
        return error.status;
    }
}

// Only construct after checking the owner's thread and busy flag. Keep this
// guard active through rollback and destruction of callback-owned inputs.
class Operation {
public:
    explicit Operation(bool& busy, std::shared_ptr<LoadedState> state = {})
        : busy_(busy), state_(std::move(state)) {
        busy_ = true;
        if (state_) {
            state_->busy = true;
        }
    }
    ~Operation() {
        if (state_) {
            state_->busy = false;
        }
        busy_ = false;
    }
    Operation(const Operation&) = delete;
    Operation& operator=(const Operation&) = delete;

private:
    bool& busy_;
    const std::shared_ptr<LoadedState> state_;
};

// An observer may use another context on the same thread. Keep a second
// invocation from entering an initializer via an alias of its definition.
class Executing {
public:
    explicit Executing(const LoadedState& state) : state_(state) {
        for (const auto& module : state_.modules) {
            if (module->executing) {
                throw ParseError{8, 0, "loading: reentrant shared execution"};
            }
        }
        for (const auto& module : state_.modules) {
            module->executing = true;
        }
    }
    ~Executing() {
        for (const auto& module : state_.modules) {
            module->executing = false;
        }
    }
    Executing(const Executing&) = delete;
    Executing& operator=(const Executing&) = delete;

private:
    const LoadedState& state_;
};

void observe_entry(void* user, const Method& method, uint32_t depth) noexcept {
    const auto& events = static_cast<LinkSession*>(user)->events;
    events.on_enter(events.observer, method.token, depth);
}

Resolution request_module(const LoadEvents& events, const ResolutionRequest& request, size_t offset) {
    for (const auto& handler : events.resolving) {
        Resolution answer;
        try {
            answer = handler(request);
        } catch (const std::bad_alloc&) {
            throw ParseError{7, offset, "loading: resolver allocation failed"};
        } catch (...) {
            throw ParseError{6, offset, "loading: resolver failed"};
        }
        if (answer.decision == ResolutionDecision::Share) {
            if (!answer.shared || !answer.image.empty()) {
                throw ParseError{2, offset, "loading: expected a shared assembly only"};
            }
            if (!request.reference_rid) {
                throw ParseError{5, offset, "loading: a satellite requires a resource image"};
            }
            return answer;
        }
        if (answer.shared) {
            throw ParseError{2, offset, "loading: unexpected shared assembly"};
        }
        if (answer.decision == ResolutionDecision::Reject) {
            throw ParseError{4, offset, "loading: resolver rejected dependency"};
        }
        if (answer.decision == ResolutionDecision::Supply) {
            if (answer.image.empty()) {
                throw ParseError{3, offset, "loading: empty resolver image"};
            }
            return answer;
        }
        if (answer.decision != ResolutionDecision::Decline || !answer.image.empty()) {
            throw ParseError{2, offset, "loading: invalid resolver decision"};
        }
    }
    throw ParseError{4, offset, "loading: missing dependency"};
}

Image parse_input(const std::vector<uint8_t>& bytes, LoadedState::Limits& remaining) {
    if (!remaining.modules || bytes.size() > remaining.bytes) {
        throw ParseError{7, 0, "loading: input limit"};
    }
    --remaining.modules;
    remaining.bytes -= bytes.size();
    return metadata::parse_image(bytes.data(), bytes.size());
}

using Version = std::array<uint32_t, 4>;

struct Binding {
    size_t module;
    Version version;
};

std::string simple_name_key(std::string_view name, VersionPolicy policy) {
    std::string key(name);
    if (policy == VersionPolicy::ResolverCompatible) {
        for (char& c : key) {
            if (c >= 'A' && c <= 'Z') {
                c = static_cast<char>(c - 'A' + 'a');
            }
        }
    }
    return key;
}

Version read_version(const metadata::Tables& tables, size_t table, uint32_t rid) {
    const size_t first = table == 32 ? 1 : 0;
    return {tables.get(table, rid, first), tables.get(table, rid, first + 1),
            tables.get(table, rid, first + 2), tables.get(table, rid, first + 3)};
}

void charge_binding(LoadedState::Limits& remaining, size_t size, size_t offset) {
    if (size > remaining.binding_bytes) {
        throw ParseError{7, offset, "loading: version binding limit"};
    }
    remaining.binding_bytes -= size;
}

void require_platform(const LoadedState& state, const LoadedState::Resources& group, size_t offset) {
    for (const auto& identity : group.platform) {
        if (!state.platform.count(identity)) {
            throw ParseError{4, offset, "loading: platform dependency of shared satellite not allowed"};
        }
    }
}

// Import only the reachable part of an already published graph. Rebase the
// source's edge indices without reparsing images or changing the provider's
// state. Only the explicitly supplied root enters the local name table.
size_t borrow_closure(LoadedState& state, const LoadedState& source, size_t root,
                      InitializationPolicy initialization, size_t offset) {
    if (source.owner != state.owner || source.busy) {
        throw ParseError{8, offset, "loading: shared assembly has a different owner or is busy"};
    }
    if (source.retired || root >= source.modules.size()) {
        throw ParseError{2, offset, "loading: invalid shared assembly"};
    }
    std::vector<size_t> ready;
    const auto retain = [&](size_t from) {
        const auto& definition = *source.modules[from];
        const auto found = state.slots.find(&definition.image);
        if (found != state.slots.end()) {
            return found->second;
        }
        if (definition.executing) {
            throw ParseError{8, offset, "loading: shared module is executing"};
        }
        if (initialization == InitializationPolicy::Reject && !definition.methods.initializers.empty()) {
            throw ParseError{5, offset, "loading: shared module requires initialization support"};
        }
        // Every published module has one neutral resource group and one
        // group per attached satellite. Charge the whole retained snapshot,
        // including already bound resources, only once per definition.
        auto& remaining = state.remaining;
        const auto modules = definition.resources.size();
        const auto bytes = definition.image.bytes.size() + definition.satellite_bytes;
        const auto references = source.edges[from].size() + definition.satellite_references;
        if (modules > remaining.modules || bytes > remaining.bytes || references > remaining.references) {
            throw ParseError{7, offset, "loading: shared dependency limit"};
        }
        remaining.modules -= modules;
        remaining.bytes -= bytes;
        remaining.references -= references;
        for (const auto& group : definition.resources) {
            if (group.second.entries.size() > remaining.resources) {
                throw ParseError{7, offset, "loading: shared resource limit"};
            }
            remaining.resources -= group.second.entries.size();
            require_platform(state, group.second, offset);
            for (const auto& identity : group.second.platform) {
                charge_binding(remaining, identity.size(), offset);
            }
        }
        for (const auto& item : definition.references) {
            charge_binding(remaining, item.first.size(), offset);
            if (source.edges[from][item.second - 1] == external && !state.platform.count(item.first)) {
                throw ParseError{4, offset, "loading: platform dependency of shared module not allowed"};
            }
        }
        for (const auto& item : definition.forwarding) {
            charge_binding(remaining, item.first.size(), offset);
        }
        ready.push_back(from);
        return state.append(source.modules[from], true);
    };
    const size_t root_slot = retain(root);
    for (size_t cursor = 0; cursor < ready.size(); ++cursor) {
        const size_t from = ready[cursor];
        const size_t local = state.index(source.modules[from]->image);
        for (size_t edge : source.edges[from]) {
            // Retaining a new edge can reallocate the destination slot table.
            const size_t target = edge == external ? external : retain(edge);
            state.edges[local].push_back(target);
        }
    }
    return root_slot;
}

template<class ResolveLower>
size_t bind_local(LoadedState& state, const Binding& bound, const Version& requested,
                  const std::string& reference, size_t offset, bool first_supply,
                  const ResolveLower& resolve_lower) {
    // The exact identity selected by a successful resolver is cached even
    // when it selected a version below the original request. Other versions
    // must be checked against the actual loaded definition.
    const auto cached = state.redirects.find(reference);
    if (cached != state.redirects.end()) {
        return cached->second;
    }
    const auto& definition = *state.modules[bound.module];
    const auto& image = definition.image;
    if (bound.version == requested && reference.compare(0, image.assembly_name.size(), image.assembly_name) == 0) {
        definition.catalog.bind(reference, offset);
        return bound.module;
    }
    // The simple name already matched the policy's lookup key. Use its
    // actual spelling and version, then check all remaining fields through
    // AssemblyCatalog, including full public keys vs public key tokens.
    const auto& identity = image.assembly_identity;
    std::string normalized = reference;
    normalized.replace(0, reference.find(", Culture="), identity, 0, identity.find(", Culture="));
    definition.catalog.bind(normalized, offset);
    if (!first_supply && bound.version < requested) {
        // A different request needs a fresh grant even when the resolver
        // chooses the same shared instance. Never replace an occupied name.
        resolve_lower(bound.module);
    }
    charge_binding(state.remaining, reference.size(), offset);
    state.redirects.emplace(reference, bound.module);
    return bound.module;
}

// AssemblyCatalog::add has validated names, parent RIDs and cycles. Store
// AssemblyRef RIDs so a shared module can keep its original forwarding path.
void index_forwarders(LoadedState& state, size_t module, const metadata::Tables& tables) {
    auto& names = state.modules[module]->forwarding;
    using Entry = decltype(LoadedState::Module::forwarding)::value_type;
    std::vector<const Entry*> rows(tables.count(39) + 1);
    std::vector<uint32_t> chain;
    for (uint32_t i = 1; i < rows.size(); ++i) {
        uint32_t rid = i;
        while (!rows[rid]) {
            chain.push_back(rid);
            const auto impl = tables.get(39, rid, 4);
            if ((impl & 3u) == 1) {
                break;
            }
            rid = impl >> 2;
        }
        while (!chain.empty()) {
            rid = chain.back();
            chain.pop_back();
            const auto impl = tables.get(39, rid, 4);
            const bool nested = (impl & 3u) == 2;
            const auto parent = impl >> 2;
            const auto target = nested ? rows[parent]->second : parent;
            std::string type = nested ? rows[parent]->first : std::string(tables.string(tables.get(39, rid, 3)));
            if (!type.empty()) {
                type += nested ? '+' : '.';
            }
            type += tables.string(tables.get(39, rid, 2));
            charge_binding(state.remaining, type.size(), tables.offset(39, rid, 2));
            rows[rid] = &*names.emplace(std::move(type), target).first;
        }
    }
}

void check_forwarders(const LoadedState& state, size_t module) {
    // Each exported nested row inherits the AssemblyRef of its outer type,
    // but the outer TypeDef alone does not prove that the child exists.
    // An explicitly granted platform leaf has no image, whether reached
    // directly or via other forwarders. Lookups still require a local TypeDef.
    for (const auto& [type, reference] : state.modules[module]->forwarding) {
        follow_forwarders(state, state.edges[module][reference - 1], type);
    }
}

// ManifestResource.Offset is relative to the CLI resources directory, not
// an RVA. Validate the length word and disjoint extents before copying data.
LoadedState::Resources read_resources(const metadata::PeView& pe, const metadata::Tables& tables,
                                      size_t& remaining) {
    LoadedState::Resources result;
    const uint32_t count = tables.count(40);
    if (count == 0) {
        return result;
    }
    if (count > remaining) {
        throw ParseError{7, tables.count_offset(40), "loading: resource count limit"};
    }
    remaining -= count;
    // An external-only manifest can legitimately omit the resource
    // directory. Reject it before attempting to interpret a zero RVA.
    for (uint32_t i = 1; i <= count; ++i) {
        if (tables.get(40, i, 3) != 0) {
            throw ParseError{5, tables.offset(40, i, 3), "loading: external resource"};
        }
    }
    const metadata::ByteReader file(pe.bytes());
    const size_t directory = pe.cli().offset + 24;
    const auto mapped = pe.map_payload_rva(file.read32(directory), directory, "loading: resource RVA");
    const size_t size = file.read32(directory + 4);
    if (size > mapped.size) {
        throw ParseError{3, directory + 4, "loading: resource directory extent"};
    }
    std::map<size_t, size_t> ranges;
    for (uint32_t i = 1; i <= count; ++i) {
        const size_t at = tables.offset(40, i, 0);
        const auto flags = tables.get(40, i, 1);
        if (flags != 1 && flags != 2) {
            throw ParseError{3, at + 4, "loading: resource visibility"};
        }
        const size_t offset = tables.get(40, i, 0);
        if (offset > size || size - offset < 4) {
            throw ParseError{3, at, "loading: resource offset"};
        }
        const size_t length = file.read32(mapped.offset + offset);
        if (length > size - offset - 4) {
            throw ParseError{3, mapped.offset + offset, "loading: resource length"};
        }
        const size_t end = offset + 4 + length;
        const auto next = ranges.lower_bound(offset);
        if ((next != ranges.end() && end > next->first) ||
            (next != ranges.begin() && std::prev(next)->second > offset)) {
            throw ParseError{3, at, "loading: overlapping resources"};
        }
        ranges.emplace_hint(next, offset, end);
        const auto name = tables.string(tables.get(40, i, 2));
        const auto* start = pe.bytes().data() + mapped.offset + offset + 4;
        LoadedState::Payload payload{mapped.offset + offset + 4, {start, start + length}};
        if (!result.entries.emplace(std::string(name), std::move(payload)).second) {
            throw ParseError{4, at, "loading: duplicate resource name"};
        }
    }
    return result;
}

// A resource set may use a different spelling of the manifest name. Keep
// raw stream lookup exact, and only search this particular module on a miss.
const LoadedState::Payload* find_resource_set(const LoadedState::Resources& group, std::string_view name) {
    const auto exact = group.entries.find(name);
    if (exact != group.entries.end()) {
        return &exact->second;
    }
    const LoadedState::Payload* match = nullptr;
    for (const auto& [candidate, payload] : group.entries) {
        if (!same_ascii(candidate, name)) {
            continue;
        }
        if (match) {
            throw ParseError{4, payload.offset, "loading: ambiguous resource set name"};
        }
        match = &payload;
    }
    return match;
}

std::string satellite_identity(const Image& owner, std::string_view culture) {
    std::string expected = owner.assembly_identity;
    constexpr std::string_view neutral = ", Culture=neutral,";
    const size_t start = expected.find(neutral);
    if (start == expected.npos) {
        throw ParseError{4, 0, "loading: satellite owner must be neutral"};
    }
    expected.replace(start, neutral.size(), ", Culture=" + std::string(culture) + ",");
    expected.insert(owner.assembly_name.size(), ".resources");
    return expected;
}

void attach_satellite(LoadedState& state, const Image& image, LoadedState::Limits remaining,
                      VersionPolicy policy, const Image* requested_owner = nullptr,
                      std::string_view requested_culture = {}) {
    const metadata::PeView pe(image.bytes);
    const metadata::Tables tables(pe);
    if (tables.count(2) != 1 || tables.count(4) || tables.count(6) || tables.count(39)) {
        throw ParseError{5, tables.count_offset(2), "loading: expected resource-only satellite"};
    }
    if (tables.count(35) > remaining.references) {
        throw ParseError{7, tables.count_offset(35), "loading: satellite dependency limit"};
    }
    remaining.references -= tables.count(35);
    std::set<std::string, std::less<>> dependencies;
    for (uint32_t i = 1; i <= tables.count(35); ++i) {
        const auto identity = metadata::read_assembly_ref(pe, tables, i);
        if (!state.platform.count(identity)) {
            throw ParseError{4, tables.offset(35, i, 0), "loading: satellite dependency"};
        }
        if (dependencies.insert(identity).second) {
            charge_binding(remaining, identity.size(), tables.offset(35, i, 6));
        }
    }
    const auto culture = tables.string(tables.get(32, 1, 8));
    if (culture.empty()) {
        throw ParseError{4, tables.offset(32, 1, 8), "loading: missing satellite culture"};
    }
    const auto identity = metadata::read_assembly_identity(pe, tables);
    if (requested_owner && !same_ascii(culture, requested_culture)) {
        throw ParseError{4, tables.offset(32, 1, 7), "loading: wrong satellite identity"};
    }
    const bool resolver = policy == VersionPolicy::ResolverCompatible;
    const bool allow_higher = resolver || (!requested_owner && policy == VersionPolicy::AllowHigherLoaded);
    bool borrowed = false;
    for (size_t i = 0; i < state.modules.size(); ++i) {
        const auto& owner = state.modules[i]->image;
        // A resolver may not redirect a request to another local assembly.
        if (requested_owner && requested_owner != &owner) {
            continue;
        }
        const std::string name = owner.assembly_name + ".resources";
        if (resolver ? !same_ascii(name, image.assembly_name) : name != image.assembly_name) {
            continue;
        }
        if (state.imported[i]) {
            borrowed = true;
            continue;
        }
        // Mirror ordinary AssemblyRef policy for this single owner/culture.
        // A lower version needs an explicit resolver grant. Preloaded images
        // cannot supply it. Never normalize the key, flags or culture.
        const auto expected = satellite_identity(owner, culture);
        if (identity != expected) {
            const auto actual_fields = identity.find(", Culture=", image.assembly_name.size());
            const auto expected_fields = expected.find(", Culture=", name.size());
            if (!allow_higher || actual_fields == identity.npos || expected_fields == expected.npos ||
                identity.compare(actual_fields, identity.npos, expected, expected_fields) != 0) {
                break;
            }
            if (!requested_owner) {
                const metadata::PeView owner_pe(owner.bytes);
                const metadata::Tables owner_tables(owner_pe);
                if (read_version(tables, 32, 1) < read_version(owner_tables, 32, 1)) {
                    break;
                }
            }
        }
        auto resources = read_resources(pe, tables, remaining.resources);
        resources.platform = std::move(dependencies);
        if (!state.modules[i]->resources.emplace(std::string(culture), std::move(resources)).second) {
            throw ParseError{4, tables.offset(32, 1, 8), "loading: duplicate satellite culture"};
        }
        state.modules[i]->satellite_bytes += image.bytes.size();
        state.modules[i]->satellite_references += tables.count(35);
        state.remaining = remaining;
        return;
    }
    if (borrowed) {
        throw ParseError{5, tables.offset(32, 1, 7), "loading: cannot attach to a shared assembly"};
    }
    throw ParseError{4, tables.offset(32, 1, 7), "loading: satellite owner mismatch"};
}

// Preserve keyword order in the satellite identity. Calendar and number
// settings are opaque here; the loader does not interpret their values.
void append_locale_keywords(std::string& result, std::string_view suffix) {
    if (suffix.size() < 8) {  // u-xx-yyy
        throw ParseError{5, 0, "loading: unsupported culture extension"};
    }
    const size_t start = result.size();
    result += '-';
    for (char c : suffix) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
        if (c != '-' && !(c >= 'a' && c <= 'z') && !(c >= '0' && c <= '9')) {
            throw ParseError{2, 0, "loading: invalid culture extension"};
        }
        result += c;
    }

    auto rest = std::string_view(result).substr(start + 3);  // skip -u-
    bool calendar = false;
    bool numbering = false;
    for (;;) {
        const auto key = rest.substr(0, 2);
        if (rest.size() < 6 || rest[2] != '-') {
            throw ParseError{5, 0, "loading: incomplete culture keyword"};
        }
        if (key == "ca" && !calendar) {
            calendar = true;
        } else if (key == "nu" && !numbering) {
            numbering = true;
        } else {
            throw ParseError{5, 0, "loading: unsupported or duplicate culture keyword"};
        }
        rest.remove_prefix(3);
        // A two-character subtag starts another key after a complete type.
        // Calendar types can have two parts, e.g. islamic-civil.
        const size_t limit = key == "ca" ? 2 : 1;
        for (size_t count = 0;; ++count) {
            const auto separator = rest.find('-');
            const auto length = rest.substr(0, separator).size();
            if (count && length == 2) {
                break;
            }
            if (count == limit || length < 3 || length > 8) {
                throw ParseError{5, 0, "loading: unsupported culture keyword value"};
            }
            if (separator == rest.npos) {
                return;
            }
            rest.remove_prefix(separator + 1);
        }
    }
}

// Support language[-Script][-REGION[-variant...]][-u-key-type...] without using
// host locale state. More complex tags require the globalization adapter.
std::string canonical_culture(std::string_view culture) {
    if (culture.empty()) {
        return {};
    }
    // Bound both tag parsing and the number of parent resource lookups.
    constexpr size_t max_variants = 4;
    // -u plus two keys, a two-part calendar and a one-part numbering system.
    constexpr size_t max_keyword_size = 2 + 2 * 3 + 3 * 9;
    constexpr size_t max_tag_size = 3 + 5 + 4 + 9 * max_variants + max_keyword_size;
    if (culture.size() > max_tag_size) {
        throw ParseError{5, 0, "loading: unsupported culture tag"};
    }
    std::string result;
    bool script = false;
    bool region = false;
    std::array<std::pair<size_t, size_t>, max_variants> variants{};
    size_t variant_count = 0;
    for (;;) {
        const size_t separator = culture.find('-');
        const auto part = culture.substr(0, separator);
        // The extension can follow a language alone or a region and its
        // variants. A script without a region still requires locale data.
        if (!result.empty() && !script && (part == "u" || part == "U")) {
            append_locale_keywords(result, culture);
            return result;
        }
        const bool language = result.empty();
        const bool variant = region;
        const bool is_script = !language && !variant && part.size() == 4 && !script;
        const bool numeric = !language && !variant && part.size() == 3;
        if (variant) {
            // A trailing BCP 47 variant is uppercased in CultureInfo.Name.
            // Only accept it after a region, so its parent is unambiguous.
            const bool short_form = part.size() == 4 && part.front() >= '0' && part.front() <= '9';
            if (variant_count == max_variants || (!short_form && (part.size() < 5 || part.size() > 8))) {
                throw ParseError{5, 0, "loading: unsupported culture tag"};
            }
        } else if (part.size() != 2 && part.size() != 3 && !is_script) {
            throw ParseError{5, 0, "loading: unsupported culture tag"};
        }
        if (!language) {
            result += '-';
        }
        for (size_t i = 0; i < part.size(); ++i) {
            char c = part[i];
            if ((numeric || variant) && c >= '0' && c <= '9') {
                result += c;
                continue;
            }
            if (c >= 'A' && c <= 'Z') {
                c = static_cast<char>(c - 'A' + 'a');
            }
            if (numeric || c < 'a' || c > 'z') {
                throw ParseError{2, 0, "loading: invalid culture subtag"};
            }
            const bool upper = !language && (!is_script || i == 0);
            result += upper ? static_cast<char>(c - 'a' + 'A') : c;
        }
        if (variant) {
            // Compare whole, normalized subtags. Offsets survive result reallocation.
            const size_t start = result.size() - part.size();
            for (size_t i = 0; i < variant_count; ++i) {
                const auto [offset, length] = variants[i];
                if (result.compare(offset, length, result, start, part.size()) == 0) {
                    throw ParseError{5, 0, "loading: duplicate culture variant"};
                }
            }
            variants[variant_count++] = {start, part.size()};
        }
        if (separator == culture.npos) {
            return result;
        }
        script = is_script;
        region = !language && !is_script;
        culture.remove_prefix(separator + 1);
    }
}

}  // namespace

LoadContext::LoadContext() : LoadContext(LoadEvents{}) {}

LoadContext::LoadContext(LoadEvents events, VersionPolicy versions, InitializationPolicy initialization)
    : owner_(current_owner()), events_(std::move(events)), versions_(versions), initialization_(initialization) {}

int32_t LoadContext::unload() noexcept {
    if (owner_ != thread_token || busy_) {
        return 8;
    }
    if (!state_) {
        return 0;
    }
    const Operation operation(busy_, state_);
    int32_t status = 0;
    for (const auto& handler : events_.unloading) {
        try {
            handler();
        } catch (const std::bad_alloc&) {
            status = 7;
        } catch (...) {
            if (!status) {
                status = 6;
            }
        }
    }
    state_->retired = true;
    state_.reset();
    return status;
}

AssemblyHandle LoadContext::load(const std::vector<std::vector<uint8_t>>& images,
                                 const std::vector<std::string>& platform,
                                 const std::vector<std::vector<uint8_t>>& satellites) {
    if (owner_ != thread_token || busy_) {
        throw ParseError{8, 0, "loading: wrong owner or reentrant operation"};
    }
    if (state_) {
        throw ParseError{8, 0, "loading: context is already active"};
    }
    if (images.empty()) {
        throw ParseError{2, 0, "loading: missing root"};
    }
    const Operation operation(busy_);
    auto candidate = std::make_shared<LoadedState>(owner_);
    auto& remaining = candidate->remaining;
    const size_t max_modules = remaining.modules;
    if (images.size() > max_modules || satellites.size() > max_modules - images.size() ||
        platform.size() > max_modules) {
        throw ParseError{7, 0, "loading: module count limit"};
    }
    std::map<std::string, Binding> names;
    for (const auto& identity : platform) {
        const size_t end = identity.find(", Version=");
        if (identity.size() > 65536 || end == 0 || end == std::string::npos) {
            throw ParseError{2, 0, "loading: invalid platform identity"};
        }
        const auto it = candidate->platform.insert(identity).first;
        const auto key = simple_name_key(std::string_view(it->data(), end), versions_);
        if (!names.emplace(key, Binding{external, {}}).second) {
            throw ParseError{2, 0, "loading: invalid or duplicate platform identity"};
        }
    }
    const auto register_name = [&](size_t module, const metadata::Tables& tables) {
        const auto& image = candidate->modules[module]->image;
        const auto key = simple_name_key(image.assembly_name, versions_);
        if (!names.emplace(key, Binding{module, read_version(tables, 32, 1)}).second) {
            throw ParseError{4, 0, "loading: duplicate simple name"};
        }
    };
    const auto add_module = [&](const std::vector<uint8_t>& bytes) {
        auto definition = std::make_shared<LoadedState::Module>();
        definition->image = parse_input(bytes, remaining);
        const metadata::PeView pe(definition->image.bytes);
        const metadata::Tables tables(pe);
        definition->catalog.add(pe, tables);
        const size_t module = candidate->append(definition, false);
        register_name(module, tables);
        definition->methods = index_methods(definition->image, tables, initialization_);
    };
    // A later resolver may unload an earlier provider. The candidate already
    // owns its modules, so track the granting generation separately and weakly.
    struct PendingShare {
        std::weak_ptr<const LoadedState> source;
        size_t offset;
    };
    std::vector<PendingShare> pending_shares;
    const auto share_module = [&](const AssemblyHandle& handle, size_t offset, size_t expected = external) {
        const auto source = handle.owner_.lock();
        if (!source) {
            throw ParseError{2, offset, "loading: stale shared assembly"};
        }
        const size_t module = borrow_closure(*candidate, *source, handle.index_, initialization_, offset);
        if (expected == external) {
            const metadata::PeView pe(candidate->modules[module]->image.bytes);
            register_name(module, metadata::Tables(pe));
        } else if (module != expected) {
            throw ParseError{4, offset, "loading: different shared instance"};
        }
        pending_shares.push_back({handle.owner_, offset});
    };
    for (const auto& bytes : images) {
        add_module(bytes);
    }
    // Own all inputs before the first callback. A callback may modify the
    // caller's original input vectors without changing the current generation.
    std::vector<Image> pending;
    for (const auto& bytes : satellites) {
        pending.push_back(parse_input(bytes, remaining));
    }
    // Resolve only edges reachable from the root. An unrelated input cannot
    // cause a host callback, and AssemblyRef cycles visit each module once.
    std::vector<bool> visited(max_modules);
    visited[0] = true;
    std::vector<size_t> ready{0};
    std::vector<size_t> forwarding;
    for (size_t cursor = 0; cursor < ready.size(); ++cursor) {
        const size_t i = ready[cursor];
        auto& definition = *candidate->modules[i];
        const metadata::PeView pe(definition.image.bytes);
        const metadata::Tables tables(pe);
        if (tables.count(35) > remaining.references) {
            throw ParseError{7, tables.count_offset(35), "loading: dependency limit"};
        }
        remaining.references -= tables.count(35);
        for (uint32_t rid = 1; rid <= tables.count(35); ++rid) {
            const auto ref = metadata::read_assembly_ref(pe, tables, rid);
            const auto offset = tables.offset(35, rid, 6);
            const auto key = simple_name_key(tables.string(tables.get(35, rid, 6)), versions_);
            auto loaded = names.find(key);
            const bool first_supply = loaded == names.end();
            if (first_supply) {
                const ResolutionRequest request{definition.image.assembly_identity, ref, rid};
                const auto answer = request_module(events_, request, offset);
                if (answer.shared) {
                    share_module(*answer.shared, offset);
                } else {
                    add_module(answer.image);
                }
                loaded = names.find(key);
                if (loaded == names.end()) {
                    throw ParseError{4, offset, "loading: resolver supplied a different simple name"};
                }
            }
            size_t target;
            const bool compatible = versions_ == VersionPolicy::ResolverCompatible ||
                                    (!first_supply && versions_ == VersionPolicy::AllowHigherLoaded);
            if (loaded->second.module == external) {
                if (!candidate->platform.count(ref)) {
                    throw ParseError{4, offset, "loading: mismatched platform reference"};
                }
                target = external;
            } else if (compatible) {
                const auto resolve_lower = [&](size_t expected) {
                    const ResolutionRequest request{definition.image.assembly_identity, ref, rid};
                    const auto answer = request_module(events_, request, offset);
                    if (versions_ != VersionPolicy::ResolverCompatible || !answer.shared ||
                        !candidate->imported[expected]) {
                        throw ParseError{4, offset, "loading: cannot replace a lower loaded version"};
                    }
                    share_module(*answer.shared, offset, expected);
                };
                target = bind_local(*candidate, loaded->second, read_version(tables, 35, rid),
                                    ref, offset, first_supply, resolve_lower);
            } else {
                target = loaded->second.module;
                candidate->modules[target]->catalog.bind(ref, offset);
            }
            charge_binding(remaining, ref.size(), offset);
            definition.references.emplace(ref, rid);
            candidate->edges[i].push_back(target);
            if (target != external && !candidate->imported[target] && !visited[target]) {
                visited[target] = true;
                ready.push_back(target);
            }
        }
        if (tables.count(39)) {
            index_forwarders(*candidate, i, tables);
            forwarding.push_back(i);
        }
        definition.resources.emplace("", read_resources(pe, tables, remaining.resources));
    }
    const size_t local_count = static_cast<size_t>(std::count(candidate->imported.begin(),
                                                            candidate->imported.end(), false));
    if (ready.size() != local_count) {
        throw ParseError{4, 0, "loading: unreachable dependency"};
    }
    for (size_t i : forwarding) {
        check_forwarders(*candidate, i);
    }
    for (const auto& image : pending) {
        attach_satellite(*candidate, image, remaining, versions_);
    }
    // All providers have this owner thread. No resolver runs between the
    // final check and publication, after which only the definitions are held.
    for (const auto& grant : pending_shares) {
        const auto source = grant.source.lock();
        if (!source || source->retired) {
            throw ParseError{2, grant.offset, "loading: stale shared assembly"};
        }
    }
    state_ = std::move(candidate);
    return {state_, 0};
}

void LoadContext::resolve_satellite(const AssemblyHandle& source, std::string_view culture) {
    const size_t index = check(source);
    const auto name = canonical_culture(culture);
    if (name.empty()) {
        throw ParseError{2, 0, "loading: missing satellite culture"};
    }
    auto& definition = *state_->modules[index];
    const auto loaded = definition.resources.find(name);
    if (loaded != definition.resources.end()) {
        if (state_->imported[index]) {
            require_platform(*state_, loaded->second, 0);
        }
        return;
    }
    if (state_->imported[index]) {
        throw ParseError{5, 0, "loading: satellite must be supplied by the defining context"};
    }
    const Operation operation(busy_, state_);
    const auto& owner = definition.image;
    const ResolutionRequest request{owner.assembly_identity, satellite_identity(owner, name), 0};
    auto remaining = state_->remaining;
    const auto image = parse_input(request_module(events_, request, 0).image, remaining);
    attach_satellite(*state_, image, remaining, versions_, &owner, name);
}

std::vector<uint8_t> LoadContext::resource(const AssemblyHandle& source, std::string_view name,
                                           std::string_view culture) const {
    const size_t index = check(source);
    const auto& by_culture = state_->modules[index]->resources;
    const auto group = by_culture.find(culture);
    if (group == by_culture.end() || group->first != culture) {
        throw ParseError{4, 0, "loading: satellite not supplied"};
    }
    if (state_->imported[index]) {
        require_platform(*state_, group->second, 0);
    }
    const auto found = group->second.entries.find(name);
    if (found == group->second.entries.end()) {
        throw ParseError{4, 0, "loading: resource not found"};
    }
    return found->second.data;
}

std::optional<ResourceValue> LoadContext::get_resource(const AssemblyHandle& source,
                                                       std::string_view base_name,
                                                       std::u16string_view key,
                                                       std::string_view culture) const {
    const size_t index = check(source);
    if (base_name.empty() || base_name.size() > 1024) {
        throw ParseError{2, 0, "loading: invalid resource base name"};
    }
    const auto& sets = state_->modules[index]->resources;
    auto current = canonical_culture(culture);
    for (;;) {
        const auto group = sets.find(current);
        if (group != sets.end()) {
            if (state_->imported[index]) {
                require_platform(*state_, group->second, 0);
            }
            std::string name(base_name);
            if (!current.empty()) {
                name += '.' + current;
            }
            name += ".resources";
            if (const auto* payload = find_resource_set(group->second, name)) {
                try {
                    auto value = detail::ResourceReader(payload->data).lookup(key);
                    if (value || current.empty()) {
                        return value;
                    }
                } catch (metadata::ParseError& error) {
                    error.offset += payload->offset;
                    throw;
                }
            }
        }
        if (current.empty()) {
            throw ParseError{4, 0, "loading: missing neutral resource set"};
        }
        // CultureInfo inserts a script parent for the Chinese region names
        // even when the requested culture did not spell out the script.
        if (current == "zh-CN" || current == "zh-SG") {
            current = "zh-Hans";
        } else if (current == "zh-TW" || current == "zh-HK" || current == "zh-MO") {
            current = "zh-Hant";
        } else {
            // Drop the extension and the last base subtag together.
            // For example, zh-CN-u-nu-hanidec has parent zh, skipping zh-CN.
            const auto base = std::string_view(current).substr(0, current.find("-u-"));
            const auto last = base.rfind('-');
            current.resize(last == current.npos ? 0 : last);
        }
    }
}
size_t LoadContext::check(const AssemblyHandle& handle) const {
    if (owner_ != thread_token || busy_) {
        throw ParseError{8, 0, "loading: wrong owner or reentrant operation"};
    }
    if (!state_ || handle.owner_.lock() != state_ || handle.index_ >= state_->modules.size()) {
        throw ParseError{2, 0, "loading: stale or foreign handle"};
    }
    return handle.index_;
}

AssemblyHandle LoadContext::dependency(const AssemblyHandle& source, uint32_t reference_rid) const {
    const size_t index = check(source);
    const auto& dependencies = state_->edges[index];
    if (reference_rid == 0 || reference_rid > dependencies.size()) {
        throw ParseError{2, 0, "loading: invalid AssemblyRef RID"};
    }
    const size_t target = dependencies[reference_rid - 1];
    if (target == external) {
        throw ParseError{5, 0, "loading: external platform dependency"};
    }
    return {state_, target};
}

TypeHandle LoadContext::resolve(const AssemblyHandle& source, std::string_view type) const {
    const size_t index = check(source);
    const auto result = bound_type(*state_, index, type);
    return {{state_, result.module}, result.type_rid};
}

TypeLocation LoadContext::describe(const TypeHandle& type) const {
    const size_t index = check(type.module_);
    const auto& image = state_->modules[index]->image;
    return {image.assembly_identity, image.mvid, type.rid_};
}

bool LoadContext::same_type(const TypeHandle& type, const LoadContext& other,
                            const TypeHandle& other_type) const {
    const size_t left = check(type.module_);
    const size_t right = other.check(other_type.module_);
    return state_->modules[left] == other.state_->modules[right] && type.rid_ == other_type.rid_;
}

int32_t LoadContext::invoke_i32(const TypeHandle& type, std::string_view method_name,
                                std::string_view signature, const int32_t* args, uint32_t count,
                                int32_t& out, uint64_t budget, uint32_t max_depth,
                                InvocationError* error) const noexcept {
    if (error) {
        *error = {};
    }
    try {
        const size_t module = check(type.module_);
        if (method_name.empty() || signature.empty() || (count && !args) ||
            max_depth == 0 || max_depth > interp::depth_limit) {
            return 2;
        }
        const Operation operation(busy_, state_);
        const Executing executing(*state_);
        const Image& image = state_->modules[module]->image;
        const auto& index = state_->modules[module]->methods;
        const auto first = index.starts[type.rid_ - 1];
        if (first == index.starts[type.rid_]) {
            return 4;
        }
        const Method* entry = nullptr;
        const auto status = metadata::resolve_method(image, image.methods[first].type, method_name,
                                                     signature, entry);
        if (status) {
            return status;
        }
        if (entry->parameter_count != count) {
            return 2;
        }
        if (!index.callable[(entry->token & 0x00ffffffu) - 1]) {
            if (error) {
                *error = {entry->token, 0, image.mvid};
            }
            return 5;
        }
        auto* loaded = state_.get();
        LinkSession session{*loaded, events_};
        ir::Linker linker;
        linker.user = &session;
        linker.declaration = link_member;
        linker.generic_i32 = link_generic_i32;
        if (initialization_ == InitializationPolicy::ExplicitI32) {
            linker.initializer = initializer;
            linker.field = static_field;
            linker.module_initializer = module_initializer;
        }
        const auto program = ir::compile_linked(image, *entry, linker);
        // Local MethodDef calls bypass the external linker. Check the whole
        // reachable graph before the interpreter is allowed to enter it.
        for (const auto& fn : program.functions) {
            const size_t owner = loaded->index(*fn.image);
            const uint32_t rid = fn.method->token & 0x00ffffffu;
            const auto& methods = loaded->modules[owner]->methods;
            if (!fn.initializer_body && !(fn.generic_arity ? methods.generic_i32[rid - 1] : methods.callable[rid - 1])) {
                if (error) {
                    *error = {fn.method->token, 0, fn.image->mvid};
                }
                return 5;
            }
        }
        interp::Options options;
        options.budget = budget;
        options.max_depth = max_depth;
        options.user = &session;
        options.initialization = initialization_cell;
        if (events_.on_enter) {
            options.on_enter = observe_entry;
        }
        const auto result = interp::execute(program, args, count, options);
        if (result.status) {
            if (error && result.method) {
                for (const auto& fn : program.functions) {
                    if (fn.method == result.method) {
                        error->token = result.method->token;
                        error->il_offset = result.il_offset;
                        error->mvid = fn.image->mvid;
                    }
                    if (fn.method == result.initializer) {
                        error->initializer_token = result.initializer->token;
                        error->initializer_mvid = fn.image->mvid;
                        error->cached = result.cached;
                    }
                }
            }
            return result.status;
        }
        out = result.value;
        return 0;
    } catch (const ir::Error& failure) {
        if (error) {
            error->token = failure.token;
            error->il_offset = failure.il_offset;
            if (failure.image) {
                error->mvid = failure.image->mvid;
            }
        }
        return failure.status;
    } catch (const ParseError& failure) {
        return failure.status;
    } catch (const std::bad_alloc&) {
        return 7;
    } catch (...) {
        return 6;
    }
}

}  // namespace novaclr::vm::loading

#include "vm/loading/member_lookup.inc"
