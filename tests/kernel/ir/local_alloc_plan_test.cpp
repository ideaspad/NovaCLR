#include "il/decode.h"
#include "interp/slot_code.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/local_alloc.h"
#include "prepare/managed_plan.h"
#include "prepare/obligations.h"
#include "runtime/call_driver.h"
#include "types/binding.h"
#include "types/instantiation.h"
#include "types/layout_table.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace novaclr;
using Index = std::uint32_t;

void check(bool condition, const char* detail) {
    if (!condition) {
        throw std::runtime_error(detail);
    }
}

std::vector<std::uint8_t> read_file(const char* path) {
    std::ifstream in(path, std::ios::binary);
    check(static_cast<bool>(in), path);
    std::vector<std::uint8_t> data(std::istreambuf_iterator<char>{in}, {});
    check(!data.empty() && data.size() <= UINT32_MAX, "invalid image size");
    return data;
}

Bytes view(const std::vector<std::uint8_t>& data) {
    return {data.data(), static_cast<Index>(data.size())};
}

template<class Action>
void rejects(Action action, Error expected = Error::Unsupported) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == expected && failure.steps == 0) {
            return;
        }
        throw;
    }
    throw std::runtime_error("expected failure did not occur");
}

void verify_plan_encode(const types::InstantiationTable& table, const prepare::CallPlan& plan) {
    Index budget = 1000000;
    prepare::validate_obligations(table, plan, budget);
    for (const auto& method : plan.methods) {
        (void)interp::encode(method.checked);
    }
}

void run_corelib_matrix(const char* core_path) {
    const auto core_buf = read_file(core_path);
    const loader::FrameworkInput core(view(core_buf), "win-x64");
    const types::BindingScope scope({&core.image()}, {&core});
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);

    const auto version_to_string = table.entry({0, 0x06002afb});
    const auto char_t = table.primitive(3);
    const auto i32_t = table.primitive(8);
    const auto u32_t = table.primitive(9);
    const auto obj_t = table.primitive(0x1c);
    const auto str_t = table.primitive(0x0e);

    // 1. classify_span_pointer_ctor positive & negative.
    {
        const auto span_def = scope.find_type(0, "System", "Span`1");
        const auto ro_def = scope.find_type(0, "System", "ReadOnlySpan`1");
        const auto span_i32 = table.construct_unary(
            table.bind_type_token(version_to_string, span_def.token), i32_t);
        const auto ro_char = table.construct_unary(
            table.bind_type_token(version_to_string, ro_def.token), char_t);
        const auto rw_ctor = table.declared_method(span_i32, 0x06001e76);
        const auto ro_ctor = table.declared_method(ro_char, 0x06001cd6);
        types::TypeId elem = 0;
        check(prepare::classify_span_pointer_ctor(table, rw_ctor, &elem) ==
                  prepare::SpanPtrCtorKind::Mutable && elem == i32_t,
              "Span<int32>(void*, int) not classified as Mutable");
        elem = 0;
        check(prepare::classify_span_pointer_ctor(table, ro_ctor, &elem) ==
                  prepare::SpanPtrCtorKind::ReadOnly && elem == char_t,
              "ReadOnlySpan<char>(void*, int) not classified as ReadOnly");
        check(prepare::classify_span_pointer_ctor(table, version_to_string, &elem) ==
                  prepare::SpanPtrCtorKind::None && elem == 0,
              "unrelated method classified as span pointer ctor");
    }

    // 2. is_admissible_local_alloc_element / layout positive & negative.
    {
        struct PrimExpect { std::uint8_t code; Index fixed; Index lay; };
        const PrimExpect prims[] = {
            {0x02, 1, 1}, {0x03, 2, 2}, {0x04, 1, 1}, {0x05, 1, 1}, {0x06, 2, 2}, {0x07, 2, 2},
            {0x08, 4, 4}, {0x09, 4, 4}, {0x0a, 8, 8}, {0x0b, 8, 8}, {0x0c, 4, 4}, {0x0d, 8, 8},
            {0x18, 0, static_cast<Index>(sizeof(std::uintptr_t))},
            {0x19, 0, static_cast<Index>(sizeof(std::uintptr_t))},
        };
        for (const auto& p : prims) {
            const auto t = table.primitive(p.code);
            Index fixed = 99;
            Index lay = 0;
            check(prepare::is_admissible_local_alloc_element(table, t, &fixed) && fixed == p.fixed,
                  "admissible primitive rejected or wrong fixed size");
            check(prepare::is_admissible_local_alloc_layout(table, layouts, t, lay) && lay == p.lay,
                  "admissible primitive layout rejected");
        }
        // Unmanaged structs: System.Range (8B), System.Decimal (16B), System.Int128 (16B), System.UInt128 (16B).
        for (const auto& [name, expected_sz] : std::vector<std::pair<const char*, Index>>{
                 {"Range", 8}, {"Decimal", 16}, {"Int128", 16}, {"UInt128", 16}}) {
            const auto td = scope.find_type(0, "System", name);
            const auto tid = table.bind_type_token(version_to_string, td.token);
            Index fixed = 99;
            Index lay = 0;
            check(prepare::is_admissible_local_alloc_element(table, tid, &fixed) && fixed == 0,
                  "unmanaged CoreLib struct rejected");
            check(prepare::is_admissible_local_alloc_layout(table, layouts, tid, lay) && lay == expected_sz,
                  "unmanaged CoreLib struct layout mismatch");
        }
        // Negative types: object, string, int[], Span<int>, ReadOnlySpan<char>, TypedReference, Exception, Enum, ValueType.
        const auto span_def = scope.find_type(0, "System", "Span`1");
        const auto ro_def = scope.find_type(0, "System", "ReadOnlySpan`1");
        const auto span_i32 = table.construct_unary(
            table.bind_type_token(version_to_string, span_def.token), i32_t);
        const auto ro_char = table.construct_unary(
            table.bind_type_token(version_to_string, ro_def.token), char_t);
        const auto typed_ref = table.primitive(0x16);
        const auto ex_t = table.core_type("Exception");
        const auto enum_t = table.core_type("Enum");
        const auto vt_t = table.core_type("ValueType");
        for (const auto bad : {obj_t, str_t, table.szarray(i32_t), span_i32, ro_char, typed_ref, ex_t, enum_t, vt_t}) {
            Index sz = 0;
            check(!prepare::is_admissible_local_alloc_element(table, bad, &sz),
                  "inadmissible type accepted for local alloc");
            check(!prepare::is_admissible_local_alloc_layout(table, layouts, bad, sz),
                  "inadmissible type layout accepted");
        }
    }

    // 3. Budget exhaustion fails with LimitExceeded and zero steps.
    {
        Index zero_budget = 0;
        rejects([&] {
            (void)prepare::LocalAllocPlan::prove(
                table, layouts, version_to_string, table.locals(version_to_string), zero_budget);
        }, Error::LimitExceeded);
        Index tiny_budget = 5;
        rejects([&] {
            (void)prepare::LocalAllocPlan::prove(
                table, layouts, version_to_string, table.locals(version_to_string), tiny_budget);
        }, Error::LimitExceeded);
    }

    // 4. CoreLib multi-site, mixed Tier-A/Tier-B, and pure non-Tier-A proofs.
    {
        Index budget = 200000;
        // Version::ToString(int): Shape 1 (char, 47 @ IL_0003).
        const auto vplan = prepare::LocalAllocPlan::prove(
            table, layouts, version_to_string, table.locals(version_to_string), budget);
        const auto* vs = vplan.at_localloc(0x03);
        check(vplan.active() && vs && vs->element == char_t && vs->element_size == 2 &&
              vs->constant_count && vs->count == 47 && vs->ctor_offset == 0x07 &&
              vs->span_kind == prepare::SpanPtrCtorKind::Mutable,
              "Version::ToString LocalAllocPlan mismatch");

        // String::Replace (0x06000a26): Shape 1 (int32, 128 @ IL_001b).
        const auto replace_id = table.entry({0, 0x06000a26});
        const auto rplan = prepare::LocalAllocPlan::prove(
            table, layouts, replace_id, table.locals(replace_id), budget);
        const auto* rs = rplan.at_localloc(0x1b);
        check(rplan.active() && rs && rs->element == i32_t && rs->element_size == 4 &&
              rs->constant_count && rs->count == 128,
              "String::Replace LocalAllocPlan mismatch");

        // String::SplitInternal (0x06000a39): multi-site (2x int32, 128 @ IL_006c & IL_0089).
        const auto split2_id = table.entry({0, 0x06000a39});
        const auto s2plan = prepare::LocalAllocPlan::prove(
            table, layouts, split2_id, table.locals(split2_id), budget);
        const auto* s2a = s2plan.at_localloc(0x6c);
        const auto* s2b = s2plan.at_localloc(0x89);
        check(s2plan.active() && s2a && s2b &&
              s2a->element == i32_t && s2a->count == 128 &&
              s2b->element == i32_t && s2b->count == 128,
              "String::SplitInternal multi-site LocalAllocPlan mismatch");

        // Rune::ChangeCaseCultureAware (0x06004ad0): multi-site (2x char, 2 @ IL_0002 & IL_000d).
        const auto rune_id = table.entry({0, 0x06004ad0});
        const auto rnplan = prepare::LocalAllocPlan::prove(
            table, layouts, rune_id, table.locals(rune_id), budget);
        check(rnplan.active() && rnplan.at_localloc(0x02) && rnplan.at_localloc(0x0d) &&
              rnplan.at_localloc(0x02)->element == char_t && rnplan.at_localloc(0x02)->count == 2 &&
              rnplan.at_localloc(0x0d)->element == char_t && rnplan.at_localloc(0x0d)->count == 2,
              "Rune::ChangeCaseCultureAware multi-site LocalAllocPlan mismatch");

        // SearchValues::Create (0x06003b19): cold-block Shape 1 (char, 4 @ IL_0162).
        const auto sv_id = table.entry({0, 0x06003b19});
        const auto svplan = prepare::LocalAllocPlan::prove(
            table, layouts, sv_id, table.locals(sv_id), budget);
        const auto* svs = svplan.at_localloc(0x162);
        check(svplan.active() && svs && svs->element == char_t && svs->count == 4,
              "SearchValues::Create LocalAllocPlan mismatch");

        // Environment::GetEnvironmentVariableCore (0x0600058a): Shape 1 (char, 128 @ IL_0006).
        const auto env_id = table.entry({0, 0x0600058a});
        const auto envplan = prepare::LocalAllocPlan::prove(
            table, layouts, env_id, table.locals(env_id), budget);
        const auto* envs = envplan.at_localloc(0x06);
        check(envplan.active() && envs && envs->element == char_t && envs->count == 128,
              "Environment::GetEnvironmentVariableCore LocalAllocPlan mismatch");

        // UInt128::DivideSlow (0x060029ba): mixed Tier-B (IL_0003, IL_0062 stay unproved) + Tier-A (IL_00c1 uint32[4]).
        const auto div_id = table.entry({0, 0x060029ba});
        const auto divplan = prepare::LocalAllocPlan::prove(
            table, layouts, div_id, table.locals(div_id), budget);
        check(divplan.active() && divplan.at_localloc(0x03) && divplan.at_localloc(0x03)->scoped_local &&
              divplan.at_localloc(0x62) && divplan.at_localloc(0x62)->scoped_local &&
              divplan.at_localloc(0xc1) && divplan.at_localloc(0xc1)->element == u32_t &&
              divplan.at_localloc(0xc1)->count == 4,
              "UInt128::DivideSlow scoped/immediate localloc selection mismatch");

        // Pure non-Tier-A controls: FormatDecimal (0x06001ae8) and Array::CreateInstance (0x06000273) stay inactive.
        for (const Index neg_tok : {0x06001ae8u, 0x06000273u}) {
            const auto nid = table.entry({0, neg_tok});
            const auto np = prepare::LocalAllocPlan::prove(table, layouts, nid, {}, budget);
            check(!np.active(), "non-Tier-A localloc method unexpectedly proved");
        }
    }

    // 5. CoreLib live progression: all 6 targets clear localloc without localloc-stage rejection.
    {
        for (const Index tok : {0x060003b1u, 0x0600122bu, 0x06002afbu, 0x06000a26u, 0x06000a39u, 0x06004ad0u}) {
            try {
                const auto plan = prepare::plan_managed(table, table.entry({0, tok}));
                verify_plan_encode(table, plan);
            } catch (const Failure& f) {
                check(std::string_view(f.reason) != "Unverified stack allocation element" &&
                      std::string_view(f.reason) != "Unproven stack allocation use" &&
                      std::string_view(f.reason) != "Unproven stack allocation constructor",
                      "CoreLib localloc site still rejected at localloc stage");
            }
        }
    }
}

void verify_site_tamper_matrix(types::InstantiationTable& table,
                               const prepare::CallPlan& plan,
                               types::MethodId other_method,
                               bool expect_mul_site) {
    const auto& pm = plan.methods.front();
    const types::MethodId caller = pm.id;
    const auto obj_t = table.primitive(0x1c);
    const auto byte_t = table.primitive(5);
    const auto i64_t = table.primitive(0x0a);

    std::size_t loc_idx = SIZE_MAX;
    std::size_t ctor_idx = SIZE_MAX;
    std::size_t mul_idx = SIZE_MAX;
    std::size_t sz_idx = SIZE_MAX;
    for (std::size_t i = 0; i < pm.checked.sites.size(); ++i) {
        const auto& s = pm.checked.sites[i];
        if (s.op == ir::ManagedOp::LocalAlloc && loc_idx == SIZE_MAX) loc_idx = i;
        else if (s.op == ir::ManagedOp::NewObject && loc_idx != SIZE_MAX && ctor_idx == SIZE_MAX) ctor_idx = i;
        else if (s.op == ir::ManagedOp::Numeric &&
                 s.binding.numeric == ir::Numeric::MulOvfUnNativeI32 && mul_idx == SIZE_MAX) mul_idx = i;
        else if (s.op == ir::ManagedOp::SizeOf && sz_idx == SIZE_MAX) sz_idx = i;
    }
    check(loc_idx != SIZE_MAX && ctor_idx != SIZE_MAX, "missing LocalAlloc/NewObject pair");
    if (expect_mul_site) check(mul_idx != SIZE_MAX, "missing MulOvfUnNativeI32 site");

    check(prepare::valid_local_alloc_site(table, caller, pm.checked, pm.checked.sites[loc_idx]),
          "genuine LocalAlloc site rejected");
    check(!prepare::valid_local_alloc_site(table, other_method, pm.checked, pm.checked.sites[loc_idx]),
          "cross-method LocalAlloc site accepted");

    const auto alt_elem = (pm.checked.sites[loc_idx].result.type == i64_t) ? byte_t : i64_t;
    auto check_reject = [&](auto mutate, const char* msg) {
        auto bad = plan;
        mutate(bad);
        check(!prepare::valid_local_alloc_site(
                  table, caller, bad.methods.front().checked, bad.methods.front().checked.sites[loc_idx]),
              msg);
    };

    check_reject([&](prepare::CallPlan& b) {
        b.methods.front().checked.sites[loc_idx].result.readonly_byref = true;
    }, "readonly LocalAlloc accepted");
    check_reject([&](prepare::CallPlan& b) {
        b.methods.front().checked.sites[loc_idx].result.type = obj_t;
    }, "object-typed LocalAlloc accepted");
    check_reject([&](prepare::CallPlan& b) {
        b.methods.front().checked.sites[loc_idx].result.type = alt_elem;
    }, "element-mismatched LocalAlloc accepted");
    check_reject([&](prepare::CallPlan& b) {
        b.methods.front().checked.sites[loc_idx].binding.service = 1;
    }, "service-tagged LocalAlloc accepted");
    check_reject([&](prepare::CallPlan& b) {
        b.methods.front().checked.sites[loc_idx].il_offset += 1;
    }, "shifted il_offset LocalAlloc accepted");
    check_reject([&](prepare::CallPlan& b) {
        b.methods.front().checked.sites[ctor_idx].binding.symbol = other_method;
    }, "forged NewObject constructor symbol accepted");
    check_reject([&](prepare::CallPlan& b) {
        b.methods.front().checked.sites[ctor_idx].binding.readonly_receiver = true;
    }, "stray ManagedBinding flag on NewObject accepted");
    check_reject([&](prepare::CallPlan& b) {
        b.methods.front().checked.sites[ctor_idx].destination =
            b.methods.front().checked.sites[ctor_idx].source + 1;
    }, "mismatched NewObject destination accepted");

    // End-to-end compile_calls gate must reject tampered plan.
    {
        auto bad = plan;
        bad.methods.front().checked.sites[ctor_idx].binding.symbol = other_method;
        vm::StaticState statics;
        rejects([&] { (void)runtime::compile_calls(bad, statics); }, Error::Unsupported);
    }

    if (mul_idx != SIZE_MAX) {
        check_reject([&](prepare::CallPlan& b) {
            b.methods.front().checked.sites[mul_idx].binding.numeric = ir::Numeric::MulOvfUn;
        }, "wrong Numeric op on MulOvfUn accepted");
        check_reject([&](prepare::CallPlan& b) {
            b.methods.front().checked.sites[mul_idx].destination += 1;
        }, "mismatched MulOvfUn destination accepted");
    }
    if (sz_idx != SIZE_MAX) {
        check_reject([&](prepare::CallPlan& b) {
            b.methods.front().checked.sites[sz_idx].binding.symbol = alt_elem;
        }, "wrong SizeOf symbol accepted");
        check_reject([&](prepare::CallPlan& b) {
            b.methods.front().checked.sites[sz_idx].destination += 1;
        }, "mismatched SizeOf destination accepted");
    }
}

void run_user_suite(const std::string& fx_dir, const std::string& rel_dll, const std::string& dbg_dll) {
    const auto core_buf = read_file((fx_dir + "/System.Private.CoreLib.dll").c_str());
    const auto rt_buf = read_file((fx_dir + "/System.Runtime.dll").c_str());
    const loader::FrameworkInput core(view(core_buf), "win-x64");
    const loader::FrameworkInput rt(view(rt_buf), "win-x64");

    struct UserCase { const char* name; std::int32_t arg; };
    const UserCase cases[] = {
        {"ConstIntTarget", 5},
        {"DynIntTarget", 0},
        {"DynIntTarget", 6},
        {"DynByte", 0},
        {"DynByte", 7},
        {"DynBoolAndChar", 5},
        {"AllPrimitivesConst", 10},
        {"StructAndNestedConst", 3},
        {"StructAndNestedDyn", 5},
        {"GenericIntDyn", 3},
        {"GenericPairDyn", 5},
        {"GenericEnumConst", 7},
        {"ReadonlySpanConst", 4},
        {"ReadonlySpanDyn", 5},
        {"ZeroLength", 9},
        {"MixedConstAndDynSameType", 5},
        {"MultiAndPassDown", 3},
        {"TryBlockLocalloc", 0},
        {"TryBlockLocalloc", 1},
        {"NestedTryFinallyLocalloc", 0},
        {"NestedTryFinallyLocalloc", 1},
        {"SkipLocalsInitDeterministic", 6},
        {"LoopAllocBounded", 8},
        {"EnumSpanTest", 5},
        {"ClearAndRefill", 5},
    };

    auto run_one = [&](const std::string& dll_path, const char* tag) {
        const auto user_buf = read_file(dll_path.c_str());
        const metadata::CliImage user_img(view(user_buf));
        const types::BindingScope scope({&user_img, &core.image(), &rt.image()}, {&core, &rt});
        types::InstantiationTable table(scope);

        for (const auto& c : cases) {
            const auto tok = user_img.resolve_i32("LocallocCases.Positive", c.name, "i32(i32)");
            const auto plan = prepare::plan_managed(table, table.entry({0, tok}));
            verify_plan_encode(table, plan);
            for (bool stress : {false, true}) {
                vm::StaticState statics;
                const auto program = runtime::compile_calls(plan, statics);
                types::LayoutTable layouts(table);
                vm::ManagedHeap heap(table, layouts);
                runtime::ManagedServices services{table, layouts, heap, stress};
                interp::Execution exec{2000000};
                runtime::CallStatus status;
                std::int32_t arg = c.arg;
                const auto v = runtime::invoke_calls(program, statics, &arg, 1, exec, {}, &status, &services);
                check(!status.faulted, c.name);
                std::printf("LOC_%s%s %s %d %d\n", tag, stress ? "_GC" : "", c.name, c.arg, v);
            }
        }

        // Verify NovaCLR deterministic zero-initialization under [SkipLocalsInit].
        {
            const auto skip_tok = user_img.resolve_i32(
                "LocallocCases.Positive", "SkipLocalsInitZeroedNovaOnly", "i32(i32)");
            const auto splan = prepare::plan_managed(table, table.entry({0, skip_tok}));
            verify_plan_encode(table, splan);
            vm::StaticState statics;
            const auto program = runtime::compile_calls(splan, statics);
            types::LayoutTable layouts(table);
            vm::ManagedHeap heap(table, layouts);
            runtime::ManagedServices services{table, layouts, heap, false};
            const std::int32_t arg = 6;
            interp::Execution exec{1000000};
            runtime::CallStatus status;
            const auto v = runtime::invoke_calls(program, statics, &arg, 1, exec, {}, &status, &services);
            check(!status.faulted && v == 60, "SkipLocalsInit fresh LocalBlock was not zero-initialized");
        }

        // Verify Opt+ if-guard nonneg propagation into NewObject Span<T>(void*, int) (#288).
        if (std::string_view(tag) == "REL") {
            const auto guard_tok = user_img.resolve_i32("LocallocCases.Positive", "DynIfGuard", "i32(i32)");
            const auto gplan = prepare::plan_managed(table, table.entry({0, guard_tok}));
            verify_plan_encode(table, gplan);
            for (bool stress : {false, true}) {
                vm::StaticState statics;
                const auto program = runtime::compile_calls(gplan, statics);
                types::LayoutTable layouts(table);
                vm::ManagedHeap heap(table, layouts);
                runtime::ManagedServices services{table, layouts, heap, stress};
                const std::int32_t arg = 5;
                interp::Execution exec{2000000};
                runtime::CallStatus status;
                const auto v = runtime::invoke_calls(program, statics, &arg, 1, exec, {}, &status, &services);
                check(!status.faulted, "DynIfGuard");
                std::printf("LOC_%s%s DynIfGuard 5 %d\n", tag, stress ? "_GC" : "", v);
            }
        }

        // Verify valid_local_alloc_site tamper matrix on Shape 1 (ConstIntTarget),
        // Shape 4 primitive (DynIntTarget), and Shape 4 struct+SizeOf (StructAndNestedDyn).
        {
            const auto const_tok = user_img.resolve_i32("LocallocCases.Positive", "ConstIntTarget", "i32(i32)");
            const auto dyn_tok = user_img.resolve_i32("LocallocCases.Positive", "DynIntTarget", "i32(i32)");
            const auto struct_tok = user_img.resolve_i32("LocallocCases.Positive", "StructAndNestedDyn", "i32(i32)");
            const auto other_id = table.entry({0, user_img.resolve_i32("LocallocCases.Positive", "ZeroLength", "i32(i32)")});
            verify_site_tamper_matrix(table, prepare::plan_managed(table, table.entry({0, const_tok})), other_id, false);
            verify_site_tamper_matrix(table, prepare::plan_managed(table, table.entry({0, dyn_tok})), other_id, true);
            verify_site_tamper_matrix(table, prepare::plan_managed(table, table.entry({0, struct_tok})), other_id, true);
        }

        // Verify runtime LimitExceeded on loop overflow, dynamic byte > 1 MiB, and dynamic int*4 > 1 MiB.
        auto expect_limit = [&](const char* name, std::int32_t arg, std::uint32_t cap) {
            const auto ltok = user_img.resolve_i32("LocallocCases.Limits", name, "i32(i32)");
            const auto lplan = prepare::plan_managed(table, table.entry({0, ltok}));
            verify_plan_encode(table, lplan);
            vm::StaticState statics;
            const auto program = runtime::compile_calls(lplan, statics);
            types::LayoutTable layouts(table);
            vm::ManagedHeap heap(table, layouts);
            runtime::ManagedServices services{table, layouts, heap, false};
            interp::Execution exec{5000000};
            runtime::CallLimits limits;
            if (cap) limits.max_localloc_bytes = cap;
            bool hit_limit = false;
            try {
                (void)runtime::invoke_calls(program, statics, &arg, 1, exec, limits, nullptr, &services);
            } catch (const Failure& f) {
                hit_limit = (f.code == Error::LimitExceeded);
            }
            check(hit_limit, name);
        };
        expect_limit("OverflowLoop", 100000, 4096);
        expect_limit("OverflowDynByte", 2 * 1024 * 1024, 0);
        expect_limit("OverflowDynIntMul", 0x20000000, 0);

        // Verify Stage-8 rejections on negative controls.
        for (const char* neg : {"ReturnLocalSpan", "ReturnLocalByRef", "AllocGcRefStruct", "LeakViaOutSpan"}) {
            const auto ntok = user_img.resolve_i32("LocallocCases.Negative", neg, "i32(i32)");
            rejects([&] { (void)prepare::plan_managed(table, table.entry({0, ntok})); }, Error::Unsupported);
        }

        // Binary IL adversarial attacks on ConstIntTarget (Shape 1) & DynIntTarget (Shape 4).
        const auto const_tok = user_img.resolve_i32("LocallocCases.Positive", "ConstIntTarget", "i32(i32)");
        const auto dyn_tok = user_img.resolve_i32("LocallocCases.Positive", "DynIntTarget", "i32(i32)");

        // Attack 1: under-allocate bytes in ConstIntTarget (`ldc.i4.s 32` -> `ldc.i4.s 16` while count stays 8).
        {
            const auto body = user_img.body(const_tok);
            auto patched = user_buf;
            auto* il = patched.data() + body.file_offset;
            bool ok = false;
            for (const auto& ins : il::decode(body.il)) {
                if (ins.code == il::Code::LdcI4 && ins.operand == 32 &&
                    ins.next_offset - ins.il_offset == 2 && il[ins.il_offset] == 0x1f) {
                    il[ins.il_offset + 1] = 16;
                    ok = true;
                    break;
                }
            }
            check(ok, "could not locate ldc.i4.s 32 in ConstIntTarget");
            const metadata::CliImage bad_img(view(patched));
            const types::BindingScope bad_scope({&bad_img, &core.image(), &rt.image()}, {&core, &rt});
            types::InstantiationTable bad_table(bad_scope);
            rejects([&] { (void)prepare::plan_managed(bad_table, bad_table.entry({0, const_tok})); },
                    Error::Unsupported);
        }

        // Attack 2: replace `mul.ovf.un` (0xd9) with unchecked `mul` (0x5a) in DynIntTarget.
        {
            const auto body = user_img.body(dyn_tok);
            auto patched = user_buf;
            auto* il = patched.data() + body.file_offset;
            bool ok = false;
            for (const auto& ins : il::decode(body.il)) {
                if (ins.code == il::Code::MulOvfUn && il[ins.il_offset] == 0xd9) {
                    il[ins.il_offset] = 0x5a;
                    ok = true;
                    break;
                }
            }
            check(ok, "could not locate mul.ovf.un in DynIntTarget");
            const metadata::CliImage bad_img(view(patched));
            const types::BindingScope bad_scope({&bad_img, &core.image(), &rt.image()}, {&core, &rt});
            types::InstantiationTable bad_table(bad_scope);
            rejects([&] { (void)prepare::plan_managed(bad_table, bad_table.entry({0, dyn_tok})); },
                    Error::Unsupported);
        }

        // Attack 3: tamper CheckedMethod ConstI32 byte size on ConstIntTarget -> runtime narrowing guard MUST reject!
        {
            auto tplan = prepare::plan_managed(table, table.entry({0, const_tok}));
            verify_plan_encode(table, tplan);
            auto& insns = tplan.methods.front().checked.instructions;
            bool tampered = false;
            for (auto& ins : insns) {
                if (ins.op == ir::Op::ConstI32 && ins.y == 32) {
                    ins.y = 8;  // shrink allocated bytes from 32 -> 8 while Span length stays 8 (32B)
                    tampered = true;
                    break;
                }
            }
            check(tampered, "could not locate ConstI32 32 in ConstIntTarget IR");
            vm::StaticState statics;
            const auto program = runtime::compile_calls(tplan, statics);
            types::LayoutTable layouts(table);
            vm::ManagedHeap heap(table, layouts);
            runtime::ManagedServices services{table, layouts, heap, false};
            const std::int32_t arg = 7;
            interp::Execution exec{1000000};
            bool caught = false;
            try {
                (void)runtime::invoke_calls(program, statics, &arg, 1, exec, {}, nullptr, &services);
            } catch (const Failure& f) {
                caught = (f.code == Error::BadArgument);
            }
            check(caught, "runtime Span narrowing guard did not reject under-allocated LocalBlock");
        }
    };

    run_one(rel_dll, "REL");
    run_one(dbg_dll, "DBG");
}

}  // namespace

int main(int argc, char** argv) {
    try {
        if (argc == 2) {
            run_corelib_matrix(argv[1]);
            std::puts("Local alloc plan analysis OK");
            return 0;
        }
        if (argc == 5 && std::string_view(argv[1]) == "--user") {
            run_user_suite(argv[2], argv[3], argv[4]);
            std::puts("Local alloc user suite OK");
            return 0;
        }
        std::fprintf(stderr, "usage: kernel_local_alloc_plan <CoreLib.dll> | --user <fx> <Rel.dll> <Dbg.dll>\n");
        return 2;
    } catch (const Failure& f) {
        std::fprintf(stderr, "Failure err=%d '%s' img=%u tok=0x%08x IL_%04x\n",
                     static_cast<int>(f.code), f.reason, f.image_index, f.token, f.il_offset);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "Exception: %s\n", e.what());
    }
    return 1;
}
