#include "aot/mixed_manifest.h"
#include "base/floating.h"
#include "bcl/net10/bitconverter_write.h"
#include "bcl/net10/managed_services.h"
#include "bcl/net10/math_services.h"
#include "bcl/net10/service_catalog.h"
#include "interp/slot_code.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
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
#include <tuple>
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
void rejects(Action action, Error expected = Error::Unsupported, const char* label = "expected failure did not occur") {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == expected) {
            return;
        }
        throw;
    }
    throw std::runtime_error(label);
}

template<class Action>
void rejects_any_failure(Action action) {
    try {
        action();
    } catch (const Failure&) {
        return;
    }
    throw std::runtime_error("expected Failure rejection did not occur");
}

template<class Action>
void rejects_null_fault(Action action) {
    try {
        action();
    } catch (const vm::ObjectFault& fault) {
        check(fault.kind == vm::FaultKind::NullReference, "expected NullReference ObjectFault");
        return;
    }
    throw std::runtime_error("expected NullReference ObjectFault did not occur");
}

void check_obligations(const types::InstantiationTable& table, const prepare::CallPlan& plan) {
    Index work = 1u << 24;
    prepare::validate_obligations(table, plan, work);
}

#if defined(_M_X64) || defined(__x86_64__)
struct HostileMxcsrGuard {
    unsigned int saved = 0;
    HostileMxcsrGuard() noexcept : saved(_mm_getcsr()) {
        // Set FTZ (0x8000), DAZ (0x0040), RZ rounding (0x6000), and unmask invalid/denormal/zero.
        _mm_setcsr((saved & ~0x7f80u) | 0xe040u);
    }
    ~HostileMxcsrGuard() noexcept {
        _mm_setcsr(saved);
    }
};
#endif

void verify_catalog_and_auth(const types::BindingScope& scope, Index core) {
    const auto& image = scope.image(core);
    const types::Definition write_ref_def{core, 0x0600837bu};
    const types::Definition write_ptr_def{core, 0x0600837au};

    // 1. All 13 BitConverter::TryWriteBytes overloads authenticate cleanly with exact write offsets.
    struct TryWriteCase {
        Index token;
        Index offset;
    };
    constexpr TryWriteCase try_writes[] = {
        {0x06000d13u, 0x17u},  // bool
        {0x06000d15u, 0x13u},  // char
        {0x06000d17u, 0x13u},  // short
        {0x06000d19u, 0x13u},  // int
        {0x06000d1bu, 0x13u},  // long
        {0x06000d1du, 0x14u},  // Int128
        {0x06000d1fu, 0x13u},  // ushort
        {0x06000d21u, 0x13u},  // uint
        {0x06000d23u, 0x13u},  // ulong
        {0x06000d25u, 0x14u},  // UInt128
        {0x06000d27u, 0x18u},  // Half
        {0x06000d29u, 0x13u},  // float
        {0x06000d2bu, 0x13u},  // double
    };
    for (const auto& tc : try_writes) {
        const types::Definition caller{core, tc.token};
        check(is_bitconverter_write_caller(scope, caller), "TryWriteBytes must authenticate");
        check(bitconverter_write_offset(scope, caller) == tc.offset, "TryWriteBytes write offset");
        check(classify_service_at(scope, caller, write_ref_def) == Service::WriteUnaligned,
              "TryWriteBytes -> WriteUnaligned(ref byte, T)");
        Index budget = 1u << 20;
        check(classify_planned_service(scope, caller, write_ref_def, tc.offset, budget) ==
                  Service::WriteUnaligned,
              "TryWriteBytes planned at exact offset");
        rejects([&] {
            Index b = 1u << 20;
            (void)classify_planned_service(scope, caller, write_ref_def, tc.offset + 1u, b);
        }, Error::Unsupported, "wrong offset must reject WriteUnaligned");
        // void* overload MUST NEVER open as WriteUnaligned for BitConverter.
        check(classify_service_at(scope, caller, write_ptr_def) == Service::Managed,
              "void* WriteUnaligned overload must stay Managed (ungranted)");
    }

    // Bare WriteUnaligned (no caller) and non-TryWriteBytes CoreLib callers MUST stay refused.
    rejects([&] { (void)classify_service(scope, write_ref_def); });
    for (const Index non_writer : {0x06000d12u, 0x06000d14u, 0x06000d18u, 0x06000d2au, 0x06000d30u}) {
        const types::Definition other{core, non_writer};
        check(!is_bitconverter_write_caller(scope, other), "GetBytes/To* is not TryWriteBytes");
        check(bitconverter_write_offset(scope, other) == unknown_offset, "unknown offset for non-writer");
        rejects([&] { (void)classify_service_at(scope, other, write_ref_def); });
    }

    // 2. Math::SinCos (0x06000629) and MathF::SinCos (0x060006AE) classify as Service::MathSinCos;
    //    private raw-pointer InternalCalls (0x0600062F, 0x060006B4) MUST stay strictly rejected.
    const types::Definition math_sincos{core, 0x06000629u};
    const types::Definition mathf_sincos{core, 0x060006aeu};
    const types::Definition priv_sincos_d{core, 0x0600062fu};
    const types::Definition priv_sincos_f{core, 0x060006b4u};

    const auto d_sc = classify_math_sincos(scope, math_sincos);
    const auto f_sc = classify_math_sincos(scope, mathf_sincos);
    check(d_sc.op == MathOp::SinCos && !d_sc.single && d_sc.arity == 1u, "Math::SinCos desc");
    check(f_sc.op == MathOp::SinCos && f_sc.single && f_sc.arity == 1u, "MathF::SinCos desc");
    check(classify_math_intrinsic(scope, math_sincos).op == MathOp::None, "SinCos not scalar intrinsic");
    check(classify_math_intrinsic(scope, mathf_sincos).op == MathOp::None, "SinCosF not scalar intrinsic");
    check(classify_service(scope, math_sincos) == Service::MathSinCos, "Math::SinCos service");
    check(classify_service(scope, mathf_sincos) == Service::MathSinCos, "MathF::SinCos service");
    check(classify_service(scope, math_sincos, {Service::MathSinCos}) == Service::MathSinCos,
          "Math::SinCos explicit grant");
    rejects([&] { (void)classify_service(scope, math_sincos, {Service::MathIntrinsic}); });
    rejects([&] { (void)classify_service(scope, math_sincos, {Service::MathSinCos, 0x06000629u}); });

    check(classify_math_sincos(scope, priv_sincos_d).op == MathOp::None, "private SinCos double rejected");
    check(classify_math_sincos(scope, priv_sincos_f).op == MathOp::None, "private SinCos float rejected");
    rejects([&] { (void)classify_service(scope, priv_sincos_d); });
    rejects([&] { (void)classify_service(scope, priv_sincos_f); });

    // 3. Double/Single::ConvertToIntegerNative<T> (0x06001253, 0x06001DDB).
    const types::Definition dbl_conv{core, 0x06001253u};
    const types::Definition flt_conv{core, 0x06001ddbu};
    const auto d_ci = classify_float_to_int_native(scope, dbl_conv);
    const auto f_ci = classify_float_to_int_native(scope, flt_conv);
    check(d_ci.matched && !d_ci.single, "Double::ConvertToIntegerNative auth");
    check(f_ci.matched && f_ci.single, "Single::ConvertToIntegerNative auth");
    // Standalone / external caller stays Service::Managed so non-primitive T runs CreateSaturating.
    check(classify_service(scope, dbl_conv) == Service::Managed, "Double::Conv external is Managed");
    check(classify_service(scope, flt_conv) == Service::Managed, "Single::Conv external is Managed");
    check(classify_service_at(scope, math_sincos, dbl_conv) == Service::Managed,
          "Double::Conv from other caller is Managed");
    // Exact self-call at IL_0012 binds Service::FloatToIntegerNative.
    {
        Index b = 1u << 20;
        check(classify_planned_service(scope, dbl_conv, dbl_conv,
                                       float_to_int_native_self_call_offset, b) ==
                  Service::FloatToIntegerNative,
              "Double::Conv self-call at IL_0012");
        check(classify_planned_service(scope, flt_conv, flt_conv,
                                       float_to_int_native_self_call_offset, b) ==
                  Service::FloatToIntegerNative,
              "Single::Conv self-call at IL_0012");
        // Wrong offset stays Managed (or refuses if self-forwarding branch).
        check(classify_planned_service(scope, dbl_conv, dbl_conv, 0x10u, b) == Service::Managed,
              "Double::Conv at wrong offset does not bind service");
    }
    // Bare grant cannot bypass caller/offset check.
    check(classify_service(scope, dbl_conv, {Service::FloatToIntegerNative}) == Service::Managed,
          "Bare grant cannot bind FloatToIntegerNative");

    // Sanity check CoreLib image tokens exist as expected.
    check(image.method(0x06000d19u).name == "TryWriteBytes", "CoreLib token sanity");
}

void verify_unaligned_hardening(types::InstantiationTable& table, types::LayoutTable& layouts, Index core) {
    vm::ManagedHeap heap(table, layouts);
    vm::CallStack stack(2, 16);
    stack.enter({core, 0, 16, 0}, nullptr, 0);
    vm::ManagedValues values(stack, heap.heap());
    values.push();

    const auto byte_t = table.primitive(0x05u);
    const auto i32_t = table.primitive(0x08u);
    const auto half_def = table.scope().find_type(core, "System", "Half");
    const auto half_t = table.bind_type_in(table.module_type(core), half_def.token);
    const auto unsafe_def = table.scope().find_type(core, "System.Runtime.CompilerServices", "Unsafe");
    const auto unsafe_t = table.bind_type_in(table.module_type(core), unsafe_def.token);
    const auto wu_i32 = table.instantiate_method(unsafe_t, 0x0600837bu, {i32_t});
    const auto ru_i32 = table.instantiate_method(unsafe_t, 0x06008379u, {i32_t});
    const auto wu_half = table.instantiate_method(unsafe_t, 0x0600837bu, {half_t});

    ir::ManagedSite write_i32{};
    write_i32.op = ir::ManagedOp::Call;
    write_i32.source = 0;
    write_i32.count = 2;
    write_i32.binding = {wu_i32, {}, {}, {{ir::Kind::ByRef, byte_t, false}, {ir::Kind::I32, i32_t}},
                         static_cast<Index>(Service::WriteUnaligned)};

    ir::ManagedSite read_i32{};
    read_i32.op = ir::ManagedOp::Call;
    read_i32.source = 0;
    read_i32.destination = 0;
    read_i32.count = 1;
    read_i32.result = {ir::Kind::I32, i32_t};
    read_i32.binding = {ru_i32, {}, read_i32.result, {{ir::Kind::ByRef, byte_t, false}},
                        static_cast<Index>(Service::ReadUnaligned)};

    ir::ManagedSite write_half{};
    write_half.op = ir::ManagedOp::Call;
    write_half.source = 0;
    write_half.count = 2;
    write_half.binding = {wu_half, {}, {}, {{ir::Kind::ByRef, byte_t, false}, {ir::Kind::Value, half_t}},
                          static_cast<Index>(Service::WriteUnaligned)};

    const auto arr = heap.allocate(table.szarray(byte_t), 8);
    const auto data = values.view(vm::ManagedAccess::elements(heap.heap(), arr, 0, 8));

    // 1. Staged zero window & zero_only window rejected with Error::Unsupported BEFORE null check.
    values.set_address(0, data.stage_byte_window(layouts.storage(byte_t)));
    values.set_bits(1, 0x12345678u);
    rejects([&] { execute_service(write_i32, values, heap, layouts); }, Error::Unsupported);
    rejects([&] { execute_service(read_i32, values, heap, layouts); }, Error::Unsupported);

    const auto obj_arr = heap.allocate(table.szarray(table.core_type("Object")), 2);
    const auto obj_view = values.view(vm::ManagedAccess::elements(heap.heap(), obj_arr, 0, 2));
    values.set_address(0, obj_view.zero_window(layouts.storage(table.core_type("Object")), 2));
    rejects([&] { execute_service(write_i32, values, heap, layouts); }, Error::Unsupported);
    rejects([&] { execute_service(read_i32, values, heap, layouts); }, Error::Unsupported);

    // 2. Null ByRef throws ObjectFault{NullReference}.
    values.set_address(0, values.null_address());
    rejects_null_fault([&] { execute_service(write_i32, values, heap, layouts); });
    rejects_null_fault([&] { execute_service(read_i32, values, heap, layouts); });

    // 3. Read-only address OR readonly_byref parameter flag rejects WriteUnaligned.
    values.set_address(0, data.read_only());
    rejects([&] { execute_service(write_i32, values, heap, layouts); }, Error::Unsupported);
    values.set_address(0, data);
    auto ro_write = write_i32;
    ro_write.binding.parameters[0].readonly_byref = true;
    rejects([&] { execute_service(ro_write, values, heap, layouts); }, Error::Unsupported);

    // 4. Short slice rejects with Error::BadArgument.
    values.set_address(0, data.advance(6));
    rejects([&] { execute_service(write_i32, values, heap, layouts); }, Error::BadArgument);

    // 5. Typed values.local defense for Kind::Value WriteUnaligned<Half>:
    //    rejects ObjectRef, ByRef, wrong struct layout (Int128), fnptr struct, and nonzero scalar!
    const auto int128_def = table.scope().find_type(core, "System", "Int128");
    const auto int128_t = table.bind_type_in(table.module_type(core), int128_def.token);
    values.set_address(0, data);
    // Positive control: genuine Half value slot succeeds.
    values.set_value(1, layouts.storage(half_t));
    values.local(1, layouts.storage(half_t)).slice(0, 2).store_bits(0x3c00u);
    execute_service(write_half, values, heap, layouts);
    check(data.slice(0, 2).load_bits() == 0x3c00u, "WriteUnaligned<Half> positive control");

    // Wrong layout (Int128 in slot 1).
    values.set_value(1, layouts.storage(int128_t));
    rejects_any_failure([&] { execute_service(write_half, values, heap, layouts); });

    // ObjectRef in slot 1.
    values.set_reference(1, arr);
    rejects_any_failure([&] { execute_service(write_half, values, heap, layouts); });

    // ByRef in slot 1.
    values.set_address(1, data);
    rejects_any_failure([&] { execute_service(write_half, values, heap, layouts); });

    // Nonzero raw scalar in slot 1.
    values.clear(1);
    values.set_bits(1, 0x3c00u);
    rejects_any_failure([&] { execute_service(write_half, values, heap, layouts); });

    // Function-pointer struct layout in slot 1.
    const types::LayoutTarget host_target{sizeof(std::uintptr_t), 8};
    const auto fn_word = types::ManagedLayout::function_pointer(host_target);
    const auto fn_struct = types::ManagedLayout::aggregate(host_target, {&fn_word});
    values.set_value(1, fn_struct);
    rejects_any_failure([&] { execute_service(write_half, values, heap, layouts); });
}

void verify_corelib_plans_and_tamper(types::InstantiationTable& table, types::LayoutTable& layouts, Index core) {
    const auto& scope = table.scope();

    const auto find_method_sig = [&](std::string_view type_name, std::string_view name,
                                     std::string_view sig_hex = {}) -> Index {
        const auto& img = scope.image(core);
        const auto& tbl = img.tables();
        const Index t = scope.find_type(core, "System", type_name).token;
        const Index row = t & 0x00ffffffu;
        const Index begin = tbl.column(t, 5);
        const Index end = row < tbl.rows(2) ? tbl.column(t + 1, 5) : tbl.rows(6) + 1;
        constexpr char digits[] = "0123456789abcdef";
        for (Index r = begin; r < end; ++r) {
            const Index tok = 0x06000000u | r;
            const auto info = img.method(tok);
            if (info.name != name) continue;
            if (!sig_hex.empty()) {
                if (sig_hex.size() != info.signature.size * 2u) continue;
                bool eq = true;
                for (std::size_t i = 0; i < info.signature.size; ++i) {
                    if (digits[info.signature.data[i] >> 4] != sig_hex[2 * i] ||
                        digits[info.signature.data[i] & 15u] != sig_hex[2 * i + 1]) {
                        eq = false;
                        break;
                    }
                }
                if (!eq) continue;
            }
            return tok;
        }
        return 0;
    };

    // Static i32(i32, i32) stub entry (zero throws, zero .cctor) so compile_calls compiles and
    // validates every method/site inside non-i32 CoreLib plans (ValueTuple, byte[], Int128, long, etc.).
    const Index max_i32_tok = find_method_sig("Int32", "Max", "0002080808");
    check(max_i32_tok != 0, "expected System.Int32::Max(int32, int32)");
    const auto stub_entry_id = table.entry({core, max_i32_tok});
    const auto stub_plan = prepare::plan_managed(table, stub_entry_id);
    check_obligations(table, stub_plan);
    const auto wrap_for_compile = [&](prepare::CallPlan plan) {
        if (plan.entry != stub_entry_id) {
            for (const auto& t : stub_plan.types) {
                bool present = false;
                for (const auto& existing : plan.types) {
                    if (existing.id == t.id) {
                        present = true;
                        break;
                    }
                }
                if (!present) plan.types.push_back(t);
            }
            for (const auto& m : stub_plan.methods) {
                bool present = false;
                for (const auto& existing : plan.methods) {
                    if (existing.id == m.id) {
                        present = true;
                        break;
                    }
                }
                if (!present) plan.methods.push_back(m);
            }
            plan.entry = stub_entry_id;
        }
        return plan;
    };

    // 1. Direct CoreLib planning of Double::SinCos / Single::SinCos (callers of Math/MathF::SinCos)
    //    plus direct execute_service IEEE-754 special values + hostile MXCSR + errno + anti-tamper.
    {
        const auto m_d = table.entry({core, 0x06000629u});
        const auto m_f = table.entry({core, 0x060006aeu});
        const auto dbl_sc_tok = find_method_sig("Double", "SinCos");
        const auto flt_sc_tok = find_method_sig("Single", "SinCos");
        check(dbl_sc_tok != 0 && flt_sc_tok != 0, "expected Double/Single::SinCos in CoreLib");
        const auto p_d = prepare::plan_managed(table, table.entry({core, dbl_sc_tok}));
        const auto p_f = prepare::plan_managed(table, table.entry({core, flt_sc_tok}));
        check_obligations(table, p_d);
        check_obligations(table, p_f);
        vm::StaticState sc_statics;
        (void)runtime::compile_calls(wrap_for_compile(p_d), sc_statics);
        (void)runtime::compile_calls(wrap_for_compile(p_f), sc_statics);
        {
            auto no_inst = wrap_for_compile(p_d);
            no_inst.instances = nullptr;
            rejects([&] { (void)runtime::compile_calls(no_inst, sc_statics); },
                    Error::Unsupported, "MathSinCos without plan.instances must reject");
        }
        // Bonus: confirm System.Numerics Quaternion::CreateFromAxisAngle, Matrix4x4::CreateRotationZ,
        // and Matrix3x2::CreateRotation now plan & compile cleanly through MathF::SinCos!
        const auto find_numerics = [&](std::string_view type_name, std::string_view name,
                                       Index param_count) -> Index {
            const auto& img = scope.image(core);
            const auto& tbl = img.tables();
            const Index t = scope.find_type(core, "System.Numerics", type_name).token;
            const Index row = t & 0x00ffffffu;
            const Index begin = tbl.column(t, 5);
            const Index end = row < tbl.rows(2) ? tbl.column(t + 1, 5) : tbl.rows(6) + 1;
            for (Index r = begin; r < end; ++r) {
                const Index tok = 0x06000000u | r;
                const auto info = img.method(tok);
                if (info.name == name && info.parameter_count == param_count) return tok;
            }
            return 0;
        };
        for (const auto& [tname, mname, arity] : std::vector<std::tuple<std::string_view, std::string_view, Index>>{
                 {"Quaternion", "CreateFromAxisAngle", 2u},
                 {"Matrix4x4", "CreateRotationX", 1u},
                 {"Matrix4x4", "CreateRotationY", 1u},
                 {"Matrix4x4", "CreateRotationZ", 1u}}) {
            const auto tok = find_numerics(tname, mname, arity);
            check(tok != 0, "expected System.Numerics SinCos rotation method");
            const auto p_rot = prepare::plan_managed(table, table.entry({core, tok}));
            check_obligations(table, p_rot);
            (void)runtime::compile_calls(wrap_for_compile(p_rot), sc_statics);
        }
        // Direct execute_service tests for MathSinCos across IEEE-754 special values + hostile MXCSR + errno.
        vm::ManagedHeap heap(table, layouts);
        vm::CallStack stack(2, 8);
        stack.enter({core, 0, 8, 0}, nullptr, 0);
        vm::ManagedValues values(stack, heap.heap());
        values.push();

        const auto f64_t = table.primitive(0x0du);
        const auto f32_t = table.primitive(0x0cu);
        const auto tuple_d = table.method(m_d).result;
        const auto tuple_f = table.method(m_f).result;
        const auto& lay_d = layouts.storage(tuple_d);
        const auto& lay_f = layouts.storage(tuple_f);

        ir::ManagedSite sc_d{};
        sc_d.op = ir::ManagedOp::Call;
        sc_d.source = 0;
        sc_d.destination = 0;
        sc_d.count = 1;
        sc_d.result = {ir::Kind::Value, tuple_d};
        sc_d.binding = {m_d, {}, sc_d.result, {{ir::Kind::F64, f64_t}},
                        static_cast<Index>(Service::MathSinCos)};

        ir::ManagedSite sc_f{};
        sc_f.op = ir::ManagedOp::Call;
        sc_f.source = 0;
        sc_f.destination = 0;
        sc_f.count = 1;
        sc_f.result = {ir::Kind::Value, tuple_f};
        sc_f.binding = {m_f, {}, sc_f.result, {{ir::Kind::F32, f32_t}},
                        static_cast<Index>(Service::MathSinCos)};

        const std::uint64_t d_cases[] = {
            0x0000000000000000ull,  // +0.0
            0x8000000000000000ull,  // -0.0
            0x3ff0000000000000ull,  // +1.0
            0xbff8000000000000ull,  // -1.5
            0x7ff0000000000000ull,  // +Inf
            0xfff0000000000000ull,  // -Inf
            0x7ff8000000000000ull,  // +qNaN
            0xfff8000000000000ull,  // -qNaN
            0x7ff8000000001234ull,  // payload qNaN
            0x7ff0000000000001ull,  // +sNaN -> quietens
            0xfff0000000000001ull,  // -sNaN -> quietens
            0x0000000000000001ull,  // min subnormal
        };
        for (const auto bits : d_cases) {
            const double x = floating::unpack<double>(bits);
            const bool nan = (bits & 0x7fffffffffffffffull) > 0x7ff0000000000000ull;
            const std::uint64_t exp_s = nan ? (bits | 0x0008000000000000ull) : floating::pack(std::sin(x));
            const std::uint64_t exp_c = nan ? (bits | 0x0008000000000000ull) : floating::pack(std::cos(x));
            errno = EDOM;
            {
#if defined(_M_X64) || defined(__x86_64__)
                HostileMxcsrGuard hostile;
#endif
                values.clear(0);
                values.set_bits(0, bits);
                execute_service(sc_d, values, heap, layouts);
            }
            check(errno == EDOM, "Math::SinCos corrupted errno");
            const auto out = values.local(0, lay_d);
            check(out.slice(0, 8).load_bits() == exp_s && out.slice(8, 8).load_bits() == exp_c,
                  "Math::SinCos double bit mismatch under hostile MXCSR");
        }

        const std::uint32_t f_cases[] = {
            0x00000000u, 0x80000000u, 0x3f800000u, 0xbfc00000u,
            0x7f800000u, 0xff800000u, 0x7fc00000u, 0xffc00000u,
            0x7fc12345u, 0x7f800001u, 0xff800001u, 0x00000001u,
        };
        for (const auto bits : f_cases) {
            const float x = floating::unpack<float>(bits);
            const bool nan = (bits & 0x7fffffffu) > 0x7f800000u;
            const std::uint32_t exp_s = nan ? (bits | 0x00400000u)
                : static_cast<std::uint32_t>(floating::pack(std::sinf(x)));
            const std::uint32_t exp_c = nan ? (bits | 0x00400000u)
                : static_cast<std::uint32_t>(floating::pack(std::cosf(x)));
            errno = ERANGE;
            {
#if defined(_M_X64) || defined(__x86_64__)
                HostileMxcsrGuard hostile;
#endif
                values.clear(0);
                values.set_bits(0, bits);
                execute_service(sc_f, values, heap, layouts);
            }
            check(errno == ERANGE, "MathF::SinCos corrupted errno");
            const auto out = values.local(0, lay_f);
            check(out.slice(0, 4).load_bits() == exp_s && out.slice(4, 4).load_bits() == exp_c,
                  "MathF::SinCos float bit mismatch under hostile MXCSR");
        }
    }

    // 2. All 22 Double/Single::ConvertToIntegerNative<primitive_int> instantiations plan, compile,
    //    pass obligations, and reject tampering cleanly.
    {
        const auto dbl_owner = table.bind_type_in(table.module_type(core),
                                                  scope.find_type(core, "System", "Double").token);
        const auto flt_owner = table.bind_type_in(table.module_type(core),
                                                  scope.find_type(core, "System", "Single").token);
        const std::uint8_t all_11[] = {
            0x03u, 0x04u, 0x05u, 0x06u, 0x07u, 0x08u, 0x09u, 0x0au, 0x0bu, 0x18u, 0x19u
        };
        vm::StaticState statics;
        for (const std::uint8_t e : all_11) {
            const auto tid = table.primitive(e);
            for (const bool single : {false, true}) {
                const auto mid = table.instantiate_method(
                    single ? flt_owner : dbl_owner,
                    single ? 0x06001ddbu : 0x06001253u, {tid});
                const auto plan = prepare::plan_managed(table, mid);
                check_obligations(table, plan);
                (void)runtime::compile_calls(wrap_for_compile(plan), statics);

                // Anti-tamper on the first instantiation (int32).
                if (e == 0x08u && !single) {
                    // Find FloatToIntegerNative site.
                    std::size_t s_idx = plan.methods[0].checked.sites.size();
                    for (std::size_t j = 0; j < plan.methods[0].checked.sites.size(); ++j) {
                        if (plan.methods[0].checked.sites[j].binding.service ==
                            static_cast<Index>(Service::FloatToIntegerNative)) {
                            s_idx = j;
                            break;
                        }
                    }
                    check(s_idx < plan.methods[0].checked.sites.size(),
                          "expected FloatToIntegerNative site in Double::ConvertToIntegerNative<int>");
                    check(plan.methods[0].checked.sites[s_idx].il_offset ==
                              float_to_int_native_self_call_offset,
                          "expected IL_0012 offset");
                    // Tamper 1: plan.instances == nullptr.
                    {
                        auto p = wrap_for_compile(plan);
                        p.instances = nullptr;
                        rejects([&] { (void)runtime::compile_calls(p, statics); },
                                Error::Unsupported, "FloatToInt without plan.instances");
                    }
                    // Tamper 2: shifted il_offset.
                    {
                        auto p = wrap_for_compile(plan);
                        p.methods[0].checked.sites[s_idx].il_offset = 0x13u;
                        for (auto& ins : p.methods[0].checked.instructions) {
                            if (ins.op == ir::Op::Managed && ins.y == s_idx) ins.il_offset = 0x13u;
                        }
                        rejects([&] { (void)runtime::compile_calls(p, statics); },
                                Error::Unsupported, "FloatToInt shifted il_offset");
                    }
                    // Tamper 3: mismatched symbol (pointing to Single<int>).
                    {
                        auto p = wrap_for_compile(plan);
                        p.methods[0].checked.sites[s_idx].binding.symbol =
                            table.instantiate_method(flt_owner, 0x06001ddbu, {tid});
                        rejects([&] { (void)runtime::compile_calls(p, statics); },
                                Error::Unsupported, "FloatToInt mismatched symbol");
                    }
                    // Tamper 4: bogus Ref root on scalar slot (bypasses slot_code kind check, caught by valid_float_to_int_native_site).
                    {
                        auto p = wrap_for_compile(plan);
                        p.methods[0].checked.sites[s_idx].roots.push_back(
                            {p.methods[0].checked.sites[s_idx].source, {ir::Kind::Ref, table.core_type("Object")}});
                        rejects([&] { (void)runtime::compile_calls(p, statics); },
                                Error::Unsupported, "FloatToInt bogus scalar root");
                    }
                    // Tamper 5: Kind mismatch.
                    {
                        auto p = wrap_for_compile(plan);
                        p.methods[0].checked.sites[s_idx].result.kind = ir::Kind::I64;
                        p.methods[0].checked.sites[s_idx].binding.value.kind = ir::Kind::I64;
                        rejects([&] { (void)runtime::compile_calls(p, statics); },
                                Error::Unsupported, "FloatToInt Kind mismatch");
                    }
                    // Tamper 6: bare execute_service with caller == 0 rejects.
                    {
                        vm::ManagedHeap heap(table, layouts);
                        vm::CallStack stack(2, 4);
                        stack.enter({core, 0, 4, 0}, nullptr, 0);
                        vm::ManagedValues values(stack, heap.heap());
                        values.push();
                        const auto& good_site = plan.methods[0].checked.sites[s_idx];
                        values.set_bits(good_site.source, floating::pack(42.5));
                        rejects([&] { execute_service(good_site, values, heap, layouts, nullptr, 0); },
                                Error::InternalError, "FloatToInt caller == 0 must reject");
                        // With real caller, executes cleanly!
                        execute_service(good_site, values, heap, layouts, nullptr, mid);
                        check(values.load_bits(good_site.destination) == 42u, "FloatToInt direct execute");
                    }
                }
            }
        }

        // Unsupported primitives (bool 0x02, float 0x0c, double 0x0d) MUST fail binding validation.
        for (const std::uint8_t bad_e : {std::uint8_t{0x02u}, std::uint8_t{0x0cu}, std::uint8_t{0x0du}}) {
            const auto bad_t = table.primitive(bad_e);
            const auto bad_m = table.instantiate_method(dbl_owner, 0x06001253u, {bad_t});
            ir::ManagedBinding bad_b{};
            bad_b.symbol = bad_m;
            bad_b.parameters = {{ir::Kind::F64, table.primitive(0x0du)}};
            bad_b.value = {bad_e == 0x02u ? ir::Kind::I32 : (bad_e == 0x0cu ? ir::Kind::F32 : ir::Kind::F64),
                           bad_t};
            bad_b.service = static_cast<Index>(Service::FloatToIntegerNative);
            rejects([&] { validate_float_to_int_native_binding(table, layouts, bad_m, bad_b); });
        }
    }

    // 3. All 12 BitConverter::GetBytes overloads (calling TryWriteBytes) + TryWriteBytes tamper matrix!
    {
        const Index get_bytes_tokens[] = {
            0x06000d14u, 0x06000d16u, 0x06000d18u, 0x06000d1au, 0x06000d1cu, 0x06000d1eu,
            0x06000d20u, 0x06000d22u, 0x06000d24u, 0x06000d26u, 0x06000d28u, 0x06000d2au
        };
        vm::StaticState statics;
        for (const Index tok : get_bytes_tokens) {
            const auto mid = table.entry({core, tok});
            const auto plan = prepare::plan_managed(table, mid);
            check_obligations(table, plan);
            (void)runtime::compile_calls(wrap_for_compile(plan), statics);

            // Run comprehensive tamper matrix on GetBytes(int) and GetBytes(Half) (Kind::Value!).
            if (tok == 0x06000d18u || tok == 0x06000d26u) {
                std::size_t m_idx = plan.methods.size();
                std::size_t s_idx = 0;
                for (std::size_t i = 0; i < plan.methods.size() && m_idx == plan.methods.size(); ++i) {
                    for (std::size_t j = 0; j < plan.methods[i].checked.sites.size(); ++j) {
                        if (plan.methods[i].checked.sites[j].binding.service ==
                            static_cast<Index>(Service::WriteUnaligned)) {
                            m_idx = i;
                            s_idx = j;
                            break;
                        }
                    }
                }
                check(m_idx < plan.methods.size(), "expected WriteUnaligned site inside TryWriteBytes");
                // Tamper A: plan.instances == nullptr.
                {
                    auto p = wrap_for_compile(plan);
                    p.instances = nullptr;
                    rejects([&] { (void)runtime::compile_calls(p, statics); },
                            Error::Unsupported, "WriteUnaligned without plan.instances");
                }
                // Tamper B: readonly_byref on byte& root.
                {
                    auto p = wrap_for_compile(plan);
                    auto& s = p.methods[m_idx].checked.sites[s_idx];
                    for (auto& r : s.roots) {
                        if (r.slot == s.source) r.value.readonly_byref = true;
                    }
                    rejects([&] { (void)runtime::compile_calls(p, statics); },
                            Error::Unsupported, "WriteUnaligned readonly_byref root");
                }
                // Tamper C: dropped root for byte& (or Value root for Half).
                {
                    auto p = wrap_for_compile(plan);
                    auto& s = p.methods[m_idx].checked.sites[s_idx];
                    const Index drop_slot = tok == 0x06000d26u ? (s.source + 1u) : s.source;
                    std::vector<ir::Root> kept;
                    for (const auto& r : s.roots) {
                        if (r.slot != drop_slot) kept.push_back(r);
                    }
                    s.roots = std::move(kept);
                    rejects([&] { (void)runtime::compile_calls(p, statics); },
                            Error::Unsupported, "WriteUnaligned dropped root");
                }
                // Tamper D: shift Span<byte>::get_Length site off IL_0002 (keeps slot_code coherent,
                // proves valid_bitconverter_write_site rejects tampered bounds check!).
                {
                    auto p = wrap_for_compile(plan);
                    for (std::size_t idx = 0; idx < p.methods[m_idx].checked.sites.size(); ++idx) {
                        auto& s = p.methods[m_idx].checked.sites[idx];
                        if (s.il_offset == 0x02u) {
                            s.il_offset = 0x01u;
                            for (auto& ins : p.methods[m_idx].checked.instructions) {
                                if (ins.op == ir::Op::Managed && ins.y == idx && ins.il_offset == 0x02u) {
                                    ins.il_offset = 0x01u;
                                }
                            }
                            break;
                        }
                    }
                    rejects([&] { (void)runtime::compile_calls(p, statics); },
                            Error::Unsupported, "WriteUnaligned tampered get_Length site");
                }
                // Tamper E: shift MemoryMarshal::GetReference site off get_ref_offset.
                {
                    auto p = wrap_for_compile(plan);
                    const Index gr_off = tok == 0x06000d26u ? 0x12u : 0x0du;
                    for (std::size_t idx = 0; idx < p.methods[m_idx].checked.sites.size(); ++idx) {
                        auto& s = p.methods[m_idx].checked.sites[idx];
                        if (s.il_offset == gr_off) {
                            s.il_offset = gr_off + 1u;
                            for (auto& ins : p.methods[m_idx].checked.instructions) {
                                if (ins.op == ir::Op::Managed && ins.y == idx && ins.il_offset == gr_off) {
                                    ins.il_offset = gr_off + 1u;
                                }
                            }
                            break;
                        }
                    }
                    rejects([&] { (void)runtime::compile_calls(p, statics); },
                            Error::Unsupported, "WriteUnaligned tampered GetReference site");
                }
                // Tamper F: shift WriteUnaligned il_offset.
                {
                    auto p = wrap_for_compile(plan);
                    const auto orig_il = p.methods[m_idx].checked.sites[s_idx].il_offset;
                    p.methods[m_idx].checked.sites[s_idx].il_offset = orig_il + 1u;
                    for (auto& ins : p.methods[m_idx].checked.instructions) {
                        if (ins.op == ir::Op::Managed && ins.y == s_idx && ins.il_offset == orig_il) {
                            ins.il_offset = orig_il + 1u;
                        }
                    }
                    rejects([&] { (void)runtime::compile_calls(p, statics); },
                            Error::Unsupported, "WriteUnaligned shifted il_offset");
                }
            }
        }
    }

    // 4. Full-body anti-tamper regression matrix (DEFECT-W14-T1-1 & DEFECT-W14-T1-2):
    //    Verify all 13 direct TryWriteBytes overloads pass valid_bitconverter_write_body,
    //    validate_obligations(..., validate_restricted_site), aot::describe_mixed, and
    //    compile_calls, and reproduce + reject ALL 9 #1238 exploits + unconditional body controls.
    {
        const Index all_tw_tokens[] = {
            0x06000d13u, 0x06000d15u, 0x06000d17u, 0x06000d19u, 0x06000d1bu, 0x06000d1du,
            0x06000d1fu, 0x06000d21u, 0x06000d23u, 0x06000d25u, 0x06000d27u, 0x06000d29u,
            0x06000d2bu
        };
        vm::StaticState statics;

        const auto check_all_gates_pass = [&](const prepare::CallPlan& plan) {
            Index work = 1u << 24;
            prepare::validate_obligations(table, plan, work, bcl::net10::validate_restricted_site);
            (void)aot::describe_mixed(plan, table, aot::win_x64);
            (void)runtime::compile_calls(wrap_for_compile(plan), statics);
        };
        const auto rejects_body = [&](auto action, const char* label) {
            try {
                action();
            } catch (const Failure& failure) {
                check(failure.code == Error::Unsupported, label);
                check(failure.reason != nullptr &&
                          std::string_view(failure.reason).find("BitConverter write helper body") !=
                              std::string_view::npos,
                      label);
                return;
            }
            throw std::runtime_error(label);
        };
        const auto check_all_gates_reject = [&](const prepare::CallPlan& tampered,
                                                const char* label) {
            for (const auto& m : tampered.methods) {
                if (is_bitconverter_write_caller(scope, m.definition)) {
                    check(!valid_bitconverter_write_body(table, m.id, m.definition, m.checked),
                          label);
                }
            }
            rejects_body([&] {
                Index work = 1u << 24;
                prepare::validate_obligations(table, tampered, work,
                                              bcl::net10::validate_restricted_site);
            }, label);
            rejects_body([&] {
                Index work = 1u << 24;
                prepare::validate_obligations(table, tampered, work);
            }, label);
            rejects_body([&] {
                (void)aot::describe_mixed(tampered, table, aot::win_x64);
            }, label);
            rejects_body([&] {
                (void)runtime::compile_calls(wrap_for_compile(tampered), statics);
            }, label);
        };

        // Positive baseline: all 13 direct TryWriteBytes overloads + site pointer identity.
        for (const Index tok : all_tw_tokens) {
            const auto mid = table.entry({core, tok});
            const auto plan = prepare::plan_managed(table, mid);
            check(!plan.methods.empty() && plan.methods[0].id == mid, "direct TryWriteBytes entry");
            check(valid_bitconverter_write_body(table, mid, plan.methods[0].definition,
                                                plan.methods[0].checked),
                  "valid_bitconverter_write_body must accept authentic TryWriteBytes");
            check_all_gates_pass(plan);

            // Site identity control: an identical out-of-vector copy must fail pointer identity.
            std::size_t w_idx = plan.methods[0].checked.sites.size();
            for (std::size_t j = 0; j < plan.methods[0].checked.sites.size(); ++j) {
                if (plan.methods[0].checked.sites[j].binding.service ==
                    static_cast<Index>(Service::WriteUnaligned)) {
                    w_idx = j;
                    break;
                }
            }
            check(w_idx < plan.methods[0].checked.sites.size(), "expected WriteUnaligned site");
            const auto& real_site = plan.methods[0].checked.sites[w_idx];
            const auto copied_site = real_site;
            check(valid_bitconverter_write_site(table, mid, plan.methods[0].definition, real_site,
                                                &plan.methods[0].checked),
                  "real site inside checked->sites must pass");
            check(!valid_bitconverter_write_site(table, mid, plan.methods[0].definition,
                                                 copied_site, &plan.methods[0].checked),
                  "out-of-vector copied site must fail site identity");
        }

        const auto plan_bool = prepare::plan_managed(table, table.entry({core, 0x06000d13u}));
        const auto plan_int = prepare::plan_managed(table, table.entry({core, 0x06000d19u}));
        const auto plan_i128 = prepare::plan_managed(table, table.entry({core, 0x06000d1du}));
        const auto plan_half = prepare::plan_managed(table, table.entry({core, 0x06000d27u}));

        // T1 & T7: Bge -> Br at IL_0008 in TryWriteBytes(int) (bypasses length check).
        {
            auto p = plan_int;
            check(p.methods[0].checked.instructions[3].op == ir::Op::Bge, "expected Bge at ins[3]");
            p.methods[0].checked.instructions[3] = {ir::Op::Br, 0u, 0u, 6u, 0x08u};
            check_all_gates_reject(p, "T1/T7 Bge->Br bypass");
        }
        // T7 also on GetBytes(int) plan containing TryWriteBytes(int).
        {
            auto p = prepare::plan_managed(table, table.entry({core, 0x06000d18u}));
            bool patched = false;
            for (auto& m : p.methods) {
                if (m.definition.token == 0x06000d19u) {
                    m.checked.instructions[3] = {ir::Op::Br, 0u, 0u, 6u, 0x08u};
                    patched = true;
                }
            }
            check(patched, "expected TryWriteBytes(int) inside GetBytes(int)");
            check_all_gates_reject(p, "T7 GetBytes(int) Bge->Br bypass");
        }

        // T2: ConstI32 16 -> 0 at IL_0007 in TryWriteBytes(Int128).
        {
            auto p = plan_i128;
            check(p.methods[0].checked.instructions[2].op == ir::Op::ConstI32 &&
                  p.methods[0].checked.instructions[2].y == 16u,
                  "expected ConstI32 16 at ins[2]");
            p.methods[0].checked.instructions[2].y = 0u;
            check_all_gates_reject(p, "T2 Int128 ConstI32 16->0");
        }

        // EXPLOIT-C: SizeOf(Half) -> ConstI32(0) at IL_0007 in TryWriteBytes(Half).
        {
            auto p = plan_half;
            check(p.methods[0].checked.instructions[2].op == ir::Op::Managed &&
                  p.methods[0].checked.sites[2].op == ir::ManagedOp::SizeOf,
                  "expected SizeOf(Half) at ins[2]/site[2]");
            p.methods[0].checked.instructions[2] = {ir::Op::ConstI32, 3u, 0u, 0u, 0x07u};
            p.methods[0].checked.sites.erase(p.methods[0].checked.sites.begin() + 2);
            for (auto& ins : p.methods[0].checked.instructions) {
                if (ins.op == ir::Op::Managed && ins.y > 2u) --ins.y;
            }
            check_all_gates_reject(p, "EXPLOIT-C SizeOf(Half)->ConstI32(0)");
        }

        // EXPLOIT-A: StaticAddress injected into TryWriteBytes(bool) overwriting byte& destination.
        {
            auto p = plan_bool;
            auto& cm = p.methods[0].checked;
            const auto byte_t = table.primitive(0x05u);
            ir::ManagedSite forged_sa{};
            forged_sa.op = ir::ManagedOp::StaticAddress;
            forged_sa.il_offset = 0x16u;
            forged_sa.source = 0u;
            forged_sa.count = 0u;
            forged_sa.destination = 2u;
            forged_sa.result = {ir::Kind::ByRef, byte_t, false};
            forged_sa.binding.value = {ir::Kind::I32, byte_t, false};
            forged_sa.roots = cm.sites[5].roots;
            const Index new_site_idx = static_cast<Index>(cm.sites.size());
            cm.sites.push_back(forged_sa);
            cm.instructions.insert(cm.instructions.begin() + 12,
                                   {ir::Op::Managed, 0u, new_site_idx, 0u, 0x16u});
            cm.blocks[2].count += 1u;
            check_all_gates_reject(p, "EXPLOIT-A injected StaticAddress in TryWriteBytes(bool)");
        }

        // EXPLOIT-B2: LoadStatic + Service::ArrayData + Copy injected into TryWriteBytes(int).
        {
            auto p = plan_int;
            auto& cm = p.methods[0].checked;
            const auto byte_t = table.primitive(0x05u);
            const auto byte_arr_t = table.szarray(byte_t);
            const Index base_site = static_cast<Index>(cm.sites.size());
            ir::ManagedSite ls{};
            ls.op = ir::ManagedOp::LoadStatic;
            ls.il_offset = 0x12u;
            ls.destination = 2u;
            ls.result = {ir::Kind::Ref, byte_arr_t, false};
            ls.binding.value = ls.result;
            ls.roots = cm.sites[3].roots;

            ir::ManagedSite ad{};
            ad.op = ir::ManagedOp::Call;
            ad.il_offset = 0x12u;
            ad.source = 2u;
            ad.count = 1u;
            ad.destination = 2u;
            ad.result = {ir::Kind::ByRef, byte_t, false};
            ad.binding.service = static_cast<Index>(Service::ArrayData);
            ad.binding.value = ad.result;
            ad.binding.parameters = {{ir::Kind::Ref, byte_arr_t, false}};
            ad.roots = cm.sites[5].roots;

            ir::ManagedSite cp{};
            cp.op = ir::ManagedOp::Copy;
            cp.il_offset = 0x12u;
            cp.source = 2u;
            cp.count = 1u;
            cp.destination = 2u;
            cp.result = {ir::Kind::ByRef, byte_t, false};
            cp.roots = cm.sites[5].roots;

            cm.sites.push_back(ls);
            cm.sites.push_back(ad);
            cm.sites.push_back(cp);
            cm.instructions.insert(cm.instructions.begin() + 9,
                                   {{ir::Op::Managed, 0u, base_site, 0u, 0x12u},
                                    {ir::Op::Managed, 2u, base_site + 1u, 1u, 0x12u},
                                    {ir::Op::Managed, 2u, base_site + 2u, 1u, 0x12u}});
            cm.blocks[2].count += 3u;
            check_all_gates_reject(p, "EXPLOIT-B2 injected LoadStatic+ArrayData+Copy");
        }

        // T3: ConvU1 -> ConstI32(0x2A) in TryWriteBytes(bool) (corrupts bool byte normalization).
        {
            auto p = plan_bool;
            check(p.methods[0].checked.instructions[11].op == ir::Op::ConvU1,
                  "expected ConvU1 at ins[11]");
            p.methods[0].checked.instructions[11] = {ir::Op::ConstI32, 3u, 0x2au, 0u, 0x16u};
            check_all_gates_reject(p, "T3 bool ConvU1->ConstI32(0x2A)");
        }

        // T4: ConstI32 0 -> 1 on short-span false return in TryWriteBytes(int).
        {
            auto p = plan_int;
            check(p.methods[0].checked.instructions[4].op == ir::Op::ConstI32 &&
                  p.methods[0].checked.instructions[4].y == 0u,
                  "expected false ConstI32 0 at ins[4]");
            p.methods[0].checked.instructions[4].y = 1u;
            check_all_gates_reject(p, "T4 short-span ConstI32 0->1");
        }

        // T6-REAL: Deleted Span<byte>::get_Length site at IL_0002 (keeps all site indices coherent).
        {
            auto p = plan_int;
            auto& cm = p.methods[0].checked;
            check(cm.instructions[1].op == ir::Op::Managed && cm.instructions[1].y == 1u &&
                  cm.sites[1].il_offset == 0x02u,
                  "expected get_Length at ins[1]/site[1]");
            cm.instructions[1] = {ir::Op::ConstI32, 2u, 4u, 0u, 0x02u};
            cm.sites.erase(cm.sites.begin() + 1);
            for (auto& ins : cm.instructions) {
                if (ins.op == ir::Op::Managed && ins.y > 1u) --ins.y;
            }
            check_all_gates_reject(p, "T6-REAL deleted get_Length");
        }

        // Unconditional body control: deleted WriteUnaligned site (no service site left at all).
        {
            auto p = plan_int;
            auto& cm = p.methods[0].checked;
            check(cm.instructions[9].op == ir::Op::Managed && cm.instructions[9].y == 5u &&
                  cm.sites[5].binding.service == static_cast<Index>(Service::WriteUnaligned),
                  "expected WriteUnaligned at ins[9]/site[5]");
            cm.instructions[9] = {ir::Op::Nop, 0u, 0u, 0u, 0x13u};
            cm.sites.erase(cm.sites.begin() + 5);
            for (auto& ins : cm.instructions) {
                if (ins.op == ir::Op::Managed && ins.y > 5u) --ins.y;
            }
            check_all_gates_reject(p, "deleted WriteUnaligned site must still reject body");
        }
    }
}

void run_core_suite(const types::BindingScope& scope) {
    const auto core = scope.core_library().value();
    verify_catalog_and_auth(scope, core);
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    verify_unaligned_hardening(table, layouts, core);
    verify_corelib_plans_and_tamper(table, layouts, core);
}

void run_user_suite(const types::BindingScope& scope) {
    const auto& user = scope.image(0);
    const auto resolve = [&](std::string_view name) -> Index {
        const auto& tables = user.tables();
        for (Index row = 1; row <= tables.rows(6); ++row) {
            const Index tok = 0x06000000u | row;
            if (user.method(tok).name == name) return tok;
        }
        throw std::runtime_error(std::string("missing user test method: ") + std::string(name));
    };

    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);

    const auto run_i32 = [&](std::string_view name, bool gc_stress, bool hostile_mxcsr) -> std::int32_t {
        const auto plan = prepare::plan_managed(table, table.entry({0, resolve(name)}));
        check_obligations(table, plan);
        vm::ManagedHeap heap(table, layouts);
        vm::StaticState statics;
        runtime::ManagedServices services{table, layouts, heap, gc_stress};
        const auto program = runtime::compile_calls(plan, statics);
        interp::Execution exec{5000000};
        runtime::CallStatus status{};
        std::int32_t out = 0;
        if (hostile_mxcsr) {
#if defined(_M_X64) || defined(__x86_64__)
            HostileMxcsrGuard hostile;
#endif
            out = runtime::invoke_calls(program, statics, nullptr, 0, exec, {}, &status, &services);
        } else {
            out = runtime::invoke_calls(program, statics, nullptr, 0, exec, {}, &status, &services);
        }
        check(!status.faulted, "unexpected fault in E2E");
        return out;
    };

    // 1. Positive E2E cases under default R8 plan_managed (normal + GC stress + hostile MXCSR).
    const char* positives[] = {
        "TestBitConverterTryWriteAll13",
        "TestBitConverterTryWriteShortAndEmpty",
        "TestBitConverterTryWriteUnalignedAndSpecialBits",
        "TestBitConverterGetBytesAll13",
        "TestMathSinCosDouble",
        "TestMathFSinCosFloat",
        "TestDoubleSingleSinCosInterface",
        "TestDoubleConvertToIntegerNativeAll11",
        "TestSingleConvertToIntegerNativeAll11",
    };
    for (const char* name : positives) {
        try {
            const auto r1 = run_i32(name, false, false);
            check(r1 == 1, name);
            const auto r2 = run_i32(name, true, true);
            check(r2 == 1, name);
        } catch (const Failure& f) {
            std::fprintf(stderr, "E2E %s failed: %s token=%08x IL=%08x\n",
                         name, f.reason, f.token, f.il_offset);
            throw;
        }
    }

    // 1b. Non-primitive Int128/UInt128 fallback stays on managed CreateSaturating path (does NOT
    //     bind Service::FloatToIntegerNative; clears Double/Single::ConvertToIntegerNative<Int128/UInt128>
    //     all the way to the known global ADR-0032 cold throw barrier 0x060039e8).
    {
        try {
            const auto plan = prepare::plan_managed(
                table, table.entry({0, resolve("TestConvertToIntegerNativeInt128Fallback")}));
            check_obligations(table, plan);
            for (const auto& m : plan.methods) {
                for (const auto& s : m.checked.sites) {
                    check(s.binding.service != static_cast<Index>(Service::FloatToIntegerNative),
                          "Int128/UInt128 fallback must not bind FloatToIntegerNative");
                }
            }
        } catch (const Failure& failure) {
            check(failure.code == Error::Unsupported && failure.token == 0x060039e8u,
                  "Int128/UInt128 fallback failed before global ADR-0032 throw barrier");
        }
    }

    // 2. Static AOT describe_mixed parity (win_x64 PASS, wasm32 rejected on win-x64 CoreLib).
    for (const char* entry_name : {"TestBitConverterGetBytesAll13", "TestMathSinCosDouble",
                                   "TestDoubleConvertToIntegerNativeAll11"}) {
        const auto plan = prepare::plan_managed(table, table.entry({0, resolve(entry_name)}));
        check_obligations(table, plan);
        const auto proof = aot::describe_mixed(plan, table, aot::win_x64);
        check(!proof.words.empty(), "Static AOT describe_mixed win_x64 must pass");
        rejects([&] { (void)aot::describe_mixed(plan, table, aot::wasm32); });

        // Live !plan.instances refusal on user plans.
        auto no_inst = plan;
        no_inst.instances = nullptr;
        vm::StaticState statics;
        rejects([&] { (void)runtime::compile_calls(no_inst, statics); });
    }

    // 3. Live MathSinCos tamper on TestMathSinCosDouble user plan.
    {
        const auto plan = prepare::plan_managed(table, table.entry({0, resolve("TestMathSinCosDouble")}));
        check_obligations(table, plan);
        std::size_t m_idx = plan.methods.size();
        std::size_t s_idx = 0;
        for (std::size_t i = 0; i < plan.methods.size() && m_idx == plan.methods.size(); ++i) {
            for (std::size_t j = 0; j < plan.methods[i].checked.sites.size(); ++j) {
                if (plan.methods[i].checked.sites[j].binding.service ==
                    static_cast<Index>(Service::MathSinCos)) {
                    m_idx = i;
                    s_idx = j;
                    break;
                }
            }
        }
        check(m_idx < plan.methods.size(), "expected live MathSinCos site");
        vm::StaticState statics;
        {
            auto p = plan;
            p.methods[m_idx].checked.sites[s_idx].binding.writes_last_argument = true;
            rejects([&] { (void)runtime::compile_calls(p, statics); });
        }
        {
            auto p = plan;
            const auto orig_il = p.methods[m_idx].checked.sites[s_idx].il_offset;
            p.methods[m_idx].checked.sites[s_idx].il_offset = orig_il + 1u;
            for (auto& ins : p.methods[m_idx].checked.instructions) {
                if (ins.op == ir::Op::Managed && ins.y == s_idx && ins.il_offset == orig_il) {
                    ins.il_offset = orig_il + 1u;
                }
            }
            rejects([&] { (void)runtime::compile_calls(p, statics); });
        }
        {
            auto p = plan;
            p.methods[m_idx].checked.sites[s_idx].roots.push_back(
                {p.methods[m_idx].checked.sites[s_idx].source, {ir::Kind::Ref, table.core_type("Object")}});
            rejects([&] { (void)runtime::compile_calls(p, statics); },
                    Error::Unsupported, "MathSinCos bogus scalar root");
        }
    }

    // 4. Negative controls: direct user Unsafe.WriteUnaligned MUST stay strictly rejected!
    for (const char* neg : {"NegUserWriteUnalignedInt", "NegUserWriteUnalignedHalf",
                            "NegUserWriteUnalignedPtr"}) {
        rejects([&] {
            const auto plan = prepare::plan_managed(table, table.entry({0, resolve(neg)}));
            check_obligations(table, plan);
        });
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 2 || argc == 4,
              "usage: wave14_bitconv_math_test System.Private.CoreLib.dll "
              "[System.Runtime.dll Wave14BitconvMathCases.dll]");
        const loader::FrameworkInput core(view(read_file(argv[1])), "win-x64", loader::FrameworkRole::CoreLib);
        if (argc == 2) {
            run_core_suite(types::BindingScope({&core.image()}, {&core}));
            std::puts("Wave 14 BitConverter write + Math SinCos/ConvertToIntegerNative CoreLib tests OK");
            return 0;
        }
        const loader::FrameworkInput runtime(view(read_file(argv[2])), "win-x64", loader::FrameworkRole::Runtime);
        const metadata::CliImage user(view(read_file(argv[3])));
        const types::BindingScope scope({&user, &core.image(), &runtime.image()}, {&core, &runtime});
        run_core_suite(scope);
        run_user_suite(scope);
        std::puts("Wave 14 BitConverter write + Math SinCos/ConvertToIntegerNative CoreLib + E2E tests OK");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "%s token=%08x IL=%08x\n", failure.reason, failure.token, failure.il_offset);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
