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
    std::fprintf(stderr, "wide group check failed at %d\n", line);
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
    std::array<std::string, 4> values;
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

void boundaries(vm::ManagedCalls& scope, const vm::WideBridge& graph, const Image& left, const Image& right,
                const int32_t* args) {
    const auto& ir = graph.program();
    const auto& caller = *ir.functions[0].image;
    const auto& entry = *ir.functions[0].method;
    const auto& package = aot::generated_group();
    const Images both{&left, &right};
    const auto twin = right;
    for (const Images& bad : {Images{}, Images{&left}, Images{&right}, Images{&left, &left},
                              Images{&left, nullptr}, Images{&left, &caller}, Images{&left, &twin}}) {
        denied([&] { (void)scope.compile_wide_group(caller, entry, bad); });
    }
    denied([&] { (void)scope.compile_wide_bridge(caller, entry, left); });
    denied([&] { (void)scope.compile_wide_group(caller, resolve(caller, "NoInput", "i32()"), both); });
    vm::ManagedCalls ambiguous({&caller, &left, &right, &twin});
    denied([&] { (void)ambiguous.compile_wide_group(caller, entry, both); });
    const aot::MixedWidePlan valid(graph, package);
    CHECK(valid.root().entry);
    aot::MixedWideTable table({valid});
    reject(table.execute(caller, entry, left, args, 2), 4);
    reject(table.execute(caller, entry, Images{&left, &left}, args, 2), 4);
    reject(table.execute(caller, entry, Images{&left, &twin}, args, 2), 4);
    reject(table.execute(caller, entry, Images{&left, &right, &twin}, args, 2), 4);
    reject(table.execute(caller, entry, both, nullptr, 2), 2);
    reject(table.execute(caller, entry, both, args, 3), 2);
    reject(table.execute(caller, entry, both, args, 2, 1000, 0), 7);
    aot::MixedWideTable duplicate({valid, valid});
    reject(duplicate.execute(caller, entry, both, args, 2), 4);
    const auto expected = interp::execute(ir, args, 2);
    CHECK(!expected.status);
    const auto decline = [&](const aot::WideGroupPackage& altered) {
        aot::MixedWideTable stale({aot::MixedWidePlan(graph, altered)});
        const auto result = stale.execute(caller, entry, both, args, 2);
        equal(result.result, expected);
        counts(result, 0, 0, 1, 8);
    };
    auto altered = package;
    ++altered.version;
    decline(altered);
    altered = package;
    altered.caller.stable_calls = false;
    decline(altered);
    altered = package;
    altered.dependencies[1][7] ^= 1;
    decline(altered);
    altered = package;
    std::swap(altered.dependencies[0], altered.dependencies[1]);
    decline(altered);
    altered = package;
    altered.bindings[0][0].dependency = 1;
    decline(altered);
    altered = package;
    altered.bindings[0][0].dependency = UINT32_MAX;
    decline(altered);
    altered = package;
    altered.bindings[0].pop_back();
    decline(altered);
    altered = package;
    ++altered.bindings[0][0].token;
    decline(altered);

    // Divide has the same RID, signature and IL in both dependencies.
    // A wrong descriptor invalidates only its own compiled helper.
    const auto& first = ir.functions.at(1);
    CHECK(first.image == &left && first.method->name == "Divide");
    size_t a = package.helpers.size(), b = a;
    for (size_t i = 0; i < package.helpers.size(); ++i) {
        const auto& item = package.helpers[i];
        if (item.method.body.token == first.method->token) (item.dependency ? b : a) = i;
    }
    CHECK(a < package.helpers.size() && b < package.helpers.size() && a != b);
    const auto single = [&](const aot::MixedWidePlan& plan, aot::Reason reason) {
        CHECK(plan.root().entry && plan.helper_reason(1) == reason);
        aot::MixedWideTable only({plan});
        const auto result = only.execute(caller, entry, both, args, 2);
        equal(result.result, expected);
        counts(result, 1, 7, 0, 1);
    };
    altered = package;
    altered.helpers[a].code = package.helpers[b].code;
    altered.helpers[a].method.entry = package.helpers[b].method.entry;
    single(aot::MixedWidePlan(graph, altered), aot::Reason::Incompatible);
    altered = package;
    altered.helpers.push_back(package.helpers[a]);
    single(aot::MixedWidePlan(graph, altered), aot::Reason::Ambiguous);
    single(aot::MixedWidePlan(graph, package, false, {first.method}), aot::Reason::InterpreterRequested);
    aot::MixedWideTable forced({aot::MixedWidePlan(graph, package, true)});
    const auto result = forced.execute(caller, entry, both, args, 2);
    equal(result.result, expected);
    counts(result, 0, 8, 1, 0);
}

// Count the independently interpreted call path with the explicit selection
// from group.py. This does not query any native plan or generated manifest.
struct Reference {
    const ir::Program& graph;
    const Image& left;
    const std::string& mode;
    unsigned compiled = 0, interpreted = 0;

    interp::Options observe() {
        compiled = interpreted = 0;
        interp::Options options;
        options.user = this;
        options.on_enter = [](void* user, const Method& method, uint32_t depth) noexcept {
            if (depth == 1) return;
            auto& ref = *static_cast<Reference*>(user);
            for (const auto& fn : ref.graph.functions) {
                if (fn.method != &method) continue;
                const auto& name = method.name;
                const bool some = fn.image == &ref.left
                    ? name == "Multiply" || name == "Divide" || name == "Seed" || name == "Fold"
                    : name == "Multiply" || name == "Shift" || name == "Reduce";
                if (ref.mode == "all" || (ref.mode == "some" && some)) ++ref.compiled;
                else ++ref.interpreted;
                return;
            }
            CHECK(false);
        };
        return options;
    }
};

void run(const Image& caller, const Image& left, const Image& right,
         const std::vector<Row>& rows, const std::string& mode) {
    CHECK(mode == "all" || mode == "some" || mode == "none");
    CHECK(left.assembly_identity != right.assembly_identity && left.mvid != right.mvid);
    const Images reversed{&right, &left}, normal{&left, &right};
    vm::ManagedCalls scope({&right, &caller, &left});
    std::vector<vm::WideBridge> graphs;
    std::vector<aot::MixedWidePlan> plans;
    graphs.reserve(4);
    for (const char* name : {"Couple", "Reverse", "Product", "Choose"}) {
        graphs.push_back(scope.compile_wide_group(caller, resolve(caller, name), reversed));
        plans.emplace_back(graphs.back(), aot::generated_group());
        CHECK(plans.back().root().entry);
    }
    const auto& warm = rows.at(18);
    CHECK(!warm.args[0] && warm.args[1] == 2);
    if (mode == "all") boundaries(scope, graphs[0], left, right, warm.args);
    aot::MixedWideTable table(std::move(plans));
    unsigned roots = 0, generated = 0, interpreted = 0, budgets = 0, depth_checks = 0;
    unsigned overflow = 0, divide = 0, left_faults = 0, right_faults = 0, recovered = 0;
    for (const auto& row : rows) {
        for (size_t n = 0; n < graphs.size(); ++n) {
            const auto& graph = graphs[n].program();
            const auto& method = *graph.functions[0].method;
            Reference ref{graph, left, mode};
            const auto expected = interp::execute(graph, row.args, 2, ref.observe());
            const auto actual = table.execute(caller, method, normal, row.args, 2);
            equal(actual.result, expected);
            counts(actual, 1, ref.compiled, 0, ref.interpreted);
            roots += static_cast<unsigned>(actual.counts.generated_roots);
            generated += static_cast<unsigned>(actual.counts.generated_helpers);
            interpreted += static_cast<unsigned>(actual.counts.interpreted_helpers);
            const auto& value = row.values[n];
            if (value == "OverflowException" || value == "DivideByZeroException") {
                CHECK(expected.status == 6 && !expected.value && expected.reason);
                CHECK(std::string(expected.reason) == "System." + value);
                const auto y = static_cast<uint32_t>(row.args[1]);
                const auto bits = (static_cast<uint64_t>(row.args[0]) << 32) | y;
                const bool first = n == 2 ? y && bits > UINT64_MAX / y : y != 1;
                const bool at_left = n == 1 ? !first : first;
                CHECK(n < 3 && expected.image == (at_left ? &left : &right));
                if (at_left) ++left_faults;
                else ++right_faults;
                if (value == "OverflowException") ++overflow;
                else ++divide;
                const auto after = table.execute(caller, method, reversed, warm.args, 2);
                CHECK(!after.result.status && after.result.value == std::stoi(warm.values[n]));
                equal(after.result, interp::execute(graph, warm.args, 2, ref.observe()));
                counts(after, 1, ref.compiled, 0, ref.interpreted);
                ++recovered;
            } else CHECK(!expected.status && expected.value == std::stoi(value));
            CHECK(expected.steps && expected.steps < 1000);
            for (uint64_t limit = 0; limit <= expected.steps; ++limit) {
                auto options = ref.observe();
                options.budget = limit;
                const auto stopped = table.execute(caller, method, reversed, row.args, 2, limit);
                equal(stopped.result, interp::execute(graph, row.args, 2, options));
                counts(stopped, 1, ref.compiled, 0, ref.interpreted);
                if (limit < expected.steps) CHECK(stopped.result.status == 7);
                ++budgets;
            }
            for (uint32_t depth = 1; depth <= 3; ++depth) {
                auto options = ref.observe();
                options.max_depth = depth;
                const auto stopped = table.execute(caller, method, reversed, row.args, 2, options.budget, depth);
                equal(stopped.result, interp::execute(graph, row.args, 2, options));
                counts(stopped, 1, ref.compiled, 0, ref.interpreted);
                ++depth_checks;
            }
        }
    }
    CHECK(roots == 200 && generated + interpreted == 720);
    CHECK(generated == (mode == "all" ? 720u : mode == "some" ? 387u : 0u));
    CHECK(overflow == 19 && divide == 40 && recovered == 59 && left_faults == 37 && right_faults == 22);
    std::printf("Wide group %s: %u generated roots, %u generated helpers, %u interpreted helpers, "
                "%u overflows, %u divide faults, %u/%u owner faults, %u recoveries, %u budgets, %u depth checks\n",
                mode.c_str(), roots, generated, interpreted, overflow, divide, left_faults, right_faults,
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
