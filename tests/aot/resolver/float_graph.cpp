#include "aot/bridge.h"
#include "metadata/type_spec.h"
#include "vm/managed_calls.h"

#include <algorithm>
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
using metadata::ElementType;
using metadata::Image;
using metadata::Method;
using Images = std::vector<const Image*>;

void check(bool value, int line) {
    if (value) return;
    std::fprintf(stderr, "float graph check failed at %d\n", line);
    std::exit(1);
}
#define CHECK(expr) check((expr), __LINE__)

Image load(const char* path) {
    std::ifstream input(path, std::ios::binary);
    const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>{input}, {}};
    return metadata::parse_image(bytes.data(), bytes.size());
}

struct Row {
    int32_t args[2];
    std::array<std::string, 5> expected;
};

const Method& entry(const Image& app, const char* name) {
    const Method* target = nullptr;
    CHECK(!metadata::resolve_method(app, "Root", name, "i32(i32,i32)", target));
    return *target;
}

void compare(const interp::Result& a, const interp::Result& b) {
    CHECK(a.status == b.status && a.steps == b.steps && a.value == b.value);
    CHECK(a.image == b.image && a.method == b.method && a.il_offset == b.il_offset);
    if (a.status) CHECK(!a.value && a.reason && b.reason && std::string(a.reason) == b.reason);
}

const auto& package() {
    return aot::generated_float_graph();
}

size_t index_of(const ir::Program& graph, const Method& method) {
    for (size_t i = 0; i < graph.functions.size(); ++i)
        if (graph.functions[i].method == &method) return i;
    CHECK(false);
    return 0;
}

bool selected(const ir::Function& fn, const std::string& mode) {
    if (mode == "float-none") return false;
    if (mode == "float-all") return true;
    CHECK(mode == "float-mixed");
    const auto& owner = fn.image->assembly_name;
    const auto& name = fn.method->name;
    if (owner == "Left") return name == "DoubleOp" || name == "Compare" || name == "NativeCast";
    if (owner == "Right") return name == "SingleOp";
    if (owner == "Common") return name == "SingleFlow" || name == "NativeNarrow";
    CHECK(owner == "Tail");
    return name == "DoubleCore" || name == "Unordered";
}

struct Reference {
    const ir::Program& graph;
    const std::string& mode;
    unsigned generated = 0, interpreted = 0;
    std::vector<const Method*> order{};

    interp::Result run(const Row& row, uint64_t budget, uint32_t depth) {
        generated = interpreted = 0;
        order.clear();
        interp::Options options;
        options.budget = budget;
        options.max_depth = depth;
        options.user = this;
        options.on_enter = [](void* user, const Method& method, uint32_t level) noexcept {
            if (level == 1) return;
            auto& self = *static_cast<Reference*>(user);
            self.order.push_back(&method);
            if (selected(self.graph.functions[index_of(self.graph, method)], self.mode)) ++self.generated;
            else ++self.interpreted;
        };
        return interp::execute(graph, row.args, 2, options);
    }
};

void checked_fault(const std::string& expected, const interp::Result& actual) {
    CHECK(actual.status == 6 && !actual.value && actual.image && actual.method && actual.reason);
    CHECK(actual.il_offset < actual.method->il_size);
    const auto opcode = actual.image->bytes.at(actual.method->il_offset + actual.il_offset);
    const auto kind = expected.substr(0, expected.find('@'));
    CHECK("System." + kind == actual.reason);
    CHECK(expected == kind + "@" + actual.image->assembly_name + "@" + std::to_string(actual.method->token) +
                      "@" + std::to_string(actual.il_offset) + "@" + std::to_string(opcode));
}

void float_storage(const std::vector<vm::WideBridge>& graphs, const Images& deps,
                   vm::ManagedCalls& calls, const Image& app) {
    using ir::Op;
    // Verify legacy scopes still reject FloatGraph roots.
    for (const auto* name : {"Route", "Wide", "Local", "Guard", "Choose"}) {
        bool threw_int = false;
        try {
            (void)calls.compile_integer_graph(app, entry(app, name), deps);
        } catch (const ir::Error& error) {
            threw_int = error.status == 5;
        }
        CHECK(threw_int);
        bool threw_chain = false;
        try {
            (void)calls.compile_wide_chain(app, entry(app, name), deps);
        } catch (const ir::Error& error) {
            threw_chain = error.status == 5;
        }
        CHECK(threw_chain);
    }

    // Verify wrong package version (integer_graph_version) is rejected by FloatGraph plan.
    {
        auto stale_ver = package();
        stale_ver.group.version = aot::integer_graph_version;
        aot::MixedWidePlan bad(graphs[0], stale_ver);
        CHECK(!bad.root().entry && bad.root().reason == aot::Reason::Incompatible);
    }

    // Verify R4 helper (Common.SingleFlow): non-paired Float32 result & params.
    bool saw_f32_helper = false;
    for (const auto& fn : graphs[0].program().functions) {
        if (fn.image != deps[2] || fn.method->name != "SingleFlow") continue;
        const auto sig = fn.wide_signature();
        CHECK(sig && sig.parameter_count == 3);
        CHECK(sig.slots[0] == static_cast<uint8_t>(ElementType::R4) && !sig.wide(0));
        CHECK(sig.slots[1] == static_cast<uint8_t>(ElementType::R4) && !sig.wide(1));
        CHECK(sig.slots[2] == static_cast<uint8_t>(ElementType::R4) && !sig.wide(2));
        CHECK(sig.slots[3] == static_cast<uint8_t>(ElementType::Boolean));
        CHECK(fn.frame.result.kind == ir::stack::Kind::Float && !fn.returns_pair());
        saw_f32_helper = true;
    }
    CHECK(saw_f32_helper);

    // Verify R8 helper (Tail.DoubleCore): paired Float64 result & params + ldc.r8 WideConst.
    bool saw_f64_helper = false;
    for (const auto& fn : graphs[1].program().functions) {
        if (fn.image != deps[3] || fn.method->name != "DoubleCore") continue;
        const auto sig = fn.wide_signature();
        CHECK(sig && sig.parameter_count == 2);
        CHECK(sig.slots[0] == static_cast<uint8_t>(ElementType::R8) && sig.wide(0));
        CHECK(sig.slots[1] == static_cast<uint8_t>(ElementType::R8) && sig.wide(1));
        CHECK(sig.slots[2] == static_cast<uint8_t>(ElementType::R8) && sig.wide(2));
        CHECK(fn.frame.result.kind == ir::stack::Kind::Float && fn.returns_pair());
        CHECK(std::any_of(fn.code.begin(), fn.code.end(), [](const auto& ins) {
            return ins.op == Op::WideConst;
        }));
        saw_f64_helper = true;
    }
    CHECK(saw_f64_helper);

    // Verify Root.Local has paired R8 local (LoadWideLocal/StoreWideLocal) and ldc.r4 Const.
    const auto& local = graphs[2].program().functions.front();
    CHECK(std::any_of(local.code.begin(), local.code.end(), [](const auto& ins) {
        return ins.op == Op::StoreWideLocal &&
               ins.immediate == static_cast<uint32_t>(ir::Extension::Float64);
    }));
    CHECK(std::any_of(local.code.begin(), local.code.end(), [](const auto& ins) {
        return ins.op == Op::LoadWideLocal;
    }));
}

void float_fallback(const vm::WideBridge& body, const Images& deps, const std::vector<Row>& rows,
                    const aot::MixedWidePlan& incompatible, size_t target) {
    const auto& graph = body.program();
    const auto& app = *graph.functions.front().image;
    const auto& root = *graph.functions.front().method;
    const auto* method = graph.functions.at(target).method;
    aot::MixedWidePlan normal(body, package()), forced(body, package(), false, {method});
    CHECK(normal.helper_reason(target) == aot::Reason::Compiled);
    CHECK(forced.helper_reason(target) == aot::Reason::InterpreterRequested);
    aot::MixedWideTable compiled({normal}), stale({incompatible}), masked({forced});
    unsigned faults = 0;
    for (const auto& row : rows) {
        const auto expected = interp::execute(graph, row.args, 2);
        const auto invoke = [&](auto& table) {
            const auto call = table.execute(app, root, deps, row.args, 2);
            compare(call.result, expected);
            CHECK(call.counts.generated_roots == 1 && !call.counts.interpreted_roots);
            return call.counts;
        };
        const auto initial = invoke(compiled);
        for (const auto& changed : {invoke(stale), invoke(masked)}) {
            CHECK(initial.generated_helpers == changed.generated_helpers + 1);
            CHECK(initial.interpreted_helpers + 1 == changed.interpreted_helpers);
        }
        if (expected.status) ++faults;
    }
    CHECK(faults && faults < rows.size());
}

void check_manifest(const std::vector<vm::WideBridge>& graphs, const Images& deps,
                    const std::vector<Row>& rows, const std::string& mode) {
    if (mode == "float-none") return;
    const auto& warm = rows.at(5);
    const auto corrupt = [&](size_t root, const char* name, const auto& edit) {
        const auto& body = graphs[root];
        auto altered = package();
        const auto found = std::find_if(altered.group.helpers.begin(), altered.group.helpers.end(),
            [&](const auto& helper) { return helper.method.body.name == name; });
        CHECK(found != altered.group.helpers.end());
        edit(found->method);
        aot::MixedWidePlan plan(body, altered);
        CHECK(plan.root().entry);
        const auto& graph = body.program();
        unsigned stale = 0;
        size_t target = 0;
        for (size_t i = 1; i < graph.functions.size(); ++i) {
            const auto& fn = graph.functions[i];
            if (plan.helper_reason(i) == aot::Reason::Incompatible) {
                CHECK(fn.method->name == name);
                target = i;
                ++stale;
            } else {
                CHECK(plan.helper_reason(i) == (selected(fn, mode) ? aot::Reason::Compiled : aot::Reason::Missing));
            }
        }
        CHECK(stale == 1);
        compare(plan.execute(warm.args, 2), interp::execute(graph, warm.args, 2));
        float_fallback(body, deps, rows, plan, target);
    };
    const auto change = [](size_t slot, ElementType from, ElementType to) {
        return [=](aot::WideMethod& helper) {
            auto& tag = helper.signature.at(slot);
            CHECK(tag == static_cast<uint8_t>(from));
            tag = static_cast<uint8_t>(to);
        };
    };
    // Strict manifest tag separation across R4, R8, I4, U4, I8, U8, NativeInt, Boolean.
    corrupt(0, "SingleFlow", change(0, ElementType::R4, ElementType::I4));
    corrupt(0, "SingleFlow", change(1, ElementType::R4, ElementType::R8));
    corrupt(0, "SingleFlow", change(2, ElementType::R4, ElementType::U4));
    corrupt(0, "SingleFlow", change(3, ElementType::Boolean, ElementType::R4));
    corrupt(1, "DoubleCore", change(0, ElementType::R8, ElementType::I8));
    corrupt(1, "DoubleCore", change(0, ElementType::R8, ElementType::NativeInt));
    corrupt(1, "DoubleCore", change(1, ElementType::R8, ElementType::U8));
    corrupt(1, "DoubleCore", change(2, ElementType::R8, ElementType::R4));
    corrupt(4, "NativeNarrow", change(1, ElementType::R8, ElementType::I8));
    corrupt(4, "NativeNarrow", change(2, ElementType::R4, ElementType::I4));
}

void run(const Image& app, Images deps, const std::vector<Row>& rows, const std::string& mode) {
    CHECK(mode == "float-all" || mode == "float-mixed" || mode == "float-none");
    CHECK(deps[0]->mvid != deps[1]->mvid);
    auto loads = deps;
    loads.push_back(&app);
    vm::ManagedCalls calls(loads);
    auto reverse = deps;
    std::reverse(reverse.begin(), reverse.end());

    const std::array<const char*, 5> names{"Route", "Wide", "Local", "Guard", "Choose"};
    std::vector<vm::WideBridge> graphs;
    std::vector<aot::MixedWidePlan> plans;
    graphs.reserve(names.size());
    for (const auto* name : names) {
        graphs.push_back(calls.compile_float_graph(app, entry(app, name), reverse));
        const auto& graph = graphs.back().program();
        plans.emplace_back(graphs.back(), package());
        CHECK(plans.back().root().entry);
        for (size_t i = 1; i < graph.functions.size(); ++i) {
            const auto& fn = graph.functions[i];
            const auto reason = selected(fn, mode) ? aot::Reason::Compiled : aot::Reason::Missing;
            CHECK(plans.back().helper_reason(i) == reason);
        }
    }

    float_storage(graphs, deps, calls, app);
    check_manifest(graphs, deps, rows, mode);

    const auto& warm = rows.at(5);
    CHECK(warm.args[0] == 17 && warm.args[1] == 4);

    aot::MixedWideTable table(std::move(plans));
    unsigned roots = 0, fast = 0, slow = 0, budgets = 0, depths = 0, overflow = 0;
    std::array<unsigned, 5> faults{};
    unsigned generated_faults = 0;

    for (size_t i = 0; i < graphs.size(); ++i) {
        const auto& graph = graphs[i].program();
        const auto& method = *graph.functions.front().method;
        Reference ref{graph, mode};
        for (const auto& row : rows) {
            const auto replay = [&](const Row& input, uint64_t budget, uint32_t depth) {
                const auto expected = ref.run(input, budget, depth);
                const auto result = table.execute(app, method, deps, input.args, 2, budget, depth);
                compare(result.result, expected);
                CHECK(result.counts.generated_roots == 1 && !result.counts.interpreted_roots);
                CHECK(result.counts.generated_helpers == ref.generated &&
                      result.counts.interpreted_helpers == ref.interpreted);
                return expected;
            };
            const auto actual = replay(row, 1000, interp::depth_limit);
            if (i == 3 && row.args[1] == 0 && row.args[0] >= 0)
                CHECK(!actual.status && actual.value == -1 && !ref.generated && !ref.interpreted);
            ++roots;
            fast += ref.generated;
            slow += ref.interpreted;
            const auto& value = row.expected[i];
            const auto kind = value.substr(0, value.find('@'));
            if (kind == "OverflowException") {
                checked_fault(value, actual);
                if (actual.image == &app || selected(graph.functions[index_of(graph, *actual.method)], mode))
                    ++generated_faults;
                const auto owner = std::find(loads.begin(), loads.end(), actual.image);
                CHECK(owner != loads.end());
                ++faults[static_cast<size_t>(owner - loads.begin())];
                ++overflow;
                const auto retry = replay(warm, 1000, interp::depth_limit);
                CHECK(!retry.status && retry.value == std::stoi(warm.expected[i]));
            } else {
                CHECK(!actual.status && actual.value == std::stoi(value));
            }
            CHECK(actual.steps && actual.steps < 1000);
            for (uint64_t limit = 0; limit <= actual.steps; ++limit) {
                const auto stopped = replay(row, limit, interp::depth_limit);
                if (limit < actual.steps) CHECK(stopped.status == 7);
                ++budgets;
            }
            for (uint32_t depth = 1; depth <= 6; ++depth) {
                (void)replay(row, 1000, depth);
                ++depths;
            }
        }
    }

    const bool wasm32 = sizeof(void*) == 4;
    const std::array<unsigned, 5> expected{4, 6, wasm32 ? 11u : 27u, wasm32 ? 32u : 3u, 3};
    CHECK(roots == 315 && overflow == (wasm32 ? 56u : 43u) && faults == expected);
    const unsigned expected_gen = mode == "float-all" ? overflow :
                                  mode == "float-none" ? 3u : wasm32 ? 9u : 25u;
    CHECK(generated_faults == expected_gen);
    std::printf("Float graph %s (%u-bit): %u roots, %u/%u generated/interpreted helpers, %u overflow, "
                "Left/Right/Common/Tail/Root faults %u/%u/%u/%u/%u, %u/%u generated/interpreted faults, "
                "%u recovered, %u budgets, %u depths\n",
                mode.c_str(), static_cast<unsigned>(sizeof(void*) * 8), roots, fast, slow, overflow,
                faults[0], faults[1], faults[2], faults[3], faults[4],
                generated_faults, overflow - generated_faults, overflow, budgets, depths);
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 8);
    const auto app = load(argv[1]);
    const auto left = load(argv[2]);
    const auto right = load(argv[3]);
    const auto common = load(argv[4]);
    const auto tail = load(argv[5]);
    std::ifstream input(argv[6]);
    std::vector<Row> rows;
    Row row;
    while (input >> row.args[0] >> row.args[1] >> row.expected[0] >> row.expected[1] >>
           row.expected[2] >> row.expected[3] >> row.expected[4]) {
        rows.push_back(row);
    }
    CHECK(rows.size() == 63);
    run(app, {&left, &right, &common, &tail}, rows, argv[7]);
    return 0;
}
