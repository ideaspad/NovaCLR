#include "aot/bridge.h"
#include "metadata/type_spec.h"
#include "vm/managed_calls.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>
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
    std::fprintf(stderr, "static graph check failed at %d\n", line);
    std::exit(1);
}
#define CHECK(expr) check((expr), __LINE__)

Image load(const char* path) {
    std::ifstream input(path, std::ios::binary);
    const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>{input}, {}};
    return metadata::parse_image(bytes.data(), bytes.size());
}

struct Step {
    uint32_t index = 0;
    uint32_t root = 0;
    int32_t args[2]{};
    std::string expected;
};

const Method& entry(const Image& app, const char* name) {
    const Method* target = nullptr;
    CHECK(!metadata::resolve_method(app, "Root", name, "i32(i32,i32)", target));
    return *target;
}

void compare(const interp::Result& a, const interp::Result& b) {
    CHECK(a.status == b.status && a.steps == b.steps && a.value == b.value);
    CHECK(a.image == b.image && a.method == b.method && a.il_offset == b.il_offset);
    CHECK(a.initializer == b.initializer && a.cached == b.cached);
    if (a.status) CHECK(!a.value && a.reason && b.reason && std::string(a.reason) == b.reason);
}

const auto& package() {
    return aot::generated_static_graph();
}

size_t index_of(const ir::Program& graph, const Method& method) {
    for (size_t i = 0; i < graph.functions.size(); ++i)
        if (graph.functions[i].method == &method) return i;
    CHECK(false);
    return 0;
}

std::string full_method_name(const ir::Function& fn) {
    if (fn.method->type == "<Module>" && fn.method->name == ".cctor") return "<Module>..cctor";
    return fn.method->type + "." + fn.method->name;
}

bool selected(const ir::Function& fn, const Image& app, const std::string& mode) {
    if (fn.image == &app) return false;
    if (mode == "static-none") return false;
    if (mode == "static-all") return true;
    CHECK(mode == "static-mixed");
    const auto& owner = fn.image->assembly_name;
    const auto full = full_method_name(fn);
    if (owner == "Left") {
        return full == "Left.Side..cctor" || full == "Left.Side.Step" || full == "Left.Side.FloatStep" ||
               full == "Left.Side.ReadLazy" || full == "Left.Side.TriggerBroken" ||
               full == "Left.Side.ReadOrder" || full == "Left.OuterBroken.Read" ||
               full == "Left.RecA..cctor" || full == "Left.RecB.Read";
    }
    if (owner == "Right") {
        return full == "Right.Side.WideStep" || full == "Right.Side.NativeStep" ||
               full == "Right.Side.TriggerOuterBroken" || full == "Right.Side.ReadBrokenSummary" ||
               full == "Right.OuterBroken..cctor" || full == "Right.RecA.Read" ||
               full == "Right.RecB..cctor";
    }
    if (owner == "Common") {
        return full == "<Module>..cctor" || full == "CommonState.AddShared" ||
               full == "CommonState.MixWide" || full == "CommonState.MixNative" ||
               full == "CommonBroken..cctor" || full == "CommonLazyBroken.Choose";
    }
    CHECK(owner == "Tail");
    return full == "TailBootstrap.Start" || full == "TailState..cctor" || full == "TailState.Bump" ||
           full == "TailState.ScaleFloat" || full == "TailState.Divide" || full == "TailLazy..cctor";
}

struct Reference {
    const Image& app;
    const std::string& mode;
    interp::StaticStore store{};
    const ir::Program* active_graph = nullptr;
    unsigned generated = 0, interpreted = 0;
    std::map<std::pair<const Image*, uint32_t>, unsigned> cctor_enters{};

    interp::Result run(const vm::WideBridge& bridge, const int32_t* args,
                       uint64_t budget, uint32_t depth) {
        active_graph = &bridge.program();
        generated = interpreted = 0;
        interp::Options options;
        options.budget = budget;
        options.max_depth = depth;
        options.user = this;
        options.on_enter = [](void* user, const Method& method, uint32_t level) noexcept {
            auto& self = *static_cast<Reference*>(user);
            const auto& fn = self.active_graph->functions[index_of(*self.active_graph, method)];
            if (fn.initializer_body) {
                ++self.cctor_enters[{fn.image, method.token}];
            }
            if (level == 1) return;
            if (selected(fn, self.app, self.mode)) ++self.generated;
            else ++self.interpreted;
        };
        return interp::execute(bridge.program(), *bridge.static_layout(), store, args, 2, options);
    }
};

void check_expected_step(const Step& step, const interp::Result& actual,
                         const Image& common, const Image& tail, bool is_cached_step) {
    if (step.expected.rfind("TypeInit@", 0) == 0) {
        const auto second = step.expected.find('@', 9);
        CHECK(second != std::string::npos);
        const auto init_type = step.expected.substr(9, second - 9);
        const auto inner_kind = step.expected.substr(second + 1);
        CHECK(actual.status == 6 && !actual.value && actual.initializer && actual.method && actual.image);
        CHECK(actual.initializer->type == init_type && actual.initializer->name == ".cctor");
        CHECK(actual.reason && std::string(actual.reason) == "System." + inner_kind);
        CHECK(actual.cached == is_cached_step);
        if (inner_kind == "OverflowException") {
            CHECK(actual.image == &common && actual.method->name == "Trigger");
        } else {
            CHECK(inner_kind == "DivideByZeroException");
            CHECK(actual.image == &tail && actual.method->name == "Divide");
        }
    } else if (step.expected == "OverflowException") {
        CHECK(actual.status == 6 && !actual.value && !actual.initializer && !actual.cached);
        CHECK(actual.image == &tail && actual.method && actual.method->name == "NativeMix");
        CHECK(actual.reason && std::string(actual.reason) == "System.OverflowException");
    } else {
        CHECK(!actual.status && !actual.initializer && !actual.cached);
        CHECK(actual.value == std::stoi(step.expected));
    }
}

void check_negative_and_readonly(const std::vector<vm::WideBridge>& graphs, const Images& deps,
                                 vm::ManagedCalls& calls, const Image& app) {
    // Legacy scopes must reject StaticGraph roots.
    for (const auto* name : {"Order", "Share", "Lazy", "Fail", "Cross"}) {
        for (int scope = 0; scope < 3; ++scope) {
            bool threw = false;
            try {
                if (scope == 0) (void)calls.compile_float_graph(app, entry(app, name), deps);
                else if (scope == 1) (void)calls.compile_integer_graph(app, entry(app, name), deps);
                else (void)calls.compile_wide_chain(app, entry(app, name), deps);
            } catch (const ir::Error& error) {
                threw = error.status == 5;
            }
            CHECK(threw);
        }
    }

    // Calling 3-arg MixedWidePlan::execute without StaticStore must cleanly return status 5.
    {
        aot::MixedWidePlan plan(graphs[0], package());
        const int32_t args[2]{0, 0};
        const auto missing = plan.execute(args, 2);
        CHECK(missing.status == 5 && !missing.value);
    }

    // Patch Left.Side.Step's stsfld Left.Side.Hits to stsfld Left.Side.Offset (initonly) -> must reject status 5.
    {
        Image tampered_left = *deps[0];
        metadata::PeView pe(tampered_left.bytes);
        metadata::Tables tables(pe);
        uint32_t hits_tok = 0, offset_tok = 0;
        for (uint32_t rid = 1; rid <= tables.count(4); ++rid) {
            const auto fname = tables.string(tables.get(4, rid, 1));
            if (fname == "Hits") hits_tok = 0x04000000u | rid;
            if (fname == "Offset") offset_tok = 0x04000000u | rid;
        }
        CHECK(hits_tok && offset_tok);
        const Method* step_method = nullptr;
        CHECK(!metadata::resolve_method(tampered_left, "Left.Side", "Step", "i32(i32,i32)", step_method));
        uint32_t patched = 0;
        for (uint32_t off = 0; off + 5 <= step_method->il_size; ++off) {
            if (tampered_left.bytes[step_method->il_offset + off] != 0x80) continue;
            uint32_t tok = 0;
            for (uint32_t b = 0; b < 4; ++b)
                tok |= static_cast<uint32_t>(tampered_left.bytes[step_method->il_offset + off + 1 + b]) << (8 * b);
            if (tok == hits_tok) {
                for (uint32_t b = 0; b < 4; ++b)
                    tampered_left.bytes[step_method->il_offset + off + 1 + b] =
                        static_cast<uint8_t>((offset_tok >> (8 * b)) & 0xffu);
                ++patched;
                break;
            }
        }
        CHECK(patched == 1);
        Images tampered_deps{&tampered_left, deps[1], deps[2], deps[3]};
        auto tampered_loads = tampered_deps;
        tampered_loads.push_back(&app);
        vm::ManagedCalls tampered_calls(tampered_loads);
        bool rejected = false;
        try {
            (void)tampered_calls.compile_static_graph(app, entry(app, "Share"), tampered_deps);
        } catch (const ir::Error& error) {
            rejected = error.status == 5;
        }
        CHECK(rejected);
    }

    // Wrong package version must be marked Incompatible and fall back cleanly.
    {
        auto stale_ver = package();
        stale_ver.group.version = aot::float_graph_version;
        aot::MixedWidePlan bad(graphs[0], stale_ver);
        CHECK(!bad.root().entry && bad.root().reason == aot::Reason::Incompatible);
    }
}

void run_sequence_parity(const Image& app, const Images& deps, const std::vector<vm::WideBridge>& graphs,
                         const std::vector<Step>& steps, const aot::StaticGraphPackage& pkg,
                         bool expect_all_interpreted, const std::vector<const Method*>& forced_interpret = {}) {
    std::vector<aot::MixedWidePlan> plans;
    plans.reserve(graphs.size());
    for (const auto& bridge : graphs) {
        plans.emplace_back(bridge, pkg, false, forced_interpret);
        if (expect_all_interpreted) {
            CHECK(!plans.back().root().entry && plans.back().root().reason == aot::Reason::Incompatible);
        }
    }
    aot::MixedWideTable table(std::move(plans));
    interp::StaticStore ref_store;
    for (const auto& step : steps) {
        const auto& bridge = graphs[step.root];
        const auto& method = *bridge.program().functions.front().method;
        const auto expected = interp::execute(bridge.program(), *bridge.static_layout(), ref_store,
                                              step.args, 2);
        const auto actual = table.execute(app, method, deps, step.args, 2);
        compare(actual.result, expected);
        if (expect_all_interpreted) {
            CHECK(!actual.counts.generated_roots && actual.counts.interpreted_roots == 1);
            CHECK(!actual.counts.generated_helpers);
        } else {
            CHECK(actual.counts.generated_roots == 1 && !actual.counts.interpreted_roots);
        }
    }
}

void check_manifest_tampers(const Image& app, const Images& deps, const std::vector<vm::WideBridge>& graphs,
                            const std::vector<Step>& steps, const std::string& mode) {
    // 1. Whole-graph static manifest tampers -> root marked Incompatible, full 27-step fallback parity.
    {
        auto bad_ver = package();
        bad_ver.group.version = aot::float_graph_version;
        run_sequence_parity(app, deps, graphs, steps, bad_ver, true);
    }
    {
        // Tamper StaticFieldEdge::element_type on every root.
        auto bad_field = package();
        for (auto& row : bad_field.fields) {
            CHECK(!row.empty());
            row.front().element_type = row.front().element_type == static_cast<uint8_t>(ElementType::I4)
                ? static_cast<uint8_t>(ElementType::U4)
                : static_cast<uint8_t>(ElementType::I4);
        }
        run_sequence_parity(app, deps, graphs, steps, bad_field, true);
    }
    {
        // Tamper StaticFieldEdge::init_only on every root.
        auto bad_ro = package();
        for (auto& row : bad_ro.fields) {
            CHECK(!row.empty());
            row.front().init_only = !row.front().init_only;
        }
        run_sequence_parity(app, deps, graphs, steps, bad_ro, true);
    }
    {
        // Tamper StaticInitEdge::before_field_init on every root.
        auto bad_bfi = package();
        for (auto& row : bad_bfi.inits) {
            CHECK(!row.empty());
            row.front().before_field_init = !row.front().before_field_init;
        }
        run_sequence_parity(app, deps, graphs, steps, bad_bfi, true);
    }
    {
        // Tamper StaticTypeEdge::word_count on every root.
        auto bad_words = package();
        for (auto& row : bad_words.types) {
            CHECK(!row.empty());
            ++row.front().word_count;
        }
        run_sequence_parity(app, deps, graphs, steps, bad_words, true);
    }

    if (mode == "static-none") return;

    // 2. Per-helper manifest tampers (ordinary static helper, wide/float helper, and .cctor helper!).
    const auto check_helper_tamper = [&](const std::string& owner_name, const std::string& full_name,
                                         const auto& edit) {
        auto altered = package();
        const Method* target_method = nullptr;
        size_t matched_helpers = 0;
        for (auto& h : altered.group.helpers) {
            const auto& body = h.method.body;
            const auto full = (body.type == "<Module>" && body.name == ".cctor")
                ? std::string("<Module>..cctor") : (body.type + "." + body.name);
            if (full != full_name) continue;
            // Match exact owner by comparing image digest.
            const auto owner_it = std::find_if(deps.begin(), deps.end(), [&](const Image* img) {
                return img->assembly_name == owner_name;
            });
            CHECK(owner_it != deps.end());
            const auto& target_img = **owner_it;
            bool token_belongs = false;
            for (const auto& m : target_img.methods) {
                if (m.token == body.token &&
                    ((m.type == "<Module>" && m.name == ".cctor" && full == "<Module>..cctor") ||
                     (m.type + "." + m.name == full))) {
                    token_belongs = true;
                    target_method = &m;
                    break;
                }
            }
            if (!token_belongs) continue;
            // Distinguish Left vs Right via digest match in h.code->image.
            if (owner_name == "Left" && h.dependency != 1) continue;
            if (owner_name == "Right" && h.dependency != 2) continue;
            if (owner_name == "Common" && h.dependency != 0) continue;
            if (owner_name == "Tail" && h.dependency != 3) continue;
            edit(h.method);
            ++matched_helpers;
        }
        CHECK(matched_helpers == 1 && target_method != nullptr);

        // Build normal, stale (Incompatible), and masked (InterpreterRequested) tables and verify
        // exact 27-step stateful parity AND exact helper fallback counts!
        std::vector<aot::MixedWidePlan> normal_plans, stale_plans, masked_plans;
        unsigned stale_slots = 0;
        for (const auto& bridge : graphs) {
            normal_plans.emplace_back(bridge, package());
            stale_plans.emplace_back(bridge, altered);
            masked_plans.emplace_back(bridge, package(), false, std::vector<const Method*>{target_method});
            CHECK(stale_plans.back().root().entry);
            const auto& graph = bridge.program();
            for (size_t i = 1; i < graph.functions.size(); ++i) {
                const auto& fn = graph.functions[i];
                if (fn.method == target_method) {
                    CHECK(normal_plans.back().helper_reason(i) == aot::Reason::Compiled);
                    CHECK(stale_plans.back().helper_reason(i) == aot::Reason::Incompatible);
                    CHECK(masked_plans.back().helper_reason(i) == aot::Reason::InterpreterRequested);
                    ++stale_slots;
                } else {
                    const auto expected_reason = selected(fn, app, mode) ? aot::Reason::Compiled : aot::Reason::Missing;
                    CHECK(stale_plans.back().helper_reason(i) == expected_reason);
                }
            }
        }
        CHECK(stale_slots >= 1);

        aot::MixedWideTable normal_table(std::move(normal_plans));
        aot::MixedWideTable stale_table(std::move(stale_plans));
        aot::MixedWideTable masked_table(std::move(masked_plans));
        uint64_t total_delta = 0;
        for (const auto& step : steps) {
            const auto& bridge = graphs[step.root];
            const auto& method = *bridge.program().functions.front().method;
            const auto r_norm = normal_table.execute(app, method, deps, step.args, 2);
            const auto r_stale = stale_table.execute(app, method, deps, step.args, 2);
            const auto r_mask = masked_table.execute(app, method, deps, step.args, 2);
            compare(r_stale.result, r_norm.result);
            compare(r_mask.result, r_norm.result);
            CHECK(r_stale.counts.generated_roots == 1 && r_mask.counts.generated_roots == 1);
            CHECK(r_stale.counts.generated_helpers == r_mask.counts.generated_helpers);
            CHECK(r_stale.counts.interpreted_helpers == r_mask.counts.interpreted_helpers);
            CHECK(r_norm.counts.generated_helpers >= r_stale.counts.generated_helpers);
            const auto delta = r_norm.counts.generated_helpers - r_stale.counts.generated_helpers;
            CHECK(r_stale.counts.interpreted_helpers == r_norm.counts.interpreted_helpers + delta);
            total_delta += delta;
        }
        CHECK(total_delta >= 1);
    };

    // Tamper TailState.Bump stsfld operand token -> Incompatible fallback.
    check_helper_tamper("Tail", "TailState.Bump", [](aot::WideMethod& m) {
        bool edited = false;
        for (auto& ins : m.body.code) {
            if (ins.op == ir::Op::StoreStatic) {
                ++ins.target;
                edited = true;
                break;
            }
        }
        CHECK(edited);
    });
    // Tamper TailState..cctor Void signature tag -> I4 -> Incompatible fallback of a .cctor helper!
    check_helper_tamper("Tail", "TailState..cctor", [](aot::WideMethod& m) {
        CHECK(m.signature.size() == 1 && m.signature[0] == static_cast<uint8_t>(ElementType::Void));
        m.signature[0] = static_cast<uint8_t>(ElementType::I4);
    });
    // Tamper Common.<Module>..cctor Void signature tag -> I4 -> Incompatible fallback of <Module>..cctor!
    check_helper_tamper("Common", "<Module>..cctor", [](aot::WideMethod& m) {
        CHECK(m.signature.size() == 1 && m.signature[0] == static_cast<uint8_t>(ElementType::Void));
        m.signature[0] = static_cast<uint8_t>(ElementType::I4);
    });
    // Tamper CommonState.MixWide I8 return tag -> U8.
    check_helper_tamper("Common", "CommonState.MixWide", [](aot::WideMethod& m) {
        CHECK(m.signature.at(0) == static_cast<uint8_t>(ElementType::I8));
        m.signature[0] = static_cast<uint8_t>(ElementType::U8);
    });
    // Tamper TailState.ScaleFloat R8 return tag -> I8.
    check_helper_tamper("Tail", "TailState.ScaleFloat", [](aot::WideMethod& m) {
        CHECK(m.signature.at(0) == static_cast<uint8_t>(ElementType::R8));
        m.signature[0] = static_cast<uint8_t>(ElementType::I8);
    });
    // Tamper CommonBroken..cctor Void tag -> I4 -> verify failure caching still works via interpreter!
    check_helper_tamper("Common", "CommonBroken..cctor", [](aot::WideMethod& m) {
        CHECK(m.signature.size() == 1 && m.signature[0] == static_cast<uint8_t>(ElementType::Void));
        m.signature[0] = static_cast<uint8_t>(ElementType::I4);
    });
}

void check_budget_and_depth(const Image& app, const Images& deps,
                            const std::vector<vm::WideBridge>& graphs, const std::string& mode,
                            unsigned& budget_checks, unsigned& depth_checks) {
    const auto make_table = [&]() {
        std::vector<aot::MixedWidePlan> plans;
        plans.reserve(graphs.size());
        for (const auto& bridge : graphs) plans.emplace_back(bridge, package());
        return aot::MixedWideTable(std::move(plans));
    };

    // 1. Cold Order(0, 0) budget rollback scan across EVERY step 0..cold_steps (plus immediate full-budget retry!).
    const int32_t cold_args[2]{0, 0};
    const auto& order_bridge = graphs[0];
    const auto& order_method = *order_bridge.program().functions.front().method;
    uint64_t cold_steps = 0;
    {
        Reference probe{app, mode, {}};
        const auto full = probe.run(order_bridge, cold_args, 10000, interp::depth_limit);
        CHECK(!full.status && full.steps > 50 && full.steps < 10000);
        cold_steps = full.steps;
    }
    for (uint64_t limit = 0; limit <= cold_steps; ++limit) {
        auto table = make_table();
        Reference ref{app, mode, {}};
        const auto expected = ref.run(order_bridge, cold_args, limit, interp::depth_limit);
        const auto actual = table.execute(app, order_method, deps, cold_args, 2, limit, interp::depth_limit);
        compare(actual.result, expected);
        if (limit < cold_steps) CHECK(actual.result.status == 7 && actual.result.steps == limit);
        else CHECK(!actual.result.status);
        CHECK(actual.counts.generated_roots == 1 && !actual.counts.interpreted_roots);
        CHECK(actual.counts.generated_helpers == ref.generated &&
              actual.counts.interpreted_helpers == ref.interpreted);
        // Immediate retry on the SAME table/store must match (proving clean .cctor rollback on status 7!).
        const auto retry_exp = ref.run(order_bridge, cold_args, 10000, interp::depth_limit);
        const auto retry_act = table.execute(app, order_method, deps, cold_args, 2, 10000, interp::depth_limit);
        compare(retry_act.result, retry_exp);
        CHECK(!retry_act.result.status);
        ++budget_checks;
    }

    // 2. Cold Order(0, 0) depth limits 1..7 on fresh contexts.
    for (uint32_t depth = 1; depth <= 7; ++depth) {
        auto table = make_table();
        Reference ref{app, mode, {}};
        const auto expected = ref.run(order_bridge, cold_args, 10000, depth);
        const auto actual = table.execute(app, order_method, deps, cold_args, 2, 10000, depth);
        compare(actual.result, expected);
        CHECK(actual.counts.generated_roots == 1 && !actual.counts.interpreted_roots);
        CHECK(actual.counts.generated_helpers == ref.generated &&
              actual.counts.interpreted_helpers == ref.interpreted);
        ++depth_checks;
    }

    // 3. Cold Fail(1, 0) budget rollback scan before/after CommonBroken..cctor throws.
    const int32_t fail_args[2]{1, 0};
    const auto& fail_bridge = graphs[3];
    const auto& fail_method = *fail_bridge.program().functions.front().method;
    uint64_t fail_steps = 0;
    {
        Reference probe{app, mode, {}};
        const auto full = probe.run(fail_bridge, fail_args, 10000, interp::depth_limit);
        CHECK(full.status == 6 && !full.cached && full.steps > 10);
        fail_steps = full.steps;
    }
    for (uint64_t limit = 0; limit <= fail_steps; ++limit) {
        auto table = make_table();
        Reference ref{app, mode, {}};
        const auto expected = ref.run(fail_bridge, fail_args, limit, interp::depth_limit);
        const auto actual = table.execute(app, fail_method, deps, fail_args, 2, limit, interp::depth_limit);
        compare(actual.result, expected);
        if (limit < fail_steps) CHECK(actual.result.status == 7);
        else CHECK(actual.result.status == 6 && !actual.result.cached);
        // Retry with full budget: if limit < fail_steps, CommonBroken rolled back to Cold -> cached==false;
        // if limit == fail_steps, CommonBroken is now Failed -> cached==true!
        const auto retry_exp = ref.run(fail_bridge, fail_args, 10000, interp::depth_limit);
        const auto retry_act = table.execute(app, fail_method, deps, fail_args, 2, 10000, interp::depth_limit);
        compare(retry_act.result, retry_exp);
        CHECK(retry_act.result.status == 6 && retry_act.result.cached == (limit == fail_steps));
        ++budget_checks;
    }
}

void run(const Image& app, Images deps, const std::vector<Step>& steps, const std::string& mode) {
    CHECK(mode == "static-all" || mode == "static-mixed" || mode == "static-none");
    CHECK(deps[0]->mvid != deps[1]->mvid);
    auto loads = deps;
    loads.push_back(&app);
    vm::ManagedCalls calls(loads);
    auto reverse = deps;
    std::reverse(reverse.begin(), reverse.end());

    const std::array<const char*, 5> names{"Order", "Share", "Lazy", "Fail", "Cross"};
    std::vector<vm::WideBridge> graphs;
    std::vector<aot::MixedWidePlan> plans;
    graphs.reserve(names.size());
    for (const auto* name : names) {
        graphs.push_back(calls.compile_static_graph(app, entry(app, name), reverse));
        const auto& graph = graphs.back().program();
        CHECK(graphs.back().static_layout() != nullptr);
        plans.emplace_back(graphs.back(), package());
        CHECK(plans.back().root().entry);
        for (size_t i = 1; i < graph.functions.size(); ++i) {
            const auto& fn = graph.functions[i];
            const auto reason = selected(fn, app, mode) ? aot::Reason::Compiled : aot::Reason::Missing;
            CHECK(plans.back().helper_reason(i) == reason);
        }
    }

    check_negative_and_readonly(graphs, deps, calls, app);

    // Execute full 27-step stateful scenario on primary MixedWideTable vs Reference interpreter.
    aot::MixedWideTable table(std::move(plans));
    Reference ref{app, mode, {}};
    unsigned gen_helpers = 0, interp_helpers = 0, type_init_faults = 0, cached_faults = 0, ovf_faults = 0;

    for (const auto& step : steps) {
        const auto& bridge = graphs[step.root];
        const auto& method = *bridge.program().functions.front().method;
        const auto expected = ref.run(bridge, step.args, 10000, interp::depth_limit);
        const auto actual = table.execute(app, method, deps, step.args, 2, 10000, interp::depth_limit);
        compare(actual.result, expected);
        CHECK(actual.counts.generated_roots == 1 && !actual.counts.interpreted_roots);
        CHECK(actual.counts.generated_helpers == ref.generated &&
              actual.counts.interpreted_helpers == ref.interpreted);
        const bool is_cached = step.index == 10 || step.index == 14 || step.index == 16 ||
                               step.index == 17 || step.index == 18 || step.index == 19;
        check_expected_step(step, actual.result, *deps[2], *deps[3], is_cached);
        gen_helpers += ref.generated;
        interp_helpers += ref.interpreted;
        if (actual.result.status == 6) {
            if (actual.result.initializer) {
                ++type_init_faults;
                if (actual.result.cached) ++cached_faults;
            } else {
                ++ovf_faults;
            }
        }
        // Verify BeforeFieldInit deferral: TailLazy..cctor must NOT have run before step 7,
        // and CommonLazyBroken..cctor must NOT have run before step 9!
        if (step.index < 7) {
            for (const auto& [key, count] : ref.cctor_enters) {
                const auto& m = key.first->methods.at((key.second & 0xffffffu) - 1);
                CHECK(m.type != "TailLazy");
            }
        }
        if (step.index < 9) {
            for (const auto& [key, count] : ref.cctor_enters) {
                const auto& m = key.first->methods.at((key.second & 0xffffffu) - 1);
                CHECK(m.type != "CommonLazyBroken");
            }
        }
    }

    // Verify EVERY reachable .cctor and <Module>..cctor ran EXACTLY ONCE across all 27 steps!
    CHECK(ref.cctor_enters.size() == 16);
    for (const auto& [key, count] : ref.cctor_enters) {
        CHECK(count == 1);
    }

    // Context isolation: a second MixedWideTable starts Cold (first Fail(1, 0) is NOT cached!).
    {
        std::vector<aot::MixedWidePlan> fresh_plans;
        for (const auto& bridge : graphs) fresh_plans.emplace_back(bridge, package());
        aot::MixedWideTable fresh_table(std::move(fresh_plans));
        const int32_t fail_args[2]{1, 0};
        const auto& fail_method = *graphs[3].program().functions.front().method;
        const auto first = fresh_table.execute(app, fail_method, deps, fail_args, 2);
        CHECK(first.result.status == 6 && !first.result.cached && first.result.initializer &&
              first.result.initializer->type == "CommonBroken");
        const auto second = fresh_table.execute(app, fail_method, deps, fail_args, 2);
        CHECK(second.result.status == 6 && second.result.cached &&
              second.result.initializer == first.result.initializer);
        // reset_static() also restores Cold state cleanly.
        fresh_table.reset_static();
        const auto after_reset = fresh_table.execute(app, fail_method, deps, fail_args, 2);
        CHECK(after_reset.result.status == 6 && !after_reset.result.cached);
    }

    check_manifest_tampers(app, deps, graphs, steps, mode);

    unsigned budget_checks = 0, depth_checks = 0;
    check_budget_and_depth(app, deps, graphs, mode, budget_checks, depth_checks);

    const bool wasm32 = sizeof(void*) == 4;
    CHECK(steps.size() == 27 && type_init_faults == 8 && cached_faults == 6);
    CHECK(ovf_faults == (wasm32 ? 2u : 0u));
    std::printf("Static graph %s (%u-bit): %zu steps, %u/%u generated/interpreted helpers, "
                "16 cctors x1, %u TypeInit (%u cached), %u native ovf, %u budgets, %u depths\n",
                mode.c_str(), static_cast<unsigned>(sizeof(void*) * 8), steps.size(),
                gen_helpers, interp_helpers, type_init_faults, cached_faults, ovf_faults,
                budget_checks, depth_checks);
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
    std::vector<Step> steps;
    Step step;
    while (input >> step.index >> step.root >> step.args[0] >> step.args[1] >> step.expected) {
        steps.push_back(step);
    }
    CHECK(steps.size() == 27);
    run(app, {&left, &right, &common, &tail}, steps, argv[7]);
    return 0;
}
