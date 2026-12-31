#include "aot/managed_ir.h"
#include "base/floating.h"
#include "il/facts.h"
#include "il/verify.h"
#include "interp/slot_code.h"
#include "interp/slot_machine.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <vector>

namespace {

using namespace novaclr;
using ir::Fact;
using ir::FactKind;
using ir::Kind;
using ir::ManagedBinding;
using ir::ManagedOp;
using ir::Op;
using ir::ValueType;
using Body = std::vector<std::uint8_t>;

constexpr ValueType i32{Kind::I32, 1};
constexpr ValueType f32{Kind::F32, 3};
constexpr ValueType f64{Kind::F64, 4};

void check(bool ok, const char* reason, int line) {
    if (!ok) {
        std::fprintf(stderr, "float_facts_test failed at line %d: %s\n", line, reason);
        std::exit(EXIT_FAILURE);
    }
}

#define CHECK(cond, msg) check((cond), (msg), __LINE__)

Fact make_i32(std::uint32_t bits) noexcept {
    return {FactKind::I32, bits};
}

Fact make_f32(std::uint32_t bits) noexcept {
    return {FactKind::F32, bits};
}

Fact make_f32_val(float v) noexcept {
    return make_f32(static_cast<std::uint32_t>(floating::pack(v)));
}

Fact make_f64(std::uint64_t bits) noexcept {
    Fact out{FactKind::F64, static_cast<std::uint32_t>(bits)};
    out.high_bits = static_cast<std::uint32_t>(bits >> 32);
    return out;
}

Fact make_f64_val(double v) noexcept {
    return make_f64(floating::pack(v));
}

void push_u32(Body& out, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) {
        out.push_back(static_cast<std::uint8_t>((v >> (i * 8)) & 0xffu));
    }
}

void push_u64(Body& out, std::uint64_t v) {
    for (int i = 0; i < 8; ++i) {
        out.push_back(static_cast<std::uint8_t>((v >> (i * 8)) & 0xffu));
    }
}

void test_meet_bit_exactness() {
    const Fact pos_zero32 = make_f32(0x00000000u);
    const Fact neg_zero32 = make_f32(0x80000000u);
    const Fact qnan32_a = make_f32(0x7fc00000u);
    const Fact qnan32_b = make_f32(0x7fc00001u);
    const Fact snan32 = make_f32(0x7f800001u);
    const Fact two32 = make_f32_val(2.0f);

    CHECK(ir::meet_fact(pos_zero32, pos_zero32) == pos_zero32, "+0.0f meets itself");
    CHECK(ir::meet_fact(neg_zero32, neg_zero32) == neg_zero32, "-0.0f meets itself");
    CHECK(ir::meet_fact(pos_zero32, neg_zero32).kind == FactKind::Unknown, "+0.0f and -0.0f must not conflate");
    CHECK(ir::meet_fact(qnan32_a, qnan32_a) == qnan32_a, "identical qNaN32 meets itself");
    CHECK(ir::meet_fact(qnan32_a, qnan32_b).kind == FactKind::Unknown, "distinct qNaN32 payloads must not conflate");
    CHECK(ir::meet_fact(qnan32_a, snan32).kind == FactKind::Unknown, "qNaN32 and sNaN32 must not conflate");
    CHECK(ir::meet_fact(two32, make_f32_val(31.0f)).kind == FactKind::Unknown, "distinct floats meet Unknown");

    const Fact pos_zero64 = make_f64(UINT64_C(0x0000000000000000));
    const Fact neg_zero64 = make_f64(UINT64_C(0x8000000000000000));
    const Fact qnan64_a = make_f64(UINT64_C(0x7ff8000000000000));
    const Fact qnan64_b = make_f64(UINT64_C(0x7ff8000000000001));
    const Fact snan64 = make_f64(UINT64_C(0x7ff0000000000001));
    const Fact hi_a = make_f64(UINT64_C(0x4000000012345678));
    const Fact hi_b = make_f64(UINT64_C(0x4001000012345678));

    CHECK(ir::meet_fact(pos_zero64, pos_zero64) == pos_zero64, "+0.0 meets itself");
    CHECK(ir::meet_fact(neg_zero64, neg_zero64) == neg_zero64, "-0.0 meets itself");
    CHECK(ir::meet_fact(pos_zero64, neg_zero64).kind == FactKind::Unknown, "+0.0 and -0.0 must not conflate");
    CHECK(ir::meet_fact(qnan64_a, qnan64_a) == qnan64_a, "identical qNaN64 meets itself");
    CHECK(ir::meet_fact(qnan64_a, qnan64_b).kind == FactKind::Unknown, "distinct qNaN64 payloads must not conflate");
    CHECK(ir::meet_fact(qnan64_a, snan64).kind == FactKind::Unknown, "qNaN64 and sNaN64 must not conflate");
    CHECK(!(hi_a == hi_b) && ir::meet_fact(hi_a, hi_b).kind == FactKind::Unknown, "high_bits must distinguish F64");
    CHECK(ir::meet_fact(pos_zero32, pos_zero64).kind == FactKind::Unknown, "F32 and F64 must not conflate");
    CHECK(ir::meet_fact(pos_zero32, make_i32(0)).kind == FactKind::Unknown, "F32 and I32 must not conflate");
    CHECK(ir::meet_fact(pos_zero64, Fact{FactKind::Null}).kind == FactKind::Unknown, "F64 and Null must not conflate");
}

void check_all_branches_f32(Fact a_fact, Fact b_fact, float a, float b) {
    CHECK(il::branch_taken(Op::BeqF32, a_fact, b_fact) == (a == b), "BeqF32");
    CHECK(il::branch_taken(Op::BneUnF32, a_fact, b_fact) == (a != b), "BneUnF32");
    CHECK(il::branch_taken(Op::BgeF32, a_fact, b_fact) == (a >= b), "BgeF32");
    CHECK(il::branch_taken(Op::BgeUnF32, a_fact, b_fact) == !(a < b), "BgeUnF32");
    CHECK(il::branch_taken(Op::BgtF32, a_fact, b_fact) == (a > b), "BgtF32");
    CHECK(il::branch_taken(Op::BgtUnF32, a_fact, b_fact) == !(a <= b), "BgtUnF32");
    CHECK(il::branch_taken(Op::BleF32, a_fact, b_fact) == (a <= b), "BleF32");
    CHECK(il::branch_taken(Op::BleUnF32, a_fact, b_fact) == !(a > b), "BleUnF32");
    CHECK(il::branch_taken(Op::BltF32, a_fact, b_fact) == (a < b), "BltF32");
    CHECK(il::branch_taken(Op::BltUnF32, a_fact, b_fact) == !(a >= b), "BltUnF32");

    CHECK(il::fold(Op::CeqF32, a_fact, b_fact) == make_i32(a == b ? 1u : 0u), "CeqF32");
    CHECK(il::fold(Op::CgtF32, a_fact, b_fact) == make_i32(a > b ? 1u : 0u), "CgtF32");
    CHECK(il::fold(Op::CgtUnF32, a_fact, b_fact) == make_i32(!(a <= b) ? 1u : 0u), "CgtUnF32");
    CHECK(il::fold(Op::CltF32, a_fact, b_fact) == make_i32(a < b ? 1u : 0u), "CltF32");
    CHECK(il::fold(Op::CltUnF32, a_fact, b_fact) == make_i32(!(a >= b) ? 1u : 0u), "CltUnF32");
}

void check_all_branches_f64(Fact a_fact, Fact b_fact, double a, double b) {
    CHECK(il::branch_taken(Op::BeqF64, a_fact, b_fact) == (a == b), "BeqF64");
    CHECK(il::branch_taken(Op::BneUnF64, a_fact, b_fact) == (a != b), "BneUnF64");
    CHECK(il::branch_taken(Op::BgeF64, a_fact, b_fact) == (a >= b), "BgeF64");
    CHECK(il::branch_taken(Op::BgeUnF64, a_fact, b_fact) == !(a < b), "BgeUnF64");
    CHECK(il::branch_taken(Op::BgtF64, a_fact, b_fact) == (a > b), "BgtF64");
    CHECK(il::branch_taken(Op::BgtUnF64, a_fact, b_fact) == !(a <= b), "BgtUnF64");
    CHECK(il::branch_taken(Op::BleF64, a_fact, b_fact) == (a <= b), "BleF64");
    CHECK(il::branch_taken(Op::BleUnF64, a_fact, b_fact) == !(a > b), "BleUnF64");
    CHECK(il::branch_taken(Op::BltF64, a_fact, b_fact) == (a < b), "BltF64");
    CHECK(il::branch_taken(Op::BltUnF64, a_fact, b_fact) == !(a >= b), "BltUnF64");

    CHECK(il::fold(Op::CeqF64, a_fact, b_fact) == make_i32(a == b ? 1u : 0u), "CeqF64");
    CHECK(il::fold(Op::CgtF64, a_fact, b_fact) == make_i32(a > b ? 1u : 0u), "CgtF64");
    CHECK(il::fold(Op::CgtUnF64, a_fact, b_fact) == make_i32(!(a <= b) ? 1u : 0u), "CgtUnF64");
    CHECK(il::fold(Op::CltF64, a_fact, b_fact) == make_i32(a < b ? 1u : 0u), "CltF64");
    CHECK(il::fold(Op::CltUnF64, a_fact, b_fact) == make_i32(!(a >= b) ? 1u : 0u), "CltUnF64");
}

void test_branches_and_fold() {
    const std::uint32_t f32_samples[] = {
        0x00000000u, // +0.0f
        0x80000000u, // -0.0f
        0x00000001u, // min subnormal
        0x40000000u, // 2.0f
        0x41f80000u, // 31.0f
        0x7f800000u, // +Inf
        0xff800000u, // -Inf
        0x7fc00000u, // qNaN
        0x7f800001u, // sNaN
        0xffc01234u, // -qNaN
    };
    for (auto ab : f32_samples) {
        for (auto bb : f32_samples) {
            check_all_branches_f32(make_f32(ab), make_f32(bb),
                                   floating::unpack<float>(ab), floating::unpack<float>(bb));
        }
    }

    const std::uint64_t f64_samples[] = {
        UINT64_C(0x0000000000000000), // +0.0
        UINT64_C(0x8000000000000000), // -0.0
        UINT64_C(0x0000000000000001), // min subnormal
        UINT64_C(0x4000000000000000), // 2.0
        UINT64_C(0x403f000000000000), // 31.0
        UINT64_C(0x7ff0000000000000), // +Inf
        UINT64_C(0xfff0000000000000), // -Inf
        UINT64_C(0x7ff8000000000000), // qNaN
        UINT64_C(0x7ff0000000000001), // sNaN
        UINT64_C(0xfff8000012345678), // -qNaN
    };
    for (auto ab : f64_samples) {
        for (auto bb : f64_samples) {
            check_all_branches_f64(make_f64(ab), make_f64(bb),
                                   floating::unpack<double>(ab), floating::unpack<double>(bb));
        }
    }

    // Mixed precision F32F64 and F64F32.
    const Fact f32_16m = make_f32_val(16777216.0f);
    const Fact f64_16m1 = make_f64_val(16777217.0);
    const Fact f32_nan = make_f32(0x7fc00000u);
    CHECK(il::branch_taken(Op::BltF32F64, f32_16m, f64_16m1) == true, "BltF32F64");
    CHECK(il::branch_taken(Op::BgtF64F32, f64_16m1, f32_16m) == true, "BgtF64F32");
    CHECK(il::branch_taken(Op::BleUnF32F64, f32_nan, f64_16m1) == true, "BleUnF32F64 NaN");
    CHECK(il::branch_taken(Op::BleF32F64, f32_nan, f64_16m1) == false, "BleF32F64 NaN");
    CHECK(il::fold(Op::CltF32F64, f32_16m, f64_16m1) == make_i32(1u), "CltF32F64");
    CHECK(il::fold(Op::CgtUnF64F32, f64_16m1, f32_nan) == make_i32(1u), "CgtUnF64F32 NaN");

    // Negation preserves exact bit payload and flips only sign bit.
    CHECK(il::fold(Op::NegF32, make_f32(0x00000000u)) == make_f32(0x80000000u), "NegF32 +0 -> -0");
    CHECK(il::fold(Op::NegF32, make_f32(0x80000000u)) == make_f32(0x00000000u), "NegF32 -0 -> +0");
    CHECK(il::fold(Op::NegF32, make_f32(0x7fc01234u)) == make_f32(0xffc01234u), "NegF32 NaN payload");
    CHECK(il::fold(Op::NegF64, make_f64(UINT64_C(0x0000000000000000))) ==
          make_f64(UINT64_C(0x8000000000000000)), "NegF64 +0 -> -0");
    CHECK(il::fold(Op::NegF64, make_f64(UINT64_C(0x7ff8123456789abc))) ==
          make_f64(UINT64_C(0xfff8123456789abc)), "NegF64 NaN payload");

    // Width conversions: exact for non-NaN, Unknown for NaN.
    CHECK(il::fold(Op::F32ToF64, make_f32_val(1.5f)) == make_f64_val(1.5), "F32ToF64 1.5");
    CHECK(il::fold(Op::F32ToF64, make_f32(0x80000000u)) == make_f64(UINT64_C(0x8000000000000000)),
          "F32ToF64 -0");
    CHECK(il::fold(Op::F32ToF64, make_f32(0x7fc00000u)).kind == FactKind::Unknown, "F32ToF64 NaN stays Unknown");
    CHECK(il::fold(Op::F64ToF32, make_f64_val(1.5)) == make_f32_val(1.5f), "F64ToF32 1.5");
    CHECK(il::fold(Op::F64ToF32, make_f64(UINT64_C(0x8000000000000000))) == make_f32(0x80000000u),
          "F64ToF32 -0");
    CHECK(il::fold(Op::F64ToF32, make_f64(UINT64_C(0x7ff8000000000000))).kind == FactKind::Unknown,
          "F64ToF32 NaN stays Unknown");

    // Strict domain isolation negative controls.
    Fact bad_f32 = make_f32(0x40000000u);
    bad_f32.high_bits = 1;
    CHECK(!il::branch_taken(Op::BeqF32, bad_f32, make_f32(0x40000000u)).has_value(), "malformed F32 high_bits rejected");
    CHECK(!il::branch_taken(Op::BeqF32, make_f64_val(2.0), make_f64_val(2.0)).has_value(), "F64 into BeqF32 rejected");
    CHECK(!il::branch_taken(Op::BeqF64, make_f32_val(2.0f), make_f32_val(2.0f)).has_value(), "F32 into BeqF64 rejected");
    CHECK(!il::branch_taken(Op::Beq, make_f32_val(0.0f), make_f32_val(0.0f)).has_value(), "F32 into integer Beq rejected");
    CHECK(!il::branch_taken(Op::Brtrue, make_f32_val(1.0f), {}).has_value(), "F32 into Brtrue rejected");
    CHECK(!il::branch_taken(Op::Brfalse, make_f64_val(0.0), {}).has_value(), "F64 into Brfalse rejected");
    CHECK(!il::branch_taken(Op::BeqF32, make_i32(0), make_i32(0)).has_value(),
          "I32 into BeqF32 rejected");
    CHECK(il::fold(Op::AddF64, make_f64_val(2.0), make_f64_val(3.0)).kind == FactKind::Unknown,
          "arithmetic AddF64 stays Unknown");

#if defined(_M_X64) || defined(__x86_64__)
    // Verify DAZ/FTZ host MXCSR cannot corrupt subnormal comparisons or promotions.
    const unsigned saved = _mm_getcsr();
    _mm_setcsr(saved | 0x8040u); // FTZ | DAZ
    const Fact sub32 = make_f32(0x00000001u);
    const auto cmp_res = il::branch_taken(Op::BgtF32, sub32, make_f32(0x00000000u));
    const auto prom_res = il::fold(Op::F32ToF64, sub32);
    _mm_setcsr(saved);
    CHECK(cmp_res == true, "subnormal > 0.0f must hold even under host DAZ/FTZ");
    CHECK(prom_res == make_f64_val(static_cast<double>(floating::unpack<float>(0x00000001u))),
          "subnormal F32ToF64 must remain exact under host DAZ/FTZ");
#endif
}

ir::CheckedMethod verify_clamp(const Body& body, ValueType T, std::vector<Fact> arg_facts,
                               int* bound_calls = nullptr) {
    il::ManagedInput input;
    input.arguments = {T, T, T};
    input.result = T;
    input.argument_facts = std::move(arg_facts);
    input.bind = [](void* ctx, ManagedOp op, std::uint32_t token, std::uint32_t) {
        CHECK(op == ManagedOp::Call && token == 0x06000001u, "unexpected bind site");
        if (ctx) {
            ++(*static_cast<int*>(ctx));
        }
        ManagedBinding b{};
        b.symbol = 99;
        return b;
    };
    input.bind_signature = [](void*, ManagedOp op, std::uint32_t token, std::uint32_t) {
        CHECK(op == ManagedOp::Call && token == 0x06000001u, "unexpected sig bind site");
        ManagedBinding b{};
        b.symbol = 99;
        return b;
    };
    return il::verify({{body.data(), static_cast<std::uint32_t>(body.size())},
                       3, 0, 4, true, true, bound_calls, nullptr, &input});
}

void test_clamp_pruning_and_execution() {
    // Exact Math.Clamp(T value, T min, T max) IL shape:
    //   IL_0000: ldarg.1; ldarg.2; ble.un.s IL_000a
    //   IL_0004: call 0x06000001 (ThrowMinMax)
    //   IL_0009: nop (fallthrough sentinel) -> wait: 1+1+2+5 = 9 -> target IL_0009!
    //   IL_0009: ldarg.0; ldarg.1; bge.un.s IL_000f; ldarg.1; ret
    //   IL_000f: ldarg.0; ldarg.2; ble.un.s IL_0015; ldarg.2; ret
    //   IL_0015: ldarg.0; ret
    const Body clamp_body{
        0x03, 0x04, 0x36, 0x05,                   // ldarg.1, ldarg.2, ble.un.s +5 (to IL_0009)
        0x28, 0x01, 0x00, 0x00, 0x06,             // call 0x06000001 (ThrowMinMax)
        0x02, 0x03, 0x34, 0x02, 0x03, 0x2a,       // ldarg.0, ldarg.1, bge.un.s +2, ldarg.1, ret
        0x02, 0x04, 0x36, 0x02, 0x04, 0x2a,       // ldarg.0, ldarg.2, ble.un.s +2, ldarg.2, ret
        0x02, 0x2a                                // ldarg.0, ret
    };

    // 1. Valid constant F64 (2.0, 31.0): ThrowMinMax call is pruned & never bound!
    {
        int calls = 0;
        const auto m = verify_clamp(clamp_body, f64, {{}, make_f64_val(2.0), make_f64_val(31.0)}, &calls);
        CHECK(calls == 0, "valid F64 Clamp must prune ThrowMinMax call");
        CHECK(m.proofs.size() == 1 && m.proofs[0].op == Op::BleUnF64 && m.proofs[0].taken,
              "expected taken BleUnF64 proof");
        const auto code = interp::encode(m);
        interp::verify_encoding(m, code);
        auto run_one = [&](double x) {
            std::vector<std::uint64_t> slots(code.slot_count);
            slots[0] = floating::pack(x);
            slots[1] = floating::pack(2.0);
            slots[2] = floating::pack(31.0);
            std::uint32_t pc = 0;
            interp::Execution exec{64};
            const auto ret = interp::resume(code, slots.data(), pc, exec);
            CHECK(ret.op == Op::Managed && code.sites.at(ret.y).op == ManagedOp::Return,
                  "expected ManagedOp::Return");
            return floating::unpack<double>(slots[code.sites.at(ret.y).source]);
        };
        CHECK(run_one(-7.0) == 2.0, "F64 Clamp(-7, 2, 31) == 2");
        CHECK(run_one(10.5) == 10.5, "F64 Clamp(10.5, 2, 31) == 10.5");
        CHECK(run_one(37.0) == 31.0, "F64 Clamp(37, 2, 31) == 31");
        CHECK(std::isnan(run_one(floating::unpack<double>(UINT64_C(0x7ff8000000000000)))),
              "F64 Clamp(NaN, 2, 31) preserves NaN");
    }

    // 2. Valid constant F32 (2.0f, 31.0f): ThrowMinMax call is pruned!
    {
        int calls = 0;
        const auto m = verify_clamp(clamp_body, f32, {{}, make_f32_val(2.0f), make_f32_val(31.0f)}, &calls);
        CHECK(calls == 0, "valid F32 Clamp must prune ThrowMinMax call");
        CHECK(m.proofs.size() == 1 && m.proofs[0].op == Op::BleUnF32 && m.proofs[0].taken,
              "expected taken BleUnF32 proof");
        const auto code = interp::encode(m);
        interp::verify_encoding(m, code);
        auto run_one = [&](float x) {
            std::vector<std::uint64_t> slots(code.slot_count);
            slots[0] = floating::pack(x);
            slots[1] = floating::pack(2.0f);
            slots[2] = floating::pack(31.0f);
            std::uint32_t pc = 0;
            interp::Execution exec{64};
            const auto ret = interp::resume(code, slots.data(), pc, exec);
            CHECK(ret.op == Op::Managed && code.sites.at(ret.y).op == ManagedOp::Return,
                  "expected ManagedOp::Return");
            return floating::unpack<float>(slots[code.sites.at(ret.y).source]);
        };
        CHECK(run_one(-7.0f) == 2.0f, "F32 Clamp(-7, 2, 31) == 2");
        CHECK(run_one(10.5f) == 10.5f, "F32 Clamp(10.5, 2, 31) == 10.5");
        CHECK(run_one(37.0f) == 31.0f, "F32 Clamp(37, 2, 31) == 31");
    }

    // 3. Inverted constant F64 (31.0, 2.0): BleUnF64 is NOT taken -> ThrowMinMax stays LIVE!
    {
        int calls = 0;
        const auto m = verify_clamp(clamp_body, f64, {{}, make_f64_val(31.0), make_f64_val(2.0)}, &calls);
        CHECK(calls == 1, "inverted F64 Clamp must keep ThrowMinMax call live");
        CHECK(m.proofs.size() == 1 && m.proofs[0].op == Op::BleUnF64 && !m.proofs[0].taken,
              "expected untaken BleUnF64 proof on inverted bounds");
    }

    // 4. Ordered guard with NaN (min = qNaN, max = 31.0): ble.s (ordered <=) is NOT taken -> Throw stays LIVE!
    {
        Body ordered_guard = clamp_body;
        ordered_guard[2] = 0x31; // ble.s (ordered <=)
        int calls = 0;
        const auto m = verify_clamp(ordered_guard, f64,
                                    {{}, make_f64(UINT64_C(0x7ff8000000000000)), make_f64_val(31.0)}, &calls);
        CHECK(calls == 1, "ordered ble.s with NaN must keep Throw live");
        CHECK(m.proofs.size() == 1 && m.proofs[0].op == Op::BleF64 && !m.proofs[0].taken,
              "expected untaken BleF64 proof on NaN");
    }

    // 5. Unknown arguments -> zero proofs, Throw stays LIVE!
    {
        int calls = 0;
        const auto m = verify_clamp(clamp_body, f64, {{}, {}, {}}, &calls);
        CHECK(calls == 1 && m.proofs.empty(), "unknown args must not fold");
    }

    // 6. Kind-mismatched entry fact (I32 fact for F64 param) must be dropped, not folded!
    {
        int calls = 0;
        const auto m = verify_clamp(clamp_body, f64, {{}, Fact{FactKind::I32, 2}, Fact{FactKind::I32, 31}}, &calls);
        CHECK(calls == 1 && m.proofs.empty(), "integer facts on F64 params must be ignored");
    }
}

void test_ldc_roundtrip_and_phi() {
    // Emit LdcR8 (0x403f123456789abc) -> stloc.0 -> ldloc.0 -> call sink(double)
    // Verify exact 64-bit low+high roundtrip in site.input_facts!
    const std::uint64_t pattern = UINT64_C(0x403f123456789abc);
    Body body;
    body.push_back(0x23); // ldc.r8
    push_u64(body, pattern);
    body.push_back(0x0a); // stloc.0
    body.push_back(0x06); // ldloc.0
    body.push_back(0x28); // call 0x06000002
    push_u32(body, 0x06000002u);
    body.push_back(0x16); // ldc.i4.0
    body.push_back(0x2a); // ret

    il::ManagedInput input;
    input.locals = {f64};
    input.result = i32;
    input.bind = [](void*, ManagedOp, std::uint32_t, std::uint32_t) {
        ManagedBinding b{};
        b.symbol = 7;
        b.parameters = {f64};
        return b;
    };
    const auto m = il::verify({{body.data(), static_cast<std::uint32_t>(body.size())},
                               0, 1, 4, true, true, nullptr, nullptr, &input});
    CHECK(m.sites.size() == 1 && m.sites[0].input_facts.size() == 1, "expected 1 call fact");
    CHECK(m.sites[0].input_facts[0] == make_f64(pattern), "exact 64-bit F64 low/high roundtrip failed");

    // Address-taken float parameter (ldarga.s 0) must not retain entry constant facts.
    const Body addr_taken{
        0x0f, 0x00, 0x26,                         // ldarga.s 0, pop
        0x02, 0x03, 0x36, 0x02, 0x16, 0x2a,       // ldarg.0, ldarg.1, ble.un.s +2, ldc.i4.0, ret
        0x17, 0x2a                                // ldc.i4.1, ret
    };
    il::ManagedInput addr_in;
    addr_in.arguments = {f64, f64};
    addr_in.result = i32;
    addr_in.argument_facts = {make_f64_val(2.0), make_f64_val(31.0)};
    const auto addr_m = il::verify({{addr_taken.data(), static_cast<std::uint32_t>(addr_taken.size())},
                                    2, 0, 4, true, true, nullptr, nullptr, &addr_in});
    CHECK(addr_m.proofs.empty(), "address-taken float parameter must not fold");

    // Phi joining +0.0 and -0.0 must meet to Unknown -> subsequent branch must NOT fold!
    Body phi;
    phi.push_back(0x02); // ldarg.0 (i32)
    phi.push_back(0x2c); phi.push_back(11); // brfalse.s +11 (to ldc.r8 -0.0)
    phi.push_back(0x23); push_u64(phi, UINT64_C(0x0000000000000000)); // +0.0 (9 bytes)
    phi.push_back(0x2b); phi.push_back(9);  // br.s +9 (2 bytes -> total 11)
    phi.push_back(0x23); push_u64(phi, UINT64_C(0x8000000000000000)); // -0.0 (9 bytes)
    phi.push_back(0x23); push_u64(phi, UINT64_C(0x0000000000000000)); // +0.0
    phi.push_back(0x2e); phi.push_back(2); // beq.s +2
    phi.push_back(0x16); phi.push_back(0x2a); // ldc.i4.0; ret
    phi.push_back(0x17); phi.push_back(0x2a); // ldc.i4.1; ret

    il::ManagedInput phi_in;
    phi_in.arguments = {i32};
    phi_in.result = i32;
    const auto phi_m = il::verify({{phi.data(), static_cast<std::uint32_t>(phi.size())},
                                   1, 0, 4, true, true, nullptr, nullptr, &phi_in});
    CHECK(phi_m.proofs.empty(), "phi(+0.0, -0.0) must not fold");
}

void test_aot_managed_ir_encoding() {
    ir::CheckedMethod base;
    base.argument_count = 1;
    base.local_count = 1;
    base.slot_count = 4;
    base.locals = {{Kind::I32, 1}};
    base.instructions = {{Op::Managed, 0, 0, 1, 0}, {Op::Ret, 0, 0, 0, 5}};
    base.proofs = {{0, Op::BeqF64, {}, {}, false, 5, 5}};
    ir::ManagedSite call{};
    call.op = ManagedOp::Call;
    call.count = 1;
    call.result = {Kind::I32, 1};
    call.binding.symbol = 1;
    call.binding.value = call.result;
    call.binding.parameters = {{Kind::F64, 4}};
    call.input_facts.resize(1);
    base.sites.push_back(call);

    const auto v5 = aot::describe_managed_ir(base);
    CHECK(!v5.empty() && v5.front() == 5u, "no F64 fact must stay version 5");

    // F32 fact preserves v5 while producing a distinct encoding per bit pattern.
    auto with_f32_a = base;
    with_f32_a.proofs[0].left = make_f32(0x00000000u);
    auto with_f32_b = base;
    with_f32_b.proofs[0].left = make_f32(0x80000000u);
    const auto enc_f32_a = aot::describe_managed_ir(with_f32_a);
    const auto enc_f32_b = aot::describe_managed_ir(with_f32_b);
    CHECK(enc_f32_a.front() == 5u && enc_f32_a != v5 && enc_f32_a != enc_f32_b,
          "F32 encoding must stay v5 and distinguish +0.0f from -0.0f");

    // F64 fact bumps to version 8 and distinguishes high_bits across all 3 fact positions.
    std::set<std::vector<std::uint32_t>> seen{v5, enc_f32_a, enc_f32_b};
    for (unsigned slot = 0; slot < 3; ++slot) {
        auto edit_slot = [&](Fact f) {
            auto copy = base;
            if (slot == 0) copy.proofs[0].left = f;
            else if (slot == 1) copy.proofs[0].right = f;
            else copy.sites[0].input_facts[0] = f;
            const auto enc = aot::describe_managed_ir(copy);
            CHECK(enc.front() == 8u, "F64 encoding must emit version 8");
            CHECK(seen.insert(enc).second, "F64 encoding collision");
        };
        edit_slot(make_f64(UINT64_C(0x0000000000000000)));
        edit_slot(make_f64(UINT64_C(0x8000000000000000)));
        edit_slot(make_f64(UINT64_C(0x403f000000000000)));
        edit_slot(make_f64(UINT64_C(0x403f000000000001)));
    }
}

}  // namespace

int main() {
    test_meet_bit_exactness();
    test_branches_and_fold();
    test_clamp_pruning_and_execution();
    test_ldc_roundtrip_and_phi();
    test_aot_managed_ir_encoding();
    std::puts("Floating constant facts OK");
    return 0;
}
