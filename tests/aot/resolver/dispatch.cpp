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

namespace novaclr::aot {
const MixedWidePackage& peer_mixed();
}

namespace {

using namespace novaclr;
using metadata::Image;
using metadata::Method;

void check(bool value, int line) {
    if (value) return;
    std::fprintf(stderr, "mixed dispatch check failed at line %d\n", line);
    std::exit(1);
}
#define CHECK(expr) check((expr), __LINE__)

Image load(const char* path) {
    std::ifstream stream(path, std::ios::binary);
    const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>{stream}, {}};
    return metadata::parse_image(bytes.data(), bytes.size());
}

struct Row {
    int32_t args[3];
    std::array<std::string, 8> values;
};

const Method& resolve(const Image& image, unsigned test) {
    constexpr const char* names[] = {"WidePair", "RemoteUnsigned", "RemoteDivide", "RemoteFold",
                                     "RemoteSeed", "RemoteCascade", "NoInput", "Triple"};
    const Method* method = nullptr;
    const auto signature = test == 6 ? "i32()" : test == 7 ? "i32(i32,i32,i32)" : "i32(i32,i32)";
    CHECK(!metadata::resolve_method(image, "Local", names[test], signature, method));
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

void counts(const aot::WideRun& run, uint64_t roots, uint64_t helpers, uint64_t slow_roots, uint64_t slow_helpers) {
    CHECK(run.counts.generated_roots == roots && run.counts.generated_helpers == helpers);
    CHECK(run.counts.interpreted_roots == slow_roots && run.counts.interpreted_helpers == slow_helpers);
}

void reject(const aot::WideRun& run, int status) {
    CHECK(run.result.status == status && !run.result.steps && !run.result.value);
    counts(run, 0, 0, 0, 0);
}

void boundaries(vm::ManagedCalls& scope, const Image& local, const Image& peer, const Image& dependency,
                const vm::WideBridge& body, const int32_t* args) {
    const auto& entry = resolve(local, 5);
    const auto& other = resolve(peer, 5);
    const auto& package = aot::generated_mixed();
    const auto& graph = body.program();
    const auto& root = graph.functions.front();
    CHECK(root.method == &entry && entry.token == other.token);
    denied([&] { (void)scope.compile_wide_bridge(local, entry); });
    denied([&] { (void)scope.compile_wide_bridge(local, entry, peer); });
    denied([&] { (void)scope.compile_wide_bridge(local, entry, local); });
    const auto twin = dependency;
    denied([&] { (void)scope.compile_wide_bridge(local, entry, twin); });
    vm::ManagedCalls ambiguous({&local, &dependency, &twin});
    denied([&] { (void)ambiguous.compile_wide_bridge(local, entry, dependency); });
    aot::MixedWidePlan plan(body, package);
    aot::MixedWideTable duplicate({plan, plan});
    reject(duplicate.execute(local, entry, dependency, args, 2), 4);
    aot::MixedWideTable table({plan});
    reject(table.execute(peer, other, dependency, args, 2), 4);
    reject(table.execute(local, other, dependency, args, 2), 4);
    reject(table.execute(peer, entry, dependency, args, 2), 4);
    reject(table.execute(local, entry, twin, args, 2), 4);
    reject(table.execute(local, entry, dependency, nullptr, 2), 2);
    reject(table.execute(local, entry, dependency, args, 3), 2);
    reject(table.execute(local, entry, dependency, args, 2, 100, 0), 7);

    const auto expected = interp::execute(graph, args, 2);
    CHECK(!expected.status);
    const auto valid = table.execute(local, entry, dependency, args, 2);
    equal(valid.result, expected);
    counts(valid, 1, 6, 0, 0);
    // Equal RIDs and signatures in the wrong caller package must never
    // authorize even one generated entry.
    aot::MixedWideTable stale({aot::MixedWidePlan(body, aot::peer_mixed())});
    const auto fallback = stale.execute(local, entry, dependency, args, 2);
    equal(fallback.result, expected);
    counts(fallback, 0, 0, 1, 6);
    uint32_t shift = 0;
    for (const auto& fn : graph.functions)
        if (fn.method->name == "Shift") shift = fn.method->token;
    CHECK(shift != 0);
    aot::MixedWideTable forced({aot::MixedWidePlan(body, package, true, {shift})});
    const auto masked = forced.execute(local, entry, dependency, args, 2);
    equal(masked.result, expected);
    counts(masked, 0, 4, 1, 2);
}

struct Reference {
    bool partial;
    unsigned generated = 0, interpreted = 0;

    interp::Options observe() {
        generated = interpreted = 0;
        interp::Options options;
        options.user = this;
        options.on_enter = [](void* user, const Method& method, uint32_t depth) noexcept {
            if (depth == 1) return;
            auto& ref = *static_cast<Reference*>(user);
            if (!ref.partial || method.name == "Divide" || method.name == "Shift" || method.name == "Fold" ||
                (method.name == "Multiply" && method.signature == "i64(i64,i64)"))
                ++ref.generated;
            else
                ++ref.interpreted;
        };
        return options;
    }
};

void run(const Image& local, const Image& peer, const Image& dependency, const std::vector<Row>& rows) {
    const Image* callers[] = {&local, &peer};
    CHECK(local.assembly_identity != peer.assembly_identity && local.mvid != peer.mvid);
    vm::ManagedCalls scope({&peer, &dependency, &local});
    std::vector<vm::WideBridge> graphs;
    std::vector<aot::MixedWidePlan> plans;
    graphs.reserve(16);
    for (unsigned test = 0; test < 8; ++test) {
        for (auto* caller : callers) {
            const auto& entry = resolve(*caller, test);
            graphs.push_back(scope.compile_wide_bridge(*caller, entry, dependency));
            const auto& package = caller == &local ? aot::generated_mixed() : aot::peer_mixed();
            plans.emplace_back(graphs.back(), package);
            CHECK(plans.back().root().entry);
        }
    }
    const auto& warm = rows.at(17);
    CHECK(!warm.args[0] && warm.args[1] == 1);
    boundaries(scope, local, peer, dependency, graphs.at(10), warm.args);
    aot::MixedWideTable table(std::move(plans));
    unsigned recovered = 0, budgets = 0, denied_inputs = 0;
    uint64_t roots = 0, generated = 0, interpreted = 0;
    for (const auto& row : rows) {
        for (unsigned test = 0; test < 8; ++test) {
            for (unsigned side = 0; side < 2; ++side) {
                const auto& graph = graphs.at(test * 2 + side).program();
                const auto& image = *callers[side];
                const auto& method = *graph.functions.front().method;
                const auto count = method.parameter_count;
                const int32_t three[] = {row.args[0], row.args[2], row.args[1]};
                const int32_t* args = count == 3 ? three : count ? row.args : nullptr;
                reject(table.execute(image, method, dependency, args, count + 1), 2);
                ++denied_inputs;
                Reference ref{side != 0};
                const auto expected = interp::execute(graph, args, count, ref.observe());
                const auto& value = row.values[test];
                const auto actual = table.execute(image, method, dependency, args, count);
                equal(actual.result, expected);
                counts(actual, 1, ref.generated, 0, ref.interpreted);
                roots += actual.counts.generated_roots;
                generated += actual.counts.generated_helpers;
                interpreted += actual.counts.interpreted_helpers;
                if (value == "OverflowException" || value == "DivideByZeroException") {
                    CHECK(expected.status == 6 && expected.image == &dependency && !expected.value);
                    CHECK(expected.reason && std::string(expected.reason) == "System." + value);
                    const int32_t recovery[] = {warm.args[0], warm.args[2], warm.args[1]};
                    const auto* fixed = count == 3 ? recovery : warm.args;
                    const auto after = table.execute(image, method, dependency, fixed, count);
                    CHECK(!after.result.status && after.result.value == std::stoi(warm.values[test]));
                    equal(after.result, interp::execute(graph, fixed, count, ref.observe()));
                    counts(after, 1, ref.generated, 0, ref.interpreted);
                    ++recovered;
                } else CHECK(!expected.status && expected.value == std::stoi(value));
                CHECK(expected.steps && expected.steps < 1000);
                for (uint64_t budget = 0; budget <= expected.steps; ++budget) {
                    auto options = ref.observe();
                    options.budget = budget;
                    const auto stopped = table.execute(image, method, dependency, args, count, budget);
                    equal(stopped.result, interp::execute(graph, args, count, options));
                    counts(stopped, 1, ref.generated, 0, ref.interpreted);
                    if (budget < expected.steps) CHECK(stopped.result.status == 7);
                    ++budgets;
                }
            }
        }
    }
    CHECK(roots == 800 && generated == 1250 && interpreted == 250 && recovered == 172 && denied_inputs == 800);
    std::printf("Wide table: 3 images, %llu generated roots, %llu generated helpers, %llu interpreted helpers, "
                "%u recoveries, %u argument rejects, %u budgets\n",
                static_cast<unsigned long long>(roots), static_cast<unsigned long long>(generated),
                static_cast<unsigned long long>(interpreted), recovered, denied_inputs, budgets);
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 5);
    std::ifstream file(argv[4]);
    std::vector<Row> rows;
    Row row{};
    while (file >> row.args[0] >> row.args[1] >> row.args[2]) {
        for (auto& item : row.values) CHECK(bool(file >> item));
        rows.push_back(row);
    }
    CHECK(file.eof() && rows.size() == 50);
    run(load(argv[1]), load(argv[2]), load(argv[3]), rows);
    return 0;
}
