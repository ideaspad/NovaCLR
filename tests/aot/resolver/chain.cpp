#include "aot/bridge.h"
#include "vm/managed_calls.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace novaclr;
using metadata::Image;
using metadata::Method;
using Images = std::vector<const Image*>;

void check(bool value, int line) {
    if (value) return;
    std::fprintf(stderr, "wide chain check failed at %d\n", line);
    std::exit(1);
}
#define CHECK(expr) check((expr), __LINE__)

Image load(const char* path) {
    std::ifstream stream(path, std::ios::binary);
    const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>{stream}, {}};
    return metadata::parse_image(bytes.data(), bytes.size());
}

struct Row {
    int32_t args[2];
    std::array<std::string, 5> values;
};

const Method& resolve(const Image& image, const char* name, const char* signature = "i32(i32,i32)") {
    const Method* method = nullptr;
    CHECK(!metadata::resolve_method(image, "Local", name, signature, method));
    return *method;
}

template<class Action>
void denied(Action action) {
    try {
        action();
        CHECK(false);
    } catch (const ir::Error& error) {
        CHECK(error.status == 5 && error.reason);
    }
}

void equal(const interp::Result& a, const interp::Result& b) {
    CHECK(a.status == b.status && a.value == b.value && a.steps == b.steps);
    CHECK(a.method == b.method && a.image == b.image && a.il_offset == b.il_offset);
    if (a.status) CHECK(a.reason && b.reason && std::string(a.reason) == b.reason);
}

void counts(const aot::WideRun& run, unsigned roots, unsigned helpers, unsigned slow_roots, unsigned slow_helpers) {
    CHECK(run.counts.generated_roots == roots && run.counts.generated_helpers == helpers);
    CHECK(run.counts.interpreted_roots == slow_roots && run.counts.interpreted_helpers == slow_helpers);
}

void reject(const aot::WideRun& run, int status) {
    CHECK(run.result.status == status && !run.result.steps && !run.result.value);
    counts(run, 0, 0, 0, 0);
}

const Image& owner(const ir::Program& graph, const Method& method) {
    for (const auto& fn : graph.functions)
        if (fn.method == &method) return *fn.image;
    CHECK(false);
    std::exit(1);
}

void boundaries(vm::ManagedCalls& scope, const vm::WideBridge& body, const Image& middle, const Image& leaf,
                const int32_t* args) {
    const auto& graph = body.program();
    const auto& caller = *graph.functions[0].image;
    const auto& entry = *graph.functions[0].method;
    CHECK(entry.name == "RunMiddle" && graph.functions.size() == 5);
    const auto& package = aot::generated_chain();
    const Images both{&middle, &leaf};
    const auto clone = leaf;
    denied([&] { (void)scope.compile_wide_group(caller, entry, both); });
    denied([&] { (void)scope.compile_wide_bridge(caller, entry, middle); });
    for (const Images& bad : {Images{}, Images{&middle}, Images{&leaf}, Images{&middle, &middle},
                              Images{&middle, nullptr}, Images{&middle, &caller}, Images{&middle, &clone}}) {
        denied([&] { (void)scope.compile_wide_chain(caller, entry, bad); });
    }
    for (const char* name : {"BadLeaf", "GenericLeaf"})
        denied([&] { (void)scope.compile_wide_chain(caller, resolve(caller, name), both); });
    vm::ManagedCalls ambiguous({&caller, &middle, &leaf, &clone});
    denied([&] { (void)ambiguous.compile_wide_chain(caller, entry, both); });

    const aot::MixedWidePlan valid(body, package);
    CHECK(valid.root().entry);
    aot::MixedWideTable table({valid});
    reject(table.execute(caller, entry, middle, args, 2), 4);
    reject(table.execute(caller, entry, Images{&middle, &middle}, args, 2), 4);
    reject(table.execute(caller, entry, Images{&middle, &clone}, args, 2), 4);
    reject(table.execute(caller, entry, both, nullptr, 2), 2);
    reject(table.execute(caller, entry, both, args, 3), 2);
    reject(table.execute(caller, entry, both, args, 2, 500, 0), 7);
    aot::MixedWideTable duplicate({valid, valid});
    reject(duplicate.execute(caller, entry, both, args, 2), 4);
    const auto expected = interp::execute(graph, args, 2);
    CHECK(!expected.status);
    const auto decline = [&](const auto& altered) {
        aot::MixedWideTable stale({aot::MixedWidePlan(body, altered)});
        const auto result = stale.execute(caller, entry, both, args, 2);
        equal(result.result, expected);
        counts(result, 0, 0, 1, 4);
    };
    decline(package.group);
    auto altered = package;
    altered.group.version = aot::wide_group_version;
    decline(altered.group);
    decline(altered);
    altered = package;
    altered.group.dependencies[1][0] ^= 1;
    decline(altered);
    CHECK(package.edges.size() == 5 && package.edges[0].size() == 1 && package.edges[1].size() == 1);
    // Through has its own graph index in each root, despite one shared
    // emitted body and identical source MemberRef.
    CHECK(package.edges[0][0].source != package.edges[1][0].source);
    CHECK(package.edges[0][0].member == package.edges[1][0].member);
    altered = package;
    std::swap(altered.edges[0], altered.edges[1]);
    decline(altered);
    altered = package;
    altered.edges.pop_back();
    decline(altered);
    altered = package;
    altered.edges[1].clear();
    decline(altered);
    altered = package;
    altered.edges[1].push_back(package.edges[1][0]);
    decline(altered);
    altered = package;
    ++altered.edges[1][0].member;
    decline(altered);
    altered = package;
    ++altered.edges[1][0].pc;
    decline(altered);
    altered = package;
    altered.edges[1][0].target.dependency = 0;
    decline(altered);
    altered = package;
    ++altered.edges[1][0].target.token;
    decline(altered);

    const Method* first = nullptr;
    const Method* second = nullptr;
    for (const auto& fn : graph.functions) {
        if (fn.method->name == "Divide") (fn.image == &middle ? first : second) = fn.method;
    }
    CHECK(first && second && first != second && first->token == second->token);
    aot::MixedWideTable masked({aot::MixedWidePlan(body, package, false, {first})});
    auto result = masked.execute(caller, entry, both, args, 2);
    equal(result.result, expected);
    counts(result, 1, 3, 0, 1);
    aot::MixedWideTable forced({aot::MixedWidePlan(body, package, true, {second})});
    result = forced.execute(caller, entry, both, args, 2);
    equal(result.result, expected);
    counts(result, 0, 3, 1, 1);
}

// Independent interpreter path for expected counts. A frame's owner is
// the declaring image, never its depth or its unqualified MethodDef token.
struct Reference {
    const ir::Program& graph;
    const Image& middle;
    bool compile_middle, compile_leaf;
    unsigned generated = 0, interpreted = 0;

    interp::Options observe() {
        generated = interpreted = 0;
        interp::Options options;
        options.user = this;
        options.on_enter = [](void* user, const Method& method, uint32_t depth) noexcept {
            if (depth == 1) return;
            auto& ref = *static_cast<Reference*>(user);
            const bool mid = &owner(ref.graph, method) == &ref.middle;
            if (mid ? ref.compile_middle : ref.compile_leaf) ++ref.generated;
            else ++ref.interpreted;
        };
        return options;
    }
};

struct Hits {
    unsigned roots = 0;
    unsigned middle = 0, leaf = 0;
    unsigned native_middle = 0, native_leaf = 0;
};

// Correlate emitted prologues with the exact frame that just entered. The
// table independently counts the actual interpreter dispatch branch.
struct Traced : aot::MixedWidePlan {
    const ir::Program& graph;
    const Image& middle;
    Hits& hits;
    const Method* current = nullptr;

    Traced(const vm::WideBridge& body, const Image& image, Hits& totals)
        : MixedWidePlan(body, aot::generated_chain()), graph(body.program()), middle(image), hits(totals) {
        on_aot = [](aot::Trace* base, uint32_t token) noexcept {
            auto& self = *static_cast<Traced*>(base);
            CHECK(self.current == self.graph.functions.front().method && self.current->token == token);
            ++self.hits.roots;
        };
        on_helper_aot = [](aot::MixedWidePlan* base, uint32_t token) noexcept {
            auto& self = *static_cast<Traced*>(base);
            CHECK(self.current && self.current->token == token);
            if (&owner(self.graph, *self.current) == &self.middle) ++self.hits.native_middle;
            else ++self.hits.native_leaf;
        };
    }

    interp::Options observe() {
        interp::Options options;
        options.on_enter = [](void* user, const Method& method, uint32_t depth) noexcept {
            auto& self = *static_cast<Traced*>(static_cast<aot::Trace*>(user));
            self.current = &method;
            if (depth == 1) return;
            if (&owner(self.graph, method) == &self.middle) ++self.hits.middle;
            else ++self.hits.leaf;
        };
        return options;
    }
};

void run(const Image& caller, const Image& middle, const Image& leaf,
         const std::vector<Row>& rows, const std::string& mode) {
    CHECK(mode == "all" || mode == "middle" || mode == "leaf" || mode == "none");
    CHECK(middle.assembly_identity != leaf.assembly_identity && middle.mvid != leaf.mvid);
    const bool fast_middle = mode == "all" || mode == "middle";
    const bool fast_leaf = mode == "all" || mode == "leaf";
    const Images reverse{&leaf, &middle}, normal{&middle, &leaf};
    vm::ManagedCalls scope({&leaf, &caller, &middle});
    std::vector<vm::WideBridge> graphs;
    std::vector<aot::MixedWidePlan> plans;
    graphs.reserve(5);
    for (const char* name : {"RunTail", "RunMiddle", "RunReduce", "RunPair", "RunChoice"}) {
        graphs.push_back(scope.compile_wide_chain(caller, resolve(caller, name), reverse));
        plans.emplace_back(graphs.back(), aot::generated_chain());
        CHECK(plans.back().root().entry);
        const auto& functions = graphs.back().program().functions;
        for (const auto& ins : functions.front().code)
            if (ins.op == ir::Op::Call) CHECK(functions.at(ins.target).image == &middle);
        for (size_t i = 1; i < functions.size(); ++i) {
            const bool fast = functions[i].image == &middle ? fast_middle : fast_leaf;
            CHECK(plans.back().helper_reason(i) == (fast ? aot::Reason::Compiled : aot::Reason::Missing));
        }
    }
    const auto& warm = rows.at(18);
    CHECK(!warm.args[0] && warm.args[1] == 2);
    if (mode == "all") boundaries(scope, graphs[1], middle, leaf, warm.args);
    aot::MixedWideTable table(std::move(plans));
    unsigned roots = 0, generated = 0, interpreted = 0, budgets = 0, depth_checks = 0;
    unsigned overflow = 0, divide = 0, middle_faults = 0, leaf_faults = 0, recovered = 0;
    Hits hits;
    for (size_t n = 0; n < graphs.size(); ++n) {
        const auto& graph = graphs[n].program();
        const auto& method = *graph.functions.front().method;
        Traced traced(graphs[n], middle, hits);
        for (const auto& row : rows) {
            Reference ref{graph, middle, fast_middle, fast_leaf};
            const auto expected = interp::execute(graph, row.args, 2, ref.observe());
            const auto actual = table.execute(caller, method, normal, row.args, 2);
            equal(actual.result, expected);
            counts(actual, 1, ref.generated, 0, ref.interpreted);
            equal(traced.execute(row.args, 2, traced.observe()), expected);
            roots += static_cast<unsigned>(actual.counts.generated_roots);
            generated += static_cast<unsigned>(actual.counts.generated_helpers);
            interpreted += static_cast<unsigned>(actual.counts.interpreted_helpers);
            const auto& value = row.values[n];
            if (value == "OverflowException" || value == "DivideByZeroException") {
                CHECK(expected.status == 6 && !expected.value && expected.reason);
                CHECK(std::string(expected.reason) == "System." + value);
                const auto y = static_cast<uint32_t>(row.args[1]);
                const auto bits = (static_cast<uint64_t>(row.args[0]) << 32) | y;
                const bool mid = (n == 1 && y == 1) || (n == 3 && y && bits <= UINT64_MAX / y);
                CHECK(expected.image == (mid ? &middle : &leaf));
                if (mid) ++middle_faults;
                else ++leaf_faults;
                if (value == "OverflowException") ++overflow;
                else ++divide;
                const auto after = table.execute(caller, method, reverse, warm.args, 2);
                CHECK(!after.result.status && after.result.value == std::stoi(warm.values[n]));
                equal(after.result, interp::execute(graph, warm.args, 2, ref.observe()));
                counts(after, 1, ref.generated, 0, ref.interpreted);
                ++recovered;
            } else CHECK(!expected.status && expected.value == std::stoi(value));
            CHECK(expected.steps && expected.steps < 1000);
            for (uint64_t limit = 0; limit <= expected.steps; ++limit) {
                auto options = ref.observe();
                options.budget = limit;
                const auto stopped = table.execute(caller, method, reverse, row.args, 2, limit);
                equal(stopped.result, interp::execute(graph, row.args, 2, options));
                counts(stopped, 1, ref.generated, 0, ref.interpreted);
                if (limit < expected.steps) CHECK(stopped.result.status == 7);
                ++budgets;
            }
            for (uint32_t depth = 1; depth <= 4; ++depth) {
                auto options = ref.observe();
                options.max_depth = depth;
                const auto stopped = table.execute(caller, method, reverse, row.args, 2, options.budget, depth);
                equal(stopped.result, interp::execute(graph, row.args, 2, options));
                counts(stopped, 1, ref.generated, 0, ref.interpreted);
                ++depth_checks;
            }
        }
    }
    CHECK(roots == 250 && hits.roots == roots && hits.middle == 493 && hits.leaf == 400);
    CHECK(hits.native_middle == (fast_middle ? hits.middle : 0));
    CHECK(hits.native_leaf == (fast_leaf ? hits.leaf : 0));
    CHECK(generated == hits.native_middle + hits.native_leaf && generated + interpreted == 893);
    CHECK(overflow == 19 && divide == 50 && recovered == 69 && middle_faults == 11 && leaf_faults == 58);
    std::printf("Wide chain %s: %u generated roots, %u generated helpers, %u interpreted helpers, "
                "B %u/%u C %u/%u generated/entered, %u overflows, %u divide faults, %u/%u owner faults, "
                "%u recoveries, %u budgets, %u depth checks\n",
                mode.c_str(), roots, generated, interpreted, hits.native_middle, hits.middle,
                hits.native_leaf, hits.leaf, overflow, divide, middle_faults, leaf_faults,
                recovered, budgets, depth_checks);
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 6);
    std::ifstream input(argv[4]);
    std::vector<Row> rows;
    Row row{};
    while (input >> row.args[0] >> row.args[1]) {
        for (auto& result : row.values) CHECK(bool(input >> result));
        rows.push_back(row);
    }
    CHECK(input.eof() && rows.size() == 50);
    run(load(argv[1]), load(argv[2]), load(argv[3]), rows, argv[5]);
    return 0;
}
