#include "aot/mixed_manifest.h"
#include "base/floating.h"
#include "bcl/net10/managed_services.h"
#include "bcl/net10/math_eval.h"
#include "bcl/net10/math_services.h"
#include "bcl/net10/service_catalog.h"
#include "bcl/net10/simd_views.h"
#include "interp/slot_code.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/field_facts.h"
#include "prepare/managed_plan.h"
#include "prepare/obligations.h"
#include "runtime/call_driver.h"
#include "types/layout_table.h"
#include "vm/call_stack.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"
#include "vm/object_ops.h"
#include "vm/static_state.h"

#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string_view>
#include <vector>

#if defined(_M_X64) || defined(__x86_64__)
#include <xmmintrin.h>
#endif

namespace {

using namespace novaclr;
using namespace novaclr::bcl::net10;
using Index = std::uint32_t;

void check(bool ok, const char* detail) {
    if (!ok) {
        throw std::runtime_error(detail);
    }
}

std::vector<std::uint8_t> read_file(const char* path) {
    std::ifstream file(path, std::ios::binary);
    std::vector<std::uint8_t> data(std::istreambuf_iterator<char>{file}, {});
    check(!data.empty() && data.size() <= UINT32_MAX, "invalid fixture");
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
        if (failure.code == expected) {
            return;
        }
        throw;
    }
    throw std::runtime_error("expected failure did not occur");
}

template<class Action>
void faults(Action action, vm::FaultKind expected) {
    try {
        action();
    } catch (const vm::ObjectFault& fault) {
        if (fault.kind == expected) {
            return;
        }
        throw;
    }
    throw std::runtime_error("expected object fault did not occur");
}

void check_obligations(const types::InstantiationTable& table, const prepare::CallPlan& plan) {
    Index work = 1u << 24;
    prepare::validate_obligations(table, plan, work);
}

bool sig_hex(Bytes bytes, std::string_view hex) {
    constexpr char digits[] = "0123456789abcdef";
    if (hex.size() % 2 != 0 || bytes.size != hex.size() / 2) return false;
    for (std::size_t i = 0; i < bytes.size; ++i) {
        if (digits[bytes.data[i] >> 4] != hex[2 * i] ||
            digits[bytes.data[i] & 15u] != hex[2 * i + 1]) {
            return false;
        }
    }
    return true;
}

Index find_method(const metadata::CliImage& image, Index type_token, std::string_view name,
                  std::string_view expected_sig = {}, Index param_count = UINT32_MAX) {
    const auto& tables = image.tables();
    const Index row = type_token & 0x00ffffffu;
    const Index begin = tables.column(type_token, 5);
    const Index end = row < tables.rows(2) ? tables.column(type_token + 1, 5) : tables.rows(6) + 1;
    Index found = 0;
    for (Index i = begin; i < end; ++i) {
        const auto m = image.method(0x06000000u | i);
        if (m.name != name) continue;
        if (!expected_sig.empty() && !sig_hex(m.signature, expected_sig)) continue;
        if (param_count != UINT32_MAX && m.parameter_count != param_count) continue;
        check(!found, "ambiguous method lookup");
        found = m.token;
    }
    check(found != 0, "missing method lookup");
    return found;
}

ir::Kind prim_kind(std::uint8_t elem) {
    switch (elem) {
    case 0x04u: case 0x05u: case 0x06u: case 0x07u: case 0x08u: case 0x09u: return ir::Kind::I32;
    case 0x0au: case 0x0bu: return ir::Kind::I64;
    case 0x0cu: return ir::Kind::F32;
    case 0x0du: return ir::Kind::F64;
    case 0x18u: case 0x19u: return ir::Kind::NativeInt;
    default: return ir::Kind::Void;
    }
}

void test_catalog_and_invariants(types::InstantiationTable& table) {
    const auto& scope = table.scope();
    const auto core = scope.core_library().value();
    const auto& image = scope.image(core);

    // 1. All 14 Groups 1-3 CoreLib SIMD leaf methods authenticate to exact SimdOp & Service.
    struct ExpectedSimd {
        Index token;
        SimdOp op;
        Service service;
        bool readonly_recv;
    };
    const ExpectedSimd expected[] = {
        {0x0600562du, SimdOp::Vector64GetElementUnsafe, Service::SimdLaneGet, true},
        {0x0600562eu, SimdOp::Vector64SetElementUnsafe, Service::SimdLaneSet, false},
        {0x0600507du, SimdOp::Vector128GetElementUnsafe, Service::SimdLaneGet, true},
        {0x0600507eu, SimdOp::Vector128SetElementUnsafe, Service::SimdLaneSet, false},
        {0x0600507fu, SimdOp::Vector128SetLowerUnsafe, Service::SimdHalfSet, false},
        {0x06005080u, SimdOp::Vector128SetUpperUnsafe, Service::SimdHalfSet, false},
        {0x06005638u, SimdOp::Vector64BitwiseAnd, Service::SimdBitwise64, false},
        {0x06005639u, SimdOp::Vector64BitwiseOr, Service::SimdBitwise64, false},
        {0x0600563du, SimdOp::Vector64ExclusiveOr, Service::SimdBitwise64, false},
        {0x06005643u, SimdOp::Vector64OnesComplement, Service::SimdBitwise64, false},
        {0x06005095u, SimdOp::Vector128AsVector2, Service::SimdVectorCast, false},
        {0x06005093u, SimdOp::Vector2AsVector128Unsafe, Service::SimdVectorCast, false},
        {0x06005096u, SimdOp::Vector128AsVector3, Service::SimdVectorCast, false},
        {0x06005094u, SimdOp::Vector3AsVector128Unsafe, Service::SimdVectorCast, false},
    };
    for (const auto& item : expected) {
        const types::Definition def{core, item.token};
        check(classify_simd_op(scope, def) == item.op, "SimdOp mismatch");
        check(simd_service_for(item.op) == item.service, "simd_service_for mismatch");
        check(is_simd_service(item.service), "is_simd_service true");
        check(supports_service(item.service), "supports_service true");
        check(simd_readonly_receiver(scope, def) == item.readonly_recv, "simd_readonly_receiver mismatch");
        check(classify_service(scope, def) == item.service, "classify_service SIMD mismatch");
        check(classify_service(scope, def, {item.service}) == item.service, "explicit grant");
        const auto wrong = item.service == Service::SimdLaneGet ? Service::SimdLaneSet : Service::SimdLaneGet;
        rejects([&] { (void)classify_service(scope, def, {wrong}); });
        rejects([&] { (void)classify_service(scope, def, {item.service, item.token}); });
    }

    // 2. Group 5: Single::MultiplyAddEstimate (06001E2D) & Double::MultiplyAddEstimate (060012A5).
    {
        const types::Definition f32_mae{core, 0x06001e2du};
        const types::Definition f64_mae{core, 0x060012a5u};
        const auto d32 = classify_math_intrinsic(scope, f32_mae);
        const auto d64 = classify_math_intrinsic(scope, f64_mae);
        check(d32.op == MathOp::FusedMultiplyAdd && d32.single && d32.arity == 3,
              "Single::MultiplyAddEstimate descriptor");
        check(d64.op == MathOp::FusedMultiplyAdd && !d64.single && d64.arity == 3,
              "Double::MultiplyAddEstimate descriptor");
        check(classify_service(scope, f32_mae) == Service::MathIntrinsic, "Single::MAE service");
        check(classify_service(scope, f64_mae) == Service::MathIntrinsic, "Double::MAE service");
        rejects([&] { (void)classify_service(scope, f32_mae, {Service::SimdLaneGet}); });
    }

    // 3. Hardware acceleration flags stay strictly FALSE; global Unsafe.AsRef/As stay rejected.
    check(!vector_accelerated && !x86_intrinsics_supported, "no hardware acceleration");
    {
        // Vector64.IsHardwareAccelerated has a real managed IL body returning false;
        // Vector128/Vector256/Vector512/Vector are VectorAcceleration (false).
        const auto v64_t = scope.find_type(core, "System.Runtime.Intrinsics", "Vector64").token;
        const auto v64_getter = find_method(image, v64_t, "get_IsHardwareAccelerated", "000002");
        check(classify_service(scope, {core, v64_getter}) == Service::Managed,
              "Vector64.IsHardwareAccelerated stays Managed");
    }
    for (const char* tname : {"Vector128", "Vector256", "Vector512"}) {
        const auto t = scope.find_type(core, "System.Runtime.Intrinsics", tname).token;
        const auto getter = find_method(image, t, "get_IsHardwareAccelerated", "000002");
        check(classify_service(scope, {core, getter}) == Service::VectorAcceleration,
              "Vector*.IsHardwareAccelerated stays VectorAcceleration");
    }
    {
        const auto vec_t = scope.find_type(core, "System.Numerics", "Vector").token;
        const auto getter = find_method(image, vec_t, "get_IsHardwareAccelerated", "000002");
        check(classify_service(scope, {core, getter}) == Service::VectorAcceleration,
              "Vector.IsHardwareAccelerated stays VectorAcceleration");
    }
    rejects([&] { (void)classify_service(scope, {core, 0x06008380u}); }); // Unsafe.AsRef
    rejects([&] { (void)classify_service(scope, {core, 0x06008362u}); }); // Unsafe.As<TFrom,TTo>

    // 4. Closed 12-primitive gate checks.
    for (std::uint8_t el = 0; el < 0x20u; ++el) {
        const bool want = (el >= 0x04u && el <= 0x0du) || el == 0x18u || el == 0x19u;
        check(is_supported_simd_primitive(el) == want, "12-primitive IsSupported table");
    }
}

void test_multiply_add_estimate_mxcsr(types::InstantiationTable& table, types::LayoutTable& layouts) {
    const auto core = table.scope().core_library().value();
    const auto f32_mae = table.entry({core, 0x06001e2du});
    const auto f64_mae = table.entry({core, 0x060012a5u});
    const auto t_f32 = table.primitive(0x0cu);
    const auto t_f64 = table.primitive(0x0du);

    vm::ManagedHeap heap(table, layouts);
    vm::CallStack stack(2, 8);
    stack.enter({core, f32_mae, 8, 0}, nullptr, 0);
    vm::ManagedValues values(stack, heap.heap());
    values.push();

    ir::ManagedSite s32;
    s32.op = ir::ManagedOp::Call;
    s32.source = 0;
    s32.destination = 0;
    s32.count = 3;
    s32.result = {ir::Kind::F32, t_f32};
    s32.binding.symbol = f32_mae;
    s32.binding.service = static_cast<Index>(Service::MathIntrinsic);
    s32.binding.value = s32.result;
    s32.binding.parameters = {s32.result, s32.result, s32.result};

    ir::ManagedSite s64;
    s64.op = ir::ManagedOp::Call;
    s64.source = 4;
    s64.destination = 4;
    s64.count = 3;
    s64.result = {ir::Kind::F64, t_f64};
    s64.binding.symbol = f64_mae;
    s64.binding.service = static_cast<Index>(Service::MathIntrinsic);
    s64.binding.value = s64.result;
    s64.binding.parameters = {s64.result, s64.result, s64.result};

    // Exact fused cancellation: (1+2^-23)*(1+2^-23) - (1+2^-22) == 2^-46 (0x28800000).
    const float e1 = 1.0f + std::ldexp(1.0f, -23);
    const float f32_c = -(1.0f + std::ldexp(1.0f, -22));
    // Exact double fused cancellation: (1+2^-52)*(1+2^-52) - (1+2^-51) == 2^-104 (0x3970000000000000).
    const double d1 = 1.0 + std::ldexp(1.0, -52);
    const double f64_c = -(1.0 + std::ldexp(1.0, -51));

#if defined(_M_X64) || defined(__x86_64__)
    // Hostile MXCSR: FTZ (0x8000) | DAZ (0x0040) | Round-Toward-Zero (0x6000) | masked exceptions.
    const unsigned saved_mxcsr = _mm_getcsr();
    const unsigned hostile = (saved_mxcsr & ~0x6000u) | 0x8040u | 0x6000u;
    _mm_setcsr(hostile);
    try {
#endif
        errno = EDOM;
        values.set_bits(0, floating::pack(e1));
        values.set_bits(1, floating::pack(e1));
        values.set_bits(2, floating::pack(f32_c));
        execute_service(s32, values, heap, layouts);
        check(static_cast<std::uint32_t>(values.load_bits(0)) == 0x28800000u,
              "Single::MultiplyAddEstimate exact FMA under hostile MXCSR");
        check(errno == EDOM, "Single::MAE preserves errno");

        // Subnormal product survival under FTZ/DAZ hostile MXCSR: 2^-149 * 1.0 + 0.0 == 2^-149.
        values.set_bits(0, 0x00000001u);
        values.set_bits(1, floating::pack(1.0f));
        values.set_bits(2, 0u);
        execute_service(s32, values, heap, layouts);
        check(static_cast<std::uint32_t>(values.load_bits(0)) == 0x00000001u,
              "Single::MAE preserves subnormals under hostile MXCSR");

        // Signed -0.0 preservation: fma(-0.0, 0.0, -0.0) == -0.0.
        values.set_bits(0, 0x80000000u);
        values.set_bits(1, 0u);
        values.set_bits(2, 0x80000000u);
        execute_service(s32, values, heap, layouts);
        check(static_cast<std::uint32_t>(values.load_bits(0)) == 0x80000000u,
              "Single::MAE preserves -0.0");

        values.set_bits(4, floating::pack(d1));
        values.set_bits(5, floating::pack(d1));
        values.set_bits(6, floating::pack(f64_c));
        execute_service(s64, values, heap, layouts);
        check(values.load_bits(4) == 0x3970000000000000ull,
              "Double::MultiplyAddEstimate exact FMA under hostile MXCSR");
        check(errno == EDOM, "Double::MAE preserves errno");
        errno = 0;
#if defined(_M_X64) || defined(__x86_64__)
        check(_mm_getcsr() == hostile, "FloatingEnvironment restored hostile MXCSR");
    } catch (...) {
        _mm_setcsr(saved_mxcsr);
        throw;
    }
    _mm_setcsr(saved_mxcsr);
#endif
}

void test_direct_simd_execution_and_tamper(types::InstantiationTable& table, types::LayoutTable& layouts) {
    const auto& scope = table.scope();
    const auto core = scope.core_library().value();
    const auto mod = table.module_type(core);
    const auto v64_static = table.bind_type_in(mod, scope.find_type(core, "System.Runtime.Intrinsics", "Vector64").token);
    const auto v128_static = table.bind_type_in(mod, scope.find_type(core, "System.Runtime.Intrinsics", "Vector128").token);
    const auto v2_id = table.bind_type_in(mod, scope.find_type(core, "System.Numerics", "Vector2").token);
    const auto v3_id = table.bind_type_in(mod, scope.find_type(core, "System.Numerics", "Vector3").token);
    const auto t_i32 = table.primitive(0x08u);
    const auto m_as_v2 = table.entry({core, 0x06005095u});
    const auto v128_f32 = table.method(m_as_v2).parameters.front();
    const auto v64_f32 = table.field(table.instance_fields(v128_f32).front()).value;

    vm::ManagedHeap heap(table, layouts);
    vm::CallStack stack(2, 16);
    stack.enter({core, 1, 16, 0}, nullptr, 0);
    vm::ManagedValues values(stack, heap.heap());
    values.push();

    // 1. All 12 supported primitives across Vector64 & Vector128 lane Set/Get + SetLower/SetUpper.
    const std::uint8_t prims[] = {0x04u, 0x05u, 0x06u, 0x07u, 0x08u, 0x09u,
                                  0x0au, 0x0bu, 0x0cu, 0x0du, 0x18u, 0x19u};
    for (const auto el : prims) {
        const auto elem_id = table.primitive(el);
        const auto elem_size = layouts.storage(elem_id).size_bytes();
        const auto v64_t = table.construct_unary(v64_f32, elem_id);
        const auto v128_t = table.construct_unary(v128_f32, elem_id);
        const auto m_get64 = table.instantiate_method(v64_static, 0x0600562du, {elem_id});
        const auto m_set64 = table.instantiate_method(v64_static, 0x0600562eu, {elem_id});
        const auto m_get128 = table.instantiate_method(v128_static, 0x0600507du, {elem_id});
        const auto m_set128 = table.instantiate_method(v128_static, 0x0600507eu, {elem_id});
        const auto m_setlo = table.instantiate_method(v128_static, 0x0600507fu, {elem_id});
        const auto m_sethi = table.instantiate_method(v128_static, 0x06005080u, {elem_id});
        const auto kind = prim_kind(el);

        // Vector64 lane round-trip (including sign/zero extension for sbyte/byte/short/ushort).
        values.set_value(0, layouts.storage(v64_t));
        const auto addr64 = values.local(0, layouts.storage(v64_t));
        const auto count64 = 8u / elem_size;
        ir::ManagedSite set64;
        set64.op = ir::ManagedOp::Call;
        set64.source = 2;
        set64.destination = 0;
        set64.count = 3;
        set64.binding.symbol = m_set64;
        set64.binding.service = static_cast<Index>(Service::SimdLaneSet);
        set64.binding.parameters = {{ir::Kind::ByRef, v64_t, false}, {ir::Kind::I32, t_i32}, {kind, elem_id}};

        ir::ManagedSite get64;
        get64.op = ir::ManagedOp::Call;
        get64.source = 6;
        get64.destination = 6;
        get64.count = 2;
        get64.result = {kind, elem_id};
        get64.binding.symbol = m_get64;
        get64.binding.service = static_cast<Index>(Service::SimdLaneGet);
        get64.binding.value = get64.result;
        get64.binding.parameters = {{ir::Kind::ByRef, v64_t, true}, {ir::Kind::I32, t_i32}};

        for (Index lane = 0; lane < count64; ++lane) {
            const std::uint64_t raw = (el == 0x04u) ? 0x81u + lane
                                    : (el == 0x06u) ? 0x8001u + lane
                                    : (0x10u + lane);
            values.set_address(2, addr64);
            values.set_bits(3, lane);
            values.set_bits(4, raw);
            execute_service(set64, values, heap, layouts);

            // Read back through a read_only() ManagedAddress (proving Get accepts readonly byref!).
            values.set_address(6, addr64.read_only());
            values.set_bits(7, lane);
            execute_service(get64, values, heap, layouts);
            const std::uint64_t want = (el == 0x04u) ? (0xffffff00u | (raw & 0xffu))
                                     : (el == 0x06u) ? (0xffff0000u | (raw & 0xffffu))
                                     : raw;
            check(values.load_bits(6) == want, "Vector64 lane round-trip");
        }

        // OOB index (count64 and -1) must reject on both Get and Set.
        for (const Index bad_idx : {count64, UINT32_MAX}) {
            values.set_address(2, addr64);
            values.set_bits(3, bad_idx);
            values.set_bits(4, 1);
            rejects([&] { execute_service(set64, values, heap, layouts); });

            values.set_address(6, addr64);
            values.set_bits(7, bad_idx);
            rejects([&] { execute_service(get64, values, heap, layouts); });
        }

        // Readonly ByRef write must reject on SetElementUnsafe.
        values.set_address(2, addr64.read_only());
        values.set_bits(3, 0);
        values.set_bits(4, 1);
        rejects([&] { execute_service(set64, values, heap, layouts); });

        // Null ByRef must throw NullReference on both Get and Set.
        values.set_address(2, values.null_address());
        values.set_bits(3, 0);
        values.set_bits(4, 1);
        faults([&] { execute_service(set64, values, heap, layouts); }, vm::FaultKind::NullReference);
        values.set_address(6, values.null_address());
        values.set_bits(7, 0);
        faults([&] { execute_service(get64, values, heap, layouts); }, vm::FaultKind::NullReference);

        // Vector128 SetLowerUnsafe + SetUpperUnsafe + GetElementUnsafe + SetElementUnsafe.
        values.set_value(1, layouts.storage(v128_t));
        const auto addr128 = values.local(1, layouts.storage(v128_t));
        ir::ManagedSite setlo;
        setlo.op = ir::ManagedOp::Call;
        setlo.source = 2;
        setlo.count = 2;
        setlo.binding.symbol = m_setlo;
        setlo.binding.service = static_cast<Index>(Service::SimdHalfSet);
        setlo.binding.parameters = {{ir::Kind::ByRef, v128_t, false}, {ir::Kind::Value, v64_t}};
        auto sethi = setlo;
        sethi.binding.symbol = m_sethi;

        values.set_address(2, addr128);
        values.copy(3, 0); // lower = v64
        execute_service(setlo, values, heap, layouts);
        values.set_address(2, addr128);
        values.set_value(3, layouts.storage(v64_t));
        values.borrow(3, 0, 8u).store_bits(0x1122334455667788ull);
        execute_service(sethi, values, heap, layouts);

        // Readonly ByRef write must reject on SetLowerUnsafe/SetUpperUnsafe.
        values.set_address(2, addr128.read_only());
        rejects([&] { execute_service(setlo, values, heap, layouts); });
        rejects([&] { execute_service(sethi, values, heap, layouts); });

        // Verify Vector128 lane read & overwrite on upper half.
        ir::ManagedSite get128 = get64;
        get128.binding.symbol = m_get128;
        get128.binding.parameters[0] = {ir::Kind::ByRef, v128_t, true};
        ir::ManagedSite set128 = set64;
        set128.binding.symbol = m_set128;
        set128.binding.parameters[0] = {ir::Kind::ByRef, v128_t, false};
        const auto last128 = (16u / elem_size) - 1u;
        values.set_address(2, addr128);
        values.set_bits(3, last128);
        values.set_bits(4, 0x2au);
        execute_service(set128, values, heap, layouts);
        values.set_address(6, addr128.read_only());
        values.set_bits(7, last128);
        execute_service(get128, values, heap, layouts);
        check(values.load_bits(6) == 0x2au, "Vector128 upper lane set/get");
    }

    // 2. Group 2: Vector64<ulong> bitwise ops (And, Or, Xor, OnesComplement) with dst == src aliasing.
    {
        const auto t_u64 = table.primitive(0x0bu);
        const auto v64_u64 = table.construct_unary(v64_f32, t_u64);
        const struct { Index tok; bool unary; std::uint64_t a, b, want; } ops[] = {
            {0x06005638u, false, 0xf0f00f0faa551234ull, 0x0ff0ff0055aa00ffull, 0x00f00f0000000034ull},
            {0x06005639u, false, 0xf0f00f0faa551234ull, 0x0ff0ff0055aa00ffull, 0xfff0ff0fffff12ffull},
            {0x0600563du, false, 0xf0f00f0faa551234ull, 0x0ff0ff0055aa00ffull, 0xff00f00fffff12cbull},
            {0x06005643u, true,  0xf0f00f0faa551234ull, 0ull,                  ~0xf0f00f0faa551234ull},
        };
        for (const auto& item : ops) {
            const auto mid = table.declared_method(v64_u64, item.tok);
            ir::ManagedSite s;
            s.op = ir::ManagedOp::Call;
            s.source = 8;
            s.destination = 8; // alias dst == src!
            s.count = item.unary ? 1u : 2u;
            s.result = {ir::Kind::Value, v64_u64};
            s.binding.symbol = mid;
            s.binding.service = static_cast<Index>(Service::SimdBitwise64);
            s.binding.value = s.result;
            s.binding.parameters.assign(s.count, s.result);
            values.set_value(8, layouts.storage(v64_u64));
            values.borrow(8, 0, 8u).store_bits(item.a);
            if (!item.unary) {
                values.set_value(9, layouts.storage(v64_u64));
                values.borrow(9, 0, 8u).store_bits(item.b);
            }
            execute_service(s, values, heap, layouts);
            check(values.borrow(8, 0, 8u).load_bits() == item.want, "Vector64 bitwise result");
        }
    }

    // 3. Group 3: Vector128<float> <-> Vector2 (8B) & Vector3 (12B) casts + OOB zero-fill guard!
    {
        const auto m_to_v2 = table.entry({core, 0x06005095u});
        const auto m_from_v2 = table.entry({core, 0x06005093u});
        const auto m_to_v3 = table.entry({core, 0x06005096u});
        const auto m_from_v3 = table.entry({core, 0x06005094u});

        // Vector3 (12B) -> Vector128<float> (16B): lane 3 MUST be deterministically 0.0f (0x00000000)!
        values.set_value(10, layouts.storage(v128_f32));
        values.borrow(10, 0, 8u).store_bits(0xdeadbeefcafebabeull);
        values.borrow(10, 8, 8u).store_bits(0x7f7fffff7f7fffffull); // dirty upper lanes before overwrite
        values.set_value(10, layouts.storage(v3_id));
        const std::uint64_t xy = floating::pack(1.5f) | (floating::pack(-2.25f) << 32);
        const std::uint32_t z = static_cast<std::uint32_t>(floating::pack(3.75f));
        values.borrow(10, 0, 8u).store_bits(xy);
        values.borrow(10, 8, 4u).store_bits(z);

        ir::ManagedSite from_v3;
        from_v3.op = ir::ManagedOp::Call;
        from_v3.source = 10;
        from_v3.destination = 10; // dst == src aliasing!
        from_v3.count = 1;
        from_v3.result = {ir::Kind::Value, v128_f32};
        from_v3.binding.symbol = m_from_v3;
        from_v3.binding.service = static_cast<Index>(Service::SimdVectorCast);
        from_v3.binding.value = from_v3.result;
        from_v3.binding.parameters = {{ir::Kind::Value, v3_id}};
        execute_service(from_v3, values, heap, layouts);
        check(values.borrow(10, 0, 8u).load_bits() == xy, "AsVector128Unsafe(Vector3) xy");
        check(values.borrow(10, 8, 4u).load_bits() == z, "AsVector128Unsafe(Vector3) z");
        check(values.borrow(10, 12, 4u).load_bits() == 0u, "AsVector128Unsafe(Vector3) lane 3 MUST be 0.0f");

        // Vector128<float> -> Vector3 (12B) round-trip.
        values.borrow(10, 12, 4u).store_bits(static_cast<std::uint32_t>(floating::pack(99.0f)));
        ir::ManagedSite to_v3;
        to_v3.op = ir::ManagedOp::Call;
        to_v3.source = 10;
        to_v3.destination = 10;
        to_v3.count = 1;
        to_v3.result = {ir::Kind::Value, v3_id};
        to_v3.binding.symbol = m_to_v3;
        to_v3.binding.service = static_cast<Index>(Service::SimdVectorCast);
        to_v3.binding.value = to_v3.result;
        to_v3.binding.parameters = {{ir::Kind::Value, v128_f32}};
        execute_service(to_v3, values, heap, layouts);
        check(values.borrow(10, 0, 8u).load_bits() == xy && values.borrow(10, 8, 4u).load_bits() == z,
              "AsVector3 round-trip");

        // Vector2 (8B) -> Vector128<float> (16B): lanes 2 & 3 MUST be 0.0f!
        values.set_value(11, layouts.storage(v2_id));
        values.borrow(11, 0, 8u).store_bits(xy);
        ir::ManagedSite from_v2;
        from_v2.op = ir::ManagedOp::Call;
        from_v2.source = 11;
        from_v2.destination = 11;
        from_v2.count = 1;
        from_v2.result = {ir::Kind::Value, v128_f32};
        from_v2.binding.symbol = m_from_v2;
        from_v2.binding.service = static_cast<Index>(Service::SimdVectorCast);
        from_v2.binding.value = from_v2.result;
        from_v2.binding.parameters = {{ir::Kind::Value, v2_id}};
        execute_service(from_v2, values, heap, layouts);
        check(values.borrow(11, 0, 8u).load_bits() == xy, "AsVector128Unsafe(Vector2) xy");
        check(values.borrow(11, 8, 8u).load_bits() == 0ull, "AsVector128Unsafe(Vector2) upper lanes zero");

        ir::ManagedSite to_v2;
        to_v2.op = ir::ManagedOp::Call;
        to_v2.source = 11;
        to_v2.destination = 11;
        to_v2.count = 1;
        to_v2.result = {ir::Kind::Value, v2_id};
        to_v2.binding.symbol = m_to_v2;
        to_v2.binding.service = static_cast<Index>(Service::SimdVectorCast);
        to_v2.binding.value = to_v2.result;
        to_v2.binding.parameters = {{ir::Kind::Value, v128_f32}};
        execute_service(to_v2, values, heap, layouts);
        check(values.borrow(11, 0, 8u).load_bits() == xy, "AsVector2 round-trip");
    }

    // 4. Forged/unsupported T tamper checks on validate_simd_binding & execute_simd_service.
    for (const std::uint8_t bad_el : {std::uint8_t{0x02u}, std::uint8_t{0x03u},
                                      std::uint8_t{0x0eu}, std::uint8_t{0x1cu}}) {
        const auto bad_t = table.primitive(bad_el);
        const auto bad_v64 = table.construct_unary(v64_f32, bad_t);
        const auto bad_m = table.instantiate_method(v64_static, 0x0600562du, {bad_t});
        ir::ManagedSite s;
        s.op = ir::ManagedOp::Call;
        s.source = 6;
        s.destination = 6;
        s.count = 2;
        s.result = {bad_el <= 0x03u ? ir::Kind::I32 : ir::Kind::Ref, bad_t};
        s.binding.symbol = bad_m;
        s.binding.service = static_cast<Index>(Service::SimdLaneGet);
        s.binding.value = s.result;
        s.binding.parameters = {{ir::Kind::ByRef, bad_v64, true}, {ir::Kind::I32, t_i32}};
        rejects([&] { validate_simd_binding(table, layouts, s.binding, Service::SimdLaneGet); });
        rejects([&] { execute_service(s, values, heap, layouts); }, Error::InternalError);
    }

    // Forged Service mismatch / forged readonly_byref flag / symbol == 0.
    {
        const auto m_set64 = table.instantiate_method(v64_static, 0x0600562eu, {t_i32});
        const auto v64_i32 = table.construct_unary(v64_f32, t_i32);
        ir::ManagedSite bad;
        bad.op = ir::ManagedOp::Call;
        bad.source = 2;
        bad.count = 3;
        bad.binding.symbol = m_set64;
        bad.binding.service = static_cast<Index>(Service::SimdLaneSet);
        bad.binding.parameters = {{ir::Kind::ByRef, v64_i32, true}, {ir::Kind::I32, t_i32}, {ir::Kind::I32, t_i32}};
        rejects([&] { execute_service(bad, values, heap, layouts); }, Error::InternalError);
        bad.binding.parameters[0].readonly_byref = false;
        bad.binding.service = static_cast<Index>(Service::SimdLaneGet);
        rejects([&] { execute_service(bad, values, heap, layouts); }, Error::InternalError);
        bad.binding.service = static_cast<Index>(Service::SimdLaneSet);
        bad.binding.symbol = 0;
        rejects([&] { execute_service(bad, values, heap, layouts); }, Error::InternalError);
    }

    // 5. DEFECT-A2-1 regressions: untyped Value slots (FnStruct, RefStruct, ObjectRef, ByRef,
    //    mismatched clean layout, nonzero scalar) MUST be rejected by SimdBitwise64, SimdVectorCast,
    //    and SimdHalfSet (never exfiltrating raw function pointers or confusing types).
    {
        const auto t_u64 = table.primitive(0x0bu);
        const auto v64_u64 = table.construct_unary(v64_f32, t_u64);
        const auto m_and64 = table.declared_method(v64_u64, 0x06005638u);
        const auto m_not64 = table.declared_method(v64_u64, 0x06005643u);
        const auto m_setlo = table.instantiate_method(v128_static, 0x0600507fu, {t_i32});
        const auto m_from_v2 = table.entry({core, 0x06005093u});
        const auto m_to_v2 = table.entry({core, 0x06005095u});
        const auto m_from_v3 = table.entry({core, 0x06005094u});
        const auto m_to_v3 = table.entry({core, 0x06005096u});
        const auto v128_i32 = table.construct_unary(v128_f32, t_i32);
        const auto v64_i32 = table.construct_unary(v64_f32, t_i32);

        const types::LayoutTarget host_target{sizeof(std::uintptr_t), 8};
        const auto fn_word = types::ManagedLayout::function_pointer(host_target);
        const auto ref_word = types::ManagedLayout::primitive(host_target, types::StorageKind::Reference);
        const auto i64_word = types::ManagedLayout::primitive(host_target, types::StorageKind::Int64);
        const auto fn_struct = types::ManagedLayout::aggregate(host_target, {&fn_word, &i64_word});
        const auto fn_8b = types::ManagedLayout::aggregate(host_target, {&fn_word});
        const auto ref_struct = types::ManagedLayout::aggregate(host_target, {&ref_word, &i64_word});
        const auto obj_payload = types::ManagedLayout::aggregate(host_target, {&fn_word, &i64_word},
                                                                 types::LayoutRule::Sequential, 0,
                                                                 types::StorageKind::ObjectData);
        const gc::HeapType secret_ht{gc::HeapShape::Object, obj_payload};
        const auto secret_obj = heap.heap().allocate(secret_ht, 0);
        values.view(vm::ManagedAccess::payload(heap.heap(), secret_obj)).slice(0, 8u)
            .store_bits(0xfeedfacecafebeefull);

        const auto expect_any_reject = [&](auto&& fn) {
            bool threw = false;
            try {
                fn();
            } catch (const Failure&) {
                threw = true;
            }
            check(threw, "expected Failure rejection for type-confused Value/ByRef slot");
        };

        ir::ManagedSite bit_not{};
        bit_not.op = ir::ManagedOp::Call;
        bit_not.source = 12;
        bit_not.destination = 12;
        bit_not.count = 1;
        bit_not.result = {ir::Kind::Value, v64_u64};
        bit_not.binding.symbol = m_not64;
        bit_not.binding.service = static_cast<Index>(Service::SimdBitwise64);
        bit_not.binding.value = bit_not.result;
        bit_not.binding.parameters = {bit_not.result};

        ir::ManagedSite bit_and = bit_not;
        bit_and.binding.symbol = m_and64;
        bit_and.count = 2;
        bit_and.binding.parameters = {bit_not.result, bit_not.result};

        ir::ManagedSite cast_from_v2{};
        cast_from_v2.op = ir::ManagedOp::Call;
        cast_from_v2.source = 12;
        cast_from_v2.destination = 12;
        cast_from_v2.count = 1;
        cast_from_v2.result = {ir::Kind::Value, v128_f32};
        cast_from_v2.binding.symbol = m_from_v2;
        cast_from_v2.binding.service = static_cast<Index>(Service::SimdVectorCast);
        cast_from_v2.binding.value = cast_from_v2.result;
        cast_from_v2.binding.parameters = {{ir::Kind::Value, v2_id}};

        ir::ManagedSite cast_to_v2 = cast_from_v2;
        cast_to_v2.binding.symbol = m_to_v2;
        cast_to_v2.result = {ir::Kind::Value, v2_id};
        cast_to_v2.binding.value = cast_to_v2.result;
        cast_to_v2.binding.parameters = {{ir::Kind::Value, v128_f32}};

        ir::ManagedSite cast_from_v3 = cast_from_v2;
        cast_from_v3.binding.symbol = m_from_v3;
        cast_from_v3.binding.parameters = {{ir::Kind::Value, v3_id}};

        ir::ManagedSite cast_to_v3 = cast_to_v2;
        cast_to_v3.binding.symbol = m_to_v3;
        cast_to_v3.result = {ir::Kind::Value, v3_id};
        cast_to_v3.binding.value = cast_to_v3.result;

        values.set_value(0, layouts.storage(v128_i32));
        const auto clean_v128_addr = values.local(0, layouts.storage(v128_i32));
        ir::ManagedSite setlo{};
        setlo.op = ir::ManagedOp::Call;
        setlo.source = 11;
        setlo.count = 2;
        setlo.binding.symbol = m_setlo;
        setlo.binding.service = static_cast<Index>(Service::SimdHalfSet);
        setlo.binding.parameters = {{ir::Kind::ByRef, v128_i32, false}, {ir::Kind::Value, v64_i32}};

        // Helper to seed slot 12 with an attacker-controlled non-matching value and verify all 6 ops reject.
        const auto verify_all_reject_slot12 = [&]() {
            expect_any_reject([&] { execute_service(bit_not, values, heap, layouts); });
            values.set_value(13, layouts.storage(v64_u64));
            expect_any_reject([&] { execute_service(bit_and, values, heap, layouts); });
            expect_any_reject([&] { execute_service(cast_from_v2, values, heap, layouts); });
            expect_any_reject([&] { execute_service(cast_to_v2, values, heap, layouts); });
            expect_any_reject([&] { execute_service(cast_from_v3, values, heap, layouts); });
            expect_any_reject([&] { execute_service(cast_to_v3, values, heap, layouts); });
            values.set_address(11, clean_v128_addr);
            expect_any_reject([&] { execute_service(setlo, values, heap, layouts); });
        };

        // Exploit A1/A2/A4: FnStruct (16B) and Fn8B (8B) carrying raw fnptr bits.
        values.set_value(12, fn_struct);
        values.local(12, fn_struct).slice(0, 8u).store_bits(0x1122334455667788ull);
        verify_all_reject_slot12();
        values.set_value(12, fn_8b);
        values.local(12, fn_8b).slice(0, 8u).store_bits(0x1122334455667788ull);
        verify_all_reject_slot12();

        // Exploit A5: Heap ObjectRef carrying raw fnptr in payload.
        values.set_reference(12, secret_obj);
        verify_all_reject_slot12();

        // Exploit A6: ByRef pointing to FnStruct.
        values.set_value(14, fn_struct);
        values.local(14, fn_struct).slice(0, 8u).store_bits(0x1122334455667788ull);
        values.set_address(12, values.local(14, fn_struct));
        verify_all_reject_slot12();

        // Nonzero raw scalar bits in Value slot.
        values.set_bits(12, 0xdeadbeefcafebabeull);
        verify_all_reject_slot12();

        // Second operand of binary SimdBitwise64 confused with FnStruct/ObjectRef.
        values.set_value(12, layouts.storage(v64_u64));
        values.set_value(13, fn_struct);
        expect_any_reject([&] { execute_service(bit_and, values, heap, layouts); });
        values.set_reference(13, secret_obj);
        expect_any_reject([&] { execute_service(bit_and, values, heap, layouts); });

        // 6. DEFECT-A2-2 & DEFECT-A2-4 regressions: short storage, whole-vector ref/fnptr overlap,
        //    and staged null clearing window ordering on SimdLaneGet/SimdLaneSet/SimdHalfSet.
        const auto m_get128 = table.instantiate_method(v128_static, 0x0600507du, {t_i32});
        const auto m_set128 = table.instantiate_method(v128_static, 0x0600507eu, {t_i32});
        ir::ManagedSite get128{};
        get128.op = ir::ManagedOp::Call;
        get128.source = 11;
        get128.destination = 11;
        get128.count = 2;
        get128.result = {ir::Kind::I32, t_i32};
        get128.binding.symbol = m_get128;
        get128.binding.service = static_cast<Index>(Service::SimdLaneGet);
        get128.binding.value = get128.result;
        get128.binding.parameters = {{ir::Kind::ByRef, v128_i32, true}, {ir::Kind::I32, t_i32}};

        ir::ManagedSite set128{};
        set128.op = ir::ManagedOp::Call;
        set128.source = 11;
        set128.count = 3;
        set128.binding.symbol = m_set128;
        set128.binding.service = static_cast<Index>(Service::SimdLaneSet);
        set128.binding.parameters = {{ir::Kind::ByRef, v128_i32, false}, {ir::Kind::I32, t_i32},
                                     {ir::Kind::I32, t_i32}};

        // Exploit B1/B2: 4B int ManagedAddress into Vector128<int> Get/Set lane 0 MUST reject!
        values.set_bits(15, 0x12345678u);
        const auto short4 = values.local(15, layouts.storage(t_i32));
        values.set_address(11, short4);
        values.set_bits(12, 0);
        rejects([&] { execute_service(get128, values, heap, layouts); });
        values.set_address(11, short4);
        values.set_bits(12, 0);
        values.set_bits(13, 0xdeadbeefu);
        rejects([&] { execute_service(set128, values, heap, layouts); });

        // Exploit B3: 8B ulong ManagedAddress into Vector128<int> SetLowerUnsafe MUST reject!
        values.set_bits(15, 0);
        const auto short8 = values.local(15, layouts.storage(t_u64));
        values.set_address(11, short8);
        values.set_value(12, layouts.storage(v64_i32));
        rejects([&] { execute_service(setlo, values, heap, layouts); });

        // Exploit B4/B5: 16B RefStruct / FnStruct (ref/fnptr at offset 0) MUST reject lane 2 & SetUpper!
        values.set_value(15, ref_struct);
        const auto ref_addr = values.local(15, ref_struct);
        ref_addr.slice(8u, 8u).store_bits(0x1111222233334444ull);
        values.set_address(11, ref_addr);
        values.set_bits(12, 2);
        rejects([&] { execute_service(get128, values, heap, layouts); });
        values.set_address(11, ref_addr);
        values.set_bits(12, 2);
        values.set_bits(13, 0xcafebabeu);
        rejects([&] { execute_service(set128, values, heap, layouts); });
        check(ref_addr.slice(8u, 8u).load_bits() == 0x1111222233334444ull,
              "rejected SetElementUnsafe must not mutate RefStruct");
        auto sethi = setlo;
        sethi.binding.symbol = table.instantiate_method(v128_static, 0x06005080u, {t_i32});
        values.set_address(11, ref_addr);
        values.set_value(12, layouts.storage(v64_i32));
        rejects([&] { execute_service(sethi, values, heap, layouts); });

        values.set_value(15, fn_struct);
        const auto fn_addr = values.local(15, fn_struct);
        values.set_address(11, fn_addr);
        values.set_bits(12, 2);
        rejects([&] { execute_service(get128, values, heap, layouts); });
        values.set_address(11, fn_addr);
        values.set_bits(12, 2);
        values.set_bits(13, 0xbadc0deu);
        rejects([&] { execute_service(set128, values, heap, layouts); });
        values.set_address(11, fn_addr);
        values.set_value(12, layouts.storage(v64_i32));
        rejects([&] { execute_service(sethi, values, heap, layouts); });

        // Exploit C (DEFECT-A2-4): staged null clearing window MUST throw Error::Unsupported,
        // NOT NullReferenceException!
        const auto staged_null = values.null_address().stage_byte_window(layouts.storage(t_i32));
        values.set_address(11, staged_null);
        values.set_bits(12, 0);
        rejects([&] { execute_service(get128, values, heap, layouts); }, Error::Unsupported);
        values.set_address(11, staged_null);
        values.set_bits(12, 0);
        values.set_bits(13, 1);
        rejects([&] { execute_service(set128, values, heap, layouts); }, Error::Unsupported);
        values.set_address(11, staged_null);
        values.set_value(12, layouts.storage(v64_i32));
        rejects([&] { execute_service(setlo, values, heap, layouts); }, Error::Unsupported);
        rejects([&] { execute_service(sethi, values, heap, layouts); }, Error::Unsupported);
    }

    // 7. DEFECT-A2-5a regression (CROSS-TARGET D): FieldFacts::fold_call / normal_result MUST use
    //    target pointer_bytes (4 vs 8), never host sizeof(std::uintptr_t)!
    {
        const auto t_nint = table.primitive(0x18u);
        const auto t_nuint = table.primitive(0x19u);
        const auto v64_nint = table.construct_unary(v64_f32, t_nint);
        const auto v128_nint = table.construct_unary(v128_f32, t_nint);
        const auto v64_nuint = table.construct_unary(v64_f32, t_nuint);
        const auto v128_nuint = table.construct_unary(v128_f32, t_nuint);
        const auto m_c64_i = table.declared_method(v64_nint, 0x06005630u);
        const auto m_c128_i = table.declared_method(v128_nint, 0x060050abu);
        const auto m_c64_u = table.declared_method(v64_nuint, 0x06005630u);
        const auto m_c128_u = table.declared_method(v128_nuint, 0x060050abu);

        rejects([&] { prepare::FieldFacts bad_ff(table, 2u); });
        prepare::FieldFacts ff8(table, 8u);
        prepare::FieldFacts ff4(table, 4u);
        types::LayoutTable lay4(table, {4, 8});
        check(lay4.storage(t_nint).size_bytes() == 4u && layouts.storage(t_nint).size_bytes() == 8u,
              "nint storage width matches target pointer_bytes");

        const auto check_count = [&](prepare::FieldFacts& ff, types::MethodId mid, Index want) {
            ir::ManagedBinding b{};
            b.symbol = mid;
            b.value = {ir::Kind::I32, t_i32};
            check(ff.fold_call(mid, {}, b, nullptr, 0) == ir::Fact{ir::FactKind::I32, want},
                  "FieldFacts::fold_call target pointer_bytes");
            check(ff.normal_result(mid, nullptr, 0) == ir::Fact{ir::FactKind::I32, want},
                  "FieldFacts::normal_result target pointer_bytes");
        };
        check_count(ff8, m_c64_i, 1u);
        check_count(ff8, m_c128_i, 2u);
        check_count(ff8, m_c64_u, 1u);
        check_count(ff8, m_c128_u, 2u);
        check_count(ff4, m_c64_i, 2u);
        check_count(ff4, m_c128_i, 4u);
        check_count(ff4, m_c64_u, 2u);
        check_count(ff4, m_c128_u, 4u);
    }
}

void test_live_corelib_plans_tamper_and_aot(types::InstantiationTable& table, types::LayoutTable& layouts) {
    const auto& scope = table.scope();
    const auto core = scope.core_library().value();
    const auto& image = scope.image(core);

    // 1. Live CoreLib methods that previously failed at 060039E8 or SIMD walls MUST plan cleanly now!
    //    - Vector4::Create(Vector2, float, float) -> exercises WithElement + get_Count + BelowUnsigned(4)
    //    - Quaternion::op_Multiply(Quaternion, Quaternion) -> exercises GetElement 0..3 + BelowUnsigned(4)
    //    - Vector3::Cross, Vector3::Dot, Vector4::Lerp (Single::MultiplyAddEstimate), Plane::CreateFromVertices
    const auto v2_t = scope.find_type(core, "System.Numerics", "Vector2").token;
    const auto v3_t = scope.find_type(core, "System.Numerics", "Vector3").token;
    const auto v4_t = scope.find_type(core, "System.Numerics", "Vector4").token;
    const auto quat_t = scope.find_type(core, "System.Numerics", "Quaternion").token;
    const auto plane_t = scope.find_type(core, "System.Numerics", "Plane").token;

    const auto v4_create_v2 = find_method(image, v4_t, "Create", "00031189b81189b00c0c");
    const auto v3_cross = find_method(image, v3_t, "Cross", {}, 2);
    const auto v3_dot = find_method(image, v3_t, "Dot", {}, 2);
    const auto v2_dist = find_method(image, v2_t, "Distance", {}, 2);
    const auto plane_verts = find_method(image, plane_t, "CreateFromVertices", {}, 3);
    // Vector4::Lerp(Vector4, Vector4, float) — distinguish from Lerp(Vector4, Vector4, Vector4).
    Index v4_lerp = 0;
    {
        const auto& tables = image.tables();
        const Index row = v4_t & 0x00ffffffu;
        const Index begin = tables.column(v4_t, 5);
        const Index end = row < tables.rows(2) ? tables.column(v4_t + 1, 5) : tables.rows(6) + 1;
        for (Index i = begin; i < end; ++i) {
            const auto m = image.method(0x06000000u | i);
            if (m.name == "Lerp" && m.parameter_count == 3 && m.signature.size > 4 &&
                m.signature.data[m.signature.size - 1] == 0x0cu) {
                v4_lerp = m.token;
                break;
            }
        }
        check(v4_lerp != 0, "missing Vector4::Lerp(Vector4, Vector4, float)");
    }
    // Quaternion::op_Multiply(Quaternion, Quaternion) — find 2-arg overload taking two Quaternions.
    Index quat_mul = 0;
    {
        const auto& tables = image.tables();
        const Index row = quat_t & 0x00ffffffu;
        const Index begin = tables.column(quat_t, 5);
        const Index end = row < tables.rows(2) ? tables.column(quat_t + 1, 5) : tables.rows(6) + 1;
        for (Index i = begin; i < end; ++i) {
            const auto m = image.method(0x06000000u | i);
            if (m.name == "op_Multiply" && m.parameter_count == 2 && m.signature.size > 4 &&
                m.signature.data[m.signature.size - 1] != 0x0cu) {
                quat_mul = m.token;
                break;
            }
        }
        check(quat_mul != 0, "missing Quaternion::op_Multiply(Quaternion, Quaternion)");
    }

    for (const Index tok : {v4_create_v2, quat_mul, v3_cross, v3_dot, v4_lerp, v2_dist, plane_verts}) {
        const auto plan = prepare::plan_managed(table, table.entry({core, tok}));
        check_obligations(table, plan);
        // Validate every planned restricted/SIMD site via publication-time validate_restricted_site!
        for (const auto& m : plan.methods) {
            for (const auto& s : m.checked.sites) {
                if (s.binding.service) {
                    validate_restricted_site(table, m.id, s);
                }
            }
        }
        // Static AOT describe_mixed MUST accept every planned SIMD/Numerics graph cleanly on win_x64!
        const auto proof = aot::describe_mixed(plan, table, aot::win_x64);
        check(!proof.words.empty(), "Static AOT describe_mixed produced proof");
        rejects([&] { (void)aot::describe_mixed(plan, table, aot::wasm32); });
    }

    // 2. Live validate_restricted_site + valid_simd_service_site anti-tamper matrix on Vector4::Create(Vector2, f, f).
    {
        const auto plan = prepare::plan_managed(table, table.entry({core, v4_create_v2}));
        check_obligations(table, plan);

        std::size_t lane_set_m = plan.methods.size(), lane_set_s = 0;
        std::size_t cast_m = plan.methods.size(), cast_s = 0;
        for (std::size_t i = 0; i < plan.methods.size(); ++i) {
            for (std::size_t j = 0; j < plan.methods[i].checked.sites.size(); ++j) {
                const auto svc = static_cast<Service>(plan.methods[i].checked.sites[j].binding.service);
                if (svc == Service::SimdLaneSet && lane_set_m == plan.methods.size()) {
                    lane_set_m = i;
                    lane_set_s = j;
                }
                if (svc == Service::SimdVectorCast && cast_m == plan.methods.size()) {
                    cast_m = i;
                    cast_s = j;
                }
            }
        }
        check(lane_set_m < plan.methods.size(), "expected live SimdLaneSet in Vector4::Create");
        check(cast_m < plan.methods.size(), "expected live SimdVectorCast in Vector4::Create");

        const auto& lm = plan.methods[lane_set_m];
        const auto& ls = lm.checked.sites[lane_set_s];
        const auto& cm = plan.methods[cast_m];
        const auto& cs = cm.checked.sites[cast_s];
        check(valid_simd_service_site(table, lm.id, lm.definition, ls), "unmodified SimdLaneSet valid");
        check(valid_simd_service_site(table, cm.id, cm.definition, cs), "unmodified SimdVectorCast valid");

        // Tamper 1: mismatched caller_definition
        check(!valid_simd_service_site(table, lm.id, cm.definition, ls), "tamper caller_definition");
        // Tamper 2: symbol == 0
        {
            auto s = ls;
            s.binding.symbol = 0;
            rejects([&] { validate_restricted_site(table, lm.id, s); });
        }
        // Tamper 3: missing ByRef root on SimdLaneSet
        {
            auto s = ls;
            s.roots.clear();
            rejects([&] { validate_restricted_site(table, lm.id, s); });
        }
        // Tamper 4: forged readonly_byref on live root for SimdLaneSet
        {
            auto s = ls;
            for (auto& r : s.roots) {
                if (r.slot == s.source) r.value.readonly_byref = true;
            }
            rejects([&] { validate_restricted_site(table, lm.id, s); });
        }
        // Tamper 5: forged il_offset breaking call_operand authentication
        {
            auto s = cs;
            s.il_offset ^= 1u;
            rejects([&] { validate_restricted_site(table, cm.id, s); });
        }
        // Tamper 6: destination != source on non-void SimdVectorCast
        {
            auto s = cs;
            s.destination += 1u;
            rejects([&] { validate_restricted_site(table, cm.id, s); });
        }
        // Tamper 7: wrong service ordinal
        {
            auto s = cs;
            s.binding.service = static_cast<Index>(Service::SimdBitwise64);
            rejects([&] { validate_restricted_site(table, cm.id, s); });
        }
    }

    // 3. Vector64/Vector128<T>::get_Count & get_IsSupported execution check.
    const auto run_i32_core = [&](types::MethodId mid) -> std::int32_t {
        const auto plan = prepare::plan_managed(table, mid);
        check_obligations(table, plan);
        vm::ManagedHeap heap(table, layouts);
        vm::StaticState statics;
        runtime::ManagedServices services{table, layouts, heap, false};
        const auto program = runtime::compile_calls(plan, statics);
        interp::Execution exec{500000};
        runtime::CallStatus status{};
        const auto res = runtime::invoke_calls(program, statics, nullptr, 0, exec, {}, &status, &services);
        check(!status.faulted, "core method faulted");
        return res;
    };
    const auto t_i32 = table.primitive(0x08u);
    const auto t_nint = table.primitive(0x18u);
    const auto t_bool = table.primitive(0x02u);
    const auto v128_f32 = table.method(table.entry({core, 0x06005095u})).parameters.front();
    const auto v64_f32 = table.field(table.instance_fields(v128_f32).front()).value;
    check(run_i32_core(table.declared_method(table.construct_unary(v64_f32, t_i32), 0x06005630u)) == 2,
          "Vector64<int>.Count == 2");
    check(run_i32_core(table.declared_method(v128_f32, 0x060050abu)) == 4, "Vector128<float>.Count == 4");
    check(run_i32_core(table.declared_method(table.construct_unary(v64_f32, t_nint), 0x06005630u)) ==
          static_cast<std::int32_t>(8u / sizeof(std::uintptr_t)), "Vector64<nint>.Count");
    check(run_i32_core(table.declared_method(table.construct_unary(v128_f32, t_nint), 0x060050abu)) ==
          static_cast<std::int32_t>(16u / sizeof(std::uintptr_t)), "Vector128<nint>.Count");
    // Vector128<float>.IsSupported and Vector128<bool>.IsSupported return bool (not i32 host entry);
    // verify both plan cleanly (and user E2E executes their exact boolean results).
    {
        const auto p_sup = prepare::plan_managed(table, table.declared_method(v128_f32, 0x060050adu));
        check_obligations(table, p_sup);
        check(!aot::describe_mixed(p_sup, table, aot::win_x64).words.empty(), "Vector128<float>.IsSupported AOT");
        const auto p_bool = prepare::plan_managed(
            table, table.declared_method(table.construct_unary(v128_f32, t_bool), 0x060050adu));
        check_obligations(table, p_bool);
    }
    // Vector128<bool>.Count MUST NOT fold and MUST fail/throw (unsupported T)!
    rejects([&] {
        (void)prepare::plan_managed(table, table.declared_method(table.construct_unary(v128_f32, t_bool), 0x060050abu));
    });
}

void run_core_suite(const types::BindingScope& scope) {
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    test_catalog_and_invariants(table);
    test_multiply_add_estimate_mxcsr(table, layouts);
    test_direct_simd_execution_and_tamper(table, layouts);
    test_live_corelib_plans_tamper_and_aot(table, layouts);
}

std::int32_t run_user_method(types::InstantiationTable& table, types::LayoutTable& layouts,
                             Index token, bool stress_gc) {
    const auto entry = table.entry({0, token});
    const auto plan = prepare::plan_managed(table, entry);
    check_obligations(table, plan);
    vm::ManagedHeap heap(table, layouts);
    vm::StaticState statics;
    runtime::ManagedServices services{table, layouts, heap, stress_gc};
    const auto program = runtime::compile_calls(plan, statics);
    interp::Execution exec{5000000};
    runtime::CallStatus status{};
    const auto result = runtime::invoke_calls(program, statics, nullptr, 0, exec, {}, &status, &services);
    check(!status.faulted, "managed user execution faulted");
    if (stress_gc) {
        check(status.stress_collections > 0, "stress GC did not run");
    }
    return result;
}

void run_user_suite(const types::BindingScope& scope) {
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    const auto& user = scope.image(0);
    const auto resolve = [&](const char* name) {
        return user.resolve_i32("SimdCoreCases", name, "i32()");
    };

    const char* positives[] = {
        "TestHardwareAccelFalse",
        "TestVector64All12Primitives",
        "TestVector128All12Primitives",
        "TestVector64Bitwise",
        "TestVector128Vector2Vector3Casts",
        "TestVector2Ops",
        "TestVector3Ops",
        "TestVector4Ops",
        "TestQuaternionOps",
        "TestPlaneOps",
        "TestMultiplyAddEstimate",
        "TestVector128HeapArrayBoxNullable",
        "TestDefectA23PositiveGuard",
        "TestDefectA23CallOrderAssoc",
        "TestDefectA23Subsumption",
        "TestDefectA23LoopConvergence",
    };

    for (const char* name : positives) {
        try {
            const auto token = resolve(name);
            const auto normal = run_user_method(table, layouts, token, false);
            check(normal == 1, name);
            const auto stressed = run_user_method(table, layouts, token, true);
            check(stressed == 1, name);
        } catch (const Failure& failure) {
            std::fprintf(stderr, "FAILED CASE %s: %s token=%08x IL=%08x\n",
                         name, failure.reason, failure.token, failure.il_offset);
            throw;
        }
    }

    // Full live compile_calls !plan.instances & site anti-tamper + Static AOT describe_mixed on i32() SIMD entries!
    {
        const auto v4_plan = prepare::plan_managed(table, table.entry({0, resolve("TestVector4Ops")}));
        check_obligations(table, v4_plan);
        const auto proof = aot::describe_mixed(v4_plan, table, aot::win_x64);
        check(!proof.words.empty(), "Static AOT describe_mixed on TestVector4Ops");
        vm::StaticState statics;
        // Tamper 1: !plan.instances MUST be refused by compile_calls!
        {
            auto p = v4_plan;
            p.instances = nullptr;
            rejects([&] { (void)runtime::compile_calls(p, statics); });
        }
        // Tamper 2: mutate live SimdLaneSet root to readonly_byref inside compile_calls!
        std::size_t m_idx = v4_plan.methods.size(), s_idx = 0;
        for (std::size_t i = 0; i < v4_plan.methods.size() && m_idx == v4_plan.methods.size(); ++i) {
            for (std::size_t j = 0; j < v4_plan.methods[i].checked.sites.size(); ++j) {
                if (v4_plan.methods[i].checked.sites[j].binding.service ==
                    static_cast<Index>(Service::SimdLaneSet)) {
                    m_idx = i;
                    s_idx = j;
                    break;
                }
            }
        }
        check(m_idx < v4_plan.methods.size(), "live SimdLaneSet in TestVector4Ops");
        {
            auto p = v4_plan;
            auto& s = p.methods[m_idx].checked.sites[s_idx];
            for (auto& r : s.roots) {
                if (r.slot == s.source) r.value.readonly_byref = true;
            }
            rejects([&] { (void)runtime::compile_calls(p, statics); });
        }
        {
            // Tamper both site.il_offset and matching instruction il_offset to bypass slot_code
            // and prove valid_simd_service_site rejects forged caller IL offsets.
            auto p = v4_plan;
            const auto orig_il = p.methods[m_idx].checked.sites[s_idx].il_offset;
            p.methods[m_idx].checked.sites[s_idx].il_offset = orig_il + 1u;
            for (auto& ins : p.methods[m_idx].checked.instructions) {
                if (ins.op == ir::Op::Managed && ins.y == s_idx && ins.il_offset == orig_il) {
                    ins.il_offset = orig_il + 1u;
                }
            }
            rejects([&] { (void)runtime::compile_calls(p, statics); });
        }
        // Also verify !plan.instances refusal on live SimdBitwise64 & SimdLaneGet plans!
        for (const char* entry_name : {"TestVector64Bitwise", "TestQuaternionOps", "TestMultiplyAddEstimate"}) {
            auto p = prepare::plan_managed(table, table.entry({0, resolve(entry_name)}));
            check_obligations(table, p);
            p.instances = nullptr;
            rejects([&] { (void)runtime::compile_calls(p, statics); });
        }
    }

    // Negative controls: OOB GetElement/WithElement MUST NOT fold away ThrowArgumentOutOfRangeException,
    // and unsupported T (bool, char, string, FnHolder) MUST reject!
    const char* negatives[] = {
        "NegVector64GetElementOobHigh",
        "NegVector64GetElementOobNeg",
        "NegVector128WithElementOobHigh",
        "NegVector128WithElementOobNeg",
        "NegUnsupportedBool",
        "NegUnsupportedChar",
        "NegUnsupportedString",
        "NegUnsupportedFnHolder",
    };
    for (const char* name : negatives) {
        const auto token = resolve(name);
        rejects([&] {
            const auto plan = prepare::plan_managed(table, table.entry({0, token}));
            check_obligations(table, plan);
            vm::ManagedHeap heap(table, layouts);
            vm::StaticState statics;
            runtime::ManagedServices services{table, layouts, heap, false};
            const auto program = runtime::compile_calls(plan, statics);
            interp::Execution exec{500000};
            runtime::CallStatus status{};
            (void)runtime::invoke_calls(program, statics, nullptr, 0, exec, {}, &status, &services);
            // If planning succeeded and runtime threw ArgumentOutOfRangeException / NotSupportedException,
            // that is also a proven negative rejection; map faulted to Unsupported so rejects() succeeds.
            if (status.faulted) {
                throw Failure{Error::Unsupported, "expected managed exception fault"};
            }
        });
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 2 || argc == 4,
              "usage: simd_core_test System.Private.CoreLib.dll "
              "[System.Runtime.dll SimdCoreCases.dll]");
        const loader::FrameworkInput core(view(read_file(argv[1])), "win-x64", loader::FrameworkRole::CoreLib);
        if (argc == 2) {
            run_core_suite(types::BindingScope({&core.image()}, {&core}));
            std::puts("SIMD core CoreLib tests OK");
            return 0;
        }
        const loader::FrameworkInput runtime(view(read_file(argv[2])), "win-x64", loader::FrameworkRole::Runtime);
        const metadata::CliImage user(view(read_file(argv[3])));
        const types::BindingScope scope({&user, &core.image(), &runtime.image()}, {&core, &runtime});
        run_core_suite(scope);
        run_user_suite(scope);
        std::puts("SIMD core CoreLib + user E2E tests OK");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "%s token=%08x IL=%08x\n", failure.reason, failure.token, failure.il_offset);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
