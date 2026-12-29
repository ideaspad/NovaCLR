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
    std::fprintf(stderr, "byref graph check failed at %d\n", line);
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
    return aot::generated_byref_graph();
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
    if (mode == "byref-none") return false;
    if (mode == "byref-all") return true;
    CHECK(mode == "byref-mixed");
    const auto& owner = fn.image->assembly_name;
    const auto full = full_method_name(fn);
    if (owner == "Left") {
        return full == "Left.SideState..cctor" || full == "Left.Side.AliasPass" ||
               full == "Left.Side.WideFloatPass" || full == "Left.Side.NativePass";
    }
    if (owner == "Right") {
        return full == "Right.Side.DivRemPass" || full == "Right.Side.NarrowPass";
    }
    if (owner == "Common") {
        return full == "CommonOps.ForwardAlias" || full == "CommonOps.ForwardDivRem" ||
               full == "CommonOps.ForwardNarrow";
    }
    CHECK(owner == "Tail");
    return full == "TailState..cctor" || full == "TailOps.SwapInt" || full == "TailOps.TryDivRem" ||
           full == "TailOps.AccumWide" || full == "TailOps.FloatRefStep" || full == "TailOps.ReadOnlyIn";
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
        return interp::execute(bridge.program(), *bridge.static_layout(), *bridge.byref_layout(),
                               store, args, 2, options);
    }
};

void check_expected_step(const Step& step, const interp::Result& actual, const Image& tail) {
    if (step.expected == "OverflowException") {
        CHECK(actual.status == 6 && !actual.value && !actual.initializer && !actual.cached);
        CHECK(actual.image == &tail && actual.method);
        CHECK(actual.reason && std::string(actual.reason) == "System.OverflowException");
        if (step.root == 0) CHECK(actual.method->name == "AliasAdd");
        else CHECK(actual.method->name == "NativeAccum");
    } else {
        CHECK(!actual.status && !actual.initializer && !actual.cached);
        CHECK(actual.value == std::stoi(step.expected));
    }
}

void check_negative_and_security(const std::vector<vm::WideBridge>& graphs, const Images& deps,
                                 vm::ManagedCalls& calls, const Image& app) {
    // 1. Legacy scopes must reject all 5 ByRefGraph roots.
    for (const auto* name : {"Alias", "OutDiv", "WideRef", "NarrowRef", "NativeRef"}) {
        for (int scope = 0; scope < 4; ++scope) {
            bool threw = false;
            try {
                if (scope == 0) (void)calls.compile_static_graph(app, entry(app, name), deps);
                else if (scope == 1) (void)calls.compile_float_graph(app, entry(app, name), deps);
                else if (scope == 2) (void)calls.compile_integer_graph(app, entry(app, name), deps);
                else (void)calls.compile_wide_chain(app, entry(app, name), deps);
            } catch (const ir::Error& error) {
                threw = error.status == 5;
            }
            CHECK(threw);
        }
    }

    // 2. Disallowed roots (escaping ref return, raw unmanaged pointer, ref object) must fail status 5.
    for (const auto* bad : {"BadEscapeRoot", "BadPointerRoot", "BadObjRefRoot"}) {
        bool threw = false;
        try {
            (void)calls.compile_byref_graph(app, entry(app, bad), deps);
        } catch (const ir::Error& error) {
            threw = error.status == 5;
        }
        CHECK(threw);
    }

    // 3. 3-arg MixedWidePlan::execute without StaticStore must cleanly return status 5.
    {
        aot::MixedWidePlan plan(graphs[0], package());
        const int32_t args[2]{1, 2};
        const auto missing = plan.execute(args, 2);
        CHECK(missing.status == 5 && !missing.value);
    }

    // 4. Passing a ByRefGraph WideBridge to a StaticGraphPackage must mark Incompatible.
    {
        aot::MixedWidePlan wrong_pkg(graphs[0], package().statics);
        CHECK(!wrong_pkg.root().entry && wrong_pkg.root().reason == aot::Reason::Incompatible);
    }

    // 5. Patch CommonOps.ForwardAlias: ldsflda TailState.Counter -> ldsflda TailState.FixedBase (initonly)
    //    passed to writable ref int parameter of TailOps.AliasAdd -> must reject status 5!
    {
        Image tampered_common = *deps[2];
        metadata::PeView pe(tampered_common.bytes);
        metadata::Tables tables(pe);
        uint32_t counter_mr = 0, fixed_mr = 0;
        for (uint32_t rid = 1; rid <= tables.count(10); ++rid) {
            const auto name = tables.string(tables.get(10, rid, 1));
            if (name == "Counter") counter_mr = 0x0a000000u | rid;
            if (name == "FixedBase") fixed_mr = 0x0a000000u | rid;
        }
        CHECK(counter_mr && fixed_mr);
        const Method* fwd = nullptr;
        for (const auto& m : tampered_common.methods)
            if (m.name == "ForwardAlias") fwd = &m;
        CHECK(fwd != nullptr);
        uint32_t patched = 0;
        for (uint32_t off = 0; off + 5 <= fwd->il_size; ++off) {
            if (tampered_common.bytes[fwd->il_offset + off] != 0x7f) continue;
            uint32_t tok = 0;
            for (uint32_t b = 0; b < 4; ++b)
                tok |= static_cast<uint32_t>(tampered_common.bytes[fwd->il_offset + off + 1 + b]) << (8 * b);
            if (tok == counter_mr) {
                for (uint32_t b = 0; b < 4; ++b)
                    tampered_common.bytes[fwd->il_offset + off + 1 + b] =
                        static_cast<uint8_t>((fixed_mr >> (8 * b)) & 0xffu);
                ++patched;
                break;
            }
        }
        CHECK(patched == 1);
        Images tampered_deps{deps[0], deps[1], &tampered_common, deps[3]};
        auto tampered_loads = tampered_deps;
        tampered_loads.push_back(&app);
        vm::ManagedCalls tampered_calls(tampered_loads);
        bool rejected = false;
        try {
            (void)tampered_calls.compile_byref_graph(app, entry(app, "Alias"), tampered_deps);
        } catch (const ir::Error& error) {
            rejected = error.status == 5;
        }
        CHECK(rejected);
    }

    // 6. Patch TailOps.ReadOnlyIn(in int ro) IL to write through `in int` via stind.i4 -> must reject status 5!
    {
        Image tampered_tail = *deps[3];
        const Method* ro_method = nullptr;
        for (const auto& m : tampered_tail.methods)
            if (m.name == "ReadOnlyIn") ro_method = &m;
        CHECK(ro_method != nullptr && ro_method->il_size >= 6);
        // Replace body with: ldarg.0 (02), ldc.i4.7 (1d), stind.i4 (54), ldc.i4.0 (16), ret (2a), nop...
        auto* il = tampered_tail.bytes.data() + ro_method->il_offset;
        il[0] = 0x02;
        il[1] = 0x1d;
        il[2] = 0x54;
        il[3] = 0x16;
        il[4] = 0x2a;
        for (size_t i = 5; i < ro_method->il_size; ++i) il[i] = 0x00;
        Images tampered_deps{deps[0], deps[1], deps[2], &tampered_tail};
        auto tampered_loads = tampered_deps;
        tampered_loads.push_back(&app);
        vm::ManagedCalls tampered_calls(tampered_loads);
        bool rejected = false;
        try {
            (void)tampered_calls.compile_byref_graph(app, entry(app, "Alias"), tampered_deps);
        } catch (const ir::Error& error) {
            rejected = error.status == 5;
        }
        CHECK(rejected);
    }

    // 7. Runtime null-byref dereference (handle == 0 on zero-initialized int32& local 0 of ForwardDivRem):
    //    test BOTH ldind.i4 and stind.i4 -> must throw status 6 "System.NullReferenceException"!
    for (int test_store = 0; test_store < 2; ++test_store) {
        Image patched_common = *deps[2];
        const Method* fwd = nullptr;
        for (const auto& m : patched_common.methods)
            if (m.name == "ForwardDivRem") fwd = &m;
        CHECK(fwd != nullptr && fwd->il_size >= 28);
        // Patch ForwardDivRem right after TryDivRem returns true (at IL offset 0x11):
        // ldind test:  ldloc.0 (06), ldind.i4 (4a), ret (2a)
        // stind test:  ldloc.0 (06), ldc.i4.1 (17), stind.i4 (54), ldc.i4.0 (16), ret (2a)
        // Verify original offset 0x11 is indeed ldarg.2 (0x04) and local 0 is int32& (0x10 0x08).
        auto* il = patched_common.bytes.data() + fwd->il_offset;
        CHECK(il[0x11] == 0x04);
        if (!test_store) {
            il[0x11] = 0x06;  // ldloc.0 (unassigned -> init_locals zero -> null byref handle 0)
            il[0x12] = 0x4a;  // ldind.i4 -> NullReferenceException!
            il[0x13] = 0x2a;  // ret
            for (size_t i = 0x14; i < fwd->il_size; ++i) il[i] = 0x00;
        } else {
            il[0x11] = 0x06;  // ldloc.0 (null byref handle 0)
            il[0x12] = 0x17;  // ldc.i4.1
            il[0x13] = 0x54;  // stind.i4 -> NullReferenceException!
            il[0x14] = 0x16;  // ldc.i4.0
            il[0x15] = 0x2a;  // ret
            for (size_t i = 0x16; i < fwd->il_size; ++i) il[i] = 0x00;
        }
        Images patched_deps{deps[0], deps[1], &patched_common, deps[3]};
        auto patched_loads = patched_deps;
        patched_loads.push_back(&app);
        vm::ManagedCalls patched_calls(patched_loads);
        auto bridge = patched_calls.compile_byref_graph(app, entry(app, "OutDiv"), patched_deps);
        interp::StaticStore null_store;
        const int32_t args[2]{100, 7};
        const auto res = interp::execute(bridge.program(), *bridge.static_layout(), *bridge.byref_layout(),
                                         null_store, args, 2);
        CHECK(res.status == 6 && !res.value && res.image == &patched_common);
        CHECK(res.method && res.method->name == "ForwardDivRem");
        CHECK(res.il_offset == (test_store ? 0x13u : 0x12u));
        CHECK(res.reason && std::string(res.reason) == "System.NullReferenceException");
    }
}

void run_sequence_parity(const Image& app, const Images& deps, const std::vector<vm::WideBridge>& graphs,
                         const std::vector<Step>& steps, const aot::ByRefGraphPackage& pkg,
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
        const auto expected = interp::execute(bridge.program(), *bridge.static_layout(),
                                              *bridge.byref_layout(), ref_store, step.args, 2);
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
    // 1. Whole-graph byref & static manifest tampers -> root marked Incompatible, full 27-step fallback parity.
    {
        auto bad_ver = package();
        bad_ver.statics.group.version = aot::static_graph_version;
        run_sequence_parity(app, deps, graphs, steps, bad_ver, true);
    }
    {
        // Tamper function_params[row][fn]: flip byref flag on a byref parameter of every root's graph.
        auto bad_byref = package();
        for (auto& row : bad_byref.function_params) {
            bool flipped = false;
            for (auto& fn_tags : row) {
                for (size_t s = 1; s < fn_tags.size(); ++s) {
                    if (fn_tags[s].byref) {
                        fn_tags[s].byref = false;
                        flipped = true;
                        break;
                    }
                }
                if (flipped) break;
            }
            CHECK(flipped);
        }
        run_sequence_parity(app, deps, graphs, steps, bad_byref, true);
    }
    {
        // Tamper function_params[row][fn]: flip read_only flag on an `in` or `ref` param of every root.
        auto bad_ro = package();
        for (auto& row : bad_ro.function_params) {
            bool flipped = false;
            for (auto& fn_tags : row) {
                for (size_t s = 1; s < fn_tags.size(); ++s) {
                    if (fn_tags[s].byref) {
                        fn_tags[s].read_only = !fn_tags[s].read_only;
                        flipped = true;
                        break;
                    }
                }
                if (flipped) break;
            }
            CHECK(flipped);
        }
        run_sequence_parity(app, deps, graphs, steps, bad_ro, true);
    }
    {
        // Tamper function_params[row][fn]: flip out_param flag on every root.
        auto bad_out = package();
        for (auto& row : bad_out.function_params) {
            bool flipped = false;
            for (auto& fn_tags : row) {
                for (size_t s = 1; s < fn_tags.size(); ++s) {
                    if (fn_tags[s].byref) {
                        fn_tags[s].out_param = !fn_tags[s].out_param;
                        flipped = true;
                        break;
                    }
                }
                if (flipped) break;
            }
            CHECK(flipped);
        }
        run_sequence_parity(app, deps, graphs, steps, bad_out, true);
    }
    {
        // Tamper statics.fields init_only on every root that has static fields (covering ldsflda too!).
        auto bad_static_ro = package();
        for (size_t r = 0; r < bad_static_ro.statics.fields.size(); ++r) {
            auto& row = bad_static_ro.statics.fields[r];
            if (!row.empty()) row.front().init_only = !row.front().init_only;
            else {
                // OutDiv has no static fields; tamper its function_params so all 5 roots fall back cleanly.
                bad_static_ro.function_params[r][0][0].element_type = static_cast<uint8_t>(ElementType::U4);
            }
        }
        run_sequence_parity(app, deps, graphs, steps, bad_static_ro, true);
    }

    if (mode == "byref-none") return;

    // 2. Per-helper tampers (only target helper becomes Incompatible; root & all other helpers stay Compiled!).
    const auto check_helper_tamper = [&](const std::string& owner_name, const std::string& full_name,
                                         const auto& edit) {
        auto altered = package();
        const Method* target_method = nullptr;
        size_t matched_helpers = 0;
        for (size_t h_idx = 0; h_idx < altered.statics.group.helpers.size(); ++h_idx) {
            auto& h = altered.statics.group.helpers[h_idx];
            const auto& body = h.method.body;
            const auto full = (body.type == "<Module>" && body.name == ".cctor")
                ? std::string("<Module>..cctor") : (body.type + "." + body.name);
            if (full != full_name) continue;
            if (owner_name == "Common" && h.dependency != 0) continue;
            if (owner_name == "Left" && h.dependency != 1) continue;
            if (owner_name == "Right" && h.dependency != 2) continue;
            if (owner_name == "Tail" && h.dependency != 3) continue;
            const auto owner_it = std::find_if(deps.begin(), deps.end(), [&](const Image* img) {
                return img->assembly_name == owner_name;
            });
            CHECK(owner_it != deps.end());
            for (const auto& m : (*owner_it)->methods) {
                if (m.token == body.token && (m.type + "." + m.name == full)) {
                    target_method = &m;
                    break;
                }
            }
            CHECK(target_method != nullptr);
            edit(h.method, altered.helper_params[h_idx]);
            ++matched_helpers;
        }
        CHECK(matched_helpers == 1 && target_method != nullptr);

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

    // Tamper TailOps.ReadOnlyIn `read_only` flag (`in int` -> `ref int`) -> Incompatible fallback.
    check_helper_tamper("Tail", "TailOps.ReadOnlyIn", [](aot::WideMethod&, std::vector<aot::ByRefParamTag>& tags) {
        CHECK(tags.size() == 2 && tags[1].byref && tags[1].read_only);
        tags[1].read_only = false;
    });
    // Tamper TailOps.TryDivRem `out_param` flag (`out int` -> `ref int`) -> Incompatible fallback.
    check_helper_tamper("Tail", "TailOps.TryDivRem", [](aot::WideMethod&, std::vector<aot::ByRefParamTag>& tags) {
        CHECK(tags.size() == 5 && tags[3].byref && tags[3].out_param);
        tags[3].out_param = false;
    });
    // Tamper TailOps.SwapInt `byref` flag -> Incompatible fallback.
    check_helper_tamper("Tail", "TailOps.SwapInt", [](aot::WideMethod&, std::vector<aot::ByRefParamTag>& tags) {
        CHECK(tags.size() == 3 && tags[1].byref);
        tags[1].byref = false;
    });
    // Tamper TailOps.AccumWide `element_type` (`I8` -> `U8`) -> Incompatible fallback.
    check_helper_tamper("Tail", "TailOps.AccumWide", [](aot::WideMethod&, std::vector<aot::ByRefParamTag>& tags) {
        CHECK(tags.size() == 4 && tags[1].element_type == static_cast<uint8_t>(ElementType::I8));
        tags[1].element_type = static_cast<uint8_t>(ElementType::U8);
    });
    // Tamper CommonOps.ForwardAlias `LoadStaticAddr` operand -> Incompatible fallback.
    check_helper_tamper("Common", "CommonOps.ForwardAlias", [](aot::WideMethod& m, std::vector<aot::ByRefParamTag>&) {
        bool edited = false;
        for (auto& ins : m.body.code) {
            if (ins.op == ir::Op::LoadStaticAddr) {
                ++ins.target;
                edited = true;
                break;
            }
        }
        CHECK(edited);
    });
    // Tamper TailState..cctor Void signature -> Incompatible fallback.
    check_helper_tamper("Tail", "TailState..cctor", [](aot::WideMethod& m, std::vector<aot::ByRefParamTag>&) {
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

    // 1. Cold Alias(10, 3) budget rollback scan across EVERY step 0..steps (plus full-budget retry!).
    const int32_t alias_args[2]{10, 3};
    const auto& alias_bridge = graphs[0];
    const auto& alias_method = *alias_bridge.program().functions.front().method;
    uint64_t alias_steps = 0;
    {
        Reference probe{app, mode, {}};
        const auto full = probe.run(alias_bridge, alias_args, 10000, interp::depth_limit);
        CHECK(!full.status && full.steps > 100 && full.steps < 10000);
        alias_steps = full.steps;
    }
    for (uint64_t limit = 0; limit <= alias_steps; ++limit) {
        auto table = make_table();
        Reference ref{app, mode, {}};
        const auto expected = ref.run(alias_bridge, alias_args, limit, interp::depth_limit);
        const auto actual = table.execute(app, alias_method, deps, alias_args, 2, limit, interp::depth_limit);
        compare(actual.result, expected);
        if (limit < alias_steps) CHECK(actual.result.status == 7 && actual.result.steps == limit);
        else CHECK(!actual.result.status);
        CHECK(actual.counts.generated_roots == 1 && !actual.counts.interpreted_roots);
        CHECK(actual.counts.generated_helpers == ref.generated &&
              actual.counts.interpreted_helpers == ref.interpreted);
        // Immediate full-budget retry on same context must match (proving clean byref cell + .cctor rollback!).
        const auto retry_exp = ref.run(alias_bridge, alias_args, 10000, interp::depth_limit);
        const auto retry_act = table.execute(app, alias_method, deps, alias_args, 2, 10000, interp::depth_limit);
        compare(retry_act.result, retry_exp);
        CHECK(!retry_act.result.status);
        ++budget_checks;
    }

    // 2. OutDiv(100, 7) budget scan (exercises byref local + out params + ternary join rollback).
    const int32_t div_args[2]{100, 7};
    const auto& div_bridge = graphs[1];
    const auto& div_method = *div_bridge.program().functions.front().method;
    uint64_t div_steps = 0;
    {
        Reference probe{app, mode, {}};
        const auto full = probe.run(div_bridge, div_args, 10000, interp::depth_limit);
        CHECK(!full.status && full.steps > 30 && full.steps < 10000);
        div_steps = full.steps;
    }
    for (uint64_t limit = 0; limit <= div_steps; ++limit) {
        auto table = make_table();
        Reference ref{app, mode, {}};
        const auto expected = ref.run(div_bridge, div_args, limit, interp::depth_limit);
        const auto actual = table.execute(app, div_method, deps, div_args, 2, limit, interp::depth_limit);
        compare(actual.result, expected);
        CHECK(actual.counts.generated_roots == 1 && !actual.counts.interpreted_roots);
        CHECK(actual.counts.generated_helpers == ref.generated &&
              actual.counts.interpreted_helpers == ref.interpreted);
        ++budget_checks;
    }

    // 3. Depth limits 1..7 on cold Alias(10, 3) and NativeRef(1000, 2000).
    for (uint32_t depth = 1; depth <= 7; ++depth) {
        for (size_t idx : {size_t{0}, size_t{4}}) {
            const int32_t args[2]{idx == 0 ? 10 : 1000, idx == 0 ? 3 : 2000};
            auto table = make_table();
            Reference ref{app, mode, {}};
            const auto& bridge = graphs[idx];
            const auto& method = *bridge.program().functions.front().method;
            const auto expected = ref.run(bridge, args, 10000, depth);
            const auto actual = table.execute(app, method, deps, args, 2, 10000, depth);
            compare(actual.result, expected);
            CHECK(actual.counts.generated_roots == 1 && !actual.counts.interpreted_roots);
            CHECK(actual.counts.generated_helpers == ref.generated &&
                  actual.counts.interpreted_helpers == ref.interpreted);
            ++depth_checks;
        }
    }
}

void run(const Image& app, Images deps, const std::vector<Step>& steps, const std::string& mode) {
    CHECK(mode == "byref-all" || mode == "byref-mixed" || mode == "byref-none");
    CHECK(deps[0]->mvid != deps[1]->mvid);
    auto loads = deps;
    loads.push_back(&app);
    vm::ManagedCalls calls(loads);
    auto reverse = deps;
    std::reverse(reverse.begin(), reverse.end());

    const std::array<const char*, 5> names{"Alias", "OutDiv", "WideRef", "NarrowRef", "NativeRef"};
    std::vector<vm::WideBridge> graphs;
    std::vector<aot::MixedWidePlan> plans;
    graphs.reserve(names.size());
    for (const auto* name : names) {
        graphs.push_back(calls.compile_byref_graph(app, entry(app, name), reverse));
        const auto& graph = graphs.back().program();
        CHECK(graphs.back().static_layout() != nullptr);
        CHECK(graphs.back().byref_layout() != nullptr);
        plans.emplace_back(graphs.back(), package());
        CHECK(plans.back().root().entry);
        for (size_t i = 1; i < graph.functions.size(); ++i) {
            const auto& fn = graph.functions[i];
            const auto reason = selected(fn, app, mode) ? aot::Reason::Compiled : aot::Reason::Missing;
            CHECK(plans.back().helper_reason(i) == reason);
        }
    }

    check_negative_and_security(graphs, deps, calls, app);

    // Execute full 27-step stateful scenario on primary MixedWideTable vs Reference interpreter.
    aot::MixedWideTable table(std::move(plans));
    Reference ref{app, mode, {}};
    unsigned gen_helpers = 0, interp_helpers = 0, ovf_faults = 0;

    for (const auto& step : steps) {
        const auto& bridge = graphs[step.root];
        const auto& method = *bridge.program().functions.front().method;
        const auto expected = ref.run(bridge, step.args, 10000, interp::depth_limit);
        const auto actual = table.execute(app, method, deps, step.args, 2, 10000, interp::depth_limit);
        compare(actual.result, expected);
        CHECK(actual.counts.generated_roots == 1 && !actual.counts.interpreted_roots);
        CHECK(actual.counts.generated_helpers == ref.generated &&
              actual.counts.interpreted_helpers == ref.interpreted);
        check_expected_step(step, actual.result, *deps[3]);
        gen_helpers += ref.generated;
        interp_helpers += ref.interpreted;
        if (actual.result.status == 6) ++ovf_faults;
    }

    // Verify ALL 4 reachable .cctor initializers ran EXACTLY ONCE across all 27 steps!
    CHECK(ref.cctor_enters.size() == 4);
    for (const auto& [key, count] : ref.cctor_enters) {
        CHECK(count == 1);
    }

    // Context isolation: second MixedWideTable starts Cold; reset_static() restores Cold state cleanly.
    {
        std::vector<aot::MixedWidePlan> fresh_plans;
        for (const auto& bridge : graphs) fresh_plans.emplace_back(bridge, package());
        aot::MixedWideTable fresh_table(std::move(fresh_plans));
        const int32_t args0[2]{10, 3};
        const auto& alias_method = *graphs[0].program().functions.front().method;
        const auto first = fresh_table.execute(app, alias_method, deps, args0, 2);
        const auto second = fresh_table.execute(app, alias_method, deps, args0, 2);
        CHECK(!first.result.status && !second.result.status);
        CHECK(first.result.value == std::stoi(steps[0].expected));
        CHECK(second.result.value != first.result.value);
        fresh_table.reset_static();
        const auto after_reset = fresh_table.execute(app, alias_method, deps, args0, 2);
        CHECK(!after_reset.result.status && after_reset.result.value == first.result.value);
    }

    check_manifest_tampers(app, deps, graphs, steps, mode);

    unsigned budget_checks = 0, depth_checks = 0;
    check_budget_and_depth(app, deps, graphs, mode, budget_checks, depth_checks);

    const bool wasm32 = sizeof(void*) == 4;
    CHECK(steps.size() == 27);
    CHECK(ovf_faults == (wasm32 ? 3u : 1u));
    std::printf("ByRef graph %s (%u-bit): %zu steps, %u/%u generated/interpreted helpers, "
                "4 cctors x1, %u ovf faults, %u budgets, %u depths\n",
                mode.c_str(), static_cast<unsigned>(sizeof(void*) * 8), steps.size(),
                gen_helpers, interp_helpers, ovf_faults, budget_checks, depth_checks);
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
