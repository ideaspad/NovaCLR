#include "aot/mixed_manifest.h"
#include "bcl/net10/managed_services.h"
#include "bcl/net10/matrix_views.h"
#include "bcl/net10/service_catalog.h"
#include "il/decode.h"
#include "il/verify.h"
#include "il/write_summary.h"
#include "interp/slot_code.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "prepare/obligations.h"
#include "runtime/call_driver.h"
#include "types/binding.h"
#include "types/instantiation.h"
#include "types/layout_table.h"
#include "vm/call_stack.h"
#include "vm/object_ops.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"
#include "vm/static_state.h"

#include <algorithm>
#include <cmath>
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

#if defined(_M_X64) || defined(__x86_64__)
#include <immintrin.h>
#endif

namespace {

using namespace novaclr;
using namespace novaclr::bcl::net10;
using U8 = std::uint8_t;
using U16 = std::uint16_t;
using U32 = std::uint32_t;
using U64 = std::uint64_t;
using Id = std::uint32_t;
using ir::Kind;
using ir::ManagedOp;
using ir::ManagedSite;

void check(bool ok, const char* detail) {
    if (!ok) {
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
    return {data.data(), static_cast<Id>(data.size())};
}

U32 f32_bits(float v) noexcept {
    U32 bits = 0;
    std::memcpy(&bits, &v, sizeof(bits));
    return bits;
}

float bits_f32(U32 bits) noexcept {
    float v = 0.0f;
    std::memcpy(&v, &bits, sizeof(v));
    return v;
}

template<class Action>
void rejects_stage8(Action action, const char* detail, Error expected = Error::Unsupported,
                    const char* substr = nullptr) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == expected && failure.steps == 0 &&
            (!substr || (failure.reason && std::string_view(failure.reason).find(substr) != std::string_view::npos))) {
            return;
        }
        throw std::runtime_error(std::string(detail) + " (got err=" +
                                 std::to_string(static_cast<int>(failure.code)) +
                                 " steps=" + std::to_string(failure.steps) + " " +
                                 (failure.reason ? failure.reason : "") + ")");
    }
    throw std::runtime_error(std::string("expected Stage 8 failure did not occur: ") + detail);
}

template<class Action>
void rejects_any_step(Action action, const char* detail, Error expected = Error::Unsupported,
                      const char* substr = nullptr) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == expected &&
            (!substr || (failure.reason && std::string_view(failure.reason).find(substr) != std::string_view::npos))) {
            return;
        }
        throw std::runtime_error(std::string(detail) + " (got err=" +
                                 std::to_string(static_cast<int>(failure.code)) + " " +
                                 (failure.reason ? failure.reason : "") + ")");
    }
    throw std::runtime_error(std::string("expected failure did not occur: ") + detail);
}

template<class Action>
void rejects_null_fault(Action action, const char* detail) {
    try {
        action();
    } catch (const vm::ObjectFault& fault) {
        if (fault.kind == vm::FaultKind::NullReference) {
            return;
        }
        throw std::runtime_error(std::string(detail) + " (wrong ObjectFault kind)");
    }
    throw std::runtime_error(std::string("expected NullReference ObjectFault: ") + detail);
}

Id find_nested_type(const types::BindingScope& scope, Id core, Id enclosing_token,
                    std::string_view name) {
    const auto& tables = scope.image(core).tables();
    const Id rows = tables.rows(2);
    for (Id r = 1; r <= rows; ++r) {
        const Id tok = 0x02000000u | r;
        if (scope.enclosing({core, tok}) == enclosing_token &&
            tables.string(tables.column(tok, 1)) == name &&
            tables.string(tables.column(tok, 2)).empty()) {
            return tok;
        }
    }
    return 0;
}

Id find_method_by_name(const metadata::CliImage& image, Id type_token, std::string_view name,
                       Id param_count = UINT32_MAX) {
    const auto& tables = image.tables();
    const Id row = type_token & 0x00ffffffu;
    const Id begin = tables.column(type_token, 5);
    const Id end = row < tables.rows(2) ? tables.column(type_token + 1u, 5) : tables.rows(6) + 1u;
    Id found = 0;
    for (Id i = begin; i < end; ++i) {
        const auto m = image.method(0x06000000u | i);
        if (m.name != name) continue;
        if (param_count != UINT32_MAX && m.parameter_count != param_count) continue;
        check(!found, "ambiguous method lookup");
        found = m.token;
    }
    check(found != 0, "missing method lookup");
    return found;
}

struct HostileMxcsrGuard {
#if defined(_M_X64) || defined(__x86_64__)
    unsigned int saved = 0;
    explicit HostileMxcsrGuard(bool enable) : saved(_mm_getcsr()) {
        if (enable) {
            // Set FTZ (0x8000) | DAZ (0x0040) | Round-Toward-+Inf (0x4000) | all masked (0x1f80).
            _mm_setcsr(0xdfc0u);
        }
    }
    ~HostileMxcsrGuard() { _mm_setcsr(saved); }
#else
    explicit HostileMxcsrGuard(bool) {}
#endif
};

std::int32_t run_i32(types::InstantiationTable& table, types::LayoutTable& layouts,
                     types::MethodId entry, std::int32_t arg,
                     bool gc_stress = false, bool verify_aot = false, bool hostile_mxcsr = false) {
    const auto plan = prepare::plan_managed(table, entry);
    Id budget = 5000000;
    prepare::validate_obligations(table, plan, budget);
    for (const auto& m : plan.methods) {
        (void)interp::encode(m.checked);
    }
    if (verify_aot) {
        const auto desc = aot::describe_mixed(plan, table);
        check(!desc.words.empty(), "aot::describe_mixed returned empty manifest");
    }
    vm::StaticState statics;
    const auto program = runtime::compile_calls(plan, statics);
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap};
    services.collect_at_stops = gc_stress;
    runtime::CallStatus status{};
    interp::Execution execution{};
    execution.remaining = 500000;
    HostileMxcsrGuard mxcsr(hostile_mxcsr);
    const auto res = runtime::invoke_calls(program, statics, &arg, 1, execution, {}, &status, &services);
    check(!status.faulted, "expected clean execution without fault");
    return res;
}

// ============================================================================
// Part 1: Additive Service Enum, Layout Parity ({8,8} & {4,8}), Caller Auth
// ============================================================================
void verify_catalog_layout_and_auth(const types::BindingScope& scope, Id core) {
    const auto& image = scope.image(core);

    // 1. Additive Service enum placement & helpers
    check(static_cast<Id>(Service::MatrixImplView) > static_cast<Id>(Service::AddressGreaterThan) &&
          static_cast<Id>(Service::MatrixReadonlyBorrow) > static_cast<Id>(Service::MatrixImplView) &&
          static_cast<Id>(Service::MatrixReadonlyImplView) > static_cast<Id>(Service::MatrixReadonlyBorrow),
          "new W13-A3 Matrix services must be additive at end of Service enum");
    for (auto svc : {Service::MatrixImplView, Service::MatrixReadonlyBorrow, Service::MatrixReadonlyImplView}) {
        check(is_matrix_view_service(svc), "is_matrix_view_service must accept all 3 Matrix services");
        check(supports_service(svc), "supports_service must accept all 3 Matrix services");
    }
    for (auto svc : {Service::Managed, Service::ReinterpretValue, Service::InlineElement,
                     Service::InlineBorrow, Service::ReadonlyBytes, Service::AddressGreaterThan}) {
        check(!is_matrix_view_service(svc), "is_matrix_view_service must reject unrelated services");
    }

    types::InstantiationTable table(scope);
    types::LayoutTable layouts_x64(table, types::LayoutTarget{8, 8});
    types::LayoutTable layouts_wasm(table, types::LayoutTarget{4, 8});

    const Id m3x2_tok = scope.find_type(core, "System.Numerics", "Matrix3x2").token;
    const Id m4x4_tok = scope.find_type(core, "System.Numerics", "Matrix4x4").token;
    const Id m3x2_impl_tok = find_nested_type(scope, core, m3x2_tok, "Impl");
    const Id m4x4_impl_tok = find_nested_type(scope, core, m4x4_tok, "Impl");
    check(m3x2_tok && m4x4_tok && m3x2_impl_tok && m4x4_impl_tok, "missing CoreLib Matrix/Impl types");

    const Id m3x2_as_impl_tok = find_method_by_name(image, m3x2_tok, "AsImpl", 0);
    const Id m3x2_as_ro_tok = find_method_by_name(image, m3x2_tok, "AsROImpl", 0);
    const Id m3x2_as_m3x2_tok = find_method_by_name(image, m3x2_impl_tok, "AsM3x2", 0);
    const Id m4x4_as_impl_tok = find_method_by_name(image, m4x4_tok, "AsImpl", 0);
    const Id m4x4_as_ro_tok = find_method_by_name(image, m4x4_tok, "AsROImpl", 0);
    const Id m4x4_as_m4x4_tok = find_method_by_name(image, m4x4_impl_tok, "AsM4x4", 0);

    const auto m3x2_as_impl = table.entry({core, m3x2_as_impl_tok});
    const auto m3x2_as_ro = table.entry({core, m3x2_as_ro_tok});
    const auto m3x2_as_m3x2 = table.entry({core, m3x2_as_m3x2_tok});
    const auto m4x4_as_impl = table.entry({core, m4x4_as_impl_tok});
    const auto m4x4_as_ro = table.entry({core, m4x4_as_ro_tok});
    const auto m4x4_as_m4x4 = table.entry({core, m4x4_as_m4x4_tok});

    // All 6 exact CoreLib helpers authenticate.
    for (const auto id : {m3x2_as_impl, m3x2_as_ro, m3x2_as_m3x2, m4x4_as_impl, m4x4_as_ro, m4x4_as_m4x4}) {
        check(is_matrix_view_caller(table, id), "expected authenticated Matrix view caller");
        // None of the 6 internal ByRef-returning helpers may be planned as standalone entry!
        rejects_stage8([&] { (void)prepare::plan_managed(table, id); },
                       "Matrix view helper must not be planned as standalone entry");
    }

    // Unrelated CoreLib Matrix methods MUST NOT authenticate as Matrix view callers.
    const auto m3x2_det = table.entry({core, find_method_by_name(image, m3x2_tok, "GetDeterminant", 0)});
    const auto m3x2_get_x = table.entry({core, find_method_by_name(image, m3x2_tok, "get_X", 0)});
    const auto m3x2_set_x = table.entry({core, find_method_by_name(image, m3x2_tok, "set_X", 1)});
    const auto m4x4_det = table.entry({core, find_method_by_name(image, m4x4_tok, "GetDeterminant", 0)});
    for (const auto id : {m3x2_det, m3x2_get_x, m3x2_set_x, m4x4_det}) {
        check(!is_matrix_view_caller(table, id), "unrelated Matrix method must not authenticate as view caller");
    }
    check(!is_matrix_view_caller(table, 0), "caller 0 must not authenticate");

    const auto t_m3x2 = table.method(m3x2_as_impl).owner;
    const auto t_m3x2_impl = table.method(m3x2_as_m3x2).owner;
    const auto t_m4x4 = table.method(m4x4_as_impl).owner;
    const auto t_m4x4_impl = table.method(m4x4_as_m4x4).owner;
    const auto t_vec2 = table.bind_type_token(m3x2_det, scope.find_type(core, "System.Numerics", "Vector2").token);
    const auto t_vec4 = table.bind_type_token(m4x4_det, scope.find_type(core, "System.Numerics", "Vector4").token);

    // 2. Identical layout validation on BOTH Win-x64 {8,8} AND Wasm32 {4,8}
    for (auto* lt : {&layouts_x64, &layouts_wasm}) {
        check(valid_matrix_view_layouts(table, *lt, t_m3x2, t_m3x2_impl, 24u), "Matrix3x2 -> Impl 24B layout");
        check(valid_matrix_view_layouts(table, *lt, t_m3x2_impl, t_m3x2, 24u), "Impl -> Matrix3x2 24B layout");
        check(valid_matrix_view_layouts(table, *lt, t_m3x2, t_m3x2, 24u), "Matrix3x2 -> Matrix3x2 24B layout");
        check(valid_matrix_view_layouts(table, *lt, t_m4x4, t_m4x4_impl, 64u), "Matrix4x4 -> Impl 64B layout");
        check(valid_matrix_view_layouts(table, *lt, t_m4x4_impl, t_m4x4, 64u), "Impl -> Matrix4x4 64B layout");
        check(valid_matrix_view_layouts(table, *lt, t_m4x4, t_m4x4, 64u), "Matrix4x4 -> Matrix4x4 64B layout");

        // Negative layout checks
        check(!valid_matrix_view_layouts(table, *lt, t_m3x2, t_m3x2_impl, 64u), "wrong expected_size 64 for 3x2");
        check(!valid_matrix_view_layouts(table, *lt, t_m4x4, t_m4x4_impl, 24u), "wrong expected_size 24 for 4x4");
        check(!valid_matrix_view_layouts(table, *lt, t_m3x2, t_m3x2_impl, 0u), "zero expected_size");
        check(!valid_matrix_view_layouts(table, *lt, t_m3x2, t_m4x4_impl, 24u), "cross-size mismatch");
        check(!valid_matrix_view_layouts(table, *lt, t_vec2, t_vec2, 8u), "non-matrix Vector2 rejected");
        check(!valid_matrix_view_layouts(table, *lt, t_vec4, t_vec4, 16u), "non-matrix Vector4 rejected");
        check(!valid_matrix_view_layouts(table, *lt, table.primitive(0x0c), table.primitive(0x0c), 24u), "primitive rejected");
        check(!valid_matrix_view_layouts(table, *lt, 0, t_m3x2_impl, 24u), "zero type rejected");
    }

    // Foreign LayoutTable rejected
    types::InstantiationTable other_table(scope);
    types::LayoutTable other_layouts(other_table);
    check(!valid_matrix_view_layouts(table, other_layouts, t_m3x2, t_m3x2_impl, 24u),
          "foreign LayoutTable must be rejected");

    // 3. Direct bind_matrix_view + is_matrix_view_call + valid_matrix_view_site across ALL 6 methods
    //    (including AsM3x2 & AsM4x4!) on BOTH Win-x64 {8,8} and Wasm32 {4,8}.
    const auto check_method_binding = [&](types::MethodId caller_id, Id il_off, Id from_ty, Id to_ty,
                                          Service expected_svc, bool expected_ro) {
        const auto def = table.method(caller_id).definition;
        const auto code = il::decode(image.body(def.token).il);
        Id spec_tok = 0;
        for (const auto& ins : code) {
            if (ins.il_offset == il_off && ins.code == il::Code::Call) {
                spec_tok = ins.operand;
                break;
            }
        }
        check(spec_tok != 0, "missing expected call operand in Matrix helper");
        const auto sym = table.bind_method(caller_id, spec_tok);

        for (auto* lt : {&layouts_x64, &layouts_wasm}) {
            ir::ManagedBinding b{};
            b.symbol = sym;
            b.parameters = {{Kind::ByRef, from_ty, false}};
            b.value = {Kind::ByRef, to_ty, false};
            Id budget = 10000;
            const auto svc = bind_matrix_view(table, *lt, caller_id, b, il_off, &budget);
            check(svc == expected_svc, "bind_matrix_view returned wrong service");
            check(b.parameters[0].readonly_byref == expected_ro && b.value.readonly_byref == expected_ro,
                  "bind_matrix_view did not set exact readonly_byref flags");
            b.service = static_cast<Id>(svc);
            check(is_matrix_view_call(table, *lt, caller_id, b, il_off, &budget),
                  "is_matrix_view_call failed post-bind");

            ManagedSite site{};
            site.op = ManagedOp::Call;
            site.il_offset = il_off;
            site.source = 1u;
            site.destination = 1u;
            site.count = 1u;
            site.result = b.value;
            site.binding = b;
            const bool slot1_ro = expected_svc == Service::MatrixReadonlyImplView;
            site.roots = {
                {0u, {Kind::ByRef, table.method(caller_id).owner, false}},
                {1u, {Kind::ByRef, from_ty, slot1_ro}},
            };
            check(valid_matrix_view_site(table, caller_id, def, site),
                  "valid_matrix_view_site failed for authentic Matrix view site");
            const auto rt = validate_matrix_view_runtime(table, *lt, expected_svc, site);
            check(rt.valid && rt.readonly == expected_ro &&
                  rt.expected_size == ((from_ty == t_m3x2 || from_ty == t_m3x2_impl) ? 24u : 64u),
                  "validate_matrix_view_runtime failed for authentic site");
        }
    };

    check_method_binding(m3x2_as_impl, 1u, t_m3x2, t_m3x2_impl, Service::MatrixImplView, false);
    check_method_binding(m3x2_as_ro, 1u, t_m3x2, t_m3x2, Service::MatrixReadonlyBorrow, true);
    check_method_binding(m3x2_as_ro, 6u, t_m3x2, t_m3x2_impl, Service::MatrixReadonlyImplView, true);
    check_method_binding(m3x2_as_m3x2, 1u, t_m3x2_impl, t_m3x2, Service::MatrixImplView, false);
    check_method_binding(m4x4_as_impl, 1u, t_m4x4, t_m4x4_impl, Service::MatrixImplView, false);
    check_method_binding(m4x4_as_ro, 1u, t_m4x4, t_m4x4, Service::MatrixReadonlyBorrow, true);
    check_method_binding(m4x4_as_ro, 6u, t_m4x4, t_m4x4_impl, Service::MatrixReadonlyImplView, true);
    check_method_binding(m4x4_as_m4x4, 1u, t_m4x4_impl, t_m4x4, Service::MatrixImplView, false);

    // 4. matrix_readonly_view_target positive & negative checks on BOTH {8,8} and {4,8}
    for (auto* lt : {&layouts_x64, &layouts_wasm}) {
        check(matrix_readonly_view_target(table, *lt, m3x2_as_ro, t_m3x2) == t_m3x2_impl,
              "Matrix3x2::AsROImpl must return Matrix3x2+Impl");
        check(matrix_readonly_view_target(table, *lt, m4x4_as_ro, t_m4x4) == t_m4x4_impl,
              "Matrix4x4::AsROImpl must return Matrix4x4+Impl");
        // Mutable helpers and mismatched referents MUST return 0!
        check(matrix_readonly_view_target(table, *lt, m3x2_as_impl, t_m3x2) == 0u,
              "mutable Matrix3x2::AsImpl must not be a readonly view target");
        check(matrix_readonly_view_target(table, *lt, m3x2_as_m3x2, t_m3x2_impl) == 0u,
              "mutable Matrix3x2+Impl::AsM3x2 must not be a readonly view target");
        check(matrix_readonly_view_target(table, *lt, m4x4_as_impl, t_m4x4) == 0u,
              "mutable Matrix4x4::AsImpl must not be a readonly view target");
        check(matrix_readonly_view_target(table, *lt, m4x4_as_m4x4, t_m4x4_impl) == 0u,
              "mutable Matrix4x4+Impl::AsM4x4 must not be a readonly view target");
        check(matrix_readonly_view_target(table, *lt, m3x2_as_ro, t_m4x4) == 0u,
              "mismatched referent on Matrix3x2::AsROImpl must return 0");
        check(matrix_readonly_view_target(table, *lt, m3x2_det, t_m3x2) == 0u,
              "unrelated Matrix3x2::GetDeterminant must return 0");
        check(matrix_readonly_view_target(table, *lt, 0u, t_m3x2) == 0u, "zero callee must return 0");
    }

    // 5. Synthetic il::summarize_writes adversarial unit tests for resolve_byref_view (DEFECT-A3-2):
    //    Ensure readonly_view allows pure reads and rejects stfld / stobj / initobj / ret-escape / writing-callee!
    {
        struct SynthEnv {
            U32 m_type = 100u;
            U32 impl_type = 101u;
            il::WriteSummary writer_summary{};
            il::WriteSummary reader_summary{};
        } env;
        env.writer_summary.complete = true;
        env.writer_summary.reach_normal = true;
        env.writer_summary.returns_value = false;
        env.writer_summary.arguments = {{false, false, true, false, env.impl_type, {6u, 0u, 3u, 0u, false}}};
        env.reader_summary.complete = true;
        env.reader_summary.reach_normal = true;
        env.reader_summary.returns_value = true;
        env.reader_summary.arguments = {{true, false, false, false, env.impl_type, {6u, 3u, 0u, 0u, false}}};

        auto run_ws = [&](std::initializer_list<U8> il_bytes, bool ret_val) {
            std::vector<U8> code(il_bytes);
            il::WriteInput wi{};
            wi.il = {code.data(), static_cast<Id>(code.size())};
            wi.arguments = {{env.m_type, 0u}};
            wi.local_count = 0u;
            wi.max_stack = 4u;
            wi.returns_value = ret_val;
            wi.context = &env;
            wi.access = &env;
            wi.resolve_type = [](void* c, U32 tok) -> U32 {
                return tok == 0x02000001u ? static_cast<SynthEnv*>(c)->impl_type : 0u;
            };
            wi.resolve_byref_view = [](void* c, U32 tok, U32, U32 src) -> U32 {
                const auto& e = *static_cast<SynthEnv*>(c);
                return (tok == 0x06000001u && src == e.m_type) ? e.impl_type : 0u;
            };
            wi.resolve_forward = [](void* c, U32 tok, U32, bool, const il::WriteSources&) -> const il::WriteSummary* {
                const auto& e = *static_cast<SynthEnv*>(c);
                if (tok == 0x06000002u) return &e.reader_summary;
                if (tok == 0x06000003u) return &e.writer_summary;
                return nullptr;
            };
            wi.field = [](void* c, U32 tok, U32 ref) -> il::WriteField {
                const auto& e = *static_cast<SynthEnv*>(c);
                if (tok == 0x04000001u && ref == e.impl_type) {
                    return {0u, 6u, 2u, 102u, 0u, false, false};
                }
                return {};
            };
            wi.plain_call = [](void*, U32 tok, bool) -> il::PlainCall {
                if (tok == 0x06000002u) return {true, 1u, true, true, false};
                if (tok == 0x06000003u) return {true, 1u, false, true, false};
                return {};
            };
            Id budget = 10000u;
            return il::summarize_writes(wi, budget);
        };

        // (a) Pure ldfld through readonly_view -> complete & is_readonly(0) & !permits(0)
        {
            // ldarg.0; call AsROImpl (06000001); ldfld Impl::X (04000001); ret
            const auto ws = run_ws({0x02, 0x28, 0x01, 0x00, 0x00, 0x06,
                                    0x7b, 0x01, 0x00, 0x00, 0x04, 0x2a}, true);
            check(ws.complete && ws.is_readonly(0u) && !ws.permits(0u) && !ws.permits_fields(0u),
                  "pure ldfld via readonly_view must certify is_readonly(0)");
        }
        // (b) Pure readonly callee through readonly_view -> complete & is_readonly(0)
        {
            // ldarg.0; call AsROImpl (06000001); call Impl::Read (06000002); ret
            const auto ws = run_ws({0x02, 0x28, 0x01, 0x00, 0x00, 0x06,
                                    0x28, 0x02, 0x00, 0x00, 0x06, 0x2a}, true);
            check(ws.complete && ws.is_readonly(0u) && !ws.permits(0u),
                  "readonly callee via readonly_view must certify is_readonly(0)");
        }
        // (c) stfld through readonly_view -> MUST fail summarization (!complete && !is_readonly(0))
        {
            // ldarg.0; call AsROImpl; ldc.i4.0; stfld Impl::X; ret
            const auto ws = run_ws({0x02, 0x28, 0x01, 0x00, 0x00, 0x06,
                                    0x16, 0x7d, 0x01, 0x00, 0x00, 0x04, 0x2a}, false);
            check(!ws.complete && !ws.is_readonly(0u) && !ws.permits(0u),
                  "stfld via readonly_view must refuse write summary");
        }
        // (d) initobj through readonly_view -> MUST fail summarization
        {
            // ldarg.0; call AsROImpl; initobj Impl (fe 15 01 00 00 02); ret
            const auto ws = run_ws({0x02, 0x28, 0x01, 0x00, 0x00, 0x06,
                                    0xfe, 0x15, 0x01, 0x00, 0x00, 0x02, 0x2a}, false);
            check(!ws.complete && !ws.is_readonly(0u) && !ws.permits(0u),
                  "initobj via readonly_view must refuse write summary");
        }
        // (e) Escaping readonly_view via ret -> MUST fail summarization
        {
            // ldarg.0; call AsROImpl; ret
            const auto ws = run_ws({0x02, 0x28, 0x01, 0x00, 0x00, 0x06, 0x2a}, true);
            check(!ws.complete && !ws.is_readonly(0u),
                  "escaping readonly_view via ret must refuse write summary");
        }
        // (f) Forwarding readonly_view to writing callee -> MUST fail summarization
        {
            // ldarg.0; call AsROImpl; call Impl::Write (06000003); ret
            const auto ws = run_ws({0x02, 0x28, 0x01, 0x00, 0x00, 0x06,
                                    0x28, 0x03, 0x00, 0x00, 0x06, 0x2a}, false);
            check(!ws.complete && !ws.is_readonly(0u) && !ws.permits(0u),
                  "writing callee via readonly_view must refuse write summary");
        }
    }

    std::printf("Part 1 catalog, {8,8}/{4,8} layout parity, 6-method auth & write_summary: ALL PASS\n");
}

// ============================================================================
// Part 2: Direct Runtime execute_service Permission & Anti-Tamper Enforcement
// ============================================================================
void verify_direct_runtime_security(const types::BindingScope& scope, Id core) {
    const auto& image = scope.image(core);
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);

    const Id m3x2_tok = scope.find_type(core, "System.Numerics", "Matrix3x2").token;
    const Id m4x4_tok = scope.find_type(core, "System.Numerics", "Matrix4x4").token;
    const Id m3x2_impl_tok = find_nested_type(scope, core, m3x2_tok, "Impl");
    const Id m4x4_impl_tok = find_nested_type(scope, core, m4x4_tok, "Impl");

    const auto m3x2_as_impl = table.entry({core, find_method_by_name(image, m3x2_tok, "AsImpl", 0)});
    const auto m3x2_as_ro = table.entry({core, find_method_by_name(image, m3x2_tok, "AsROImpl", 0)});
    const auto m3x2_as_m3x2 = table.entry({core, find_method_by_name(image, m3x2_impl_tok, "AsM3x2", 0)});
    const auto m4x4_as_impl = table.entry({core, find_method_by_name(image, m4x4_tok, "AsImpl", 0)});
    const auto m4x4_as_ro = table.entry({core, find_method_by_name(image, m4x4_tok, "AsROImpl", 0)});
    const auto m4x4_as_m4x4 = table.entry({core, find_method_by_name(image, m4x4_impl_tok, "AsM4x4", 0)});

    const auto t_m3x2 = table.method(m3x2_as_impl).owner;
    const auto t_m3x2_impl = table.method(m3x2_as_m3x2).owner;
    const auto t_m4x4 = table.method(m4x4_as_impl).owner;
    const auto t_m4x4_impl = table.method(m4x4_as_m4x4).owner;

    const auto call_sym = [&](types::MethodId helper, Id off) {
        const auto code = il::decode(image.body(table.method(helper).definition.token).il);
        for (const auto& ins : code) {
            if (ins.il_offset == off && ins.code == il::Code::Call) {
                return table.bind_method(helper, ins.operand);
            }
        }
        throw std::runtime_error("missing call op");
    };
    const auto sym_3x2_as = call_sym(m3x2_as_impl, 1u);
    const auto sym_3x2_asref = call_sym(m3x2_as_ro, 1u);
    const auto sym_3x2_back = call_sym(m3x2_as_m3x2, 1u);
    const auto sym_4x4_as = call_sym(m4x4_as_impl, 1u);
    const auto sym_4x4_asref = call_sym(m4x4_as_ro, 1u);

    auto make_site = [](Service svc, Id sym, Id from, Id to, bool ro) {
        ManagedSite site{};
        site.op = ManagedOp::Call;
        site.il_offset = 1u;
        site.source = 1u;
        site.destination = 1u;
        site.count = 1u;
        site.binding.symbol = sym;
        site.binding.service = static_cast<Id>(svc);
        site.binding.parameters = {{Kind::ByRef, from, ro}};
        site.binding.value = {Kind::ByRef, to, ro};
        site.result = site.binding.value;
        return site;
    };

    vm::ManagedHeap heap(table, layouts);
    vm::CallStack stack(4u, 16u);
    vm::ManagedValues values(stack, heap.heap());
    stack.enter_typed({1u, 0u, 4u, 0u});
    values.push();

    // Allocate local Matrix3x2 (slot 0) and seed float bits 1..6.
    const auto& stack_3x2 = layouts.stack(t_m3x2);
    values.set_value(0, stack_3x2);
    const auto loc_3x2 = values.local(0, stack_3x2.layout);
    for (Id i = 0; i < 6u; ++i) {
        loc_3x2.slice(i * 4u, 4u).store_bits(f32_bits(static_cast<float>(i + 1u)));
    }

    // 1. MatrixImplView on writable Matrix3x2 -> writable 24B view
    {
        const auto site = make_site(Service::MatrixImplView, sym_3x2_as, t_m3x2, t_m3x2_impl, false);
        values.set_address(1, loc_3x2);
        execute_service(site, values, heap, layouts, nullptr, m3x2_as_impl);
        const auto view_addr = values.address(1);
        check(view_addr.size_bytes() == 24u && view_addr.writable_storage(),
              "MatrixImplView must return writable 24B address");
        check(view_addr.slice(8u, 4u).load_bits() == f32_bits(3.0f), "MatrixImplView read mismatch");
        view_addr.slice(8u, 4u).store_bits(f32_bits(42.5f));
        check(loc_3x2.slice(8u, 4u).load_bits() == f32_bits(42.5f), "MatrixImplView write did not alias");
    }

    // 2. MatrixReadonlyBorrow + MatrixReadonlyImplView -> STRICTLY READ-ONLY 24B view + write trap!
    {
        const auto s_borrow = make_site(Service::MatrixReadonlyBorrow, sym_3x2_asref, t_m3x2, t_m3x2, true);
        const auto s_view = make_site(Service::MatrixReadonlyImplView, sym_3x2_as, t_m3x2, t_m3x2_impl, true);
        values.set_address(1, loc_3x2);
        execute_service(s_borrow, values, heap, layouts, nullptr, m3x2_as_ro);
        const auto borrowed = values.address(1);
        check(borrowed.size_bytes() == 24u && !borrowed.writable_storage() && borrowed.is_read_only_plain(),
              "MatrixReadonlyBorrow must produce read-only 24B address");
        rejects_any_step([&] { borrowed.slice(0u, 4u).store_bits(f32_bits(99.0f)); },
                         "write through MatrixReadonlyBorrow must trap");
        rejects_any_step([&] { borrowed.clear(); }, "clear through MatrixReadonlyBorrow must trap");

        execute_service(s_view, values, heap, layouts, nullptr, m3x2_as_ro);
        const auto ro_impl = values.address(1);
        check(ro_impl.size_bytes() == 24u && !ro_impl.writable_storage() && ro_impl.is_read_only_plain(),
              "MatrixReadonlyImplView must produce read-only 24B address");
        check(ro_impl.slice(8u, 4u).load_bits() == f32_bits(42.5f), "AsROImpl read mismatch");
        rejects_any_step([&] { ro_impl.slice(0u, 4u).store_bits(f32_bits(-1.0f)); },
                         "write through AsROImpl (MatrixReadonlyImplView) must trap");
        rejects_any_step([&] { ro_impl.clear(); }, "clear through AsROImpl must trap");
        rejects_any_step([&] { ro_impl.copy_from(loc_3x2); }, "copy_from into AsROImpl must trap");

        // Passing read-only address into mutable MatrixImplView MUST TRAP!
        const auto s_mut_back = make_site(Service::MatrixImplView, sym_3x2_back, t_m3x2_impl, t_m3x2, false);
        values.set_address(1, ro_impl);
        rejects_any_step([&] {
            execute_service(s_mut_back, values, heap, layouts, nullptr, m3x2_as_m3x2);
        }, "readonly address entering mutable MatrixImplView must trap");
    }

    // 3. Matrix4x4 64B readonly + mutable + short-slice rejection
    {
        const auto& stack_4x4 = layouts.stack(t_m4x4);
        values.set_value(2, stack_4x4);
        const auto loc_4x4 = values.local(2, stack_4x4.layout);
        loc_4x4.slice(60u, 4u).store_bits(f32_bits(16.25f));

        const auto s4_borrow = make_site(Service::MatrixReadonlyBorrow, sym_4x4_asref, t_m4x4, t_m4x4, true);
        const auto s4_ro = make_site(Service::MatrixReadonlyImplView, sym_4x4_as, t_m4x4, t_m4x4_impl, true);
        values.set_address(1, loc_4x4);
        execute_service(s4_borrow, values, heap, layouts, nullptr, m4x4_as_ro);
        execute_service(s4_ro, values, heap, layouts, nullptr, m4x4_as_ro);
        const auto ro4 = values.address(1);
        check(ro4.size_bytes() == 64u && !ro4.writable_storage(), "Matrix4x4 AsROImpl must be readonly 64B");
        check(ro4.slice(60u, 4u).load_bits() == f32_bits(16.25f), "Matrix4x4 AsROImpl tail read");
        rejects_any_step([&] { ro4.slice(60u, 4u).store_bits(0u); }, "Matrix4x4 AsROImpl write must trap");

        // Short slice (32B < 64B) MUST reject
        const auto s4_mut = make_site(Service::MatrixImplView, sym_4x4_as, t_m4x4, t_m4x4_impl, false);
        values.set_address(1, loc_4x4.slice(0u, 32u));
        rejects_any_step([&] {
            execute_service(s4_mut, values, heap, layouts, nullptr, m4x4_as_impl);
        }, "short 32B storage for Matrix4x4 must reject");
    }

    // 4. Null address -> NullReference ObjectFault across all 3 services
    {
        const auto s_mut = make_site(Service::MatrixImplView, sym_3x2_as, t_m3x2, t_m3x2_impl, false);
        const auto s_bor = make_site(Service::MatrixReadonlyBorrow, sym_3x2_asref, t_m3x2, t_m3x2, true);
        const auto s_ro = make_site(Service::MatrixReadonlyImplView, sym_3x2_as, t_m3x2, t_m3x2_impl, true);
        for (const auto& s : {s_mut, s_bor, s_ro}) {
            values.set_address(1, values.null_address());
            rejects_null_fault([&] {
                execute_service(s, values, heap, layouts);
            }, "null address must fault with NullReference");
        }
    }

    // 5. Zero-only window & staged zero window MUST reject
    {
        const auto s_mut = make_site(Service::MatrixImplView, sym_3x2_as, t_m3x2, t_m3x2_impl, false);
        const auto s_bor = make_site(Service::MatrixReadonlyBorrow, sym_3x2_asref, t_m3x2, t_m3x2, true);
        const auto t_obj = table.primitive(0x1c);
        const auto obj_arr = heap.allocate(table.szarray(t_obj), 4u);
        const auto arr_addr = values.view(vm::ManagedAccess::elements(heap.heap(), obj_arr, 0u, 4u));
        const auto zwin = arr_addr.zero_window(layouts.storage(t_obj), 4u);
        check(zwin.only_zero(), "expected only_zero address");
        values.set_address(1, zwin);
        rejects_any_step([&] {
            execute_service(s_mut, values, heap, layouts);
        }, "only_zero window into MatrixImplView must reject");
        const auto staged = loc_3x2.stage_byte_window(layouts.storage(table.primitive(0x05)));
        check(staged.staged_zero_window(), "expected staged_zero_window address");
        values.set_address(1, staged);
        rejects_any_step([&] {
            execute_service(s_bor, values, heap, layouts);
        }, "staged_zero_window into MatrixReadonlyBorrow must reject");
    }

    // 6. Forged site invariants in execute_service MUST reject (Error::InternalError via require)
    {
        auto bad_ro = make_site(Service::MatrixReadonlyImplView, sym_3x2_as, t_m3x2, t_m3x2_impl, false);
        values.set_address(1, loc_3x2);
        rejects_any_step([&] {
            execute_service(bad_ro, values, heap, layouts);
        }, "MatrixReadonlyImplView with readonly_byref=false must reject", Error::InternalError);

        auto bad_svc = make_site(Service::MatrixImplView, sym_3x2_as, t_m3x2, t_m3x2_impl, false);
        bad_svc.binding.service = static_cast<Id>(Service::MatrixReadonlyImplView);
        values.set_address(1, loc_3x2);
        rejects_any_step([&] {
            execute_service(bad_svc, values, heap, layouts);
        }, "service enum mismatch must reject", Error::InternalError);

        auto bad_rev = make_site(Service::MatrixReadonlyImplView, sym_3x2_back, t_m3x2_impl, t_m3x2, true);
        values.set_address(1, loc_3x2);
        rejects_any_step([&] {
            execute_service(bad_rev, values, heap, layouts);
        }, "MatrixReadonlyImplView from Impl->Matrix must reject", Error::InternalError);

        auto bad_sym0 = make_site(Service::MatrixImplView, 0u, t_m3x2, t_m3x2_impl, false);
        values.set_address(1, loc_3x2);
        rejects_any_step([&] {
            execute_service(bad_sym0, values, heap, layouts);
        }, "symbol==0 must reject", Error::InternalError);
    }

    values.discard();
    stack.discard();
    std::printf("Part 2 direct runtime permission, readonly write-trap & anti-tamper: ALL PASS\n");
}

// ============================================================================
// Minimal Synthetic User PE Exercising Live .NET 10.0.14 CoreLib Matrix3x2/4x4
// ============================================================================
struct MatrixUserImage {
    std::vector<U8> pe;
    U32 m_m3x2_det_cases = 0;
    U32 m_m3x2_row_roundtrip = 0;
    U32 m_m3x2_array_gc = 0;
    U32 m_m4x4_det_cases = 0;
    U32 m_m4x4_row_roundtrip = 0;
    U32 m_m4x4_array_gc = 0;
    // DEFECT-A3-1 live AsM3x2/AsM4x4 + StaticAddress target + DEFECT-A3-2 readonly fields & readonly struct:
    U32 m_m3x2_op_add = 0;
    U32 m_m4x4_op_add = 0;
    U32 m_ro_field_m3x2 = 0;
    U32 m_ro_field_m4x4 = 0;
    U32 m_ro_struct_holder = 0;
    U32 m_vec128_equals = 0;
    // Negative Stage-8 security controls:
    U32 m_bad_unsafe_asref = 0;
    U32 m_bad_readonly_set_x = 0;
    U32 m_bad_readonly_set_x4 = 0;
    U32 m_bad_local_escape = 0;

    explicit MatrixUserImage(const metadata::CliImage& core) {
        const auto& ct = core.tables();
        const U16 core_maj = static_cast<U16>(ct.column(0x20000001u, 1));
        const U16 core_min = static_cast<U16>(ct.column(0x20000001u, 2));
        const U16 core_bld = static_cast<U16>(ct.column(0x20000001u, 3));
        const U16 core_rev = static_cast<U16>(ct.column(0x20000001u, 4));
        const U32 core_flags = ct.column(0x20000001u, 5);
        const auto core_pk = ct.blob(ct.column(0x20000001u, 6));

        std::vector<U8> strings{0};
        auto add_str = [&](const char* s) -> U16 {
            const U16 off = static_cast<U16>(strings.size());
            while (*s) strings.push_back(static_cast<U8>(*s++));
            strings.push_back(0);
            return off;
        };

        std::vector<U8> blobs{0};
        auto add_blob = [&](const std::vector<U8>& b) -> U16 {
            const U16 off = static_cast<U16>(blobs.size());
            if (b.size() < 0x80u) {
                blobs.push_back(static_cast<U8>(b.size()));
            } else {
                blobs.push_back(static_cast<U8>((b.size() >> 8) | 0x80u));
                blobs.push_back(static_cast<U8>(b.size() & 0xffu));
            }
            blobs.insert(blobs.end(), b.begin(), b.end());
            return off;
        };
        auto add_blob_il = [&](std::initializer_list<U8> b) -> U16 {
            return add_blob(std::vector<U8>(b));
        };

        const U16 s_mod = add_str("MatrixViewsCases.dll");
        const U16 s_asm = add_str("MatrixViewsCases");
        const U16 s_core = add_str("System.Private.CoreLib");
        const U16 s_ns = add_str("MatrixCases");
        const U16 s_cases = add_str("Cases");
        const U16 s_holder = add_str("Holder");
        const U16 s_rostruct = add_str("RoStruct");
        const U16 s_sys = add_str("System");
        const U16 s_num = add_str("System.Numerics");
        const U16 s_cs = add_str("System.Runtime.CompilerServices");
        const U16 s_obj = add_str("Object");
        const U16 s_vt = add_str("ValueType");
        const U16 s_m3x2 = add_str("Matrix3x2");
        const U16 s_m4x4 = add_str("Matrix4x4");
        const U16 s_vec2 = add_str("Vector2");
        const U16 s_vec3 = add_str("Vector3");
        const U16 s_vec4 = add_str("Vector4");
        const U16 s_unsafe = add_str("Unsafe");
        const U16 s_bitconv = add_str("BitConverter");

        const U16 b_core_pk = add_blob(std::vector<U8>(core_pk.data, core_pk.data + core_pk.size));

        // TypeRefs (scope = AssemblyRef 1 -> ResolutionScope coded (1<<2)|2 = 6)
        struct TypeRefRow { U16 scope; U16 name; U16 ns; };
        std::vector<TypeRefRow> type_refs;
        auto add_tref = [&](U16 name, U16 ns) -> U32 {
            type_refs.push_back({6u, name, ns});
            return static_cast<U32>(type_refs.size());
        };
        const U32 rid_obj = add_tref(s_obj, s_sys);
        const U32 rid_vt = add_tref(s_vt, s_sys);
        const U32 rid_m3x2 = add_tref(s_m3x2, s_num);
        const U32 rid_m4x4 = add_tref(s_m4x4, s_num);
        const U32 rid_vec2 = add_tref(s_vec2, s_num);
        const U32 rid_vec3 = add_tref(s_vec3, s_num);
        const U32 rid_vec4 = add_tref(s_vec4, s_num);
        const U32 rid_unsafe = add_tref(s_unsafe, s_cs);
        const U32 rid_bitconv = add_tref(s_bitconv, s_sys);

        auto tdor_tref = [](U32 rid) -> U32 { return (rid << 2) | 1u; };
        auto enc_u32 = [](U32 v) -> std::vector<U8> {
            if (v < 0x80u) return {static_cast<U8>(v)};
            return {static_cast<U8>((v >> 8) | 0x80u), static_cast<U8>(v & 0xffu)};
        };
        auto vt_sig = [&](U32 rid) -> std::vector<U8> {
            std::vector<U8> s{0x11};
            auto c = enc_u32(tdor_tref(rid));
            s.insert(s.end(), c.begin(), c.end());
            return s;
        };
        auto vt_tdef_sig = [&](U32 tdef_rid) -> std::vector<U8> {
            std::vector<U8> s{0x11};
            auto c = enc_u32(tdef_rid << 2);
            s.insert(s.end(), c.begin(), c.end());
            return s;
        };
        auto cls_tdef_sig = [&](U32 tdef_rid) -> std::vector<U8> {
            std::vector<U8> s{0x12};
            auto c = enc_u32(tdef_rid << 2);
            s.insert(s.end(), c.begin(), c.end());
            return s;
        };

        const auto sv_m3x2 = vt_sig(rid_m3x2);
        const auto sv_m4x4 = vt_sig(rid_m4x4);
        const auto sv_vec2 = vt_sig(rid_vec2);
        const auto sv_vec3 = vt_sig(rid_vec3);
        const auto sv_vec4 = vt_sig(rid_vec4);
        const auto sv_rostruct = vt_tdef_sig(4u);

        // MemberRefs
        struct MemberRefRow { U16 parent; U16 name; U16 sig; };
        std::vector<MemberRefRow> member_refs;
        auto add_mref = [&](U32 tref_rid, const char* name, const std::vector<U8>& sig) -> U32 {
            member_refs.push_back({static_cast<U16>((tref_rid << 3) | 1u), add_str(name), add_blob(sig)});
            return 0x0a000000u | static_cast<U32>(member_refs.size());
        };

        const U32 mr_obj_ctor = add_mref(rid_obj, ".ctor", {0x20, 0x00, 0x01});
        const U32 mr_vec2_x = add_mref(rid_vec2, "X", {0x06, 0x0c});
        const U32 mr_vec2_y = add_mref(rid_vec2, "Y", {0x06, 0x0c});
        const U32 mr_vec3_x = add_mref(rid_vec3, "X", {0x06, 0x0c});
        const U32 mr_vec3_y = add_mref(rid_vec3, "Y", {0x06, 0x0c});
        const U32 mr_vec3_z = add_mref(rid_vec3, "Z", {0x06, 0x0c});
        const U32 mr_vec4_x = add_mref(rid_vec4, "X", {0x06, 0x0c});
        const U32 mr_vec4_y = add_mref(rid_vec4, "Y", {0x06, 0x0c});
        const U32 mr_vec4_z = add_mref(rid_vec4, "Z", {0x06, 0x0c});
        const U32 mr_vec4_w = add_mref(rid_vec4, "W", {0x06, 0x0c});

        const U32 mr_m3x2_det = add_mref(rid_m3x2, "GetDeterminant", {0x20, 0x00, 0x0c});
        auto make_get_sig = [&](const std::vector<U8>& ret) {
            std::vector<U8> s{0x20, 0x00};
            s.insert(s.end(), ret.begin(), ret.end());
            return s;
        };
        auto make_set_sig = [&](const std::vector<U8>& arg) {
            std::vector<U8> s{0x20, 0x01, 0x01};
            s.insert(s.end(), arg.begin(), arg.end());
            return s;
        };
        const U32 mr_m3x2_get_x = add_mref(rid_m3x2, "get_X", make_get_sig(sv_vec2));
        const U32 mr_m3x2_get_y = add_mref(rid_m3x2, "get_Y", make_get_sig(sv_vec2));
        const U32 mr_m3x2_get_z = add_mref(rid_m3x2, "get_Z", make_get_sig(sv_vec2));
        const U32 mr_m3x2_get_trans = add_mref(rid_m3x2, "get_Translation", make_get_sig(sv_vec2));
        const U32 mr_m3x2_get_isid = add_mref(rid_m3x2, "get_IsIdentity", {0x20, 0x00, 0x02});
        const U32 mr_m3x2_equals = add_mref(rid_m3x2, "Equals", [&] {
            std::vector<U8> s{0x20, 0x01, 0x02};
            s.insert(s.end(), sv_m3x2.begin(), sv_m3x2.end());
            return s;
        }());
        const U32 mr_m3x2_op_add = add_mref(rid_m3x2, "op_Addition", [&] {
            std::vector<U8> s{0x00, 0x02};
            s.insert(s.end(), sv_m3x2.begin(), sv_m3x2.end());
            s.insert(s.end(), sv_m3x2.begin(), sv_m3x2.end());
            s.insert(s.end(), sv_m3x2.begin(), sv_m3x2.end());
            return s;
        }());
        const U32 mr_m3x2_set_x = add_mref(rid_m3x2, "set_X", make_set_sig(sv_vec2));
        const U32 mr_m3x2_set_y = add_mref(rid_m3x2, "set_Y", make_set_sig(sv_vec2));
        const U32 mr_m3x2_set_z = add_mref(rid_m3x2, "set_Z", make_set_sig(sv_vec2));
        const U32 mr_m3x2_f[6] = {
            add_mref(rid_m3x2, "M11", {0x06, 0x0c}), add_mref(rid_m3x2, "M12", {0x06, 0x0c}),
            add_mref(rid_m3x2, "M21", {0x06, 0x0c}), add_mref(rid_m3x2, "M22", {0x06, 0x0c}),
            add_mref(rid_m3x2, "M31", {0x06, 0x0c}), add_mref(rid_m3x2, "M32", {0x06, 0x0c}),
        };

        const U32 mr_m4x4_det = add_mref(rid_m4x4, "GetDeterminant", {0x20, 0x00, 0x0c});
        const U32 mr_m4x4_get_x = add_mref(rid_m4x4, "get_X", make_get_sig(sv_vec4));
        const U32 mr_m4x4_get_y = add_mref(rid_m4x4, "get_Y", make_get_sig(sv_vec4));
        const U32 mr_m4x4_get_z = add_mref(rid_m4x4, "get_Z", make_get_sig(sv_vec4));
        const U32 mr_m4x4_get_w = add_mref(rid_m4x4, "get_W", make_get_sig(sv_vec4));
        const U32 mr_m4x4_get_trans = add_mref(rid_m4x4, "get_Translation", make_get_sig(sv_vec3));
        const U32 mr_m4x4_get_isid = add_mref(rid_m4x4, "get_IsIdentity", {0x20, 0x00, 0x02});
        const U32 mr_m4x4_equals = add_mref(rid_m4x4, "Equals", [&] {
            std::vector<U8> s{0x20, 0x01, 0x02};
            s.insert(s.end(), sv_m4x4.begin(), sv_m4x4.end());
            return s;
        }());
        const U32 mr_vec4_equals = add_mref(rid_vec4, "Equals", [&] {
            std::vector<U8> s{0x20, 0x01, 0x02};
            s.insert(s.end(), sv_vec4.begin(), sv_vec4.end());
            return s;
        }());
        const U32 mr_m4x4_op_add = add_mref(rid_m4x4, "op_Addition", [&] {
            std::vector<U8> s{0x00, 0x02};
            s.insert(s.end(), sv_m4x4.begin(), sv_m4x4.end());
            s.insert(s.end(), sv_m4x4.begin(), sv_m4x4.end());
            s.insert(s.end(), sv_m4x4.begin(), sv_m4x4.end());
            return s;
        }());
        const U32 mr_m4x4_set_x = add_mref(rid_m4x4, "set_X", make_set_sig(sv_vec4));
        const U32 mr_m4x4_set_y = add_mref(rid_m4x4, "set_Y", make_set_sig(sv_vec4));
        const U32 mr_m4x4_set_z = add_mref(rid_m4x4, "set_Z", make_set_sig(sv_vec4));
        const U32 mr_m4x4_set_w = add_mref(rid_m4x4, "set_W", make_set_sig(sv_vec4));
        const U32 mr_m4x4_f[16] = {
            add_mref(rid_m4x4, "M11", {0x06, 0x0c}), add_mref(rid_m4x4, "M12", {0x06, 0x0c}),
            add_mref(rid_m4x4, "M13", {0x06, 0x0c}), add_mref(rid_m4x4, "M14", {0x06, 0x0c}),
            add_mref(rid_m4x4, "M21", {0x06, 0x0c}), add_mref(rid_m4x4, "M22", {0x06, 0x0c}),
            add_mref(rid_m4x4, "M23", {0x06, 0x0c}), add_mref(rid_m4x4, "M24", {0x06, 0x0c}),
            add_mref(rid_m4x4, "M31", {0x06, 0x0c}), add_mref(rid_m4x4, "M32", {0x06, 0x0c}),
            add_mref(rid_m4x4, "M33", {0x06, 0x0c}), add_mref(rid_m4x4, "M34", {0x06, 0x0c}),
            add_mref(rid_m4x4, "M41", {0x06, 0x0c}), add_mref(rid_m4x4, "M42", {0x06, 0x0c}),
            add_mref(rid_m4x4, "M43", {0x06, 0x0c}), add_mref(rid_m4x4, "M44", {0x06, 0x0c}),
        };

        const U32 mr_f32_to_i32 = add_mref(rid_bitconv, "SingleToInt32Bits", {0x00, 0x01, 0x08, 0x0c});
        const U32 mr_unsafe_asref = add_mref(rid_unsafe, "AsRef", {0x10, 0x01, 0x01, 0x10, 0x1e, 0x00, 0x10, 0x1e, 0x00});
        const U32 mr_unsafe_as = add_mref(rid_unsafe, "As", {0x10, 0x02, 0x01, 0x10, 0x1e, 0x01, 0x10, 0x1e, 0x00});

        // MethodSpecs
        struct MethodSpecRow { U16 method; U16 sig; };
        std::vector<MethodSpecRow> method_specs;
        auto add_mspec = [&](U32 mref, const std::vector<U8>& sig) -> U32 {
            method_specs.push_back({static_cast<U16>(((mref & 0x00ffffffu) << 1) | 1u), add_blob(sig)});
            return 0x2b000000u | static_cast<U32>(method_specs.size());
        };
        std::vector<U8> msig_m3x2{0x0a, 0x01};
        msig_m3x2.insert(msig_m3x2.end(), sv_m3x2.begin(), sv_m3x2.end());
        const U32 ms_asref_m3x2 = add_mspec(mr_unsafe_asref, msig_m3x2);

        std::vector<U8> msig_m3x2_m3x2{0x0a, 0x02};
        msig_m3x2_m3x2.insert(msig_m3x2_m3x2.end(), sv_m3x2.begin(), sv_m3x2.end());
        msig_m3x2_m3x2.insert(msig_m3x2_m3x2.end(), sv_m3x2.begin(), sv_m3x2.end());
        const U32 ms_as_m3x2_m3x2 = add_mspec(mr_unsafe_as, msig_m3x2_m3x2);

        // StandAloneSigs (locals)
        std::vector<U16> standalone_sigs;
        auto add_lsig = [&](const std::vector<U8>& sig) -> U32 {
            standalone_sigs.push_back(add_blob(sig));
            return 0x11000000u | static_cast<U32>(standalone_sigs.size());
        };
        auto lsig1 = [&](const std::vector<U8>& a) {
            std::vector<U8> s{0x07, 0x01};
            s.insert(s.end(), a.begin(), a.end());
            return add_lsig(s);
        };
        auto lsig2 = [&](const std::vector<U8>& a, const std::vector<U8>& b) {
            std::vector<U8> s{0x07, 0x02};
            s.insert(s.end(), a.begin(), a.end());
            s.insert(s.end(), b.begin(), b.end());
            return add_lsig(s);
        };
        auto lsig3 = [&](const std::vector<U8>& a, const std::vector<U8>& b, const std::vector<U8>& c) {
            std::vector<U8> s{0x07, 0x03};
            s.insert(s.end(), a.begin(), a.end());
            s.insert(s.end(), b.begin(), b.end());
            s.insert(s.end(), c.begin(), c.end());
            return add_lsig(s);
        };
        auto szarr_sig = [](const std::vector<U8>& elem) {
            std::vector<U8> s{0x1d};
            s.insert(s.end(), elem.begin(), elem.end());
            return s;
        };

        const U32 ls_m3x2 = lsig1(sv_m3x2);
        const U32 ls_m3x2_v2 = lsig2(sv_m3x2, sv_vec2);
        const U32 ls_m3x2_pair = lsig2(sv_m3x2, sv_m3x2);
        const U32 ls_m3x2_arr_v2 = lsig2(szarr_sig(sv_m3x2), sv_vec2);
        const U32 ls_m4x4 = lsig1(sv_m4x4);
        const U32 ls_m4x4_v4 = lsig2(sv_m4x4, sv_vec4);
        const U32 ls_m4x4_pair = lsig2(sv_m4x4, sv_m4x4);
        const U32 ls_m4x4_arr_v4 = lsig2(szarr_sig(sv_m4x4), sv_vec4);
        const U32 ls_holder_v2 = lsig3(cls_tdef_sig(3u), sv_vec2, sv_m3x2);
        const U32 ls_holder_v4_v3 = [&] {
            std::vector<U8> s{0x07, 0x04};
            auto c = cls_tdef_sig(3u);
            s.insert(s.end(), c.begin(), c.end());
            s.insert(s.end(), sv_vec4.begin(), sv_vec4.end());
            s.insert(s.end(), sv_vec3.begin(), sv_vec3.end());
            s.insert(s.end(), sv_m4x4.begin(), sv_m4x4.end());
            return add_lsig(s);
        }();
        const U32 ls_v2_v4 = lsig2(sv_vec2, sv_vec4);
        const U32 ls_holder_only = lsig1(cls_tdef_sig(3u));

        // Fields table (0x04):
        //   0x04000001 (Cases):    public static Matrix3x2 Secret (for T2' StaticAddress target!)
        //   0x04000002 (Holder):   public readonly Matrix3x2 M
        //   0x04000003 (Holder):   public readonly Matrix4x4 M4
        //   0x04000004 (Holder):   public readonly RoStruct S
        //   0x04000005 (RoStruct): public readonly byte Tag (creates 3B padding!)
        //   0x04000006 (RoStruct): public readonly Matrix3x2 M3
        //   0x04000007 (RoStruct): public readonly Matrix4x4 M4
        const U16 s_field_secret = add_str("Secret");
        const U16 s_field_m = add_str("M");
        const U16 s_field_m4 = add_str("M4");
        const U16 s_field_s = add_str("S");
        const U16 s_field_tag = add_str("Tag");
        const U16 s_field_m3 = add_str("M3");
        auto make_field_sig = [](const std::vector<U8>& t) {
            std::vector<U8> s{0x06};
            s.insert(s.end(), t.begin(), t.end());
            return s;
        };
        const U16 b_field_m3x2 = add_blob(make_field_sig(sv_m3x2));
        const U16 b_field_m4x4 = add_blob(make_field_sig(sv_m4x4));
        const U16 b_field_rostruct = add_blob(make_field_sig(sv_rostruct));
        const U16 b_field_u1 = add_blob_il({0x06, 0x05});
        constexpr U32 tok_field_secret = 0x04000001u;
        constexpr U32 tok_field_ro_m3x2 = 0x04000002u;
        constexpr U32 tok_field_ro_m4x4 = 0x04000003u;
        constexpr U32 tok_field_ro_s = 0x04000004u;
        constexpr U32 tok_field_rs_tag = 0x04000005u;
        constexpr U32 tok_field_rs_m3 = 0x04000006u;
        constexpr U32 tok_field_rs_m4 = 0x04000007u;

        // Helper IL emitters
        std::vector<U8> code_area;
        struct MethodRow { U32 rva; U16 impl; U16 flags; U16 name; U16 sig; U16 param; };
        std::vector<MethodRow> methods;
        auto add_method = [&](const char* name, U16 sig, const std::vector<U8>& il,
                              U32 local_sig = 0, U16 flags = 0x0096u, U16 max_stack = 20u) -> U32 {
            while (code_area.size() % 4u) code_area.push_back(0);
            const U32 rva = 0x2080u + static_cast<U32>(code_area.size());
            if (il.size() < 64u && !local_sig && max_stack <= 8u) {
                code_area.push_back(static_cast<U8>((il.size() << 2) | 2u));
            } else {
                const U16 fh = static_cast<U16>(0x3003u | (local_sig ? 0x0010u : 0u));
                code_area.push_back(static_cast<U8>(fh & 0xffu));
                code_area.push_back(static_cast<U8>(fh >> 8));
                code_area.push_back(static_cast<U8>(max_stack & 0xffu));
                code_area.push_back(static_cast<U8>(max_stack >> 8));
                const U32 sz = static_cast<U32>(il.size());
                for (U32 i = 0; i < 4u; ++i) code_area.push_back(static_cast<U8>(sz >> (8u * i)));
                for (U32 i = 0; i < 4u; ++i) code_area.push_back(static_cast<U8>(local_sig >> (8u * i)));
            }
            code_area.insert(code_area.end(), il.begin(), il.end());
            methods.push_back({rva, 0u, flags, add_str(name), sig, 1u});
            return 0x06000000u | static_cast<U32>(methods.size());
        };

        auto emit_op_tok = [](std::vector<U8>& il, U8 op, U32 tok) {
            il.push_back(op);
            for (U32 i = 0; i < 4u; ++i) il.push_back(static_cast<U8>(tok >> (8u * i)));
        };
        auto emit_r4 = [](std::vector<U8>& il, float v) {
            il.push_back(0x22);  // ldc.r4
            const U32 b = f32_bits(v);
            for (U32 i = 0; i < 4u; ++i) il.push_back(static_cast<U8>(b >> (8u * i)));
        };
        auto emit_r4_bits = [](std::vector<U8>& il, U32 b) {
            il.push_back(0x22);  // ldc.r4
            for (U32 i = 0; i < 4u; ++i) il.push_back(static_cast<U8>(b >> (8u * i)));
        };
        auto emit_i4 = [](std::vector<U8>& il, std::int32_t v) {
            il.push_back(0x20);  // ldc.i4
            const U32 u = static_cast<U32>(v);
            for (U32 i = 0; i < 4u; ++i) il.push_back(static_cast<U8>(u >> (8u * i)));
        };

        const U16 sig_i32_i32 = add_blob_il({0x00, 0x01, 0x08, 0x08});
        const U16 sig_ctor_void = add_blob_il({0x20, 0x00, 0x01});
        const U32 tok_tref_m3x2 = 0x01000000u | rid_m3x2;
        const U32 tok_tref_m4x4 = 0x01000000u | rid_m4x4;

        // Helper: populate Vector2 local (slot `loc`) via pure stfld (zero Vector128 ctor dependency!)
        auto emit_set_vec2_bits = [&](std::vector<U8>& il, U8 loc, U32 xb, U32 yb) {
            il.push_back(0x12); il.push_back(loc); emit_r4_bits(il, xb); emit_op_tok(il, 0x7d, mr_vec2_x);
            il.push_back(0x12); il.push_back(loc); emit_r4_bits(il, yb); emit_op_tok(il, 0x7d, mr_vec2_y);
        };
        auto emit_set_vec4_bits = [&](std::vector<U8>& il, U8 loc, U32 xb, U32 yb, U32 zb, U32 wb) {
            il.push_back(0x12); il.push_back(loc); emit_r4_bits(il, xb); emit_op_tok(il, 0x7d, mr_vec4_x);
            il.push_back(0x12); il.push_back(loc); emit_r4_bits(il, yb); emit_op_tok(il, 0x7d, mr_vec4_y);
            il.push_back(0x12); il.push_back(loc); emit_r4_bits(il, zb); emit_op_tok(il, 0x7d, mr_vec4_z);
            il.push_back(0x12); il.push_back(loc); emit_r4_bits(il, wb); emit_op_tok(il, 0x7d, mr_vec4_w);
        };

        // 1. Matrix3x2::GetDeterminant selected by case id (arg0 = 0..8), returning SingleToInt32Bits(det)!
        {
            const U32 cases[9][6] = {
                {f32_bits(1.0f), f32_bits(0.0f), f32_bits(0.0f), f32_bits(1.0f), f32_bits(0.0f), f32_bits(0.0f)},
                {f32_bits(3.0f), f32_bits(4.0f), f32_bits(2.0f), f32_bits(5.0f), f32_bits(9.0f), f32_bits(-7.0f)},
                {f32_bits(2.0f), f32_bits(4.0f), f32_bits(1.0f), f32_bits(2.0f), f32_bits(0.0f), f32_bits(0.0f)},
                {0x80000000u, f32_bits(-1.0f), f32_bits(0.0f), f32_bits(1.0f), 0u, 0u},
                {0x7fc00000u, f32_bits(1.0f), f32_bits(2.0f), f32_bits(3.0f), 0u, 0u},
                {0x7f800000u, f32_bits(0.0f), f32_bits(0.0f), f32_bits(1.0f), 0u, 0u},
                {0xff800000u, f32_bits(0.0f), f32_bits(0.0f), f32_bits(1.0f), 0u, 0u},
                {f32_bits(1e-22f), f32_bits(0.0f), f32_bits(0.0f), f32_bits(1e-22f), 0u, 0u},
                {f32_bits(1e20f), f32_bits(0.0f), f32_bits(0.0f), f32_bits(1e20f), 0u, 0u},
            };
            std::vector<U8> il;
            for (U32 idx = 0; idx < 9u; ++idx) {
                il.push_back(0x02);  // ldarg.0
                emit_i4(il, static_cast<std::int32_t>(idx));
                il.push_back(0x40);  // bne.un (4-byte rel)
                const std::size_t next_patch = il.size();
                il.insert(il.end(), 4u, 0);
                for (U32 k = 0; k < 6u; ++k) {
                    il.push_back(0x12); il.push_back(0x00);
                    emit_r4_bits(il, cases[idx][k]);
                    emit_op_tok(il, 0x7d, mr_m3x2_f[k]);
                }
                il.push_back(0x12); il.push_back(0x00);
                emit_op_tok(il, 0x28, mr_m3x2_det);
                emit_op_tok(il, 0x28, mr_f32_to_i32);
                il.push_back(0x2a);
                const U32 rel = static_cast<U32>(il.size() - (next_patch + 4u));
                for (U32 b = 0; b < 4u; ++b) il[next_patch + b] = static_cast<U8>(rel >> (8u * b));
            }
            emit_i4(il, -1);
            il.push_back(0x2a);
            m_m3x2_det_cases = add_method("M3x2DetCases", sig_i32_i32, il, ls_m3x2);
        }

        // 2. Matrix3x2 set_X/Y/Z (AsImpl) + get_X/Y/Z (AsROImpl) + M11/M32 field check + GetDeterminant
        {
            std::vector<U8> il;
            // Seed initial Matrix3x2 fields 1..6 via stfld
            for (U32 k = 0; k < 6u; ++k) {
                il.push_back(0x12); il.push_back(0x00);
                emit_r4(il, static_cast<float>(k + 1u));
                emit_op_tok(il, 0x7d, mr_m3x2_f[k]);
            }
            // loc.0.set_X((10.5f, -2.25f))
            emit_set_vec2_bits(il, 1u, f32_bits(10.5f), f32_bits(-2.25f));
            il.push_back(0x12); il.push_back(0x00); il.push_back(0x07);
            emit_op_tok(il, 0x28, mr_m3x2_set_x);
            // loc.0.set_Y((4.0f, 8.5f))
            emit_set_vec2_bits(il, 1u, f32_bits(4.0f), f32_bits(8.5f));
            il.push_back(0x12); il.push_back(0x00); il.push_back(0x07);
            emit_op_tok(il, 0x28, mr_m3x2_set_y);
            // loc.0.set_Z((-0.0f, 99.75f))
            emit_set_vec2_bits(il, 1u, 0x80000000u, f32_bits(99.75f));
            il.push_back(0x12); il.push_back(0x00); il.push_back(0x07);
            emit_op_tok(il, 0x28, mr_m3x2_set_z);

            auto emit_branch = [&](std::int32_t id, const auto& body_fn) {
                il.push_back(0x02);
                emit_i4(il, id);
                il.push_back(0x40);
                const std::size_t p = il.size();
                il.insert(il.end(), 4u, 0);
                body_fn();
                emit_op_tok(il, 0x28, mr_f32_to_i32);
                il.push_back(0x2a);
                const U32 rel = static_cast<U32>(il.size() - (p + 4u));
                for (U32 b = 0; b < 4u; ++b) il[p + b] = static_cast<U8>(rel >> (8u * b));
            };
            auto get_row_comp = [&](U32 getter, U32 field) {
                il.push_back(0x12); il.push_back(0x00);
                emit_op_tok(il, 0x28, getter);
                il.push_back(0x0b);  // stloc.1 (Vector2)
                il.push_back(0x12); il.push_back(0x01);
                emit_op_tok(il, 0x7b, field);
            };
            emit_branch(0, [&] { get_row_comp(mr_m3x2_get_x, mr_vec2_x); });
            emit_branch(1, [&] { get_row_comp(mr_m3x2_get_x, mr_vec2_y); });
            emit_branch(2, [&] { get_row_comp(mr_m3x2_get_y, mr_vec2_x); });
            emit_branch(3, [&] { get_row_comp(mr_m3x2_get_y, mr_vec2_y); });
            emit_branch(4, [&] { get_row_comp(mr_m3x2_get_z, mr_vec2_x); });
            emit_branch(5, [&] { get_row_comp(mr_m3x2_get_z, mr_vec2_y); });
            emit_branch(6, [&] { il.push_back(0x12); il.push_back(0x00); emit_op_tok(il, 0x7b, mr_m3x2_f[0]); });
            emit_branch(7, [&] { il.push_back(0x12); il.push_back(0x00); emit_op_tok(il, 0x7b, mr_m3x2_f[5]); });
            emit_branch(8, [&] { il.push_back(0x12); il.push_back(0x00); emit_op_tok(il, 0x28, mr_m3x2_det); });
            emit_i4(il, -1);
            il.push_back(0x2a);
            m_m3x2_row_roundtrip = add_method("M3x2RowRoundtrip", sig_i32_i32, il, ls_m3x2_v2);
        }

        // 3. Heap array Matrix3x2[2] interior ByRef passed to set_X / set_Y / GetDeterminant (for GC stress!)
        {
            std::vector<U8> il;
            il.push_back(0x18);
            emit_op_tok(il, 0x8d, tok_tref_m3x2);
            il.push_back(0x0a);
            emit_set_vec2_bits(il, 1u, f32_bits(6.0f), f32_bits(1.0f));
            il.push_back(0x06); il.push_back(0x17);
            emit_op_tok(il, 0x8f, tok_tref_m3x2);
            il.push_back(0x07);
            emit_op_tok(il, 0x28, mr_m3x2_set_x);
            emit_set_vec2_bits(il, 1u, f32_bits(2.0f), f32_bits(5.0f));
            il.push_back(0x06); il.push_back(0x17);
            emit_op_tok(il, 0x8f, tok_tref_m3x2);
            il.push_back(0x07);
            emit_op_tok(il, 0x28, mr_m3x2_set_y);
            il.push_back(0x06); il.push_back(0x17);
            emit_op_tok(il, 0x8f, tok_tref_m3x2);
            emit_op_tok(il, 0x28, mr_m3x2_det);
            emit_op_tok(il, 0x28, mr_f32_to_i32);
            il.push_back(0x2a);
            m_m3x2_array_gc = add_method("M3x2ArrayGc", sig_i32_i32, il, ls_m3x2_arr_v2);
        }

        // 4. Matrix4x4::GetDeterminant cases (arg0 = 0..6)
        {
            const float m_cases[7][16] = {
                {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1},
                {2,0,0,0, 0,3,0,0, 0,0,5,0, 0,0,0,7},
                {1,2,0,1, 0,1,3,0, 2,0,1,2, 1,1,0,4},
                {1,2,3,4, 2,4,6,8, 0,1,0,1, 1,0,1,0},
                {bits_f32(0x7fc00000u),0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1},
                {bits_f32(0x7f800000u),0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1},
                {bits_f32(0xff800000u),0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1},
            };
            std::vector<U8> il;
            for (U32 idx = 0; idx < 7u; ++idx) {
                il.push_back(0x02);
                emit_i4(il, static_cast<std::int32_t>(idx));
                il.push_back(0x40);
                const std::size_t p = il.size();
                il.insert(il.end(), 4u, 0);
                for (U32 k = 0; k < 16u; ++k) {
                    il.push_back(0x12); il.push_back(0x00);
                    emit_r4(il, m_cases[idx][k]);
                    emit_op_tok(il, 0x7d, mr_m4x4_f[k]);
                }
                il.push_back(0x12); il.push_back(0x00);
                emit_op_tok(il, 0x28, mr_m4x4_det);
                emit_op_tok(il, 0x28, mr_f32_to_i32);
                il.push_back(0x2a);
                const U32 rel = static_cast<U32>(il.size() - (p + 4u));
                for (U32 b = 0; b < 4u; ++b) il[p + b] = static_cast<U8>(rel >> (8u * b));
            }
            emit_i4(il, -1);
            il.push_back(0x2a);
            m_m4x4_det_cases = add_method("M4x4DetCases", sig_i32_i32, il, ls_m4x4);
        }

        // 5. Matrix4x4 set_X/Y/Z/W (AsImpl) + get_X/Y/Z/W (AsROImpl) + M11/M44 + GetDeterminant
        {
            std::vector<U8> il;
            emit_set_vec4_bits(il, 1u, f32_bits(2.0f), 0u, 0u, 0u);
            il.push_back(0x12); il.push_back(0x00); il.push_back(0x07);
            emit_op_tok(il, 0x28, mr_m4x4_set_x);

            emit_set_vec4_bits(il, 1u, 0u, f32_bits(3.0f), 0u, 0u);
            il.push_back(0x12); il.push_back(0x00); il.push_back(0x07);
            emit_op_tok(il, 0x28, mr_m4x4_set_y);

            emit_set_vec4_bits(il, 1u, 0u, 0u, f32_bits(-4.5f), 0u);
            il.push_back(0x12); il.push_back(0x00); il.push_back(0x07);
            emit_op_tok(il, 0x28, mr_m4x4_set_z);

            emit_set_vec4_bits(il, 1u, 0x80000000u, f32_bits(1.5f), f32_bits(-2.5f), f32_bits(5.0f));
            il.push_back(0x12); il.push_back(0x00); il.push_back(0x07);
            emit_op_tok(il, 0x28, mr_m4x4_set_w);

            auto emit_branch = [&](std::int32_t id, const auto& body_fn) {
                il.push_back(0x02);
                emit_i4(il, id);
                il.push_back(0x40);
                const std::size_t p = il.size();
                il.insert(il.end(), 4u, 0);
                body_fn();
                emit_op_tok(il, 0x28, mr_f32_to_i32);
                il.push_back(0x2a);
                const U32 rel = static_cast<U32>(il.size() - (p + 4u));
                for (U32 b = 0; b < 4u; ++b) il[p + b] = static_cast<U8>(rel >> (8u * b));
            };
            auto get_row_comp = [&](U32 getter, U32 field) {
                il.push_back(0x12); il.push_back(0x00);
                emit_op_tok(il, 0x28, getter);
                il.push_back(0x0b);  // stloc.1 (Vector4)
                il.push_back(0x12); il.push_back(0x01);
                emit_op_tok(il, 0x7b, field);
            };
            emit_branch(0, [&] { get_row_comp(mr_m4x4_get_x, mr_vec4_x); });
            emit_branch(1, [&] { get_row_comp(mr_m4x4_get_y, mr_vec4_y); });
            emit_branch(2, [&] { get_row_comp(mr_m4x4_get_z, mr_vec4_z); });
            emit_branch(3, [&] { get_row_comp(mr_m4x4_get_w, mr_vec4_x); });  // -0.0f
            emit_branch(4, [&] { get_row_comp(mr_m4x4_get_w, mr_vec4_w); });
            emit_branch(5, [&] { il.push_back(0x12); il.push_back(0x00); emit_op_tok(il, 0x7b, mr_m4x4_f[0]); });
            emit_branch(6, [&] { il.push_back(0x12); il.push_back(0x00); emit_op_tok(il, 0x7b, mr_m4x4_f[15]); });
            emit_branch(7, [&] { il.push_back(0x12); il.push_back(0x00); emit_op_tok(il, 0x28, mr_m4x4_det); });
            emit_i4(il, -1);
            il.push_back(0x2a);
            m_m4x4_row_roundtrip = add_method("M4x4RowRoundtrip", sig_i32_i32, il, ls_m4x4_v4);
        }

        // 6. Heap array Matrix4x4[2] interior ByRef passed to set_X/Y/Z/W & GetDeterminant (GC stress!)
        {
            std::vector<U8> il;
            il.push_back(0x18);
            emit_op_tok(il, 0x8d, tok_tref_m4x4);
            il.push_back(0x0a);
            auto set_diag = [&](U32 setter, float x, float y, float z, float w) {
                emit_set_vec4_bits(il, 1u, f32_bits(x), f32_bits(y), f32_bits(z), f32_bits(w));
                il.push_back(0x06); il.push_back(0x17);
                emit_op_tok(il, 0x8f, tok_tref_m4x4);
                il.push_back(0x07);
                emit_op_tok(il, 0x28, setter);
            };
            set_diag(mr_m4x4_set_x, 2, 0, 0, 0);
            set_diag(mr_m4x4_set_y, 0, 3, 0, 0);
            set_diag(mr_m4x4_set_z, 0, 0, 4, 0);
            set_diag(mr_m4x4_set_w, 0, 0, 0, 5);
            il.push_back(0x06); il.push_back(0x17);
            emit_op_tok(il, 0x8f, tok_tref_m4x4);
            emit_op_tok(il, 0x28, mr_m4x4_det);
            emit_op_tok(il, 0x28, mr_f32_to_i32);
            il.push_back(0x2a);
            m_m4x4_array_gc = add_method("M4x4ArrayGc", sig_i32_i32, il, ls_m4x4_arr_v4);
        }

        // 7. Matrix3x2::op_Addition (exercises Matrix3x2+Impl::AsM3x2 LIVE + touches static Cases::Secret for T2'!)
        {
            std::vector<U8> il;
            // Seed static Cases::Secret.M11 = 77.0f so plan.fields includes Cases::Secret!
            emit_op_tok(il, 0x7f, tok_field_secret);  // ldsflda Cases::Secret
            emit_r4(il, 77.0f);
            emit_op_tok(il, 0x7d, mr_m3x2_f[0]);      // stfld M11
            // loc.0 = (1,2,3,4,5,6), loc.1 = (10,20,30,40,50,60)
            for (U32 k = 0; k < 6u; ++k) {
                il.push_back(0x12); il.push_back(0x00);
                emit_r4(il, static_cast<float>(k + 1u));
                emit_op_tok(il, 0x7d, mr_m3x2_f[k]);
                il.push_back(0x12); il.push_back(0x01);
                emit_r4(il, static_cast<float>((k + 1u) * 10u));
                emit_op_tok(il, 0x7d, mr_m3x2_f[k]);
            }
            il.push_back(0x06);  // ldloc.0
            il.push_back(0x07);  // ldloc.1
            emit_op_tok(il, 0x28, mr_m3x2_op_add);  // calls Matrix3x2+Impl::AsM3x2!
            il.push_back(0x0a);  // stloc.0
            il.push_back(0x12); il.push_back(0x00);
            emit_op_tok(il, 0x28, mr_m3x2_det);
            emit_op_tok(il, 0x28, mr_f32_to_i32);
            il.push_back(0x2a);
            m_m3x2_op_add = add_method("M3x2OpAdd", sig_i32_i32, il, ls_m3x2_pair);
        }

        // 8. Matrix4x4::op_Addition (exercises Matrix4x4+Impl::AsM4x4 LIVE!)
        {
            std::vector<U8> il;
            const float d0[4] = {1.0f, 2.0f, 3.0f, 4.0f};
            const float d1[4] = {1.0f, 1.0f, 2.0f, 3.0f};  // sum diag = (2, 3, 5, 7) -> det = 210.0f!
            for (U32 k = 0; k < 4u; ++k) {
                const U32 fidx = k * 5u;
                il.push_back(0x12); il.push_back(0x00);
                emit_r4(il, d0[k]);
                emit_op_tok(il, 0x7d, mr_m4x4_f[fidx]);
                il.push_back(0x12); il.push_back(0x01);
                emit_r4(il, d1[k]);
                emit_op_tok(il, 0x7d, mr_m4x4_f[fidx]);
            }
            il.push_back(0x06);
            il.push_back(0x07);
            emit_op_tok(il, 0x28, mr_m4x4_op_add);  // calls Matrix4x4+Impl::AsM4x4!
            il.push_back(0x0a);
            il.push_back(0x12); il.push_back(0x00);
            emit_op_tok(il, 0x28, mr_m4x4_det);
            emit_op_tok(il, 0x28, mr_f32_to_i32);
            il.push_back(0x2a);
            m_m4x4_op_add = add_method("M4x4OpAdd", sig_i32_i32, il, ls_m4x4_pair);
        }

        // 9. Negative Control: non-AsROImpl user method calling Unsafe.AsRef<Matrix3x2> MUST REJECT!
        {
            std::vector<U8> il{0x12, 0x00};
            emit_op_tok(il, 0x28, ms_asref_m3x2);
            il.push_back(0x26);
            il.push_back(0x16);
            il.push_back(0x2a);
            m_bad_unsafe_asref = add_method("BadUnsafeAsRef", sig_i32_i32, il, ls_m3x2);
        }

        // 10. Negative Control: local Matrix3x2 ByRef escape MUST REJECT!
        const U32 m_escape_callee = [&] {
            std::vector<U8> sig_ret_ref_m3x2{0x00, 0x00, 0x10};
            sig_ret_ref_m3x2.insert(sig_ret_ref_m3x2.end(), sv_m3x2.begin(), sv_m3x2.end());
            std::vector<U8> il{0x12, 0x00};
            emit_op_tok(il, 0x28, ms_as_m3x2_m3x2);
            il.push_back(0x2a);
            return add_method("BadEscapeCallee", add_blob(sig_ret_ref_m3x2), il, ls_m3x2);
        }();
        {
            std::vector<U8> il;
            emit_op_tok(il, 0x28, m_escape_callee);
            emit_op_tok(il, 0x28, mr_m3x2_det);
            emit_op_tok(il, 0x28, mr_f32_to_i32);
            il.push_back(0x2a);
            m_bad_local_escape = add_method("BadLocalEscape", sig_i32_i32, il);
        }

        // 10b. #1160/#1161: Vector4::Equals -> Vector128<float>::Equals (060050C6 IL=99 -> Vector64::GetElementUnsafe)
        {
            const U32 ls_v4_pair = lsig2(sv_vec4, sv_vec4);
            std::vector<U8> il;
            emit_set_vec4_bits(il, 0u, f32_bits(1.0f), f32_bits(2.0f), f32_bits(3.0f), f32_bits(4.0f));
            emit_set_vec4_bits(il, 1u, f32_bits(1.0f), f32_bits(2.0f), f32_bits(3.0f), f32_bits(4.0f));
            il.push_back(0x02);  // ldarg.0
            il.push_back(0x2c);  // brfalse.s equal_case
            il.push_back(0x0c);
            il.push_back(0x12); il.push_back(0x01);  // ldloca.s 1
            emit_r4(il, 9.0f);
            emit_op_tok(il, 0x7d, mr_vec4_w);  // loc1.W = 9.0f (unequal!)
            il.push_back(0x12); il.push_back(0x00);  // ldloca.s 0
            il.push_back(0x07);                      // ldloc.1
            emit_op_tok(il, 0x28, mr_vec4_equals);
            il.push_back(0x2a);
            m_vec128_equals = add_method("Vec128Equals", sig_i32_i32, il, ls_v4_pair);
        }

        // Reserve tokens for Holder::.ctor (owned by TypeDef 3), RoStruct::.ctor and RoStruct::Compute (TypeDef 4).
        // We emit 5 more Cases methods below before Holder::.ctor.
        const U32 base_after_cases = static_cast<U32>(methods.size()) + 6u;
        const U32 tok_holder_ctor = 0x06000000u | base_after_cases;
        const U32 tok_rostruct_ctor = 0x06000000u | (base_after_cases + 1u);
        const U32 tok_rostruct_compute = 0x06000000u | (base_after_cases + 2u);

        // 11. DEFECT-A3-2 + #1161 Positive: readonly Matrix3x2 field (ldflda readonly_byref=true, NO defensive copy!)
        //     arg0: 0=GetDeterminant(7), 1=get_X.X(3), 2=get_Y.Y(5), 3=get_Z.Y(9), 4=get_Translation.X(7),
        //           5=get_IsIdentity(0), 6=Equals(same->1), 7=Equals(diff->0)
        {
            std::vector<U8> il;
            emit_op_tok(il, 0x73, tok_holder_ctor);
            il.push_back(0x0a);  // loc.0 = Holder
            auto emit_br = [&](std::int32_t id, const auto& body_fn, bool is_f32) {
                il.push_back(0x02);
                emit_i4(il, id);
                il.push_back(0x40);
                const std::size_t p = il.size();
                il.insert(il.end(), 4u, 0);
                body_fn();
                if (is_f32) emit_op_tok(il, 0x28, mr_f32_to_i32);
                il.push_back(0x2a);
                const U32 rel = static_cast<U32>(il.size() - (p + 4u));
                for (U32 b = 0; b < 4u; ++b) il[p + b] = static_cast<U8>(rel >> (8u * b));
            };
            auto ldflda_ro_m3 = [&] {
                il.push_back(0x06);
                emit_op_tok(il, 0x7c, tok_field_ro_m3x2);
            };
            emit_br(0, [&] { ldflda_ro_m3(); emit_op_tok(il, 0x28, mr_m3x2_det); }, true);
            emit_br(1, [&] { ldflda_ro_m3(); emit_op_tok(il, 0x28, mr_m3x2_get_x); il.push_back(0x0b); il.push_back(0x12); il.push_back(0x01); emit_op_tok(il, 0x7b, mr_vec2_x); }, true);
            emit_br(2, [&] { ldflda_ro_m3(); emit_op_tok(il, 0x28, mr_m3x2_get_y); il.push_back(0x0b); il.push_back(0x12); il.push_back(0x01); emit_op_tok(il, 0x7b, mr_vec2_y); }, true);
            emit_br(3, [&] { ldflda_ro_m3(); emit_op_tok(il, 0x28, mr_m3x2_get_z); il.push_back(0x0b); il.push_back(0x12); il.push_back(0x01); emit_op_tok(il, 0x7b, mr_vec2_y); }, true);
            emit_br(4, [&] { ldflda_ro_m3(); emit_op_tok(il, 0x28, mr_m3x2_get_trans); il.push_back(0x0b); il.push_back(0x12); il.push_back(0x01); emit_op_tok(il, 0x7b, mr_vec2_x); }, true);
            emit_br(5, [&] { ldflda_ro_m3(); emit_op_tok(il, 0x28, mr_m3x2_get_isid); }, false);
            emit_br(6, [&] {
                il.push_back(0x06); emit_op_tok(il, 0x7b, tok_field_ro_m3x2); il.push_back(0x0c);  // loc.2 = copy
                ldflda_ro_m3(); il.push_back(0x08);
                emit_op_tok(il, 0x28, mr_m3x2_equals);
            }, false);
            emit_br(7, [&] {
                il.push_back(0x06); emit_op_tok(il, 0x7b, tok_field_ro_m3x2); il.push_back(0x0c);
                il.push_back(0x12); il.push_back(0x02); emit_r4(il, 99.0f); emit_op_tok(il, 0x7d, mr_m3x2_f[0]);
                ldflda_ro_m3(); il.push_back(0x08);
                emit_op_tok(il, 0x28, mr_m3x2_equals);
            }, false);
            emit_i4(il, -1);
            il.push_back(0x2a);
            m_ro_field_m3x2 = add_method("RoFieldM3x2", sig_i32_i32, il, ls_holder_v2);
        }

        // 12. DEFECT-A3-2 + #1161 Positive: readonly Matrix4x4 field (ldflda readonly_byref=true, NO defensive copy!)
        //     arg0: 0=GetDeterminant(210), 1=get_X.X(2), 2=get_Y.Y(3), 3=get_Z.Z(5), 4=get_W.W(7),
        //           5=get_Translation.Z(13), 6=get_IsIdentity(0), 7=Equals(same->1), 8=Equals(diff->0)
        {
            std::vector<U8> il;
            emit_op_tok(il, 0x73, tok_holder_ctor);
            il.push_back(0x0a);  // loc.0 = Holder
            auto emit_br = [&](std::int32_t id, const auto& body_fn, bool is_f32) {
                il.push_back(0x02);
                emit_i4(il, id);
                il.push_back(0x40);
                const std::size_t p = il.size();
                il.insert(il.end(), 4u, 0);
                body_fn();
                if (is_f32) emit_op_tok(il, 0x28, mr_f32_to_i32);
                il.push_back(0x2a);
                const U32 rel = static_cast<U32>(il.size() - (p + 4u));
                for (U32 b = 0; b < 4u; ++b) il[p + b] = static_cast<U8>(rel >> (8u * b));
            };
            auto ldflda_ro_m4 = [&] {
                il.push_back(0x06);
                emit_op_tok(il, 0x7c, tok_field_ro_m4x4);
            };
            emit_br(0, [&] { ldflda_ro_m4(); emit_op_tok(il, 0x28, mr_m4x4_det); }, true);
            emit_br(1, [&] { ldflda_ro_m4(); emit_op_tok(il, 0x28, mr_m4x4_get_x); il.push_back(0x0b); il.push_back(0x12); il.push_back(0x01); emit_op_tok(il, 0x7b, mr_vec4_x); }, true);
            emit_br(2, [&] { ldflda_ro_m4(); emit_op_tok(il, 0x28, mr_m4x4_get_y); il.push_back(0x0b); il.push_back(0x12); il.push_back(0x01); emit_op_tok(il, 0x7b, mr_vec4_y); }, true);
            emit_br(3, [&] { ldflda_ro_m4(); emit_op_tok(il, 0x28, mr_m4x4_get_z); il.push_back(0x0b); il.push_back(0x12); il.push_back(0x01); emit_op_tok(il, 0x7b, mr_vec4_z); }, true);
            emit_br(4, [&] { ldflda_ro_m4(); emit_op_tok(il, 0x28, mr_m4x4_get_w); il.push_back(0x0b); il.push_back(0x12); il.push_back(0x01); emit_op_tok(il, 0x7b, mr_vec4_w); }, true);
            emit_br(5, [&] { ldflda_ro_m4(); emit_op_tok(il, 0x28, mr_m4x4_get_trans); il.push_back(0x0c); il.push_back(0x12); il.push_back(0x02); emit_op_tok(il, 0x7b, mr_vec3_z); }, true);
            emit_br(6, [&] { ldflda_ro_m4(); emit_op_tok(il, 0x28, mr_m4x4_get_isid); }, false);
            emit_br(7, [&] {
                il.push_back(0x06); emit_op_tok(il, 0x7b, tok_field_ro_m4x4); il.push_back(0x0d);  // loc.3 = copy
                ldflda_ro_m4(); il.push_back(0x09);
                emit_op_tok(il, 0x28, mr_m4x4_equals);
            }, false);
            emit_br(8, [&] {
                il.push_back(0x06); emit_op_tok(il, 0x7b, tok_field_ro_m4x4); il.push_back(0x0d);
                il.push_back(0x12); il.push_back(0x03); emit_r4(il, 99.0f); emit_op_tok(il, 0x7d, mr_m4x4_f[15]);
                ldflda_ro_m4(); il.push_back(0x09);
                emit_op_tok(il, 0x28, mr_m4x4_equals);
            }, false);
            emit_i4(il, -1);
            il.push_back(0x2a);
            m_ro_field_m4x4 = add_method("RoFieldM4x4", sig_i32_i32, il, ls_holder_v4_v3);
        }

        // 13. DEFECT-A3-2 Positive: padded readonly struct Holder::S -> RoStruct::Compute()!
        {
            std::vector<U8> il;
            emit_op_tok(il, 0x73, tok_holder_ctor);
            il.push_back(0x0a);
            il.push_back(0x06);
            emit_op_tok(il, 0x7c, tok_field_ro_s);  // ldflda readonly Holder::S (padded readonly struct!)
            emit_op_tok(il, 0x28, tok_rostruct_compute);
            emit_op_tok(il, 0x28, mr_f32_to_i32);
            il.push_back(0x2a);
            m_ro_struct_holder = add_method("RoStructHolder", sig_i32_i32, il, ls_holder_only);
        }

        // 14. DEFECT-A3-2 Negative: mutating Matrix3x2::set_X on readonly field -> Controlled address refusal!
        {
            std::vector<U8> il;
            emit_op_tok(il, 0x73, tok_holder_ctor);
            il.push_back(0x0a);
            emit_set_vec2_bits(il, 1u, f32_bits(1.0f), f32_bits(2.0f));
            il.push_back(0x06);
            emit_op_tok(il, 0x7c, tok_field_ro_m3x2);
            il.push_back(0x07);
            emit_op_tok(il, 0x28, mr_m3x2_set_x);
            il.push_back(0x16);
            il.push_back(0x2a);
            m_bad_readonly_set_x = add_method("BadReadonlySetX", sig_i32_i32, il, ls_holder_v2);
        }

        // 15. DEFECT-A3-2 Negative: mutating Matrix4x4::set_X on readonly field -> Controlled address refusal!
        {
            std::vector<U8> il;
            emit_op_tok(il, 0x73, tok_holder_ctor);
            il.push_back(0x0a);
            emit_set_vec4_bits(il, 1u, f32_bits(1.0f), f32_bits(2.0f), f32_bits(3.0f), f32_bits(4.0f));
            il.push_back(0x06);
            emit_op_tok(il, 0x7c, tok_field_ro_m4x4);
            il.push_back(0x07);
            emit_op_tok(il, 0x28, mr_m4x4_set_x);
            il.push_back(0x16);
            il.push_back(0x2a);
            m_bad_readonly_set_x4 = add_method("BadReadonlySetX4", sig_i32_i32, il, ls_holder_v4_v3);
        }

        // TypeDef 3 (Holder) methods: Holder::.ctor() initializing readonly M, M4, S!
        const U32 holder_first_method = static_cast<U32>(methods.size()) + 1u;
        {
            std::vector<U8> il{0x02};
            emit_op_tok(il, 0x28, mr_obj_ctor);
            // Initialize this.M = (3, 4, 2, 5, 7, 9) -> det = 7.0f
            const float m3_vals[6] = {3.0f, 4.0f, 2.0f, 5.0f, 7.0f, 9.0f};
            for (U32 k = 0; k < 6u; ++k) {
                il.push_back(0x02);
                emit_op_tok(il, 0x7c, tok_field_ro_m3x2);
                emit_r4(il, m3_vals[k]);
                emit_op_tok(il, 0x7d, mr_m3x2_f[k]);
            }
            // Initialize this.M4 = diag(2, 3, 5, 7) + W=(11, 12, 13, 7) -> det = 210.0f
            const float m4_vals[16] = {2,0,0,0, 0,3,0,0, 0,0,5,0, 11,12,13,7};
            for (U32 k = 0; k < 16u; ++k) {
                if (m4_vals[k] == 0.0f) continue;
                il.push_back(0x02);
                emit_op_tok(il, 0x7c, tok_field_ro_m4x4);
                emit_r4(il, m4_vals[k]);
                emit_op_tok(il, 0x7d, mr_m4x4_f[k]);
            }
            // Initialize this.S = new RoStruct(42)
            il.push_back(0x02);
            emit_i4(il, 42);
            emit_op_tok(il, 0x73, tok_rostruct_ctor);
            emit_op_tok(il, 0x7d, tok_field_ro_s);
            il.push_back(0x2a);
            const U32 actual_ctor = add_method(".ctor", sig_ctor_void, il, 0u, 0x1886u, 8u);
            check(actual_ctor == tok_holder_ctor, "Holder ctor token mismatch");
        }

        // TypeDef 4 (RoStruct) methods: RoStruct::.ctor(byte) and RoStruct::Compute()!
        const U32 rostruct_first_method = static_cast<U32>(methods.size()) + 1u;
        {
            const U16 sig_rs_ctor = add_blob_il({0x20, 0x01, 0x01, 0x05});
            std::vector<U8> il;
            // this.Tag = arg1
            il.push_back(0x02); il.push_back(0x03);
            emit_op_tok(il, 0x7d, tok_field_rs_tag);
            // this.M3 = (4, 1, 2, 5, 1, 2) -> det = 18.0f, X.X = 4.0f
            const float m3v[6] = {4, 1, 2, 5, 1, 2};
            for (U32 k = 0; k < 6u; ++k) {
                il.push_back(0x02);
                emit_op_tok(il, 0x7c, tok_field_rs_m3);
                emit_r4(il, m3v[k]);
                emit_op_tok(il, 0x7d, mr_m3x2_f[k]);
            }
            // this.M4 = diag(1, 2, 3, 4) -> det = 24.0f, W.W = 4.0f
            const float m4d[4] = {1, 2, 3, 4};
            for (U32 k = 0; k < 4u; ++k) {
                il.push_back(0x02);
                emit_op_tok(il, 0x7c, tok_field_rs_m4);
                emit_r4(il, m4d[k]);
                emit_op_tok(il, 0x7d, mr_m4x4_f[k * 5u]);
            }
            il.push_back(0x2a);
            const U32 actual_rs_ctor = add_method(".ctor", sig_rs_ctor, il, 0u, 0x1886u, 8u);
            check(actual_rs_ctor == tok_rostruct_ctor, "RoStruct ctor token mismatch");
        }
        {
            const U16 sig_rs_compute = add_blob_il({0x20, 0x00, 0x0c});
            std::vector<U8> il;
            // M3.GetDeterminant() + M4.GetDeterminant() + M3.X.X + M4.W.W = 18 + 24 + 4 + 4 = 50.0f
            il.push_back(0x02); emit_op_tok(il, 0x7c, tok_field_rs_m3); emit_op_tok(il, 0x28, mr_m3x2_det);
            il.push_back(0x02); emit_op_tok(il, 0x7c, tok_field_rs_m4); emit_op_tok(il, 0x28, mr_m4x4_det);
            il.push_back(0x58);  // add
            il.push_back(0x02); emit_op_tok(il, 0x7c, tok_field_rs_m3); emit_op_tok(il, 0x28, mr_m3x2_get_x);
            il.push_back(0x0a); il.push_back(0x12); il.push_back(0x00); emit_op_tok(il, 0x7b, mr_vec2_x);
            il.push_back(0x58);  // add
            il.push_back(0x02); emit_op_tok(il, 0x7c, tok_field_rs_m4); emit_op_tok(il, 0x28, mr_m4x4_get_w);
            il.push_back(0x0b); il.push_back(0x12); il.push_back(0x01); emit_op_tok(il, 0x7b, mr_vec4_w);
            il.push_back(0x58);  // add
            il.push_back(0x2a);
            const U32 actual_rs_comp = add_method("Compute", sig_rs_compute, il, ls_v2_v4, 0x0086u, 8u);
            check(actual_rs_comp == tok_rostruct_compute, "RoStruct::Compute token mismatch");
        }

        // TypeDefs
        struct TypeDefRow { U32 flags; U16 name; U16 ns; U16 extends; U16 flist; U16 mlist; };
        const std::vector<TypeDefRow> types{
            {0x00000000u, add_str("<Module>"), 0, 0, 1, 1},
            {0x00100181u, s_cases, s_ns, static_cast<U16>(tdor_tref(rid_obj)), 1, 1},
            {0x00100001u, s_holder, s_ns, static_cast<U16>(tdor_tref(rid_obj)), 2, static_cast<U16>(holder_first_method)},
            {0x00100109u, s_rostruct, s_ns, static_cast<U16>(tdor_tref(rid_vt)), 5, static_cast<U16>(rostruct_first_method)},
        };
        (void)mr_vec3_x;
        (void)mr_vec3_y;

        // Metadata Root
        std::vector<U8> md;
        auto app = [&](U32 v, U32 w = 4) {
            for (U32 i = 0; i < w; ++i) md.push_back(static_cast<U8>(v >> (8u * i)));
        };
        auto app64 = [&](U64 v) {
            app(static_cast<U32>(v), 4);
            app(static_cast<U32>(v >> 32), 4);
        };
        auto pad4 = [&] { while (md.size() % 4u) md.push_back(0); };

        app(0x424a5342u);
        app(1, 2); app(1, 2); app(0);
        const char ver[] = "v4.0.30319\0\0";
        app(12);
        md.insert(md.end(), ver, ver + 12);
        app(0, 2);
        app(5, 2);

        auto add_stream_hdr = [&](const char* name) -> std::size_t {
            const std::size_t pos = md.size();
            app(0); app(0);
            for (const char* p = name; *p; ++p) md.push_back(static_cast<U8>(*p));
            md.push_back(0);
            pad4();
            return pos;
        };
        const auto h_til = add_stream_hdr("#~");
        const auto h_str = add_stream_hdr("#Strings");
        const auto h_us = add_stream_hdr("#US");
        const auto h_blb = add_stream_hdr("#Blob");
        const auto h_gds = add_stream_hdr("#GUID");

        auto close_stream = [&](std::size_t hdr_pos, U32 start) {
            pad4();
            const U32 size = static_cast<U32>(md.size()) - start;
            for (U32 i = 0; i < 4u; ++i) {
                md[hdr_pos + i] = static_cast<U8>(start >> (8u * i));
                md[hdr_pos + 4 + i] = static_cast<U8>(size >> (8u * i));
            }
        };

        const U32 til_start = static_cast<U32>(md.size());
        app(0);
        md.push_back(2); md.push_back(0); md.push_back(0); md.push_back(1);
        constexpr U64 valid_mask = (U64{1} << 0) | (U64{1} << 1) | (U64{1} << 2) |
                                   (U64{1} << 4) | (U64{1} << 6) | (U64{1} << 10) |
                                   (U64{1} << 17) | (U64{1} << 32) | (U64{1} << 35) | (U64{1} << 43);
        app64(valid_mask);
        app64(0);
        app(1);
        app(static_cast<U32>(type_refs.size()));
        app(static_cast<U32>(types.size()));
        app(7);  // Field (table 4): Secret + Holder::{M,M4,S} + RoStruct::{Tag,M3,M4}
        app(static_cast<U32>(methods.size()));
        app(static_cast<U32>(member_refs.size()));
        app(static_cast<U32>(standalone_sigs.size()));
        app(1);
        app(1);
        app(static_cast<U32>(method_specs.size()));

        app(0, 2); app(s_mod, 2); app(1, 2); app(0, 2); app(0, 2);
        for (const auto& tr : type_refs) {
            app(tr.scope, 2); app(tr.name, 2); app(tr.ns, 2);
        }
        for (const auto& t : types) {
            app(t.flags, 4); app(t.name, 2); app(t.ns, 2);
            app(t.extends, 2); app(t.flist, 2); app(t.mlist, 2);
        }
        // Field table (7 rows):
        app(0x0016u, 2); app(s_field_secret, 2); app(b_field_m3x2, 2);  // 1: public static Matrix3x2 Secret
        app(0x0026u, 2); app(s_field_m, 2); app(b_field_m3x2, 2);       // 2: Holder::M
        app(0x0026u, 2); app(s_field_m4, 2); app(b_field_m4x4, 2);      // 3: Holder::M4
        app(0x0026u, 2); app(s_field_s, 2); app(b_field_rostruct, 2);   // 4: Holder::S
        app(0x0026u, 2); app(s_field_tag, 2); app(b_field_u1, 2);       // 5: RoStruct::Tag
        app(0x0026u, 2); app(s_field_m3, 2); app(b_field_m3x2, 2);      // 6: RoStruct::M3
        app(0x0026u, 2); app(s_field_m4, 2); app(b_field_m4x4, 2);      // 7: RoStruct::M4
        for (const auto& m : methods) {
            app(m.rva, 4); app(m.impl, 2); app(m.flags, 2);
            app(m.name, 2); app(m.sig, 2); app(m.param, 2);
        }
        for (const auto& r : member_refs) {
            app(r.parent, 2); app(r.name, 2); app(r.sig, 2);
        }
        for (const auto sig : standalone_sigs) app(sig, 2);
        app(0x8004u, 4); app(1, 2); app(0, 2); app(0, 2); app(0, 2);
        app(0, 4); app(0, 2); app(s_asm, 2); app(0, 2);
        app(core_maj, 2); app(core_min, 2); app(core_bld, 2); app(core_rev, 2);
        app(core_flags, 4); app(b_core_pk, 2); app(s_core, 2); app(0, 2); app(0, 2);
        for (const auto& ms : method_specs) {
            app(ms.method, 2); app(ms.sig, 2);
        }
        close_stream(h_til, til_start);

        const U32 str_start = static_cast<U32>(md.size());
        md.insert(md.end(), strings.begin(), strings.end());
        close_stream(h_str, str_start);

        const U32 us_start = static_cast<U32>(md.size());
        md.push_back(0);
        close_stream(h_us, us_start);

        const U32 blb_start = static_cast<U32>(md.size());
        md.insert(md.end(), blobs.begin(), blobs.end());
        close_stream(h_blb, blb_start);

        const U32 guid_start = static_cast<U32>(md.size());
        for (U32 i = 0; i < 16u; ++i) md.push_back(static_cast<U8>(0x80 + i));
        close_stream(h_gds, guid_start);

        check(code_area.size() <= 0x4500u, "synthetic IL code area overflow");
        check(md.size() <= 0x3800u, "synthetic metadata overflow");
        pe.assign(0x8200u, 0);
        auto w = [&](U32 off, U32 val, U32 width = 4) {
            for (U32 i = 0; i < width; ++i) pe[off + i] = static_cast<U8>(val >> (8u * i));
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
        w(opt + 56, 0xc000u, 4);
        w(opt + 60, 0x0200u, 4);
        w(opt + 92, 16, 4);
        w(opt + 96 + 14 * 8, 0x2000u, 4);
        w(opt + 96 + 14 * 8 + 4, 72, 4);
        constexpr U32 sec = opt + 224;
        std::memcpy(pe.data() + sec, ".text", 5);
        w(sec + 8, 0x8000u, 4);
        w(sec + 12, 0x2000u, 4);
        w(sec + 16, 0x8000u, 4);
        w(sec + 20, 0x0200u, 4);
        w(sec + 36, 0x60000020u, 4);
        constexpr U32 cli = 0x200;
        w(cli + 0, 72, 4);
        w(cli + 4, 2, 2);
        w(cli + 6, 5, 2);
        w(cli + 8, 0x6600u, 4);
        w(cli + 12, static_cast<U32>(md.size()), 4);
        w(cli + 16, 1, 4);

        std::memcpy(pe.data() + 0x280, code_area.data(), code_area.size());
        std::memcpy(pe.data() + 0x4800, md.data(), md.size());
    }
};

// ============================================================================
// Part 4 Helper: Full Publication-Time Tamper Matrix
// ============================================================================
void verify_plan_tamper_matrix(types::InstantiationTable& table, const prepare::CallPlan& original_plan,
                               Service target_svc, const char* label) {
    // 1. Untampered compiles cleanly
    {
        vm::StaticState statics;
        (void)runtime::compile_calls(original_plan, statics);
    }
    // 2. !plan.instances MUST reject!
    {
        auto no_table = original_plan;
        no_table.instances = nullptr;
        vm::StaticState statics;
        rejects_any_step([&] { (void)runtime::compile_calls(no_table, statics); },
                         label, Error::Unsupported);
    }

    bool found = false;
    const auto check_reject = [&](const prepare::CallPlan& tampered, Id caller_id, const ManagedSite& bad_site,
                                  const char* detail) {
        rejects_stage8([&] { validate_restricted_site(table, caller_id, bad_site); }, detail);
        vm::StaticState statics;
        try {
            (void)runtime::compile_calls(tampered, statics);
        } catch (const Failure& f) {
            if (f.code == Error::Unsupported || f.code == Error::InternalError) {
                return;
            }
            throw std::runtime_error(std::string(detail) + " (unexpected compile_calls err=" +
                                     std::to_string(static_cast<int>(f.code)) + ")");
        }
        throw std::runtime_error(std::string("compile_calls did not reject tampered site: ") + detail);
    };

    for (std::size_t mi = 0; mi < original_plan.methods.size(); ++mi) {
        const auto& m = original_plan.methods[mi];
        for (std::size_t si = 0; si < m.checked.sites.size(); ++si) {
            const auto& site = m.checked.sites[si];
            if (static_cast<Service>(site.binding.service) != target_svc) continue;
            found = true;

            auto tamper = [&](const char* detail, auto mutator) {
                auto p = original_plan;
                mutator(p.methods[mi], p.methods[mi].checked.sites[si]);
                check_reject(p, p.methods[mi].id, p.methods[mi].checked.sites[si], detail);
            };

            // (a) Caller definition mismatch (only checked in compile_calls / valid_matrix_view_site)
            {
                auto p = original_plan;
                p.methods[mi].definition.token ^= 1u;
                check(!valid_matrix_view_site(table, p.methods[mi].id, p.methods[mi].definition,
                                              p.methods[mi].checked.sites[si]),
                      "caller definition mismatch must fail valid_matrix_view_site");
                vm::StaticState statics;
                rejects_any_step([&] { (void)runtime::compile_calls(p, statics); },
                                 "caller definition mismatch must fail compile_calls");
            }
            // (b) Wrong il_offset
            tamper("wrong il_offset", [](auto&, ManagedSite& s) {
                s.il_offset = s.il_offset == 1u ? 6u : 1u;
            });
            // (c) Cross-service swap (e.g. MatrixReadonlyImplView -> MatrixImplView inside AsROImpl!)
            tamper("cross-service swap", [&](auto&, ManagedSite& s) {
                s.binding.service = static_cast<Id>(
                    target_svc == Service::MatrixImplView ? Service::MatrixReadonlyImplView : Service::MatrixImplView);
            });
            // (d) Flip readonly_byref on parameter
            tamper("flip param readonly_byref", [](auto&, ManagedSite& s) {
                s.binding.parameters[0].readonly_byref = !s.binding.parameters[0].readonly_byref;
            });
            // (e) Flip readonly_byref on result/value
            tamper("flip result readonly_byref", [](auto&, ManagedSite& s) {
                s.binding.value.readonly_byref = !s.binding.value.readonly_byref;
                s.result.readonly_byref = !s.result.readonly_byref;
            });
            // (f) Zero symbol
            tamper("symbol == 0", [](auto&, ManagedSite& s) { s.binding.symbol = 0u; });
            // (g) Wrong slot-0/slot-1 root readonly_byref
            if (target_svc == Service::MatrixImplView) {
                tamper("slot-0 root readonly_byref=true on MatrixImplView", [](auto&, ManagedSite& s) {
                    for (auto& r : s.roots) {
                        if (r.slot == 0u) r.value.readonly_byref = true;
                    }
                });
            }
            if (target_svc != Service::MatrixReadonlyBorrow) {
                tamper("slot-1 root readonly_byref flip", [](auto&, ManagedSite& s) {
                    for (auto& r : s.roots) {
                        if (r.slot == s.source) r.value.readonly_byref = !r.value.readonly_byref;
                    }
                });
            }
            // (h) Missing slot-1 root
            tamper("missing slot-1 root", [](auto&, ManagedSite& s) {
                s.roots.erase(std::remove_if(s.roots.begin(), s.roots.end(),
                                             [&](const ir::Root& r) { return r.slot == s.source; }),
                              s.roots.end());
            });
            // (i) Missing slot-0 root
            tamper("missing slot-0 root", [](auto&, ManagedSite& s) {
                s.roots.erase(std::remove_if(s.roots.begin(), s.roots.end(),
                                             [](const ir::Root& r) { return r.slot == 0u; }),
                              s.roots.end());
            });
            // (j) Extra stray root
            tamper("extra stray root", [](auto&, ManagedSite& s) {
                s.roots.push_back({2u, s.binding.parameters[0]});
            });
            // (k) Wrong root type on slot-1
            tamper("wrong slot-1 root type", [&](auto&, ManagedSite& s) {
                for (auto& r : s.roots) {
                    if (r.slot == s.source) r.value.type = table.primitive(0x0c);
                }
            });
            // (l) Extraneous binding flag
            tamper("extraneous writes_receiver flag", [](auto&, ManagedSite& s) {
                s.binding.writes_receiver = true;
            });
            tamper("extraneous readonly_receiver flag", [](auto&, ManagedSite& s) {
                s.binding.readonly_receiver = true;
            });
            // (m) Wrong site.source / destination / count
            tamper("site.destination != site.source", [](auto&, ManagedSite& s) {
                s.destination = 0u;
            });
            tamper("site.count != 1", [](auto&, ManagedSite& s) {
                s.count = 2u;
            });
            // (n) site.result != site.binding.value
            tamper("site.result mismatch", [](auto&, ManagedSite& s) {
                s.result.readonly_byref = !s.result.readonly_byref;
            });
        }
    }
    check(found, label);
}

// ============================================================================
// Part 4B Helper: DEFECT-A3-1 Full CheckedMethod Body Exploit Matrix
// Reproduces ALL #1151 exploits: T1'' / T2' / T3'' / T4'' / T4b'' / T5' / T9'
// ============================================================================
void verify_body_exploits(types::InstantiationTable& table, const prepare::CallPlan& original_plan,
                          const char* label) {
    bool saw_any = false;
    const auto expect_compile_reject = [&](const prepare::CallPlan& tampered, Id caller_id,
                                           types::Definition caller_def,
                                           const ir::CheckedMethod& bad_body, const char* detail) {
        check(!valid_matrix_view_body(table, caller_id, caller_def, bad_body),
              (std::string("valid_matrix_view_body accepted: ") + detail).c_str());
        for (const auto& s : bad_body.sites) {
            if (is_matrix_view_service(static_cast<Service>(s.binding.service))) {
                check(!valid_matrix_view_site(table, caller_id, caller_def, s, &bad_body),
                      (std::string("valid_matrix_view_site(checked) accepted: ") + detail).c_str());
            }
        }
        vm::StaticState statics;
        try {
            (void)runtime::compile_calls(tampered, statics);
        } catch (const Failure& f) {
            if (f.code == Error::Unsupported || f.code == Error::InternalError) {
                return;
            }
            throw std::runtime_error(std::string(detail) + " (unexpected compile_calls err=" +
                                     std::to_string(static_cast<int>(f.code)) + ")");
        }
        throw std::runtime_error(std::string("compile_calls did not reject body exploit: ") + detail);
    };

    // Grab an existing static Matrix3x2 field (if present in plan) for real T2' StaticAddress exploit!
    const ir::ManagedSite* static_addr_template = nullptr;
    for (const auto& pm : original_plan.methods) {
        for (const auto& s : pm.checked.sites) {
            if (s.op == ManagedOp::StaticAddress) {
                static_addr_template = &s;
                break;
            }
        }
        if (static_addr_template) break;
    }

    for (std::size_t mi = 0; mi < original_plan.methods.size(); ++mi) {
        const auto& m = original_plan.methods[mi];
        if (!is_matrix_view_caller(table, m.id)) continue;
        saw_any = true;
        check(valid_matrix_view_body(table, m.id, m.definition, m.checked),
              "untampered Matrix helper body must pass valid_matrix_view_body");
        const bool is_ro = table.method(m.id).read_only_index != 0u;

        // T5' / T9': Redirect Return(slot 1) -> Return(slot 0) on ALL 6 helpers!
        {
            auto p = original_plan;
            auto& cm = p.methods[mi].checked;
            const std::size_t last = cm.sites.size() - 1u;
            cm.instructions[last].x = 0u;
            cm.sites[last].source = 0u;
            expect_compile_reject(p, m.id, m.definition, cm, "T5'/T9' Return(slot 1->slot 0)");
        }

        // T2': Replace ins[0] Copy(0->1) with StaticAddress (or forged site) leaving service site + Return intact!
        {
            auto p = original_plan;
            auto& cm = p.methods[mi].checked;
            if (static_addr_template) {
                cm.sites[0] = *static_addr_template;
                cm.sites[0].il_offset = 0u;
                cm.sites[0].destination = 1u;
                cm.sites[0].source = 0u;
                cm.sites[0].count = 0u;
                cm.instructions[0].x = 0u;
                cm.instructions[0].z = 0u;
            } else {
                cm.sites[0].op = ManagedOp::Address;
            }
            expect_compile_reject(p, m.id, m.definition, cm, "T2' replace ins[0] Copy with StaticAddress/Address");
        }

        // T1'' (mutable) / T4b'' (readonly): Delete ALL Matrix service sites, leaving Copy + Return!
        {
            auto p = original_plan;
            auto& cm = p.methods[mi].checked;
            auto copy_ins = cm.instructions.front();
            auto ret_ins = cm.instructions.back();
            auto copy_site = cm.sites.front();
            auto ret_site = cm.sites.back();
            ret_ins.y = 1u;
            cm.instructions = {copy_ins, ret_ins};
            cm.sites = {copy_site, ret_site};
            cm.blocks[0].count = 2u;
            expect_compile_reject(p, m.id, m.definition, cm,
                                  is_ro ? "T4b'' delete BOTH MatrixReadonly* sites"
                                        : "T1'' delete MatrixImplView site");
        }

        if (is_ro) {
            // T4'': Delete MatrixReadonlyBorrow (ins[1]), leaving Copy + MatrixReadonlyImplView + Return!
            {
                auto p = original_plan;
                auto& cm = p.methods[mi].checked;
                auto ins0 = cm.instructions[0];
                auto ins2 = cm.instructions[2];
                auto ins3 = cm.instructions[3];
                auto s0 = cm.sites[0];
                auto s2 = cm.sites[2];
                auto s3 = cm.sites[3];
                ins2.y = 1u;
                ins3.y = 2u;
                cm.instructions = {ins0, ins2, ins3};
                cm.sites = {s0, s2, s3};
                cm.blocks[0].count = 3u;
                expect_compile_reject(p, m.id, m.definition, cm, "T4'' delete MatrixReadonlyBorrow from AsROImpl");
            }

            // T3'': Inject Copy(0->2) + ConstF32(3=999.0f) between IL_0001 and IL_0006 in AsROImpl
            //       leaving BOTH MatrixReadonly* sites intact!
            {
                auto p = original_plan;
                auto& cm = p.methods[mi].checked;
                cm.slot_count = 4u;
                auto s_copy = cm.sites[0];
                s_copy.destination = 2u;
                s_copy.il_offset = 1u;
                const Id extra_site_idx = static_cast<Id>(cm.sites.size());
                cm.sites.push_back(s_copy);
                const ir::Instruction ins_copy{ir::Op::Managed, 0u, extra_site_idx, 1u, 1u};
                const ir::Instruction ins_const{ir::Op::ConstF32, 3u, f32_bits(999.0f), 0u, 1u};
                cm.instructions.insert(cm.instructions.begin() + 2, {ins_copy, ins_const});
                cm.blocks[0].count = static_cast<Id>(cm.instructions.size());
                expect_compile_reject(p, m.id, m.definition, cm, "T3'' inject mutation payload into AsROImpl");
            }

            // Return site slot-1 root weakened to readonly_byref=false in AsROImpl!
            {
                auto p = original_plan;
                auto& cm = p.methods[mi].checked;
                for (auto& r : cm.sites.back().roots) {
                    if (r.slot == 1u) r.value.readonly_byref = false;
                }
                expect_compile_reject(p, m.id, m.definition, cm, "AsROImpl Return root readonly_byref=false");
            }
        }

        // Extra slot_count / extra block / extra proof tampers
        {
            auto p = original_plan;
            p.methods[mi].checked.slot_count = 3u;
            expect_compile_reject(p, m.id, m.definition, p.methods[mi].checked, "extra slot_count=3");
        }
        {
            auto p = original_plan;
            p.methods[mi].checked.blocks.push_back({p.methods[mi].checked.blocks[0].count, 0u, 6u});
            expect_compile_reject(p, m.id, m.definition, p.methods[mi].checked, "extra basic block");
        }
    }
    check(saw_any, label);
}

// ============================================================================
// Part 3 & 4: Live .NET 10.0.14 E2E, IEEE-754 Edge Cases, GC Stress, AOT, Tamper
// ============================================================================
void verify_e2e_and_tamper(const loader::FrameworkInput& core_input) {
    const MatrixUserImage user_pe(core_input.image());
    const metadata::CliImage user_img(view(user_pe.pe));
    const types::BindingScope scope({&user_img, &core_input.image()}, {&core_input});
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);

    const auto entry = [&](U32 tok) { return table.entry({0u, tok}); };

    // 1. Matrix3x2::GetDeterminant IEEE-754 oracle matrix (normal + hostile MXCSR + GC stress + Static AOT)
    {
        const auto m_det = entry(user_pe.m_m3x2_det_cases);
        // Exact IEEE-754 binary32 determinant: m11 * m22 - m21 * m12
        const auto det_bits = [](U32 m11, U32 m12, U32 m21, U32 m22) {
            volatile float a = bits_f32(m11);
            volatile float b = bits_f32(m12);
            volatile float c = bits_f32(m21);
            volatile float d = bits_f32(m22);
            volatile float prod1 = a * d;
            volatile float prod2 = c * b;
            return f32_bits(prod1 - prod2);
        };
        const U32 expected_3x2[] = {
            f32_bits(1.0f),
            f32_bits(7.0f),
            f32_bits(0.0f),
            det_bits(0x80000000u, f32_bits(-1.0f), f32_bits(0.0f), f32_bits(1.0f)),
            0x7fc00000u,  // NaN (check isnan below)
            0x7f800000u,  // +Inf
            0xff800000u,  // -Inf
            det_bits(f32_bits(1e-22f), 0u, 0u, f32_bits(1e-22f)),
            0x7f800000u,  // overflow -> +Inf
        };
        for (int idx = 0; idx < 9; ++idx) {
            const U32 got = static_cast<U32>(run_i32(table, layouts, m_det, idx, false, idx == 0, idx == 1 || idx == 7));
            if (idx == 4) {
                check(std::isnan(bits_f32(got)), "Matrix3x2 NaN determinant mismatch");
            } else {
                check(got == expected_3x2[idx], "Matrix3x2 GetDeterminant IEEE-754 bit mismatch");
            }
        }
        // Verify full tamper matrix on Matrix3x2::AsROImpl plan!
        const auto plan = prepare::plan_managed(table, m_det);
        verify_plan_tamper_matrix(table, plan, Service::MatrixReadonlyBorrow, "Matrix3x2::AsROImpl Borrow");
        verify_plan_tamper_matrix(table, plan, Service::MatrixReadonlyImplView, "Matrix3x2::AsROImpl ImplView");
    }

    // 2. Matrix3x2 set_X/Y/Z (AsImpl) + get_X/Y/Z (AsROImpl) + M11/M32 + GetDeterminant + tamper matrix!
    {
        const auto m_rt = entry(user_pe.m_m3x2_row_roundtrip);
        const U32 expected[] = {
            f32_bits(10.5f),
            f32_bits(-2.25f),
            f32_bits(4.0f),
            f32_bits(8.5f),
            0x80000000u,  // -0.0f preserved bit-identically through set_Z -> get_Z!
            f32_bits(99.75f),
            f32_bits(10.5f),
            f32_bits(99.75f),
            f32_bits(10.5f * 8.5f - 4.0f * (-2.25f)),  // 89.25 + 9.0 = 98.25f
        };
        for (int idx = 0; idx < 9; ++idx) {
            const U32 got = static_cast<U32>(run_i32(table, layouts, m_rt, idx, idx == 8, idx == 0, idx == 4));
            check(got == expected[idx], "Matrix3x2 row roundtrip bit mismatch");
        }
        const auto plan = prepare::plan_managed(table, m_rt);
        verify_plan_tamper_matrix(table, plan, Service::MatrixImplView, "Matrix3x2::AsImpl ImplView");
        verify_plan_tamper_matrix(table, plan, Service::MatrixReadonlyBorrow, "Matrix3x2::AsROImpl Borrow (RT)");
        verify_plan_tamper_matrix(table, plan, Service::MatrixReadonlyImplView, "Matrix3x2::AsROImpl View (RT)");
    }

    // 3. Matrix3x2 heap array interior ByRef under GC stress (collect_at_stops = true)
    {
        const auto m_gc = entry(user_pe.m_m3x2_array_gc);
        const U32 got = static_cast<U32>(run_i32(table, layouts, m_gc, 0, true, true, false));
        check(got == f32_bits(28.0f), "Matrix3x2 array GC stress mismatch");
    }

    // 4. Matrix4x4::GetDeterminant IEEE-754 oracle matrix + Static AOT + hostile MXCSR + tamper matrix!
    {
        const auto m_det4 = entry(user_pe.m_m4x4_det_cases);
        // Case 2 exact det of [[1,2,0,1],[0,1,3,0],[2,0,1,2],[1,1,0,4]]:
        // Expand row 1 (1,2,0,1):
        //   +1 * det([[1,3,0],[0,1,2],[1,0,4]]) = 1*(1*4 - 3*(-2)) = 10
        //   -2 * det([[0,3,0],[2,1,2],[1,0,4]]) = -2*(-3*(8-2)) = +36
        //   -1 * det([[0,1,3],[2,0,1],[1,1,0]]) = -1*(-1*(-1) + 3*(2)) = -7
        //   Total = 10 + 36 - 7 = 39.0f!
        const U32 expected_4x4[] = {
            f32_bits(1.0f),
            f32_bits(210.0f),
            f32_bits(39.0f),
            f32_bits(0.0f),
            0x7fc00000u,
            0x7f800000u,
            0xff800000u,
        };
        for (int idx = 0; idx < 7; ++idx) {
            const U32 got = static_cast<U32>(run_i32(table, layouts, m_det4, idx, false, idx == 0, idx == 2));
            if (idx == 4) {
                check(std::isnan(bits_f32(got)), "Matrix4x4 NaN determinant mismatch");
            } else {
                check(got == expected_4x4[idx], "Matrix4x4 GetDeterminant IEEE-754 bit mismatch");
            }
        }
        const auto plan = prepare::plan_managed(table, m_det4);
        verify_plan_tamper_matrix(table, plan, Service::MatrixReadonlyBorrow, "Matrix4x4::AsROImpl Borrow");
        verify_plan_tamper_matrix(table, plan, Service::MatrixReadonlyImplView, "Matrix4x4::AsROImpl ImplView");
    }

    // 5. Matrix4x4 set_X/Y/Z/W (AsImpl) + get_X/Y/Z/W (AsROImpl) + M11/M44 + GetDeterminant + tamper matrix!
    {
        const auto m_rt4 = entry(user_pe.m_m4x4_row_roundtrip);
        const U32 expected[] = {
            f32_bits(2.0f),
            f32_bits(3.0f),
            f32_bits(-4.5f),
            0x80000000u,  // -0.0f preserved bit-identically!
            f32_bits(5.0f),
            f32_bits(2.0f),
            f32_bits(5.0f),
            f32_bits(2.0f * 3.0f * (-4.5f) * 5.0f),  // -135.0f (lower-triangular!)
        };
        for (int idx = 0; idx < 8; ++idx) {
            const U32 got = static_cast<U32>(run_i32(table, layouts, m_rt4, idx, idx == 7, idx == 0, idx == 3));
            check(got == expected[idx], "Matrix4x4 row roundtrip bit mismatch");
        }
        const auto plan = prepare::plan_managed(table, m_rt4);
        verify_plan_tamper_matrix(table, plan, Service::MatrixImplView, "Matrix4x4::AsImpl ImplView");
        verify_plan_tamper_matrix(table, plan, Service::MatrixReadonlyBorrow, "Matrix4x4::AsROImpl Borrow (RT)");
        verify_plan_tamper_matrix(table, plan, Service::MatrixReadonlyImplView, "Matrix4x4::AsROImpl View (RT)");
    }

    // 6. Matrix4x4 heap array interior ByRef under GC stress (collect_at_stops = true)
    {
        const auto m_gc4 = entry(user_pe.m_m4x4_array_gc);
        const U32 got = static_cast<U32>(run_i32(table, layouts, m_gc4, 0, true, true, false));
        check(got == f32_bits(120.0f), "Matrix4x4 array GC stress mismatch");
    }

    // 7. DEFECT-A3-1: Live body exploit matrix across ALL 6 CoreLib Matrix helpers
    //    (AsImpl, AsROImpl, AsM3x2 for Matrix3x2 AND AsImpl, AsROImpl, AsM4x4 for Matrix4x4!)
    {
        const auto m_add3 = entry(user_pe.m_m3x2_op_add);
        // (1,2,3,4)+(10,20,30,40) = (11,22,33,44) -> det = 11*44 - 33*22 = 484 - 726 = -242.0f
        check(static_cast<U32>(run_i32(table, layouts, m_add3, 0, true, true, false)) == f32_bits(-242.0f),
              "Matrix3x2::op_Addition (AsM3x2) mismatch");
        const auto plan_add3 = prepare::plan_managed(table, m_add3);
        verify_body_exploits(table, plan_add3, "Matrix3x2 AsImpl/AsROImpl/AsM3x2 body exploits");

        const auto m_add4 = entry(user_pe.m_m4x4_op_add);
        check(static_cast<U32>(run_i32(table, layouts, m_add4, 0, true, true, false)) == f32_bits(210.0f),
              "Matrix4x4::op_Addition (AsM4x4) mismatch");
        const auto plan_add4 = prepare::plan_managed(table, m_add4);
        verify_body_exploits(table, plan_add4, "Matrix4x4 AsImpl/AsROImpl/AsM4x4 body exploits");

        const auto plan_rt3 = prepare::plan_managed(table, entry(user_pe.m_m3x2_row_roundtrip));
        verify_body_exploits(table, plan_rt3, "Matrix3x2 AsImpl+AsROImpl body exploits");
        const auto plan_rt4 = prepare::plan_managed(table, entry(user_pe.m_m4x4_row_roundtrip));
        verify_body_exploits(table, plan_rt4, "Matrix4x4 AsImpl+AsROImpl body exploits");
    }

    // 8. DEFECT-A3-2 + #1161 Positive: Vector128<float>::Equals, readonly Matrix3x2 / Matrix4x4 instance fields & padded readonly struct!
    {
        const auto m_v128 = entry(user_pe.m_vec128_equals);
        check(run_i32(table, layouts, m_v128, 0, true, true, false) == 1,
              "Vector4/Vector128<float>::Equals(same) mismatch");
        check(run_i32(table, layouts, m_v128, 1, false, true, false) == 0,
              "Vector4/Vector128<float>::Equals(diff) mismatch");

        const auto m_ro3 = entry(user_pe.m_ro_field_m3x2);
        const U32 exp_ro3[] = {
            f32_bits(7.0f),   // GetDeterminant
            f32_bits(3.0f),   // get_X().X
            f32_bits(5.0f),   // get_Y().Y
            f32_bits(9.0f),   // get_Z().Y
            f32_bits(7.0f),   // get_Translation().X
            0u,               // get_IsIdentity == false (via Vector2::op_Equality -> Vector128<float>::Equals)
            1u,               // Equals(same) == true
            0u,               // Equals(diff) == false
        };
        for (int idx = 0; idx < 8; ++idx) {
            const U32 got = static_cast<U32>(run_i32(table, layouts, m_ro3, idx, idx == 0 || idx == 6, idx == 0, false));
            check(got == exp_ro3[idx], "readonly Matrix3x2 field [IsReadOnly] member mismatch");
        }

        const auto m_ro4 = entry(user_pe.m_ro_field_m4x4);
        const U32 exp_ro4[] = {
            f32_bits(210.0f), // GetDeterminant
            f32_bits(2.0f),   // get_X().X
            f32_bits(3.0f),   // get_Y().Y
            f32_bits(5.0f),   // get_Z().Z
            f32_bits(7.0f),   // get_W().W
            f32_bits(13.0f),  // get_Translation().Z
            0u,               // get_IsIdentity == false (via Vector4::op_Equality -> Vector128<float>::Equals)
            1u,               // Equals(same) == true
            0u,               // Equals(diff) == false
        };
        for (int idx = 0; idx < 9; ++idx) {
            const U32 got = static_cast<U32>(run_i32(table, layouts, m_ro4, idx, idx == 0 || idx == 7, idx == 0, false));
            check(got == exp_ro4[idx], "readonly Matrix4x4 field [IsReadOnly] member mismatch");
        }

        const auto m_ros = entry(user_pe.m_ro_struct_holder);
        check(static_cast<U32>(run_i32(table, layouts, m_ros, 0, true, true, false)) == f32_bits(50.0f),
              "padded readonly struct containing readonly Matrix3x2 + Matrix4x4 mismatch");
    }

    // 9. Stage-8 Negative Controls (zero global Unsafe.AsRef, genuine readonly-receiver refusal on set_X, local escape)
    rejects_stage8([&] { (void)prepare::plan_managed(table, entry(user_pe.m_bad_unsafe_asref)); },
                   "user Unsafe.AsRef<Matrix3x2> must be rejected at Stage 8");
    rejects_stage8([&] { (void)prepare::plan_managed(table, entry(user_pe.m_bad_readonly_set_x)); },
                   "mutating Matrix3x2::set_X (AsImpl) on readonly field must fail readonly-receiver check",
                   Error::BadImage, "Controlled address requires a read-only consumer");
    rejects_stage8([&] { (void)prepare::plan_managed(table, entry(user_pe.m_bad_readonly_set_x4)); },
                   "mutating Matrix4x4::set_X (AsImpl) on readonly field must fail readonly-receiver check",
                   Error::BadImage, "Controlled address requires a read-only consumer");
    rejects_stage8([&] { (void)prepare::plan_managed(table, entry(user_pe.m_bad_local_escape)); },
                   "local Matrix3x2 ByRef escape must be rejected at Stage 8");

    std::printf("Part 3 & 4 live CoreLib Matrix3x2/4x4 E2E, DEFECT-A3-1 exploits, DEFECT-A3-2 readonly fields & tamper: ALL PASS\n");
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 2, "usage: kernel_matrix_views <System.Private.CoreLib.dll>");
        const auto core_bytes = read_file(argv[1]);
        const loader::FrameworkInput core_input(view(core_bytes), "win-x64");
        const types::BindingScope scope({&core_input.image()}, {&core_input});
        const auto core = *scope.core_library();

        verify_catalog_layout_and_auth(scope, core);
        verify_direct_runtime_security(scope, core);
        verify_e2e_and_tamper(core_input);
        return 0;
    } catch (const Failure& f) {
        std::fprintf(stderr, "matrix_views_test FAILED (Failure code=%d il=0x%x tok=0x%x): %s\n",
                     static_cast<int>(f.code), f.il_offset, f.token, f.reason ? f.reason : "");
        return 1;
    } catch (const std::exception& ex) {
        std::fprintf(stderr, "matrix_views_test FAILED: %s\n", ex.what());
        return 1;
    }
}
