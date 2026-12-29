#include "dhe/analyze.h"

#include "metadata/pe.h"
#include "metadata/tables.h"

#include <algorithm>
#include <map>
#include <string_view>
#include <tuple>

namespace novaclr::dhe {
namespace {

using vm::routing::Decision;
using vm::routing::Failure;
using vm::routing::Reason;
using metadata::Image;
using metadata::Method;
using metadata::Tables;
constexpr uint32_t first_method = 0x06000001;

size_t index_of(uint32_t token, size_t size) {
    if (token < first_method || token - first_method >= size) {
        throw Failure{"unbound method", token};
    }
    return token - first_method;
}

Reason cause(Dependency kind) {
    switch (kind) {
    case Dependency::Stable: return Reason::Reuse;
    case Dependency::Direct: return Reason::Direct;
    case Dependency::Inline: return Reason::Inline;
    case Dependency::Devirtualized: return Reason::Devirtualized;
    case Dependency::Folded: return Reason::Folded;
    default: throw Failure{"unknown final dependency"};
    }
}

// Compare resolved ECMA-335 columns, never heap indices. Conservative first
// subset requires identical TypeDef, TypeRef and AssemblyRef row ordering.
void verify_structure(const Image& baseline, const Image& candidate) {
    if (baseline.module_name != candidate.module_name ||
        baseline.assembly_identity != candidate.assembly_identity ||
        baseline.methods.empty() || baseline.methods.size() != candidate.methods.size()) {
        throw Failure{"assembly or method set"};
    }
    const metadata::PeView a(baseline.bytes), b(candidate.bytes);
    const Tables left(a), right(b);
    for (size_t table = 0; table < 45; ++table) {
        switch (table) {
        case 0: case 1: case 2: case 6: case 8: case 10:
        case 12: case 17: case 32: case 35:
            break;
        default:
            if (left.count(table) || right.count(table)) {
                throw Failure{"unsupported structure or layout"};
            }
        }
    }
    auto compare_rows = [&](size_t table, std::string_view columns) {
        if (left.count(table) != right.count(table)) {
            throw Failure{"metadata row count"};
        }
        for (uint32_t row = 1; row <= left.count(table); ++row) {
            for (size_t col = 0; col < columns.size(); ++col) {
                const auto x = left.get(table, row, col);
                const auto y = right.get(table, row, col);
                bool same = x == y;
                if (columns[col] == 's') {
                    same = left.string(x) == right.string(y);
                } else if (columns[col] == 'b') {
                    const auto u = left.blob(x), v = right.blob(y);
                    same = u.size == v.size && std::equal(a.bytes().data() + u.offset,
                        a.bytes().data() + u.offset + u.size, b.bytes().data() + v.offset);
                }
                if (!same) {
                    throw Failure{"type, reference or layout mismatch"};
                }
            }
        }
    };
    compare_rows(32, "nnnnnnbss");
    compare_rows(35, "nnnnnbssb");
    compare_rows(1, "nss");
    compare_rows(2, "nssnnn");
    for (uint32_t row = 1; row <= left.count(2); ++row) {
        const auto flags = left.get(2, row, 0);
        if (row == 1) {
            if (left.string(left.get(2, row, 1)) != "<Module>" || left.get(2, row, 3)) {
                throw Failure{"module type"};
            }
            continue;
        }
        // Abstract + sealed, auto layout, no interfaces, no business state.
        const auto parent = left.get(2, row, 3);
        if ((flags & 0x1b8u) != 0x180u || (parent & 3u) != 1 || !(parent >> 2) ||
            left.string(left.get(1, parent >> 2, 1)) != "Object" ||
            left.string(left.get(1, parent >> 2, 2)) != "System") {
            throw Failure{"unsupported class"};
        }
    }
}

// A typed tuple keeps every string boundary; there is no hash-only equality.
// Assemblies matched above. Nested/generic/instance and non-i32 signatures
// are rejected, so there is no shared implementation or dictionary identity.
using Key = std::tuple<std::string_view, std::string_view, std::string_view, uint8_t>;

Key key(const Method& method) {
    if (!method.supported || method.has_sections || !method.locals_i32 ||
        method.calling_convention != 0 || !(method.flags & 0x10u) ||
        method.impl_flags != 0 || method.name == ".cctor" || method.name == ".ctor" ||
        method.type == "<Module>") {
        throw Failure{"unsupported scalar method", method.token};
    }
    return {method.type, method.name, method.signature, method.calling_convention};
}

struct Definitions {
    std::map<Key, const Method*> by_key;
    ir::Program program;

    explicit Definitions(const Image& image) {
        std::vector<const Method*> roots;
        for (const auto& method : image.methods) {
            if (!by_key.emplace(key(method), &method).second) {
                throw Failure{"ambiguous definition", method.token};
            }
            roots.push_back(&method);
        }
        program = ir::compile(image, roots);
    }
};

}  // namespace

std::vector<Decision> invalidate(const std::vector<bool>& changed,
                                 const std::vector<Edge>& dependencies) {
    const size_t n = changed.size();
    if (n > 0x00ffffffu) {
        throw Failure{"too many definitions"};
    }
    std::vector<std::vector<const Edge*>> incoming(n);
    for (const Edge& edge : dependencies) {
        index_of(edge.caller, n);
        const auto target = index_of(edge.target, n);
        if (cause(edge.kind) != Reason::Reuse) {
            incoming[target].push_back(&edge);
        }
    }
    std::vector<Decision> decisions(n);
    std::vector<size_t> queue;
    for (size_t i = 0; i < n; ++i) {
        if (changed[i]) {
            decisions[i].reason = Reason::Changed;
            queue.push_back(i);
        }
    }
    for (size_t head = 0; head < queue.size(); ++head) {
        for (const auto* edge : incoming[queue[head]]) {
            const auto i = index_of(edge->caller, n);
            if (decisions[i].reason == Reason::Reuse) {
                decisions[i] = {cause(edge->kind), edge->target, edge->il_offset};
                queue.push_back(i);
            }
        }
    }
    return decisions;
}

vm::routing::Plan Analyzer::analyze(const aot::Package& package, const Image& source,
                                    const Image& input,
                                    const std::vector<uint32_t>& patchable,
                                    const std::vector<Edge>& verified_dependencies) {
    // Bind analysis to exactly the bytes retained for VM revalidation, not
    // caller-owned cached metadata, a cached digest or stale Token mappings.
    auto baseline = metadata::parse_image(source.bytes.data(), source.bytes.size());
    auto candidate = metadata::parse_image(input.bytes.data(), input.bytes.size());
    const auto n = baseline.methods.size();
    if (!aot::compatible(package, baseline) || package.methods.size() != n) {
        throw Failure{"baseline manifest"};
    }
    verify_structure(baseline, candidate);
    const Definitions old(baseline), next(candidate);
    std::vector<bool> allowed(n), changed(n);
    for (auto token : patchable) {
        allowed[index_of(token, n)] = true;
    }
    std::vector<const aot::Method*> compiled(n);
    for (const auto& method : package.methods) {
        auto& item = compiled[index_of(method.token, n)];
        if (item || !aot::matches(method, old.program.functions[method.token - first_method])) {
            throw Failure{"unverified baseline entry", method.token};
        }
        item = &method;
    }

    vm::routing::Plan plan;
    plan.stable_calls_ = package.stable_calls;
    std::vector<Edge> dependencies = verified_dependencies;
    // Trusted link verification can supply several relationships per IL
    // site. Reject partial sets and references to a different baseline.
    using Site = std::tuple<uint32_t, uint32_t, uint32_t>;
    std::map<Site, bool> coverage;
    const bool require_report = !package.stable_calls || !dependencies.empty();
    for (const auto& edge : dependencies) {
        coverage.emplace(Site{edge.caller, edge.target, edge.il_offset}, false);
    }
    for (size_t i = 0; i < n; ++i) {
        const auto& before = baseline.methods[i];
        const auto found = next.by_key.find(key(before));
        if (found == next.by_key.end() || before.flags != found->second->flags) {
            throw Failure{"method definition", before.token};
        }
        const auto& after = *found->second;
        const auto& function = next.program.functions[index_of(after.token, n)];
        const auto& body = *compiled[i];
        changed[i] = before.init_locals != after.init_locals ||
            before.max_stack != after.max_stack || before.local_count != after.local_count ||
            !aot::same_shape(body, function);
        for (size_t pc = 0; pc < body.code.size(); ++pc) {
            const auto& call = body.code[pc];
            if (call.op != ir::Op::Call) {
                continue;
            }
            if (require_report) {
                const auto site = coverage.find({before.token, call.immediate, call.il_offset});
                if (site == coverage.end()) {
                    throw Failure{"missing final dependency", before.token};
                }
                site->second = true;
            } else {
                dependencies.push_back({before.token, call.immediate, Dependency::Stable,
                                        call.il_offset});
            }
            if (!changed[i]) {
                const auto& original_target = baseline.methods[index_of(call.immediate, n)];
                const auto& target = candidate.methods[index_of(function.code[pc].immediate, n)];
                changed[i] = key(original_target) != key(target);
            }
        }
        if (changed[i] && !allowed[i]) {
            throw Failure{"frozen body", before.token};
        }
        plan.routes_.push_back({before.token, after.token, allowed[i], {}});
    }
    for (const auto& site : coverage) {
        if (!site.second) {
            throw Failure{"unexpected final dependency", std::get<0>(site.first)};
        }
    }
    const auto decisions = invalidate(changed, dependencies);
    for (size_t i = 0; i < n; ++i) {
        plan.routes_[i].decision = decisions[i];
    }
    plan.baseline_.swap(baseline.bytes);
    plan.candidate_.swap(candidate.bytes);
    return plan;
}

}  // namespace novaclr::dhe
