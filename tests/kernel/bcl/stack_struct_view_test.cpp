#include "aot/mixed_manifest.h"
#include "bcl/net10/service_catalog.h"
#include "il/decode.h"
#include "interp/slot_code.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "prepare/obligations.h"
#include "prepare/stack_struct_view.h"
#include "runtime/call_driver.h"
#include "runtime/tracing_session.h"
#include "types/binding.h"
#include "types/instantiation.h"
#include "types/layout_table.h"
#include "vm/exception_driver.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"
#include "vm/object_ops.h"
#include "vm/static_state.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace novaclr;
using U8 = std::uint8_t;
using U16 = std::uint16_t;
using U32 = std::uint32_t;
using U64 = std::uint64_t;
using Index = std::uint32_t;
using bcl::net10::Service;

void check(bool condition, const char* detail) {
    if (!condition) {
        throw std::runtime_error(detail);
    }
}

std::vector<U8> read_file(const char* path) {
    std::ifstream in(path, std::ios::binary);
    check(static_cast<bool>(in), path);
    std::vector<U8> data(std::istreambuf_iterator<char>{in}, {});
    check(!data.empty() && data.size() <= UINT32_MAX, "invalid image size");
    return data;
}

Bytes view(const std::vector<U8>& data) {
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
    throw std::runtime_error("expected Stage 8 failure did not occur");
}

template<class Action>
void rejects_any_step(Action action, Error expected) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == expected) {
            return;
        }
        throw;
    }
    throw std::runtime_error("expected failure did not occur");
}

template<class Action>
void rejects_managed_exception(Action action, std::string_view expected_name) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == Error::ManagedException) {
            return;
        }
        throw std::runtime_error(std::string("expected ManagedException (") +
                                 std::string(expected_name) + "), got err=" +
                                 std::to_string(static_cast<int>(failure.code)) + " " +
                                 (failure.reason ? failure.reason : ""));
    }
    throw std::runtime_error(std::string("expected ManagedException (") +
                             std::string(expected_name) + ") did not occur");
}

void verify_plan_encode(const types::InstantiationTable& table, const prepare::CallPlan& plan) {
    Index budget = 5000000;
    prepare::validate_obligations(table, plan, budget);
    for (const auto& method : plan.methods) {
        (void)interp::encode(method.checked);
    }
}

prepare::CallPlan plan_rk(types::InstantiationTable& table, types::MethodId entry) {
    prepare::LifetimePlanOptions opts{};
    opts.resource_key_experiment = true;
    return prepare::plan_managed_lifetime(table, entry, {}, {}, {}, opts, true);
}

std::vector<U8> enc_u32(U32 v) {
    if (v < 0x80u) return {static_cast<U8>(v)};
    if (v < 0x4000u) return {static_cast<U8>((v >> 8) | 0x80u), static_cast<U8>(v & 0xffu)};
    return {static_cast<U8>((v >> 24) | 0xc0u), static_cast<U8>((v >> 16) & 0xffu),
            static_cast<U8>((v >> 8) & 0xffu), static_cast<U8>(v & 0xffu)};
}

void append_bytes(std::vector<U8>& dst, std::initializer_list<U8> src) {
    dst.insert(dst.end(), src.begin(), src.end());
}

void append_vec(std::vector<U8>& dst, const std::vector<U8>& src) {
    dst.insert(dst.end(), src.begin(), src.end());
}

void append_u32(std::vector<U8>& dst, U32 v) {
    dst.push_back(static_cast<U8>(v & 0xffu));
    dst.push_back(static_cast<U8>((v >> 8) & 0xffu));
    dst.push_back(static_cast<U8>((v >> 16) & 0xffu));
    dst.push_back(static_cast<U8>((v >> 24) & 0xffu));
}

struct StubFinalizerRuntime final : runtime::FinalizerRuntime {
    vm::ManagedHeap& heap;
    vm::StaticState& state;
    StubFinalizerRuntime(vm::ManagedHeap& h, vm::StaticState& s) : heap(h), state(s) {}
    types::MethodId approved_finalizer(types::TypeId) const noexcept override { return 0; }
    void suppress_finalize(gc::ObjectRef) override {
        throw Failure{Error::Unsupported, "unexpected suppress_finalize"};
    }
    void reregister_finalize(gc::ObjectRef) override {
        throw Failure{Error::Unsupported, "unexpected reregister_finalize"};
    }
    gc::CollectionStats collect(const runtime::ManagedStop& stop) override {
        std::vector<gc::ObjectRef> extra;
        if (stop.temporary.address) extra.push_back(stop.temporary);
        stop.exceptions.visit_roots([&](std::uintptr_t addr, std::uint64_t gen) {
            extra.push_back({addr, gen});
        });
        return heap.collect(state, stop.values, extra.data(), extra.size());
    }
    void wait_for_pending_finalizers(const runtime::ManagedStop&, std::uint64_t, bool,
                                     std::uint64_t&) override {
        throw Failure{Error::Unsupported, "unexpected wait_for_pending_finalizers"};
    }
    void check_active_finalizer(const gc::FinalizerWork&) const override {
        throw Failure{Error::Unsupported, "unexpected check_active_finalizer"};
    }
};

struct StubTracingRuntime final : runtime::TracingRuntime {
    void execute_service(runtime::TracingCallContext&) override {
        throw Failure{Error::Unsupported, "unexpected tracing service call"};
    }
    void unwind_init_scopes(std::uint32_t) noexcept override {}
    bool has_tracing_state() const noexcept override { return false; }
};

std::int32_t run_ordinary_i32(types::InstantiationTable& table, types::LayoutTable& layouts,
                              types::MethodId entry, std::int32_t arg,
                              bool check_aot = false, bool stress = false) {
    const auto plan = prepare::plan_managed(table, entry);
    verify_plan_encode(table, plan);
    if (check_aot) {
        const auto proof = aot::describe_mixed(plan, table);
        check(!proof.words.empty(), "empty mixed AOT proof");
    }
    vm::StaticState statics;
    const auto prog = runtime::compile_calls(plan, statics);
    vm::ManagedHeap mheap(table, layouts);
    runtime::ManagedServices services{table, layouts, mheap, stress};
    interp::Execution exec{5000000};
    runtime::CallStatus status{};
    return runtime::invoke_calls(prog, statics, &arg, 1, exec, {}, &status, &services);
}

std::int32_t run_rk_i32(types::InstantiationTable& table, types::LayoutTable& layouts,
                        types::MethodId entry, std::int32_t arg) {
    const auto plan = plan_rk(table, entry);
    verify_plan_encode(table, plan);
    vm::StaticState statics;
    const auto prog = runtime::compile_lifetime(plan, statics, true);
    vm::ManagedHeap mheap(table, layouts);
    StubFinalizerRuntime stub_fin(mheap, statics);
    StubTracingRuntime stub_trace;
    runtime::ManagedServices services{table, layouts, mheap};
    services.finalizers = &stub_fin;
    services.tracing = &stub_trace;
    interp::Execution exec{5000000};
    runtime::CallStatus status{};
    return runtime::invoke_calls(prog, statics, &arg, 1, exec, {}, &status, &services);
}

void verify_tail_site_tamper(const types::InstantiationTable& table,
                             types::MethodId caller,
                             types::MethodId wrong_caller,
                             const ir::CheckedMethod& checked,
                             const ir::ManagedSite& genuine) {
    const auto caller_def = table.method(caller).definition;
    const auto wrong_def = table.method(wrong_caller).definition;
    check(prepare::valid_stack_struct_view_site(table, caller, caller_def, checked, genuine),
          "genuine StructFieldTailView site rejected");
    check(!prepare::valid_stack_struct_view_site(table, wrong_caller, wrong_def, checked, genuine),
          "wrong caller accepted for StructFieldTailView");
    check(!prepare::valid_stack_struct_view_site(table, caller, wrong_def, checked, genuine),
          "caller_definition mismatch accepted for StructFieldTailView");
    {
        auto bad = genuine;
        bad.op = ir::ManagedOp::LoadField;
        check(!prepare::valid_stack_struct_view_site(table, caller, caller_def, checked, bad),
              "LoadField accepted for StructFieldTailView");
    }
    {
        auto bad = genuine;
        bad.il_offset = 0;
        check(!prepare::valid_stack_struct_view_site(table, caller, caller_def, checked, bad),
              "non-Ldflda offset accepted for StructFieldTailView");
    }
    {
        auto bad = genuine;
        bad.binding.readonly_field = true;
        check(!prepare::valid_stack_struct_view_site(table, caller, caller_def, checked, bad),
              "readonly_field=true accepted on StructFieldTailView");
    }
    {
        auto bad = genuine;
        bad.destination = bad.source + 1;
        check(!prepare::valid_stack_struct_view_site(table, caller, caller_def, checked, bad),
              "mismatched dst accepted for StructFieldTailView");
    }
    {
        auto bad = genuine;
        bad.roots.clear();
        check(!prepare::valid_stack_struct_view_site(table, caller, caller_def, checked, bad),
              "missing input root accepted for StructFieldTailView");
    }
    {
        auto bad = genuine;
        for (auto& r : bad.roots) {
            if (r.slot == bad.source) r.value.readonly_byref = true;
        }
        bad.result.readonly_byref = false;
        check(!prepare::valid_stack_struct_view_site(table, caller, caller_def, checked, bad),
              "readonly weakening accepted for StructFieldTailView");
    }
    {
        auto bad = genuine;
        bad.binding.owner.kind = ir::Kind::Ref;
        check(!prepare::valid_stack_struct_view_site(table, caller, caller_def, checked, bad),
              "Ref owner accepted for StructFieldTailView");
    }
    {
        auto bad = genuine;
        bad.binding.value.kind = (genuine.binding.value.kind == ir::Kind::I32)
            ? ir::Kind::I64 : ir::Kind::I32;
        check(!prepare::valid_stack_struct_view_site(table, caller, caller_def, checked, bad),
              "wrong binding.value.kind accepted for StructFieldTailView");
    }
}

// ============================================================================
// Part 1: Authentic .NET 10.0.14 CoreLib DecCalc Prover & Planning Matrix
// ============================================================================
void run_corelib_deccalc_matrix(const std::vector<U8>& core_buf) {
    const loader::FrameworkInput core(view(core_buf), "win-x64", loader::FrameworkRole::CoreLib);
    const types::BindingScope scope({&core.image()}, {&core});
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);

    // 1. plain_unmanaged_active_span exact checks on Buf12/16/24/28/DecCalc & non-plain types.
    const auto dec_add = table.entry({0, 0x06000471u});
    const auto& tables = core.image().tables();
    bool saw_b12 = false, saw_b16 = false, saw_b24 = false, saw_b28 = false, saw_dec = false;
    for (U32 r = 1; r <= tables.rows(2); ++r) {
        const U32 td = 0x02000000u | r;
        const auto nm = tables.string(tables.column(td, 1));
        if (nm == "Buf12") {
            check(prepare::plain_unmanaged_active_span(table, layouts, table.bind_type_token(dec_add, td)) == 12u,
                  "Buf12 active span != 12");
            saw_b12 = true;
        } else if (nm == "Buf16") {
            check(prepare::plain_unmanaged_active_span(table, layouts, table.bind_type_token(dec_add, td)) == 16u,
                  "Buf16 active span != 16");
            saw_b16 = true;
        } else if (nm == "Buf24") {
            check(prepare::plain_unmanaged_active_span(table, layouts, table.bind_type_token(dec_add, td)) == 24u,
                  "Buf24 active span != 24");
            saw_b24 = true;
        } else if (nm == "Buf28") {
            check(prepare::plain_unmanaged_active_span(table, layouts, table.bind_type_token(dec_add, td)) == 28u,
                  "Buf28 active span != 28");
            saw_b28 = true;
        } else if (nm == "DecCalc") {
            check(prepare::plain_unmanaged_active_span(table, layouts, table.bind_type_token(dec_add, td)) == 16u,
                  "DecCalc active span != 16");
            saw_dec = true;
        }
    }
    check(saw_b12 && saw_b16 && saw_b24 && saw_b28 && saw_dec, "missing DecCalc/Buf* types");
    check(prepare::plain_unmanaged_active_span(table, layouts, table.primitive(9)) == 4u,
          "uint active span != 4");
    check(prepare::plain_unmanaged_active_span(table, layouts, table.core_type("String")) == 0u,
          "String must not be plain unmanaged");
    check(prepare::plain_unmanaged_active_span(table, layouts, table.core_type("Object")) == 0u,
          "Object must not be plain unmanaged");

    // 2. Prove all 7 DecCalc methods & check entry==true refusal on Mode B helpers.
    const U32 mode_b_helpers[] = {0x06000466u, 0x0600046cu, 0x0600046du};
    for (const U32 tok : mode_b_helpers) {
        const auto id = table.entry({0, tok});
        Index budget = 200000;
        check(!prepare::StackStructView::prove(table, layouts, id, true, budget).active(),
              "Mode B helper admitted as root entry");
        const auto sv = prepare::StackStructView::prove(table, layouts, id, false, budget);
        check(sv.active() && sv.parameter(0).has_value(), "Mode B DecCalc helper proof inactive");
    }
    const U32 mode_a_callers[] = {0x06000471u, 0x06000475u, 0x0600047bu, 0x0600047du};
    for (const U32 tok : mode_a_callers) {
        const auto id = table.entry({0, tok});
        Index budget = 300000;
        const auto sv = prepare::StackStructView::prove(table, layouts, id, false, budget);
        check(sv.active(), "Mode A DecCalc caller proof inactive");
    }
    // Budget exhaustion fails cleanly with LimitExceeded.
    {
        Index tiny = 1;
        rejects([&] {
            (void)prepare::StackStructView::prove(table, layouts, table.entry({0, 0x0600047du}), false, tiny);
        }, Error::LimitExceeded);
    }
    // Scalar-only conv.u4/u8 method (IncreaseScale(Buf16)) stays inactive.
    {
        Index budget = 200000;
        check(!prepare::StackStructView::prove(table, layouts, table.entry({0, 0x0600046au}), false, budget).active(),
              "IncreaseScale(Buf16) unexpectedly activated StackStructView");
    }

    // 3. All 10 System.Decimal arithmetic decls clear all 7 DecCalc blockers on R0..R8 & plan cleanly on R9+RK.
    const U32 dec_decls[] = {
        0x0600039bu, 0x060003a0u, 0x060003bbu, 0x060003bcu, 0x060003c3u,
        0x060003eau, 0x060003ebu, 0x060003ecu, 0x060003edu, 0x060003eeu
    };
    bool checked_tail_tamper = false;
    for (const U32 tok : dec_decls) {
        // Default R0..R8 must advance past all DecCalc methods to 0x060039e8 (ADR-0032 finalizable).
        try {
            (void)prepare::plan_managed(table, table.entry({0, tok}));
            check(false, "unexpected R0..R8 plan success on Decimal arithmetic");
        } catch (const Failure& f) {
            check(f.code == Error::Unsupported && f.token == 0x060039e8u,
                  "R0..R8 Decimal decl did not advance past DecCalc to 0x060039e8");
        }
        // R9+RK must plan, validate obligations, and encode completely.
        const auto plan = plan_rk(table, table.entry({0, tok}));
        verify_plan_encode(table, plan);
        if (tok == 0x060003bbu) {
            const auto mod_full_id = table.entry({0, 0x0600047du});
            const auto add_sub_id = table.entry({0, 0x06000471u});
            for (const auto& m : plan.methods) {
                if (m.id != mod_full_id) continue;
                for (const auto& s : m.checked.sites) {
                    if (s.binding.service == static_cast<Index>(Service::StructFieldTailView)) {
                        verify_tail_site_tamper(table, mod_full_id, add_sub_id, m.checked, s);
                        checked_tail_tamper = true;
                        break;
                    }
                }
            }
        }
    }
    check(checked_tail_tamper, "missing StructFieldTailView site in VarDecModFull plan");
}

// ============================================================================
// Part 2 & Part 3: Synthetic User Assembly Builder (Decimal Live Execution +
// Generic User Stack-Struct Views + >=15 Negative/Tamper Controls + Static AOT)
// ============================================================================
struct SyntheticImage {
    std::vector<U8> pe;

    // Part 2: Authentic .NET 10.0.14 System.Decimal live execution harnesses (arg = word index 0..3)
    U32 m_dec_add_exact = 0;
    U32 m_dec_sub_exact = 0;
    U32 m_dec_add_scale = 0;
    U32 m_dec_sub_scale = 0;
    U32 m_dec_mul_scale = 0;
    U32 m_dec_div_max64 = 0;
    U32 m_dec_div_96by96 = 0;
    U32 m_dec_mod_full64 = 0;
    U32 m_dec_mod_full96 = 0;
    U32 m_dec_ops_smoke = 0;
    U32 m_dec_add_ovf = 0;
    U32 m_dec_mul_ovf = 0;
    U32 m_dec_div_zero = 0;
    U32 m_dec_mod_zero = 0;

    // Part 3: Generic non-CoreLib user stack-struct positive & negative cases
    U32 m_user_pat1_pat2 = 0;      // Pattern I1 + Pattern I2 AddressScale + nested S28->S24->U4->S12
    U32 m_user_mode_b_entry = 0;   // Calls Mode B Helper16(S16*, out uint) [init_locals=0, tail + implicit cast]
    U32 m_user_helper16 = 0;       // Mode B helper itself (tested as entry==true -> rejected!)
    U32 m_user_oob_add = 0;        // Runtime OOB p[4] on S16 -> Error::BadArgument
    U32 m_user_back_sub = 0;       // Runtime backward p[-1] past StructFieldTailView start_ -> Error::BadArgument

    // Stage-8 static negatives
    U32 m_neg_with_ref = 0;        // N1: struct with object ref
    U32 m_neg_with_fnptr = 0;      // N2: struct with delegate*<int,int> (0x1b)
    U32 m_neg_byref_like = 0;      // N3: ReadOnlySpan<byte>
    U32 m_neg_widen_12_to_16 = 0;  // N4: S12 (12B active) -> ref S16 (16B)
    U32 m_neg_oob_tail = 0;        // N5: S16::U2 (+8, 8B left) -> ref S12 (12B)
    U32 m_neg_ret_ptr = 0;         // N6: Mode B helper returning uint*
    U32 m_neg_ptr_to_i64 = 0;      // N7: conv.i8 on uint*
    U32 m_neg_ptr_ceq = 0;         // N8a: ceq on uint*
    U32 m_neg_ptr_brtrue = 0;      // N8b: brtrue on uint*
    U32 m_neg_store_static = 0;    // N9: stsfld of uint*
    U32 m_neg_uninit_convu = 0;    // N11a: init_locals=0 uninit S16 -> ldloca; conv.u
    U32 m_neg_uninit_ptr_arg = 0;  // N11b: init_locals=0 uninit S16 -> Helper16(S16*, out uint)
    U32 m_neg_ldobj_narrow = 0;    // N12: ldobj S12 (16B) on 12B S16+4 view

    // #989 Stage 11.2B security & anti-tamper regression methods
    U32 m_poc1a_forbid_tail = 0;       // [SkipLocalsInit] PadTrailing logical init -> (uint*)&s.A
    U32 m_poc1a_forbid_interior = 0;   // [SkipLocalsInit] PadInterior logical init -> (uint*)&s.A
    U32 m_poc1b_trailing_uint = 0;     // PadTrailing -> (uint*)&s -> p[arg] (0 OK, 1 BadArgument)
    U32 m_poc1b2_trailing_byte = 0;    // PadTrailing -> (byte*)&s -> p[arg] (0..4 OK, 5/7 BadArgument)
    U32 m_poc1b3_trailing_tail = 0;    // PadTrailing -> (uint*)&s.A -> p[arg] (0 OK, 1 BadArgument)
    U32 m_poc1c_auto_layout = 0;       // AutoStruct -> (uint*)&s -> Stage 8 reject
    U32 m_poc1d_interior_pad = 0;      // PadInterior -> (uint*)&s -> Stage 8 reject
    U32 m_poc1f_generic_tail = 0;      // ValueTuple<uint,uint> -> (ulong*)&p.Item1 -> Stage 8 reject
    U32 m_poc2b3_safe_copy_entry = 0;  // SafeCopyEntry calling SafeCopyTarget(ref int)
    U32 m_poc2b3_safe_copy_tgt = 0;    // SafeCopyTarget(ref int) -> tamper Copy -> load-form AddressCast
    U32 m_poc3a_safe_with_ref = 0;     // SafeWithRefLdflda -> tamper StructFieldTailView on WithRef::Val
    U32 m_poc3a_safe_with_fn = 0;      // SafeWithFnPtrLdflda -> tamper StructFieldTailView on WithFnPtr::Val
    U32 m_poc3b_safe_array_elem = 0;   // SafeArrayElemLdflda -> tamper StructFieldTailView on S16[] elem

    // Helpers & Types for tamper tests
    U32 td_with_ref = 0;
    U32 td_with_fn = 0;
    U32 td_pad_interior = 0;
    U32 td_pad_trailing = 0;
    U32 td_auto_struct = 0;
    U32 td_outer_pad_hole = 0;
    U32 ts_vtuple_u32_u32 = 0;
    U32 f_s16_u1 = 0;
    U32 f_ro_u1 = 0;

    explicit SyntheticImage(const metadata::CliImage& core) {
        const auto& ct = core.tables();
        const U16 core_maj = static_cast<U16>(ct.column(0x20000001u, 1));
        const U16 core_min = static_cast<U16>(ct.column(0x20000001u, 2));
        const U16 core_bld = static_cast<U16>(ct.column(0x20000001u, 3));
        const U16 core_rev = static_cast<U16>(ct.column(0x20000001u, 4));
        const U32 core_flags = ct.column(0x20000001u, 5);
        const Bytes core_pk = ct.blob(ct.column(0x20000001u, 6));

        std::vector<U8> strings{0};
        auto add_str = [&](const char* s) -> U16 {
            const auto off = static_cast<U16>(strings.size());
            while (*s) strings.push_back(static_cast<U8>(*s++));
            strings.push_back(0);
            return off;
        };
        std::vector<U8> blobs{0};
        auto add_blob = [&](const std::vector<U8>& b) -> U16 {
            const auto off = static_cast<U16>(blobs.size());
            append_vec(blobs, enc_u32(static_cast<U32>(b.size())));
            append_vec(blobs, b);
            return off;
        };

        const U16 b_core_pk = add_blob(std::vector<U8>(core_pk.data, core_pk.data + core_pk.size));
        const U16 s_mod = add_str("StackStructCases.dll");
        const U16 s_asm = add_str("StackStructCases");
        const U16 s_core = add_str("System.Private.CoreLib");
        const U16 s_sys = add_str("System");
        const U16 s_obj = add_str("Object");
        const U16 s_vt = add_str("ValueType");
        const U16 s_dec = add_str("Decimal");
        const U16 s_rospan = add_str("ReadOnlySpan`1");
        const U16 s_vtuple2 = add_str("ValueTuple`2");
        const U16 s_ns = add_str("Tests");
        const U16 s_cases = add_str("Cases");

        // TypeRefs:
        //   1: System.Object         (coded TypeDefOrRef = (1<<2)|1 = 5)
        //   2: System.ValueType      (coded = 9)
        //   3: System.Decimal        (coded = 13)
        //   4: System.ReadOnlySpan`1 (coded = 17)
        //   5: System.ValueTuple`2   (coded = 21)
        constexpr U32 tr_obj = (1u << 2) | 1u;
        constexpr U32 tr_vt = (2u << 2) | 1u;
        constexpr U32 tr_dec = (3u << 2) | 1u;
        constexpr U32 tr_rospan = (4u << 2) | 1u;
        constexpr U32 tr_vtuple2 = (5u << 2) | 1u;

        // TypeDefs (1-based; coded TypeDefOrRef = (rid<<2)|0):
        //   1: <Module>
        //   2: Tests.S12          (Explicit, size=16, active=12: U0@0, U1@4, U2@8, Lo64@0, Hi64@4)
        //   3: Tests.S16          (Explicit, size=16, active=16: U0@0, U1@4, U2@8, U3@12, Lo64@0, Hi64@8)
        //   4: Tests.S24          (Explicit, size=24, active=24: U0..U5@0..20, Lo64@0)
        //   5: Tests.S28          (Explicit, size=32, active=28: B24@0 (S24), U6@24)
        //   6: Tests.WithRef      (Sequential: Obj(object), Val(uint))
        //   7: Tests.WithFnPtr    (Sequential: Fn(delegate*<int,int>), Val(uint))
        //   8: Tests.RoStruct     (Explicit, size=16: U0@0, initonly U1@4, U2@8, U3@12)
        //   9: Tests.Cases        (static uint s_val + test methods)
        //  10: Tests.PadInterior  (Sequential: byte A; int B; -> interior pad [1..4))
        //  11: Tests.PadTrailing  (Sequential: int A; byte B; -> size=8, active=5, trailing pad [5..8))
        //  12: Tests.AutoStruct   (Auto: byte A; int B; byte C;)
        //  13: Tests.OuterPadHole (Sequential: PadTrailing X; int Y; -> interior hole [5..8))
        constexpr U32 td_s12_c = (2u << 2) | 0u;
        constexpr U32 td_s16_c = (3u << 2) | 0u;
        constexpr U32 td_s24_c = (4u << 2) | 0u;
        constexpr U32 td_s28_c = (5u << 2) | 0u;
        constexpr U32 td_ref_c = (6u << 2) | 0u;
        constexpr U32 td_fn_c = (7u << 2) | 0u;
        constexpr U32 td_pad_int_c = (10u << 2) | 0u;
        constexpr U32 td_pad_trl_c = (11u << 2) | 0u;
        constexpr U32 td_auto_c = (12u << 2) | 0u;
        td_with_ref = 0x02000006u;
        td_with_fn = 0x02000007u;
        td_pad_interior = 0x0200000au;
        td_pad_trailing = 0x0200000bu;
        td_auto_struct = 0x0200000cu;
        td_outer_pad_hole = 0x0200000du;

        auto val_sig = [](U32 coded) {
            std::vector<U8> v{0x11};
            append_vec(v, enc_u32(coded));
            return v;
        };
        auto byref_val_sig = [&](U32 coded) {
            std::vector<U8> v{0x10};
            append_vec(v, val_sig(coded));
            return v;
        };
        auto ptr_val_sig = [&](U32 coded) {
            std::vector<U8> v{0x0f};
            append_vec(v, val_sig(coded));
            return v;
        };

        // Field signatures
        const U16 fsig_u8 = add_blob({0x06, 0x05});
        const U16 fsig_i32 = add_blob({0x06, 0x08});
        const U16 fsig_u32 = add_blob({0x06, 0x09});
        const U16 fsig_u64 = add_blob({0x06, 0x0b});
        const U16 fsig_obj = add_blob({0x06, 0x1c});
        const U16 fsig_fn = add_blob({0x06, 0x1b, 0x00, 0x01, 0x08, 0x08});  // delegate*<int,int>
        const U16 fsig_var0 = add_blob({0x06, 0x13, 0x00});  // !0
        std::vector<U8> fsig_s24_v{0x06}; append_vec(fsig_s24_v, val_sig(td_s24_c));
        const U16 fsig_s24 = add_blob(fsig_s24_v);
        std::vector<U8> fsig_pad_trl_v{0x06}; append_vec(fsig_pad_trl_v, val_sig(td_pad_trl_c));
        const U16 fsig_pad_trl = add_blob(fsig_pad_trl_v);

        struct FieldRow { U16 flags; U16 name; U16 sig; };
        struct FieldLayRow { U32 offset; U16 field; };
        std::vector<FieldRow> fields;
        std::vector<FieldLayRow> field_layouts;
        auto add_field = [&](U16 flags, const char* name, U16 sig, U32 offset = UINT32_MAX) -> U32 {
            const U16 rid = static_cast<U16>(fields.size() + 1);
            fields.push_back({flags, add_str(name), sig});
            if (offset != UINT32_MAX) field_layouts.push_back({offset, rid});
            return 0x04000000u | rid;
        };

        // S12 fields (1..5)
        const U32 f_s12_u0 = add_field(0x0006u, "U0", fsig_u32, 0);
        const U32 f_s12_u1 = add_field(0x0006u, "U1", fsig_u32, 4);
        const U32 f_s12_u2 = add_field(0x0006u, "U2", fsig_u32, 8);
        (void)add_field(0x0006u, "Lo64", fsig_u64, 0);
        const U32 f_s12_hi64 = add_field(0x0006u, "Hi64", fsig_u64, 4);
        // S16 fields (6..11)
        const U32 f_s16_u0 = add_field(0x0006u, "U0", fsig_u32, 0);
        f_s16_u1 = add_field(0x0006u, "U1", fsig_u32, 4);
        const U32 f_s16_u2 = add_field(0x0006u, "U2", fsig_u32, 8);
        const U32 f_s16_u3 = add_field(0x0006u, "U3", fsig_u32, 12);
        (void)add_field(0x0006u, "Lo64", fsig_u64, 0);
        (void)add_field(0x0006u, "Hi64", fsig_u64, 8);
        // S24 fields (12..18)
        (void)add_field(0x0006u, "U0", fsig_u32, 0);
        (void)add_field(0x0006u, "U1", fsig_u32, 4);
        (void)add_field(0x0006u, "U2", fsig_u32, 8);
        (void)add_field(0x0006u, "U3", fsig_u32, 12);
        const U32 f_s24_u4 = add_field(0x0006u, "U4", fsig_u32, 16);
        (void)add_field(0x0006u, "U5", fsig_u32, 20);
        (void)add_field(0x0006u, "Lo64", fsig_u64, 0);
        // S28 fields (19..20)
        const U32 f_s28_b24 = add_field(0x0006u, "B24", fsig_s24, 0);
        (void)add_field(0x0006u, "U6", fsig_u32, 24);
        // WithRef fields (21..22)
        (void)add_field(0x0006u, "Obj", fsig_obj);
        const U32 f_with_ref_val = add_field(0x0006u, "Val", fsig_u32);
        // WithFnPtr fields (23..24)
        (void)add_field(0x0006u, "Fn", fsig_fn);
        const U32 f_with_fn_val = add_field(0x0006u, "Val", fsig_u32);
        // RoStruct fields (25..28)
        (void)add_field(0x0006u, "U0", fsig_u32, 0);
        f_ro_u1 = add_field(0x0026u, "U1", fsig_u32, 4);  // InitOnly!
        (void)add_field(0x0006u, "U2", fsig_u32, 8);
        (void)add_field(0x0006u, "U3", fsig_u32, 12);
        // Cases static field (29)
        const U32 f_cases_static = add_field(0x0016u, "SVal", fsig_u32);
        // PadInterior fields (30..31): byte A; int B;
        const U32 f_pad_int_a = add_field(0x0006u, "A", fsig_u8);
        const U32 f_pad_int_b = add_field(0x0006u, "B", fsig_i32);
        // PadTrailing fields (32..33): int A; byte B;
        const U32 f_pad_trl_a = add_field(0x0006u, "A", fsig_i32);
        const U32 f_pad_trl_b = add_field(0x0006u, "B", fsig_u8);
        // AutoStruct fields (34..36): byte A; int B; byte C;
        (void)add_field(0x0006u, "A", fsig_u8);
        (void)add_field(0x0006u, "B", fsig_i32);
        (void)add_field(0x0006u, "C", fsig_u8);
        // OuterPadHole fields (37..38): PadTrailing X; int Y;
        (void)add_field(0x0006u, "X", fsig_pad_trl);
        (void)add_field(0x0006u, "Y", fsig_i32);

        // Method signatures
        const U16 sig_i32_i32 = add_blob({0x00, 0x01, 0x08, 0x08});
        const U16 sig_dec_u64 = add_blob({0x20, 0x01, 0x01, 0x0b});  // Decimal::.ctor(ulong)
        std::vector<U8> b_dec_bin{0x00, 0x02};
        append_vec(b_dec_bin, val_sig(tr_dec));
        append_vec(b_dec_bin, val_sig(tr_dec));
        append_vec(b_dec_bin, val_sig(tr_dec));
        const U16 sig_dec_bin = add_blob(b_dec_bin);
        std::vector<U8> b_dec_bits{0x00, 0x01, 0x1d, 0x08};
        append_vec(b_dec_bits, val_sig(tr_dec));
        const U16 sig_dec_bits = add_blob(b_dec_bits);

        std::vector<U8> b_sum12{0x00, 0x01, 0x09};
        append_vec(b_sum12, byref_val_sig(td_s12_c));
        const U16 sig_sum12 = add_blob(b_sum12);

        std::vector<U8> b_read16{0x00, 0x01, 0x09};
        append_vec(b_read16, byref_val_sig(td_s16_c));
        const U16 sig_read16 = add_blob(b_read16);

        std::vector<U8> b_helper16{0x00, 0x02, 0x09};
        append_vec(b_helper16, ptr_val_sig(td_s16_c));
        append_bytes(b_helper16, {0x10, 0x09});  // out uint
        const U16 sig_helper16 = add_blob(b_helper16);

        const U16 sig_ret_u32ptr = add_blob({0x00, 0x01, 0x0f, 0x09, 0x0f, 0x09});  // uint*(uint*)
        const U16 sig_idx_u32ptr = add_blob({0x00, 0x02, 0x09, 0x0f, 0x09, 0x08});  // uint(uint*, int)
        const U16 sig_ref_i32_i32 = add_blob({0x00, 0x01, 0x08, 0x10, 0x08});        // int(ref int)

        // TypeSpec table (27): 1 = System.ValueTuple<uint, uint>
        std::vector<U16> type_specs;
        std::vector<U8> b_ts_vtuple{0x15, 0x11};
        append_vec(b_ts_vtuple, enc_u32(tr_vtuple2));
        append_bytes(b_ts_vtuple, {0x02, 0x09, 0x09});
        type_specs.push_back(add_blob(b_ts_vtuple));
        ts_vtuple_u32_u32 = 0x1b000001u;

        // MemberRefs to System.Decimal (parent = MemberRefParent coded for TypeRef 3: (3<<3)|1 = 25)
        struct MemberRefRow { U16 parent; U16 name; U16 sig; };
        std::vector<MemberRefRow> member_refs;
        auto add_mref = [&](U16 parent, const char* name, U16 sig) -> U32 {
            const U32 tok = 0x0a000000u | static_cast<U32>(member_refs.size() + 1);
            member_refs.push_back({parent, add_str(name), sig});
            return tok;
        };
        constexpr U16 p_dec = (3u << 3) | 1u;
        const U32 mr_dec_u64 = add_mref(p_dec, ".ctor", sig_dec_u64);
        const U32 mr_dec_add = add_mref(p_dec, "Add", sig_dec_bin);
        const U32 mr_dec_sub = add_mref(p_dec, "Subtract", sig_dec_bin);
        const U32 mr_dec_mul = add_mref(p_dec, "Multiply", sig_dec_bin);
        const U32 mr_dec_div = add_mref(p_dec, "Divide", sig_dec_bin);
        const U32 mr_dec_rem = add_mref(p_dec, "Remainder", sig_dec_bin);
        const U32 mr_dec_op_add = add_mref(p_dec, "op_Addition", sig_dec_bin);
        const U32 mr_dec_op_sub = add_mref(p_dec, "op_Subtraction", sig_dec_bin);
        const U32 mr_dec_op_mul = add_mref(p_dec, "op_Multiply", sig_dec_bin);
        const U32 mr_dec_op_div = add_mref(p_dec, "op_Division", sig_dec_bin);
        const U32 mr_dec_op_mod = add_mref(p_dec, "op_Modulus", sig_dec_bin);
        const U32 mr_dec_bits = add_mref(p_dec, "GetBits", sig_dec_bits);
        // MemberRef on TypeSpec 1 (parent_tag == 4: (1<<3)|4 = 12): ValueTuple<uint,uint>::Item1
        const U32 mr_vtuple_item1 = add_mref(static_cast<U16>((1u << 3) | 4u), "Item1", fsig_var0);

        // StandAloneSigs (locals)
        std::vector<U16> standalone_sigs;
        auto add_lsig = [&](const std::vector<U8>& b) -> U32 {
            const U32 tok = 0x11000000u | static_cast<U32>(standalone_sigs.size() + 1);
            standalone_sigs.push_back(add_blob(b));
            return tok;
        };
        // lsig 1: [S28, uint*, int32, uint32]
        std::vector<U8> b_ls_s28{0x07, 0x04};
        append_vec(b_ls_s28, val_sig(td_s28_c));
        append_bytes(b_ls_s28, {0x0f, 0x09, 0x08, 0x09});
        const U32 lsig_s28_ptr = add_lsig(b_ls_s28);

        // lsig 2: [S16, uint32]
        std::vector<U8> b_ls_s16_u{0x07, 0x02};
        append_vec(b_ls_s16_u, val_sig(td_s16_c));
        b_ls_s16_u.push_back(0x09);
        const U32 lsig_s16_u = add_lsig(b_ls_s16_u);

        // lsig 3: [S16, uint*]
        std::vector<U8> b_ls_s16_p{0x07, 0x02};
        append_vec(b_ls_s16_p, val_sig(td_s16_c));
        append_bytes(b_ls_s16_p, {0x0f, 0x09});
        const U32 lsig_s16_p = add_lsig(b_ls_s16_p);

        // lsig 4: [S12]
        std::vector<U8> b_ls_s12{0x07, 0x01};
        append_vec(b_ls_s12, val_sig(td_s12_c));
        const U32 lsig_s12 = add_lsig(b_ls_s12);

        // lsig 5: [WithRef, uint*]
        std::vector<U8> b_ls_ref{0x07, 0x02};
        append_vec(b_ls_ref, val_sig(td_ref_c));
        append_bytes(b_ls_ref, {0x0f, 0x09});
        const U32 lsig_with_ref = add_lsig(b_ls_ref);

        // lsig 6: [WithFnPtr, uint*]
        std::vector<U8> b_ls_fn{0x07, 0x02};
        append_vec(b_ls_fn, val_sig(td_fn_c));
        append_bytes(b_ls_fn, {0x0f, 0x09});
        const U32 lsig_with_fn = add_lsig(b_ls_fn);

        // lsig 7: [ReadOnlySpan<byte>, uint*]
        std::vector<U8> b_ls_ros{0x07, 0x02, 0x15, 0x11};
        append_vec(b_ls_ros, enc_u32(tr_rospan));
        append_bytes(b_ls_ros, {0x01, 0x05, 0x0f, 0x09});
        const U32 lsig_ros = add_lsig(b_ls_ros);

        // #989 PoC locals:
        std::vector<U8> b_ls_pad_int{0x07, 0x02};
        append_vec(b_ls_pad_int, val_sig(td_pad_int_c));
        append_bytes(b_ls_pad_int, {0x0f, 0x09});
        const U32 lsig_pad_int_u32p = add_lsig(b_ls_pad_int);

        std::vector<U8> b_ls_pad_trl_u32p{0x07, 0x02};
        append_vec(b_ls_pad_trl_u32p, val_sig(td_pad_trl_c));
        append_bytes(b_ls_pad_trl_u32p, {0x0f, 0x09});
        const U32 lsig_pad_trl_u32p = add_lsig(b_ls_pad_trl_u32p);

        std::vector<U8> b_ls_pad_trl_u8p{0x07, 0x02};
        append_vec(b_ls_pad_trl_u8p, val_sig(td_pad_trl_c));
        append_bytes(b_ls_pad_trl_u8p, {0x0f, 0x05});
        const U32 lsig_pad_trl_u8p = add_lsig(b_ls_pad_trl_u8p);

        std::vector<U8> b_ls_auto_u32p{0x07, 0x02};
        append_vec(b_ls_auto_u32p, val_sig(td_auto_c));
        append_bytes(b_ls_auto_u32p, {0x0f, 0x09});
        const U32 lsig_auto_u32p = add_lsig(b_ls_auto_u32p);

        std::vector<U8> b_ls_vt_u64p{0x07, 0x02};
        append_vec(b_ls_vt_u64p, b_ts_vtuple);
        append_bytes(b_ls_vt_u64p, {0x0f, 0x0b});
        const U32 lsig_vt_u64p = add_lsig(b_ls_vt_u64p);

        const U32 lsig_i32_only = add_lsig({0x07, 0x01, 0x08});
        std::vector<U8> b_ls_with_ref_only{0x07, 0x01};
        append_vec(b_ls_with_ref_only, val_sig(td_ref_c));
        const U32 lsig_with_ref_only = add_lsig(b_ls_with_ref_only);
        std::vector<U8> b_ls_with_fn_only{0x07, 0x01};
        append_vec(b_ls_with_fn_only, val_sig(td_fn_c));
        const U32 lsig_with_fn_only = add_lsig(b_ls_with_fn_only);

        // Method body emitter
        std::vector<U8> code_area;
        constexpr U32 code_base_rva = 0x2080u;
        auto emit_body = [&](const std::vector<U8>& il, U32 lsig, bool init_locals = true) -> U32 {
            while (code_area.size() % 4) code_area.push_back(0);
            const U32 rva = code_base_rva + static_cast<U32>(code_area.size());
            const U16 flags = static_cast<U16>((init_locals ? 0x3013u : 0x3003u));
            code_area.push_back(static_cast<U8>(flags & 0xffu));
            code_area.push_back(static_cast<U8>(flags >> 8));
            code_area.push_back(12);  // maxstack = 12
            code_area.push_back(0);
            append_u32(code_area, static_cast<U32>(il.size()));
            append_u32(code_area, lsig);
            append_vec(code_area, il);
            return rva;
        };

        auto emit_ldc_u64 = [](std::vector<U8>& il, U64 val) {
            il.push_back(0x21);  // ldc.i8
            append_u32(il, static_cast<U32>(val & 0xffffffffULL));
            append_u32(il, static_cast<U32>(val >> 32));
        };
        auto emit_dec_u64 = [&](std::vector<U8>& il, U64 val) {
            emit_ldc_u64(il, val);
            il.push_back(0x73);  // newobj Decimal::.ctor(ulong)
            append_u32(il, mr_dec_u64);
        };
        auto pow10_u64 = [](U8 n) -> U64 {
            U64 r = 1;
            for (U8 i = 0; i < n; ++i) r *= 10ULL;
            return r;
        };
        auto emit_new_dec = [&](std::vector<U8>& il, U32 lo, U32 mid, U32 hi, U8 neg, U8 scale) {
            (void)neg;
            const U64 lo64 = (static_cast<U64>(mid) << 32) | static_cast<U64>(lo);
            if (hi == 0) {
                emit_dec_u64(il, lo64);
            } else {
                // hi * (2^32 * 2^32) + lo64
                emit_dec_u64(il, static_cast<U64>(hi));
                emit_dec_u64(il, 0x100000000ULL);
                il.push_back(0x28); append_u32(il, mr_dec_mul);
                emit_dec_u64(il, 0x100000000ULL);
                il.push_back(0x28); append_u32(il, mr_dec_mul);
                if (lo64 != 0) {
                    emit_dec_u64(il, lo64);
                    il.push_back(0x28); append_u32(il, mr_dec_add);
                }
            }
            if (scale > 0) {
                const U8 s1 = static_cast<U8>(scale / 2);
                const U8 s2 = static_cast<U8>(scale - s1);
                if (s1 > 0) {
                    emit_dec_u64(il, pow10_u64(s1));
                    il.push_back(0x28); append_u32(il, mr_dec_div);
                }
                if (s2 > 0) {
                    emit_dec_u64(il, pow10_u64(s2));
                    il.push_back(0x28); append_u32(il, mr_dec_div);
                }
            }
        };
        auto build_dec_bin_il = [&](U32 op_mr,
                                    U32 lo1, U32 mid1, U32 hi1, U8 neg1, U8 sc1,
                                    U32 lo2, U32 mid2, U32 hi2, U8 neg2, U8 sc2) -> std::vector<U8> {
            std::vector<U8> il;
            emit_new_dec(il, lo1, mid1, hi1, neg1, sc1);
            emit_new_dec(il, lo2, mid2, hi2, neg2, sc2);
            il.push_back(0x28);  // call Decimal::<op>
            append_u32(il, op_mr);
            il.push_back(0x28);  // call Decimal::GetBits(Decimal) -> int[]
            append_u32(il, mr_dec_bits);
            append_bytes(il, {0x02, 0x94, 0x2a});  // ldarg.0; ldelem.i4; ret
            return il;
        };

        struct MethodRow { U32 rva; U16 impl; U16 flags; U16 name; U16 sig; U16 param; };
        std::vector<MethodRow> methods;
        auto add_method = [&](U16 flags, const char* name, U16 sig, const std::vector<U8>& il,
                              U32 lsig, bool init_locals = true) -> U32 {
            const U32 rva = emit_body(il, lsig, init_locals);
            const U32 tok = 0x06000000u | static_cast<U32>(methods.size() + 1);
            methods.push_back({rva, 0, flags, add_str(name), sig, 1});
            return tok;
        };
        constexpr U16 m_pub_stat = 0x0096u;

        // Helper methods on Tests.Cases first so callers can reference their MethodDef tokens:
        // Sum12(ref S12 s): return s.U0 + s.U1 * 3 + s.U2 * 7 + (uint)(s.Hi64 >> 32)
        // Exercises all fields in [0..12) including unaligned 8-byte Hi64 @ +4!
        std::vector<U8> il_sum12;
        append_bytes(il_sum12, {0x02, 0x7b}); append_u32(il_sum12, f_s12_u0);
        append_bytes(il_sum12, {0x02, 0x7b}); append_u32(il_sum12, f_s12_u1);
        append_bytes(il_sum12, {0x19, 0x5a, 0x58});  // * 3 +
        append_bytes(il_sum12, {0x02, 0x7b}); append_u32(il_sum12, f_s12_u2);
        append_bytes(il_sum12, {0x1d, 0x5a, 0x58});  // * 7 +
        append_bytes(il_sum12, {0x02, 0x7b}); append_u32(il_sum12, f_s12_hi64);
        append_bytes(il_sum12, {0x1f, 32, 0x64, 0x6d, 0x58, 0x2a});  // shr.un 32; conv.u4; add; ret
        const U32 m_sum12 = add_method(m_pub_stat, "Sum12", sig_sum12, il_sum12, 0);

        // Read16(ref S16 s): return s.U0 + s.U3
        std::vector<U8> il_read16;
        append_bytes(il_read16, {0x02, 0x7b}); append_u32(il_read16, f_s16_u0);
        append_bytes(il_read16, {0x02, 0x7b}); append_u32(il_read16, f_s16_u3);
        append_bytes(il_read16, {0x58, 0x2a});
        const U32 m_read16 = add_method(m_pub_stat, "Read16", sig_read16, il_read16, 0);

        // Ldobj12(ref S12 s): ldarg.0; ldobj S12; ldfld U0; ret  (tests whole-struct 16B ldobj on 12B slice!)
        std::vector<U8> il_ldobj12;
        append_bytes(il_ldobj12, {0x02, 0x71}); append_u32(il_ldobj12, 0x02000002u);  // ldobj S12
        il_ldobj12.push_back(0x7b); append_u32(il_ldobj12, f_s12_u0);
        il_ldobj12.push_back(0x2a);
        const U32 m_ldobj12 = add_method(m_pub_stat, "Ldobj12", sig_sum12, il_ldobj12, 0);

        // Mode B Helper16(S16* p, out uint quo) [init_locals=0]:
        //   quo = Sum12(ref *(S12*)&p->U1)  [tail-window +4 -> 12B slice!]
        //   return Sum12(ref *(S12*)p)      [implicit S16* -> ref S12 without conv.u!]
        std::vector<U8> il_helper16;
        append_bytes(il_helper16, {0x03, 0x02, 0x7c}); append_u32(il_helper16, f_s16_u1);
        append_bytes(il_helper16, {0xe0, 0x28}); append_u32(il_helper16, m_sum12);
        append_bytes(il_helper16, {0x54});  // stind.i4 (writes out uint quo!)
        append_bytes(il_helper16, {0x02, 0x28}); append_u32(il_helper16, m_sum12);  // implicit ldarg.0 -> ref S12!
        il_helper16.push_back(0x2a);
        m_user_helper16 = add_method(m_pub_stat, "Helper16", sig_helper16, il_helper16, 0, false);

        // Mode B ReadIdx(uint* p, int idx): return *(p + (nint)idx * 4)  [tests runtime OOB / backward sub!]
        std::vector<U8> il_read_idx;
        append_bytes(il_read_idx, {0x02, 0x03, 0xd3, 0x1a, 0x5a, 0x58, 0x4b, 0x2a});
        const U32 m_read_idx = add_method(m_pub_stat, "ReadIdx", sig_idx_u32ptr, il_read_idx, 0);

        // Mode B Negative N6: RetPtr(uint* p) => return p;
        const U32 m_bad_ret_ptr = add_method(m_pub_stat, "BadRetPtr", sig_ret_u32ptr, {0x02, 0x2a}, 0);

        // --- Part 2: Live .NET 10.0.14 System.Decimal Arithmetic Harnesses ---
        m_dec_add_exact = add_method(m_pub_stat, "DecAddExact", sig_i32_i32,
            build_dec_bin_il(mr_dec_add, 1234, 0, 0, 0, 2, 5678, 0, 0, 0, 2), 0);
        m_dec_sub_exact = add_method(m_pub_stat, "DecSubExact", sig_i32_i32,
            build_dec_bin_il(mr_dec_sub, 1234, 0, 0, 0, 2, 5678, 0, 0, 0, 2), 0);
        m_dec_add_scale = add_method(m_pub_stat, "DecAddScale", sig_i32_i32,
            build_dec_bin_il(mr_dec_add, 0x4a000000u, 0x16140148u, 0x00084595u, 0, 0,
                             0x075bcd15u, 0, 0, 0, 9), 0);
        m_dec_sub_scale = add_method(m_pub_stat, "DecSubScale", sig_i32_i32,
            build_dec_bin_il(mr_dec_sub, 0x4a000000u, 0x16140148u, 0x00084595u, 0, 0,
                             0x075bcd15u, 0, 0, 0, 9), 0);
        m_dec_mul_scale = add_method(m_pub_stat, "DecMulScale", sig_i32_i32,
            build_dec_bin_il(mr_dec_mul, 0x6e398115u, 0x46bec9b1u, 0x27e41b32u, 0, 28,
                             0xe360b478u, 0x4ccc0fb8u, 0x1fe9af60u, 0, 27), 0);
        m_dec_div_max64 = add_method(m_pub_stat, "DecDivMax64", sig_i32_i32,
            build_dec_bin_il(mr_dec_div, 0xffffffffu, 0xffffffffu, 0xffffffffu, 0, 0,
                             0x00000001u, 0x00000001u, 0, 0, 0), 0);
        m_dec_div_96by96 = add_method(m_pub_stat, "DecDiv96By96", sig_i32_i32,
            build_dec_bin_il(mr_dec_div, 0x12345678u, 0x23456789u, 0x3456789au, 0, 4,
                             0x01020304u, 0x05060708u, 0x00000007u, 0, 2), 0);
        m_dec_mod_full64 = add_method(m_pub_stat, "DecModFull64", sig_i32_i32,
            build_dec_bin_il(mr_dec_rem, 0x4a000000u, 0x16140148u, 0x00084595u, 0, 0,
                             0x075bcd15u, 0x3ade68b1u, 0, 0, 28), 0);
        m_dec_mod_full96 = add_method(m_pub_stat, "DecModFull96", sig_i32_i32,
            build_dec_bin_il(mr_dec_rem, 0x4a000000u, 0x16140148u, 0x00084595u, 0, 0,
                             0x11111111u, 0x22222222u, 0x00000003u, 0, 24), 0);
        // op_Addition, op_Subtraction, op_Multiply, op_Division, op_Modulus smoke:
        // (10 + 5) * 4 / 3 % 7 - 2 == 20 % 7 - 2 == 6 - 2 == 4 -> GetBits[0] == 4!
        {
            std::vector<U8> il;
            emit_new_dec(il, 10, 0, 0, 0, 0);
            emit_new_dec(il, 5, 0, 0, 0, 0);
            il.push_back(0x28); append_u32(il, mr_dec_op_add);
            emit_new_dec(il, 4, 0, 0, 0, 0);
            il.push_back(0x28); append_u32(il, mr_dec_op_mul);
            emit_new_dec(il, 3, 0, 0, 0, 0);
            il.push_back(0x28); append_u32(il, mr_dec_op_div);
            emit_new_dec(il, 7, 0, 0, 0, 0);
            il.push_back(0x28); append_u32(il, mr_dec_op_mod);
            emit_new_dec(il, 2, 0, 0, 0, 0);
            il.push_back(0x28); append_u32(il, mr_dec_op_sub);
            il.push_back(0x28); append_u32(il, mr_dec_bits);
            append_bytes(il, {0x02, 0x94, 0x2a});
            m_dec_ops_smoke = add_method(m_pub_stat, "DecOpsSmoke", sig_i32_i32, il, 0);
        }
        m_dec_add_ovf = add_method(m_pub_stat, "DecAddOvf", sig_i32_i32,
            build_dec_bin_il(mr_dec_add, 0xffffffffu, 0xffffffffu, 0xffffffffu, 0, 0,
                             1, 0, 0, 0, 0), 0);
        m_dec_mul_ovf = add_method(m_pub_stat, "DecMulOvf", sig_i32_i32,
            build_dec_bin_il(mr_dec_mul, 0xffffffffu, 0xffffffffu, 0xffffffffu, 0, 0,
                             2, 0, 0, 0, 0), 0);
        m_dec_div_zero = add_method(m_pub_stat, "DecDivZero", sig_i32_i32,
            build_dec_bin_il(mr_dec_div, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0), 0);
        m_dec_mod_zero = add_method(m_pub_stat, "DecModZero", sig_i32_i32,
            build_dec_bin_il(mr_dec_rem, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0), 0);

        // --- Part 3: Generic User Stack-Struct Positive Tests ---
        // UserPat1Pat2(int arg):
        //   S28 b; uint* p = (uint*)&b;
        //   Pattern I1: for i=0..6: p[i] = (uint)(arg + i + 1)
        //   Pattern I2: p[5] += p[4] (uses conv.i; ldc.i4.4; mul; add -> AddressScale + AddressAdd!)
        //   Nested tail view: return (int)Sum12(ref *(S12*)&b.B24.U4)
        //     where U4=arg+5, U5=(arg+6)+(arg+5)=2*arg+11, U6=arg+7!
        //     Sum12 = U4 + U5*3 + U6*7 + U6 (Hi64>>32 == U6!)
        //           = (arg+5) + 3*(2*arg+11) + 8*(arg+7) = 15*arg + 94!
        {
            std::vector<U8> il;
            // p = (uint*)&b (loc 0 = S28, loc 1 = uint*, loc 2 = i)
            append_bytes(il, {0x12, 0x00, 0xe0, 0x0b});  // ldloca.s 0; conv.u; stloc.1
            // Pattern I1 loop: for (i = 0; i < 7; ++i) *(p + (nint)((ulong)(uint)i * 4UL)) = (uint)(arg + i + 1)
            append_bytes(il, {0x16, 0x0c});  // ldc.i4.0; stloc.2
            const U32 loop_top = static_cast<U32>(il.size());
            // p + (nint)((ulong)(uint)i * 4UL)
            append_bytes(il, {0x07, 0x08, 0x6e, 0x1a, 0x6a, 0x5a, 0xd3, 0x58});
            // val = arg + i + 1
            append_bytes(il, {0x02, 0x08, 0x58, 0x17, 0x58, 0x54});  // stind.i4
            // i = i + 1; if (i < 7) goto loop_top
            append_bytes(il, {0x08, 0x17, 0x58, 0x0c, 0x08, 0x1d});
            const auto after_blt = static_cast<U32>(il.size() + 2);
            const auto rel = static_cast<std::int8_t>(static_cast<std::int32_t>(loop_top) -
                                                      static_cast<std::int32_t>(after_blt));
            append_bytes(il, {0x32, static_cast<U8>(rel)});
            // Pattern I2: *(p + (nint)5 * 4) = *(p + (nint)5 * 4) + *(p + (nint)4 * 4)
            append_bytes(il, {0x07, 0x1b, 0xd3, 0x1a, 0x5a, 0x58});  // &p[5]
            append_bytes(il, {0x07, 0x1b, 0xd3, 0x1a, 0x5a, 0x58, 0x4b});  // p[5]
            append_bytes(il, {0x07, 0x1a, 0xd3, 0x1a, 0x5a, 0x58, 0x4b});  // p[4]
            append_bytes(il, {0x58, 0x54});  // add; stind.i4
            // Nested ldflda tail view: Sum12(ref *(S12*)&b.B24.U4)
            append_bytes(il, {0x12, 0x00, 0x7c}); append_u32(il, f_s28_b24);
            il.push_back(0x7c); append_u32(il, f_s24_u4);
            append_bytes(il, {0xe0, 0x28}); append_u32(il, m_sum12);
            il.push_back(0x2a);
            m_user_pat1_pat2 = add_method(m_pub_stat, "UserPat1Pat2", sig_i32_i32, il, lsig_s28_ptr);
        }

        // UserModeBEntry(int arg) [init_locals=0!!]:
        //   S16 s; initobj S16; s.U0 = arg; s.U1 = arg+1; s.U2 = arg+2; s.U3 = arg+3;
        //   uint quo;  // UNINITIALIZED! Proven by write_analysis.cpp via Helper16(S16*, out uint)!
        //   uint r = Helper16(&s, out quo);
        //   return (int)(r + quo);
        //   r   = Sum12(U0,U1,U2) = arg + 3*(arg+1) + 8*(arg+2) = 12*arg + 19
        //   quo = Sum12(U1,U2,U3) = (arg+1) + 3*(arg+2) + 8*(arg+3) = 12*arg + 31
        //   total = 24*arg + 50!
        {
            std::vector<U8> il;
            append_bytes(il, {0x12, 0x00, 0xfe, 0x15}); append_u32(il, 0x02000003u);  // ldloca 0; initobj S16
            append_bytes(il, {0x12, 0x00, 0x02, 0x7d}); append_u32(il, f_s16_u0);
            append_bytes(il, {0x12, 0x00, 0x02, 0x17, 0x58, 0x7d}); append_u32(il, f_s16_u1);
            append_bytes(il, {0x12, 0x00, 0x02, 0x18, 0x58, 0x7d}); append_u32(il, f_s16_u2);
            append_bytes(il, {0x12, 0x00, 0x02, 0x19, 0x58, 0x7d}); append_u32(il, f_s16_u3);
            // ldloca 0; conv.u; ldloca 1 (uninit quo!); call Helper16; ldloc 1; add; ret
            append_bytes(il, {0x12, 0x00, 0xe0, 0x12, 0x01, 0x28});
            append_u32(il, m_user_helper16);
            append_bytes(il, {0x07, 0x58, 0x2a});
            m_user_mode_b_entry = add_method(m_pub_stat, "UserModeBEntry", sig_i32_i32, il, lsig_s16_u, false);
        }

        // Runtime OOB AddressAdd: S16 s; return ReadIdx((uint*)&s, arg)  (arg=3 OK, arg=4 -> BadArgument!)
        {
            std::vector<U8> il;
            append_bytes(il, {0x12, 0x00, 0x1f, 77, 0x7d}); append_u32(il, f_s16_u3);
            append_bytes(il, {0x12, 0x00, 0xe0, 0x02, 0x28});
            append_u32(il, m_read_idx);
            il.push_back(0x2a);
            m_user_oob_add = add_method(m_pub_stat, "UserOobAdd", sig_i32_i32, il, lsig_s16_u);
        }

        // Runtime backward AddressSub past StructFieldTailView start_:
        //   S16 s; s.U0=11; s.U1=22; s.U2=33; s.U3=44;
        //   return ReadIdx((uint*)&s.U1, arg)  -- arg=0 -> 22, arg=2 -> 44, arg=-1 -> BadArgument (cannot walk back to U0!)
        //   Note: to trigger StructFieldTailView on s.U1, cast &s.U1 -> S12* (or pass &s.U1 -> uint* via ReadIdx,
        //   wait: &s.U1 -> uint* keeps same field type uint, so let's cast &s.U1 -> Buf12/S12 then into uint* via helper,
        //   OR directly via S28::B24 -> S24::U4 -> S12! Let's use S16::U1 -> conv.u -> S12 -> ReadIdx via S16* helper!)
        //   Actually even simpler: TailBackHelper(S12* p, int idx) { uint* q = (uint*)p; return *(q + idx*4); }!
        std::vector<U8> b_tail_back_sig{0x00, 0x02, 0x09};
        append_vec(b_tail_back_sig, ptr_val_sig(td_s12_c));
        b_tail_back_sig.push_back(0x08);
        const U16 sig_tail_back = add_blob(b_tail_back_sig);
        const U32 lsig_u32ptr = add_lsig({0x07, 0x01, 0x0f, 0x09});
        std::vector<U8> il_tail_back_h;
        append_bytes(il_tail_back_h, {0x02, 0x0a, 0x06, 0x03, 0xd3, 0x1a, 0x5a, 0x58, 0x4b, 0x2a});
        const U32 m_tail_back_h = add_method(m_pub_stat, "TailBackHelper", sig_tail_back,
                                             il_tail_back_h, lsig_u32ptr);
        {
            std::vector<U8> il;
            append_bytes(il, {0x12, 0x00, 0x1f, 11, 0x7d}); append_u32(il, f_s16_u0);
            append_bytes(il, {0x12, 0x00, 0x1f, 22, 0x7d}); append_u32(il, f_s16_u1);
            append_bytes(il, {0x12, 0x00, 0x1f, 33, 0x7d}); append_u32(il, f_s16_u2);
            append_bytes(il, {0x12, 0x00, 0x1f, 44, 0x7d}); append_u32(il, f_s16_u3);
            // ldloca 0; ldflda S16::U1; conv.u; ldarg.0; call TailBackHelper(S12*, int); ret
            append_bytes(il, {0x12, 0x00, 0x7c}); append_u32(il, f_s16_u1);
            append_bytes(il, {0xe0, 0x02, 0x28}); append_u32(il, m_tail_back_h);
            il.push_back(0x2a);
            m_user_back_sub = add_method(m_pub_stat, "UserBackSub", sig_i32_i32, il, lsig_s16_u);
        }

        // --- Stage 8 Static Negative Controls (ALL must fail with steps==0) ---
        // N1: WithRef (GC ref field) -> ldloca 0; conv.u; stloc.1; ldloc.1; ldind.u4; ret
        m_neg_with_ref = add_method(m_pub_stat, "NegWithRef", sig_i32_i32,
            {0x12, 0x00, 0xe0, 0x0b, 0x07, 0x4b, 0x2a}, lsig_with_ref);
        // N2: WithFnPtr (0x1b fnptr field)
        m_neg_with_fnptr = add_method(m_pub_stat, "NegWithFnPtr", sig_i32_i32,
            {0x12, 0x00, 0xe0, 0x0b, 0x07, 0x4b, 0x2a}, lsig_with_fn);
        // N3: ReadOnlySpan<byte> (byref-like)
        m_neg_byref_like = add_method(m_pub_stat, "NegByRefLike", sig_i32_i32,
            {0x12, 0x00, 0xe0, 0x0b, 0x07, 0x4b, 0x2a}, lsig_ros);
        // N4: Widening cast S12 (12B active) -> ref S16 (16B)
        {
            std::vector<U8> il{0x12, 0x00, 0xe0, 0x28};
            append_u32(il, m_read16);
            il.push_back(0x2a);
            m_neg_widen_12_to_16 = add_method(m_pub_stat, "NegWiden12To16", sig_i32_i32, il, lsig_s12);
        }
        // N5: OOB tail cast S16::U2 (+8, 8B left) -> ref S12 (12B)
        {
            std::vector<U8> il{0x12, 0x00, 0x7c};
            append_u32(il, f_s16_u2);
            append_bytes(il, {0xe0, 0x28});
            append_u32(il, m_sum12);
            il.push_back(0x2a);
            m_neg_oob_tail = add_method(m_pub_stat, "NegOobTail", sig_i32_i32, il, lsig_s16_u);
        }
        // N6: Calling Mode B helper that returns uint*
        {
            std::vector<U8> il{0x12, 0x00, 0xe0, 0x28};
            append_u32(il, m_bad_ret_ptr);
            append_bytes(il, {0x4b, 0x2a});
            m_neg_ret_ptr = add_method(m_pub_stat, "NegRetPtr", sig_i32_i32, il, lsig_s16_p);
        }
        // N7: Pointer-to-int escape (conv.i8 on uint*)
        m_neg_ptr_to_i64 = add_method(m_pub_stat, "NegPtrToI64", sig_i32_i32,
            {0x12, 0x00, 0xe0, 0x0b, 0x07, 0x6a, 0x69, 0x2a}, lsig_s16_p);
        // N8a: Pointer ceq comparison
        m_neg_ptr_ceq = add_method(m_pub_stat, "NegPtrCeq", sig_i32_i32,
            {0x12, 0x00, 0xe0, 0x0b, 0x07, 0x07, 0xfe, 0x01, 0x2a}, lsig_s16_p);
        // N8b: Pointer brtrue branch
        m_neg_ptr_brtrue = add_method(m_pub_stat, "NegPtrBrtrue", sig_i32_i32,
            {0x12, 0x00, 0xe0, 0x0b, 0x07, 0x2d, 0x02, 0x16, 0x2a, 0x17, 0x2a}, lsig_s16_p);
        // N9: Pointer stored into static field
        {
            std::vector<U8> il{0x12, 0x00, 0xe0, 0x0b, 0x07, 0x80};
            append_u32(il, f_cases_static);
            append_bytes(il, {0x16, 0x2a});
            m_neg_store_static = add_method(m_pub_stat, "NegStoreStatic", sig_i32_i32, il, lsig_s16_p);
        }
        // N11a: init_locals=0 uninitialized S16 local passed directly to ldloca; conv.u
        m_neg_uninit_convu = add_method(m_pub_stat, "NegUninitConvU", sig_i32_i32,
            {0x12, 0x00, 0xe0, 0x0b, 0x07, 0x4b, 0x2a}, lsig_s16_p, false);
        // N11b: init_locals=0 uninitialized S16 local passed into Mode B Helper16(S16*, out uint)
        {
            std::vector<U8> il{0x12, 0x00, 0xe0, 0x12, 0x01, 0x28};
            append_u32(il, m_user_helper16);
            il.push_back(0x2a);
            m_neg_uninit_ptr_arg = add_method(m_pub_stat, "NegUninitPtrArg", sig_i32_i32, il, lsig_s16_u, false);
        }
        // N12: Whole-struct ldobj S12 (16B) on 12B S16::U1 view (rejected at runtime by indirect()!)
        //   Note: Ldobj12 takes ref S12 (16B storage) and does ldobj S12; calling it with 12B S16::U1 view
        //   triggers runtime Error::BadArgument in indirect()!
        {
            std::vector<U8> il{0x12, 0x00, 0x7c};
            append_u32(il, f_s16_u1);
            append_bytes(il, {0xe0, 0x28});
            append_u32(il, m_ldobj12);
            il.push_back(0x2a);
            m_neg_ldobj_narrow = add_method(m_pub_stat, "NegLdobjNarrow", sig_i32_i32, il, lsig_s16_u);
        }

        // --- #989 Stage 11.2B Security & Anti-Tamper Regression Methods ---
        // PoC1A (trailing): [SkipLocalsInit] PadTrailing s; s.A = 0x42; s.B = 1; uint* p = (uint*)&s.A; return *p;
        {
            std::vector<U8> il;
            append_bytes(il, {0x12, 0x00, 0x1f, 0x42, 0x7d}); append_u32(il, f_pad_trl_a);
            append_bytes(il, {0x12, 0x00, 0x17, 0x7d}); append_u32(il, f_pad_trl_b);
            append_bytes(il, {0x12, 0x00, 0x7c}); append_u32(il, f_pad_trl_a);
            append_bytes(il, {0xe0, 0x0b, 0x07, 0x4b, 0x2a});
            m_poc1a_forbid_tail = add_method(m_pub_stat, "PoC1AForbidTail", sig_i32_i32,
                                             il, lsig_pad_trl_u32p, false);
        }
        // PoC1A (interior): [SkipLocalsInit] PadInterior s; s.A = 0x42; s.B = 1; uint* p = (uint*)&s.A; return *p;
        {
            std::vector<U8> il;
            append_bytes(il, {0x12, 0x00, 0x1f, 0x42, 0x7d}); append_u32(il, f_pad_int_a);
            append_bytes(il, {0x12, 0x00, 0x17, 0x7d}); append_u32(il, f_pad_int_b);
            append_bytes(il, {0x12, 0x00, 0x7c}); append_u32(il, f_pad_int_a);
            append_bytes(il, {0xe0, 0x0b, 0x07, 0x4b, 0x2a});
            m_poc1a_forbid_interior = add_method(m_pub_stat, "PoC1AForbidInterior", sig_i32_i32,
                                                 il, lsig_pad_int_u32p, false);
        }
        // PoC1B: PadTrailing s = default; s.A = 0x11223344; s.B = 0x55; uint* p = (uint*)&s; return *(p + arg*4);
        {
            std::vector<U8> il;
            append_bytes(il, {0x12, 0x00, 0x20}); append_u32(il, 0x11223344u);
            il.push_back(0x7d); append_u32(il, f_pad_trl_a);
            append_bytes(il, {0x12, 0x00, 0x1f, 0x55, 0x7d}); append_u32(il, f_pad_trl_b);
            append_bytes(il, {0x12, 0x00, 0xe0, 0x0b});
            append_bytes(il, {0x07, 0x02, 0xd3, 0x1a, 0x5a, 0x58, 0x4b, 0x2a});
            m_poc1b_trailing_uint = add_method(m_pub_stat, "PoC1BTrailingUint", sig_i32_i32,
                                               il, lsig_pad_trl_u32p);
        }
        // PoC1B2: PadTrailing s = default; s.A = 0x11223344; s.B = 0x55; byte* p = (byte*)&s; return *(p + arg);
        {
            std::vector<U8> il;
            append_bytes(il, {0x12, 0x00, 0x20}); append_u32(il, 0x11223344u);
            il.push_back(0x7d); append_u32(il, f_pad_trl_a);
            append_bytes(il, {0x12, 0x00, 0x1f, 0x55, 0x7d}); append_u32(il, f_pad_trl_b);
            append_bytes(il, {0x12, 0x00, 0xe0, 0x0b});
            append_bytes(il, {0x07, 0x02, 0xd3, 0x58, 0x47, 0x2a});  // ldind.u1
            m_poc1b2_trailing_byte = add_method(m_pub_stat, "PoC1B2TrailingByte", sig_i32_i32,
                                                il, lsig_pad_trl_u8p);
        }
        // PoC1B3: PadTrailing s = default; s.A = 0x11223344; s.B = 0x55; uint* p = (uint*)&s.A; return *(p + arg*4);
        {
            std::vector<U8> il;
            append_bytes(il, {0x12, 0x00, 0x20}); append_u32(il, 0x11223344u);
            il.push_back(0x7d); append_u32(il, f_pad_trl_a);
            append_bytes(il, {0x12, 0x00, 0x1f, 0x55, 0x7d}); append_u32(il, f_pad_trl_b);
            append_bytes(il, {0x12, 0x00, 0x7c}); append_u32(il, f_pad_trl_a);
            append_bytes(il, {0xe0, 0x0b, 0x07, 0x02, 0xd3, 0x1a, 0x5a, 0x58, 0x4b, 0x2a});
            m_poc1b3_trailing_tail = add_method(m_pub_stat, "PoC1B3TrailingTail", sig_i32_i32,
                                                il, lsig_pad_trl_u32p);
        }
        // PoC1C: AutoStruct s; uint* p = (uint*)&s; return *p;
        m_poc1c_auto_layout = add_method(m_pub_stat, "PoC1CAutoLayout", sig_i32_i32,
            {0x12, 0x00, 0xe0, 0x0b, 0x07, 0x4b, 0x2a}, lsig_auto_u32p);
        // PoC1D: PadInterior s; uint* p = (uint*)&s; return *p;
        m_poc1d_interior_pad = add_method(m_pub_stat, "PoC1DInteriorPad", sig_i32_i32,
            {0x12, 0x00, 0xe0, 0x0b, 0x07, 0x4b, 0x2a}, lsig_pad_int_u32p);
        // PoC1F: ValueTuple<uint, uint> p; ulong* ptr = (ulong*)&p.Item1; return (int)*ptr;
        {
            std::vector<U8> il{0x12, 0x00, 0x7c};
            append_u32(il, mr_vtuple_item1);
            append_bytes(il, {0xe0, 0x0b, 0x07, 0x4c, 0x69, 0x2a});  // conv.u; stloc.1; ldloc.1; ldind.i8; conv.i4; ret
            m_poc1f_generic_tail = add_method(m_pub_stat, "PoC1FGenericTail", sig_i32_i32,
                                              il, lsig_vt_u64p);
        }
        // PoC2B3: SafeCopyTarget(ref int x) { return x; } + SafeCopyEntry(int a) { int v = a; return SafeCopyTarget(ref v); }
        m_poc2b3_safe_copy_tgt = add_method(m_pub_stat, "SafeCopyTarget", sig_ref_i32_i32,
            {0x02, 0x4a, 0x2a}, 0);
        {
            std::vector<U8> il{0x02, 0x0a, 0x12, 0x00, 0x28};
            append_u32(il, m_poc2b3_safe_copy_tgt);
            il.push_back(0x2a);
            m_poc2b3_safe_copy_entry = add_method(m_pub_stat, "SafeCopyEntry", sig_i32_i32,
                                                  il, lsig_i32_only);
        }
        // PoC3A: SafeWithRefLdflda & SafeWithFnPtrLdflda (ordinary ldflda WithRef::Val / WithFnPtr::Val, zero conv.u!)
        {
            std::vector<U8> il{0x12, 0x00, 0x7c};
            append_u32(il, f_with_ref_val);
            append_bytes(il, {0x4b, 0x2a});
            m_poc3a_safe_with_ref = add_method(m_pub_stat, "SafeWithRefLdflda", sig_i32_i32,
                                               il, lsig_with_ref_only);
        }
        {
            std::vector<U8> il{0x12, 0x00, 0x7c};
            append_u32(il, f_with_fn_val);
            append_bytes(il, {0x4b, 0x2a});
            m_poc3a_safe_with_fn = add_method(m_pub_stat, "SafeWithFnPtrLdflda", sig_i32_i32,
                                              il, lsig_with_fn_only);
        }
        // PoC3B: SafeArrayElemLdflda (newarr S16; ldc.i4.0; ldelema S16; ldflda S16::U0; ldind.u4; ret — ZERO conv.u!)
        {
            std::vector<U8> il{0x18, 0x8d};  // ldc.i4.2; newarr S16
            append_u32(il, 0x02000003u);
            append_bytes(il, {0x16, 0x8f});  // ldc.i4.0; ldelema S16
            append_u32(il, 0x02000003u);
            il.push_back(0x7c); append_u32(il, f_s16_u0);
            append_bytes(il, {0x4b, 0x2a});
            m_poc3b_safe_array_elem = add_method(m_pub_stat, "SafeArrayElemLdflda", sig_i32_i32, il, 0);
        }

        // TypeDefs table
        struct TypeRow { U32 flags; U16 name; U16 ns; U16 extends; U16 flist; U16 mlist; };
        std::vector<TypeRow> types;
        constexpr U32 td_explicit_val = 0x00000111u;  // Public | ExplicitLayout | Sealed
        constexpr U32 td_seq_val = 0x00000109u;       // Public | SequentialLayout | Sealed
        constexpr U32 td_auto_val = 0x00000101u;      // Public | AutoLayout | Sealed
        const U16 end_mlist = static_cast<U16>(methods.size() + 1);
        types.push_back({0x00000000u, add_str("<Module>"), 0, 0, 1, 1});
        types.push_back({td_explicit_val, add_str("S12"), s_ns, static_cast<U16>(tr_vt), 1, 1});
        types.push_back({td_explicit_val, add_str("S16"), s_ns, static_cast<U16>(tr_vt), 6, 1});
        types.push_back({td_explicit_val, add_str("S24"), s_ns, static_cast<U16>(tr_vt), 12, 1});
        types.push_back({td_explicit_val, add_str("S28"), s_ns, static_cast<U16>(tr_vt), 19, 1});
        types.push_back({td_seq_val, add_str("WithRef"), s_ns, static_cast<U16>(tr_vt), 21, 1});
        types.push_back({td_seq_val, add_str("WithFnPtr"), s_ns, static_cast<U16>(tr_vt), 23, 1});
        types.push_back({td_explicit_val, add_str("RoStruct"), s_ns, static_cast<U16>(tr_vt), 25, 1});
        types.push_back({0x00100181u, s_cases, s_ns, static_cast<U16>(tr_obj), 29, 1});
        types.push_back({td_seq_val, add_str("PadInterior"), s_ns, static_cast<U16>(tr_vt), 30, end_mlist});
        types.push_back({td_seq_val, add_str("PadTrailing"), s_ns, static_cast<U16>(tr_vt), 32, end_mlist});
        types.push_back({td_auto_val, add_str("AutoStruct"), s_ns, static_cast<U16>(tr_vt), 34, end_mlist});
        types.push_back({td_seq_val, add_str("OuterPadHole"), s_ns, static_cast<U16>(tr_vt), 37, end_mlist});

        // Build BSJB metadata root
        std::vector<U8> md;
        auto put = [&](U32 pos, U32 val, U32 width = 4) {
            for (U32 i = 0; i < width; ++i) md[pos + i] = static_cast<U8>(val >> (8 * i));
        };
        auto app = [&](U32 val, U32 width = 4) {
            const auto pos = static_cast<U32>(md.size());
            md.resize(pos + width);
            put(pos, val, width);
        };
        auto app64 = [&](U64 val) {
            app(static_cast<U32>(val), 4);
            app(static_cast<U32>(val >> 32), 4);
        };
        auto align4 = [&] { while (md.size() % 4) md.push_back(0); };

        md.resize(28, 0);
        put(0, 0x424a5342u);
        put(4, 1, 2);
        put(6, 1, 2);
        put(12, 8);
        md[16] = 'v'; md[17] = '4'; md[18] = '.'; md[19] = '0';
        put(26, 4, 2);

        auto add_stream_hdr = [&](const char* name) -> U32 {
            const auto pos = static_cast<U32>(md.size());
            md.resize(pos + 8, 0);
            while (*name) md.push_back(static_cast<U8>(*name++));
            md.push_back(0);
            align4();
            return pos;
        };
        const U32 h_til = add_stream_hdr("#~");
        const U32 h_str = add_stream_hdr("#Strings");
        const U32 h_blb = add_stream_hdr("#Blob");
        const U32 h_gds = add_stream_hdr("#GUID");
        auto close_stream = [&](U32 hdr, U32 start) {
            align4();
            put(hdr, start);
            put(hdr + 4, static_cast<U32>(md.size()) - start);
        };

        // Tables: 0 Module, 1 TypeRef, 2 TypeDef, 4 Field, 6 MethodDef, 10 MemberRef,
        //         16 FieldLayout, 17 StandAloneSig, 27 TypeSpec, 32 Assembly, 35 AssemblyRef.
        const U32 til_start = static_cast<U32>(md.size());
        app(0, 4);
        app(0x01000002u, 4);
        constexpr U64 valid_mask = (U64{1} << 0) | (U64{1} << 1) | (U64{1} << 2) |
                                   (U64{1} << 4) | (U64{1} << 6) | (U64{1} << 10) |
                                   (U64{1} << 16) | (U64{1} << 17) | (U64{1} << 27) |
                                   (U64{1} << 32) | (U64{1} << 35);
        app64(valid_mask);
        app64(0);
        app(1);                                          // 0: Module
        app(5);                                          // 1: TypeRef
        app(static_cast<U32>(types.size()));             // 2: TypeDef
        app(static_cast<U32>(fields.size()));            // 4: Field
        app(static_cast<U32>(methods.size()));           // 6: MethodDef
        app(static_cast<U32>(member_refs.size()));       // 10: MemberRef
        app(static_cast<U32>(field_layouts.size()));     // 16: FieldLayout
        app(static_cast<U32>(standalone_sigs.size()));   // 17: StandAloneSig
        app(static_cast<U32>(type_specs.size()));        // 27: TypeSpec
        app(1);                                          // 32: Assembly
        app(1);                                          // 35: AssemblyRef

        // 0: Module
        app(0, 2); app(s_mod, 2); app(1, 2); app(0, 2); app(0, 2);
        // 1: TypeRef (ResolutionScope AssemblyRef 1 => coded (1<<2)|2 = 6)
        app(6, 2); app(s_obj, 2); app(s_sys, 2);
        app(6, 2); app(s_vt, 2); app(s_sys, 2);
        app(6, 2); app(s_dec, 2); app(s_sys, 2);
        app(6, 2); app(s_rospan, 2); app(s_sys, 2);
        app(6, 2); app(s_vtuple2, 2); app(s_sys, 2);
        // 2: TypeDef
        for (const auto& t : types) {
            app(t.flags, 4); app(t.name, 2); app(t.ns, 2);
            app(t.extends, 2); app(t.flist, 2); app(t.mlist, 2);
        }
        // 4: Field
        for (const auto& f : fields) {
            app(f.flags, 2); app(f.name, 2); app(f.sig, 2);
        }
        // 6: MethodDef
        for (const auto& m : methods) {
            app(m.rva, 4); app(m.impl, 2); app(m.flags, 2);
            app(m.name, 2); app(m.sig, 2); app(m.param, 2);
        }
        // 10: MemberRef
        for (const auto& r : member_refs) {
            app(r.parent, 2); app(r.name, 2); app(r.sig, 2);
        }
        // 16: FieldLayout
        for (const auto& fl : field_layouts) {
            app(fl.offset, 4); app(fl.field, 2);
        }
        // 17: StandAloneSig
        for (const auto sig : standalone_sigs) app(sig, 2);
        // 27: TypeSpec
        for (const auto sig : type_specs) app(sig, 2);
        // 32: Assembly
        app(0x8004u, 4); app(1, 2); app(0, 2); app(0, 2); app(0, 2);
        app(0, 4); app(0, 2); app(s_asm, 2); app(0, 2);
        // 35: AssemblyRef (System.Private.CoreLib)
        app(core_maj, 2); app(core_min, 2); app(core_bld, 2); app(core_rev, 2);
        app(core_flags, 4); app(b_core_pk, 2); app(s_core, 2); app(0, 2); app(0, 2);
        close_stream(h_til, til_start);

        const U32 str_start = static_cast<U32>(md.size());
        md.insert(md.end(), strings.begin(), strings.end());
        close_stream(h_str, str_start);

        const U32 blb_start = static_cast<U32>(md.size());
        md.insert(md.end(), blobs.begin(), blobs.end());
        close_stream(h_blb, blb_start);

        const U32 guid_start = static_cast<U32>(md.size());
        for (U32 i = 0; i < 16; ++i) md.push_back(static_cast<U8>(0x50 + i));
        close_stream(h_gds, guid_start);

        check(code_area.size() <= 0x2580, "synthetic IL code area overflow");
        check(md.size() <= 0x2800, "synthetic metadata overflow");
        pe.assign(0x5200, 0);
        auto w = [&](U32 off, U32 val, U32 width = 4) {
            for (U32 i = 0; i < width; ++i) pe[off + i] = static_cast<U8>(val >> (8 * i));
        };
        w(0, 0x5a4du, 2);
        w(60, 0x80u, 4);
        w(0x80, 0x4550u, 4);
        w(0x84, 0x014cu, 2);
        w(0x86, 1, 2);
        w(0x94, 224, 2);
        w(0x96, 0x2002u, 2);
        constexpr U32 opt = 0x98;
        w(opt + 0, 0x010bu, 2);
        w(opt + 32, 0x2000u, 4);
        w(opt + 36, 0x0200u, 4);
        w(opt + 56, 0x8000u, 4);
        w(opt + 60, 0x0200u, 4);
        w(opt + 92, 16, 4);
        w(opt + 96 + 14 * 8, 0x2000u, 4);
        w(opt + 96 + 14 * 8 + 4, 72, 4);
        constexpr U32 sec = opt + 224;
        std::memcpy(pe.data() + sec, ".text", 5);
        w(sec + 8, 0x5000u, 4);
        w(sec + 12, 0x2000u, 4);
        w(sec + 16, 0x5000u, 4);
        w(sec + 20, 0x0200u, 4);
        w(sec + 36, 0x60000020u, 4);
        constexpr U32 cli = 0x200;
        w(cli + 0, 72, 4);
        w(cli + 4, 2, 2);
        w(cli + 6, 5, 2);
        w(cli + 8, 0x4600u, 4);
        w(cli + 12, static_cast<U32>(md.size()), 4);
        w(cli + 16, 1, 4);

        std::memcpy(pe.data() + 0x280, code_area.data(), code_area.size());
        std::memcpy(pe.data() + 0x2800, md.data(), md.size());
    }
};

void check_dec_bits(types::InstantiationTable& table, types::LayoutTable& layouts,
                    U32 method_tok, U32 exp_lo, U32 exp_mid, U32 exp_hi, U32 exp_flags,
                    const char* label) {
    const auto id = table.entry({1, method_tok});
    const U32 expected[4] = {exp_lo, exp_mid, exp_hi, exp_flags};
    for (int w = 0; w < 4; ++w) {
        const auto got = static_cast<U32>(run_rk_i32(table, layouts, id, w));
        if (got != expected[w]) {
            throw std::runtime_error(std::string("Decimal oracle mismatch in ") + label +
                                     " word " + std::to_string(w));
        }
    }
}

void run_synthetic_and_live_decimal(const std::vector<U8>& core_buf) {
    const loader::FrameworkInput core(view(core_buf), "win-x64", loader::FrameworkRole::CoreLib);
    const SyntheticImage syn(core.image());
    const metadata::CliImage user_img(view(syn.pe));
    const types::BindingScope scope({&core.image(), &user_img}, {&core});
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);

    // --- Part 2: Live .NET 10.0.14 System.Decimal Arithmetic Bit-Exact Oracle Parity ---
    check_dec_bits(table, layouts, syn.m_dec_add_exact,
                   0x00001b00u, 0x00000000u, 0x00000000u, 0x00020000u, "AddExact");
    check_dec_bits(table, layouts, syn.m_dec_sub_exact,
                   0x0000115cu, 0x00000000u, 0x00000000u, 0x80020000u, "SubExact");
    check_dec_bits(table, layouts, syn.m_dec_add_scale,
                   0x1000007bu, 0x3e250261u, 0x204fce5eu, 0x00030000u, "AddScaleResult");
    check_dec_bits(table, layouts, syn.m_dec_sub_scale,
                   0x0fffff85u, 0x3e250261u, 0x204fce5eu, 0x00030000u, "SubScaleResult");
    check_dec_bits(table, layouts, syn.m_dec_mul_scale,
                   0x10beb069u, 0xe0cf5224u, 0x276607e5u, 0x001b0000u, "MulScaleResult");
    check_dec_bits(table, layouts, syn.m_dec_div_max64,
                   0x00000001u, 0xffffffffu, 0x00000000u, 0x00000000u, "DivMaxBy64");
    check_dec_bits(table, layouts, syn.m_dec_div_96by96,
                   0x04268df4u, 0xd96010e4u, 0x286b2c57u, 0x00160000u, "Div96By96");
    check_dec_bits(table, layouts, syn.m_dec_mod_full64,
                   0xf065286fu, 0x2d368704u, 0x00000000u, 0x001c0000u, "ModFull64");
    check_dec_bits(table, layouts, syn.m_dec_mod_full96,
                   0x22718f39u, 0x8a4b4fb9u, 0x00000002u, 0x00180000u, "ModFull96");
    check_dec_bits(table, layouts, syn.m_dec_ops_smoke,
                   0x00000004u, 0x00000000u, 0x00000000u, 0x00000000u, "OpsSmoke");

    // Authentic managed exceptions on overflow / divide-by-zero:
    rejects_managed_exception([&] {
        (void)run_rk_i32(table, layouts, table.entry({1, syn.m_dec_add_ovf}), 0);
    }, "OverflowException (Add)");
    rejects_managed_exception([&] {
        (void)run_rk_i32(table, layouts, table.entry({1, syn.m_dec_mul_ovf}), 0);
    }, "OverflowException (Mul)");
    rejects_managed_exception([&] {
        (void)run_rk_i32(table, layouts, table.entry({1, syn.m_dec_div_zero}), 0);
    }, "DivideByZeroException (Div)");
    rejects_managed_exception([&] {
        (void)run_rk_i32(table, layouts, table.entry({1, syn.m_dec_mod_zero}), 0);
    }, "DivideByZeroException (Mod)");

    // --- Part 3A: Generic Non-CoreLib User Stack-Struct Positives + Static AOT Manifest + GC Stress ---
    check(run_ordinary_i32(table, layouts, table.entry({1, syn.m_user_pat1_pat2}), 10, true, false) == 244,
          "UserPat1Pat2(10) != 244");
    check(run_ordinary_i32(table, layouts, table.entry({1, syn.m_user_pat1_pat2}), 10, false, true) == 244,
          "UserPat1Pat2(10) under GC stress != 244");
    check(run_ordinary_i32(table, layouts, table.entry({1, syn.m_user_pat1_pat2}), 0) == 94,
          "UserPat1Pat2(0) != 94");
    check(run_ordinary_i32(table, layouts, table.entry({1, syn.m_user_mode_b_entry}), 5, true, false) == 170,
          "UserModeBEntry(5) != 170");
    check(run_ordinary_i32(table, layouts, table.entry({1, syn.m_user_mode_b_entry}), 5, false, true) == 170,
          "UserModeBEntry(5) under GC stress != 170");
    check(run_ordinary_i32(table, layouts, table.entry({1, syn.m_user_mode_b_entry}), 0) == 50,
          "UserModeBEntry(0) != 50");

    // In-bounds vs OOB runtime AddressAdd checks:
    check(run_ordinary_i32(table, layouts, table.entry({1, syn.m_user_oob_add}), 3) == 77,
          "UserOobAdd(3) != 77");
    rejects_any_step([&] {
        (void)run_ordinary_i32(table, layouts, table.entry({1, syn.m_user_oob_add}), 4);
    }, Error::BadArgument);
    rejects_any_step([&] {
        (void)run_ordinary_i32(table, layouts, table.entry({1, syn.m_user_oob_add}), -1);
    }, Error::BadArgument);

    // Monotonic StructFieldTailView slice: in-bounds [0..2] OK, backward -1 and OOB 3 rejected!
    check(run_ordinary_i32(table, layouts, table.entry({1, syn.m_user_back_sub}), 0) == 22,
          "UserBackSub(0) != 22");
    check(run_ordinary_i32(table, layouts, table.entry({1, syn.m_user_back_sub}), 2) == 44,
          "UserBackSub(2) != 44");
    rejects_any_step([&] {
        (void)run_ordinary_i32(table, layouts, table.entry({1, syn.m_user_back_sub}), -1);
    }, Error::BadArgument);
    rejects_any_step([&] {
        (void)run_ordinary_i32(table, layouts, table.entry({1, syn.m_user_back_sub}), 3);
    }, Error::BadArgument);

    // N12: Whole-struct 16B ldobj S12 on 12B S16::U1 slice rejected at runtime by indirect()!
    rejects_any_step([&] {
        (void)run_ordinary_i32(table, layouts, table.entry({1, syn.m_neg_ldobj_narrow}), 0);
    }, Error::BadArgument);

    // --- Part 3B: Stage 8 Static Negative Controls (N1..N11) ---
    rejects([&] { (void)prepare::plan_managed(table, table.entry({1, syn.m_neg_with_ref})); });
    rejects([&] { (void)prepare::plan_managed(table, table.entry({1, syn.m_neg_with_fnptr})); });
    rejects([&] { (void)prepare::plan_managed(table, table.entry({1, syn.m_neg_byref_like})); });
    rejects([&] { (void)prepare::plan_managed(table, table.entry({1, syn.m_neg_widen_12_to_16})); });
    rejects([&] { (void)prepare::plan_managed(table, table.entry({1, syn.m_neg_oob_tail})); });
    rejects([&] { (void)prepare::plan_managed(table, table.entry({1, syn.m_neg_ret_ptr})); });
    rejects([&] { (void)prepare::plan_managed(table, table.entry({1, syn.m_neg_ptr_to_i64})); });
    rejects([&] { (void)prepare::plan_managed(table, table.entry({1, syn.m_neg_ptr_ceq})); });
    rejects([&] { (void)prepare::plan_managed(table, table.entry({1, syn.m_neg_ptr_brtrue})); });
    rejects([&] { (void)prepare::plan_managed(table, table.entry({1, syn.m_neg_store_static})); });
    rejects([&] { (void)prepare::plan_managed(table, table.entry({1, syn.m_user_helper16})); });
    rejects([&] { (void)prepare::plan_managed(table, table.entry({1, syn.m_neg_uninit_convu})); });
    rejects([&] { (void)prepare::plan_managed(table, table.entry({1, syn.m_neg_uninit_ptr_arg})); });

    // --- Part 3C: Publication-Time & Runtime Tamper Controls (T1 & T2) ---
    {
        // T1a: Forged CallPlan AddressCast targeting System.Object (Ref) rejected by compile_calls!
        auto forged = prepare::plan_managed(table, table.entry({1, syn.m_user_pat1_pat2}));
        bool mutated = false;
        const auto obj_t = table.core_type("Object");
        for (auto& m : forged.methods) {
            for (auto& s : m.checked.sites) {
                if (s.op == ir::ManagedOp::AddressCast) {
                    s.result = {ir::Kind::ByRef, obj_t, false};
                    mutated = true;
                    break;
                }
            }
            if (mutated) break;
        }
        check(mutated, "no AddressCast site found to tamper");
        vm::StaticState statics;
        rejects_any_step([&] { (void)runtime::compile_calls(forged, statics); }, Error::Unsupported);
    }
    {
        // T1b: Runtime vm::execute_object AddressCast targeting WithRef (struct with GC ref) rejected!
        const auto entry_id = table.entry({1, syn.m_user_pat1_pat2});
        const auto with_ref_id = table.bind_type_token(entry_id, syn.td_with_ref);
        vm::ManagedHeap mheap(table, layouts);
        vm::CallStack stack(4, 64, 16);
        stack.enter_typed({entry_id, syn.m_user_pat1_pat2, 4, 0});
        vm::ManagedValues values(stack, mheap.heap());
        values.push();
        const auto u32_t = table.primitive(9);
        values.set_bits(0, 42);
        values.set_address(1, values.local(0, layouts.storage(u32_t)));
        ir::ManagedSite cast_site{};
        cast_site.op = ir::ManagedOp::AddressCast;
        cast_site.source = 1;
        cast_site.destination = 2;
        cast_site.count = 1;
        cast_site.result = {ir::Kind::ByRef, with_ref_id, false};
        rejects_any_step([&] {
            vm::execute_object(cast_site, values, mheap, layouts);
        }, Error::Unsupported);
    }
    {
        // T2: Forged CallPlan StructFieldTailView with initonly field rejected by compile_calls!
        auto forged = prepare::plan_managed(table, table.entry({1, syn.m_user_pat1_pat2}));
        const auto entry_id = table.entry({1, syn.m_user_pat1_pat2});
        const auto ro_fid = table.bind_field(entry_id, syn.f_ro_u1);
        bool mutated = false;
        for (auto& m : forged.methods) {
            for (auto& s : m.checked.sites) {
                if (s.binding.service == static_cast<Index>(Service::StructFieldTailView)) {
                    s.binding.symbol = ro_fid;
                    mutated = true;
                    break;
                }
            }
            if (mutated) break;
        }
        check(mutated, "no StructFieldTailView site found to tamper");
        vm::StaticState statics;
        rejects_any_step([&] { (void)runtime::compile_calls(forged, statics); }, Error::Unsupported);
    }

    // --- Part 4: #989 Stage 11.2B Security & Anti-Tamper Regression Suite ---
    const auto entry_ref = table.entry({1, syn.m_user_pat1_pat2});
    const auto tid_with_ref = table.bind_type_token(entry_ref, syn.td_with_ref);
    const auto tid_with_fn = table.bind_type_token(entry_ref, syn.td_with_fn);
    const auto tid_pad_int = table.bind_type_token(entry_ref, syn.td_pad_interior);
    const auto tid_pad_trl = table.bind_type_token(entry_ref, syn.td_pad_trailing);
    const auto tid_auto = table.bind_type_token(entry_ref, syn.td_auto_struct);
    const auto tid_outer_hole = table.bind_type_token(entry_ref, syn.td_outer_pad_hole);
    const auto tid_vtuple = table.bind_type(entry_ref, syn.ts_vtuple_u32_u32);
    const auto tid_rah = table.core_type("RuntimeArgumentHandle");

    // DEFECT-1 & DEFECT-4 active span invariants:
    check(prepare::plain_unmanaged_active_span(table, layouts, tid_pad_int) == 0u,
          "PadInterior must have active span 0");
    check(prepare::plain_unmanaged_active_span(table, layouts, tid_pad_trl) == 5u,
          "PadTrailing active span != 5");
    check(prepare::plain_unmanaged_active_span(table, layouts, tid_auto) == 0u,
          "AutoStruct must have active span 0");
    check(prepare::plain_unmanaged_active_span(table, layouts, tid_outer_hole) == 0u,
          "OuterPadHole must have active span 0");
    check(prepare::plain_unmanaged_active_span(table, layouts, tid_vtuple) == 0u,
          "Generic ValueTuple<uint,uint> must have active span 0");
    check(prepare::plain_unmanaged_active_span(table, layouts, tid_rah) == 0u,
          "RuntimeArgumentHandle must have active span 0");

    // PoC1A (validate_forbid_raw_bytes on StructFieldTailView) + PoC1C (Auto) + PoC1D (InteriorPad) + PoC1F (Generic):
    rejects([&] { (void)prepare::plan_managed(table, table.entry({1, syn.m_poc1a_forbid_tail})); });
    rejects([&] { (void)prepare::plan_managed(table, table.entry({1, syn.m_poc1a_forbid_interior})); });
    rejects([&] { (void)prepare::plan_managed(table, table.entry({1, syn.m_poc1c_auto_layout})); });
    rejects([&] { (void)prepare::plan_managed(table, table.entry({1, syn.m_poc1d_interior_pad})); });
    rejects([&] { (void)prepare::plan_managed(table, table.entry({1, syn.m_poc1f_generic_tail})); });

    // PoC1B / PoC1B2 / PoC1B3 (runtime trailing-padding clamping at AddressCast & StructFieldTailView):
    check(run_ordinary_i32(table, layouts, table.entry({1, syn.m_poc1b_trailing_uint}), 0) == 0x11223344,
          "PoC1B in-bounds p[0] failed");
    rejects_any_step([&] {
        (void)run_ordinary_i32(table, layouts, table.entry({1, syn.m_poc1b_trailing_uint}), 1);
    }, Error::BadArgument);
    check(run_ordinary_i32(table, layouts, table.entry({1, syn.m_poc1b2_trailing_byte}), 0) == 0x44,
          "PoC1B2 byte[0] failed");
    check(run_ordinary_i32(table, layouts, table.entry({1, syn.m_poc1b2_trailing_byte}), 4) == 0x55,
          "PoC1B2 byte[4] failed");
    rejects_any_step([&] {
        (void)run_ordinary_i32(table, layouts, table.entry({1, syn.m_poc1b2_trailing_byte}), 5);
    }, Error::BadArgument);
    rejects_any_step([&] {
        (void)run_ordinary_i32(table, layouts, table.entry({1, syn.m_poc1b2_trailing_byte}), 7);
    }, Error::BadArgument);
    check(run_ordinary_i32(table, layouts, table.entry({1, syn.m_poc1b3_trailing_tail}), 0) == 0x11223344,
          "PoC1B3 tail p[0] failed");
    rejects_any_step([&] {
        (void)run_ordinary_i32(table, layouts, table.entry({1, syn.m_poc1b3_trailing_tail}), 1);
    }, Error::BadArgument);

    // DEFECT-2 PoC2A: !plan.instances rejected for ALL 6 Address* ops in compile_calls!
    {
        auto forged = prepare::plan_managed(table, table.entry({1, syn.m_user_pat1_pat2}));
        forged.instances = nullptr;
        vm::StaticState statics;
        rejects_any_step([&] { (void)runtime::compile_calls(forged, statics); }, Error::Unsupported);
    }
    {
        // Minimal synthetic CallPlan with instances == nullptr for each of the 6 Address* ops:
        const auto u32_t = table.primitive(9);
        const auto nint_t = table.primitive(0x18);
        const ir::ManagedOp ops[] = {
            ir::ManagedOp::AddressNull, ir::ManagedOp::AddressCast,
            ir::ManagedOp::AddressScale, ir::ManagedOp::AddressAdd,
            ir::ManagedOp::AddressSub, ir::ManagedOp::AddressLoad
        };
        for (const auto op : ops) {
            prepare::CallPlan plan{};
            plan.entry = 1;
            plan.instances = nullptr;
            plan.types.push_back({1, 0, 0, false, false});
            prepare::PlannedMethod pm{};
            pm.id = 1;
            pm.owner = 1;
            pm.definition = {1, syn.m_user_pat1_pat2};
            pm.checked.argument_count = 1;
            pm.checked.local_count = 0;
            pm.checked.slot_count = 4;
            pm.checked.returns_value = true;
            ir::ManagedSite s{};
            s.op = op;
            s.il_offset = 3;
            s.source = 1;
            s.destination = 1;
            if (op == ir::ManagedOp::AddressNull) {
                s.count = 1;
                s.result = {ir::Kind::ByRef, u32_t, false};
            } else if (op == ir::ManagedOp::AddressCast) {
                s.count = 1;
                s.result = {ir::Kind::ByRef, u32_t, false};
                s.roots.push_back({1, {ir::Kind::ByRef, u32_t, false}});
            } else if (op == ir::ManagedOp::AddressScale) {
                s.count = 2;
                s.result = {ir::Kind::NativeInt, nint_t, false};
            } else if (op == ir::ManagedOp::AddressAdd || op == ir::ManagedOp::AddressSub) {
                s.count = 2;
                s.result = {ir::Kind::ByRef, u32_t, false};
                s.binding.value = {ir::Kind::I32, 0, false};
                s.roots.push_back({1, {ir::Kind::ByRef, u32_t, false}});
            } else {
                s.count = 1;
                s.result = {ir::Kind::I32, u32_t, false};
                s.binding.owner = {ir::Kind::ByRef, u32_t, true};
                s.binding.value = {ir::Kind::I32, u32_t, false};
                s.roots.push_back({1, {ir::Kind::ByRef, u32_t, true}});
            }
            pm.checked.sites.push_back(s);
            pm.checked.instructions.push_back({ir::Op::Nop, 0, 0, 0, 0});
            pm.checked.instructions.push_back({ir::Op::Managed, s.source, 0, s.count, 3});
            pm.checked.instructions.push_back({ir::Op::Ret, 0, 0, 0, 6});
            plan.methods.push_back(std::move(pm));
            vm::StaticState statics;
            rejects_any_step([&] { (void)runtime::compile_calls(plan, statics); }, Error::Unsupported);
        }
    }

    // Direct valid_address_cast_site positive & tamper matrix (ConvU stack-form + Ldarg Mode B load-form):
    {
        const auto plan = prepare::plan_managed(table, table.entry({1, syn.m_user_mode_b_entry}));
        const auto helper_id = table.entry({1, syn.m_user_helper16});
        const auto entry_id = table.entry({1, syn.m_user_mode_b_entry});
        const auto helper_def = table.method(helper_id).definition;
        const auto entry_def = table.method(entry_id).definition;
        bool saw_convu = false;
        bool saw_ldarg = false;
        for (const auto& m : plan.methods) {
            if (m.id != helper_id) continue;
            for (const auto& s : m.checked.sites) {
                if (s.op != ir::ManagedOp::AddressCast) continue;
                const Index frame = m.checked.argument_count + m.checked.local_count;
                if (s.source == s.destination && s.source >= frame) {
                    saw_convu = true;
                    check(prepare::valid_address_cast_site(table, helper_id, helper_def, m.checked, s, false),
                          "genuine ConvU AddressCast rejected");
                    check(!prepare::valid_address_cast_site(table, helper_id, entry_def, m.checked, s, false),
                          "ConvU AddressCast accepted mismatched caller_definition");
                    auto bad_off = s;
                    bad_off.il_offset = 0;
                    check(!prepare::valid_address_cast_site(table, helper_id, helper_def, m.checked, bad_off, false),
                          "ConvU AddressCast accepted non-ConvU offset");
                    auto bad_ro = s;
                    for (auto& r : bad_ro.roots) {
                        if (r.slot == bad_ro.source) r.value.readonly_byref = true;
                    }
                    bad_ro.result.readonly_byref = false;
                    check(!prepare::valid_address_cast_site(table, helper_id, helper_def, m.checked, bad_ro, false),
                          "ConvU AddressCast accepted readonly weakening");
                } else if (s.source < m.checked.argument_count && s.destination >= frame) {
                    saw_ldarg = true;
                    check(prepare::valid_address_cast_site(table, helper_id, helper_def, m.checked, s, false),
                          "genuine Ldarg Mode B AddressCast rejected");
                    check(!prepare::valid_address_cast_site(table, helper_id, helper_def, m.checked, s, true),
                          "Ldarg Mode B AddressCast accepted entry==true");
                }
            }
        }
        check(saw_convu && saw_ldarg, "missing ConvU or Ldarg AddressCast in Helper16");
    }

    // DEFECT-2 PoC2B1/2B2/2B2c: Forged AddressCast targeting WithRef / WithFnPtr / Auto / PadInterior / RAH rejected at compile_calls!
    for (const auto bad_target : {tid_with_ref, tid_with_fn, tid_auto, tid_pad_int, tid_rah}) {
        auto forged = prepare::plan_managed(table, table.entry({1, syn.m_user_pat1_pat2}));
        bool mutated = false;
        for (auto& m : forged.methods) {
            for (auto& s : m.checked.sites) {
                if (s.op == ir::ManagedOp::AddressCast) {
                    s.result = {ir::Kind::ByRef, bad_target, false};
                    mutated = true;
                    break;
                }
            }
            if (mutated) break;
        }
        check(mutated, "no AddressCast site found for PoC2B");
        vm::StaticState statics;
        rejects_any_step([&] { (void)runtime::compile_calls(forged, statics); }, Error::Unsupported);
    }

    // DEFECT-2 PoC2B3: SafeCopyTarget(ref int) mutating Copy on ldarg.0 -> load-form AddressCast rejected at compile_calls!
    {
        auto forged = prepare::plan_managed(table, table.entry({1, syn.m_poc2b3_safe_copy_entry}));
        const auto tgt_id = table.entry({1, syn.m_poc2b3_safe_copy_tgt});
        const auto u32_t = table.primitive(9);
        bool mutated = false;
        for (auto& m : forged.methods) {
            if (m.id != tgt_id) continue;
            for (auto& s : m.checked.sites) {
                if (s.op == ir::ManagedOp::Copy) {
                    s.op = ir::ManagedOp::AddressCast;
                    s.result = {ir::Kind::ByRef, u32_t, false};
                    mutated = true;
                    break;
                }
            }
        }
        check(mutated, "no Copy site found in SafeCopyTarget for PoC2B3");
        vm::StaticState statics;
        rejects_any_step([&] { (void)runtime::compile_calls(forged, statics); }, Error::Unsupported);
    }

    // DEFECT-2 PoC2C: Direct vm::execute_object AddressCast rejects RuntimeArgumentHandle / WithFnPtr / Auto / PadInterior (even on null)!
    for (const auto bad_target : {tid_rah, tid_with_ref, tid_with_fn, tid_auto, tid_pad_int}) {
        vm::ManagedHeap mheap(table, layouts);
        vm::CallStack stack(4, 64, 16);
        stack.enter_typed({entry_ref, syn.m_user_pat1_pat2, 4, 0});
        vm::ManagedValues values(stack, mheap.heap());
        values.push();
        values.set_address(1, values.null_address());
        ir::ManagedSite cast_site{};
        cast_site.op = ir::ManagedOp::AddressCast;
        cast_site.source = 1;
        cast_site.destination = 2;
        cast_site.count = 1;
        cast_site.result = {ir::Kind::ByRef, bad_target, false};
        rejects_any_step([&] {
            vm::execute_object(cast_site, values, mheap, layouts);
        }, Error::Unsupported);
    }

    // DEFECT-3 PoC3A: Forged StructFieldTailView on WithRef::Val and WithFnPtr::Val rejected at compile_calls!
    for (const U32 m_tok : {syn.m_poc3a_safe_with_ref, syn.m_poc3a_safe_with_fn}) {
        auto forged = prepare::plan_managed(table, table.entry({1, m_tok}));
        bool mutated = false;
        for (auto& m : forged.methods) {
            for (auto& s : m.checked.sites) {
                if (s.op == ir::ManagedOp::FieldAddress) {
                    s.binding.service = static_cast<Index>(Service::StructFieldTailView);
                    mutated = true;
                    break;
                }
            }
            if (mutated) break;
        }
        check(mutated, "no FieldAddress site found for PoC3A");
        vm::StaticState statics;
        rejects_any_step([&] { (void)runtime::compile_calls(forged, statics); }, Error::Unsupported);
    }

    // DEFECT-3 PoC3B: Forged StructFieldTailView on ordinary S16[] element ldflda (ZERO conv.u) rejected at compile_calls!
    {
        auto forged = prepare::plan_managed(table, table.entry({1, syn.m_poc3b_safe_array_elem}));
        bool mutated = false;
        for (auto& m : forged.methods) {
            for (auto& s : m.checked.sites) {
                if (s.op == ir::ManagedOp::FieldAddress) {
                    s.binding.service = static_cast<Index>(Service::StructFieldTailView);
                    mutated = true;
                    break;
                }
            }
            if (mutated) break;
        }
        check(mutated, "no FieldAddress site found for PoC3B");
        vm::StaticState statics;
        rejects_any_step([&] { (void)runtime::compile_calls(forged, statics); }, Error::Unsupported);
    }
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::fprintf(stderr, "usage: %s <System.Private.CoreLib.dll>\n", argv[0]);
        return 2;
    }
    try {
        const auto core_buf = read_file(argv[1]);
        run_corelib_deccalc_matrix(core_buf);
        run_synthetic_and_live_decimal(core_buf);
        std::printf("PASS stack_struct_view_test\n");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "FAIL stack_struct_view_test: err=%d tok=0x%08x il=0x%x reason=%s\n",
                     static_cast<int>(failure.code), failure.token, failure.il_offset,
                     failure.reason ? failure.reason : "");
        return 1;
    } catch (const std::exception& ex) {
        std::fprintf(stderr, "FAIL stack_struct_view_test: %s\n", ex.what());
        return 1;
    }
}
