#include "bcl/net10/managed_services.h"
#include "bcl/net10/math_eval.h"
#include "bcl/net10/math_services.h"
#include "bcl/net10/read_view.h"
#include "bcl/net10/readonly_bytes.h"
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

void check_obligations(const types::InstantiationTable& table, const prepare::CallPlan& plan) {
    Index work = 1u << 24;
    prepare::validate_obligations(table, plan, work);
}

bool sig_hex(Bytes bytes, std::string_view hex) {
    constexpr char digits[] = "0123456789abcdef";
    if (hex.size() % 2 || bytes.size != hex.size() / 2) return false;
    for (std::size_t i = 0; i < bytes.size; ++i) {
        if (digits[bytes.data[i] >> 4] != hex[2 * i] ||
            digits[bytes.data[i] & 15] != hex[2 * i + 1]) {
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

void test_math_catalog(types::InstantiationTable& table) {
    const auto& scope = table.scope();
    const auto core = scope.core_library().value();
    const auto& image = scope.image(core);
    const auto math_type = scope.find_type(core, "System", "Math").token;
    const auto mathf_type = scope.find_type(core, "System", "MathF").token;

    struct Expected {
        std::string_view name;
        MathOp op;
        std::uint8_t arity;
    };
    const Expected all[] = {
        {"Acos", MathOp::Acos, 1}, {"Acosh", MathOp::Acosh, 1},
        {"Asin", MathOp::Asin, 1}, {"Asinh", MathOp::Asinh, 1},
        {"Atan", MathOp::Atan, 1}, {"Atanh", MathOp::Atanh, 1},
        {"Atan2", MathOp::Atan2, 2}, {"Cbrt", MathOp::Cbrt, 1},
        {"Ceiling", MathOp::Ceiling, 1}, {"Cos", MathOp::Cos, 1},
        {"Cosh", MathOp::Cosh, 1}, {"Exp", MathOp::Exp, 1},
        {"Floor", MathOp::Floor, 1}, {"FusedMultiplyAdd", MathOp::FusedMultiplyAdd, 3},
        {"Log", MathOp::Log, 1}, {"Log2", MathOp::Log2, 1},
        {"Log10", MathOp::Log10, 1}, {"Pow", MathOp::Pow, 2},
        {"Sin", MathOp::Sin, 1}, {"Sinh", MathOp::Sinh, 1},
        {"Sqrt", MathOp::Sqrt, 1}, {"Tan", MathOp::Tan, 1},
        {"Tanh", MathOp::Tanh, 1}, {"Truncate", MathOp::Truncate, 1},
        {"ReciprocalEstimate", MathOp::ReciprocalEstimate, 1},
        {"ReciprocalSqrtEstimate", MathOp::ReciprocalSqrtEstimate, 1},
    };

    for (const bool single : {false, true}) {
        const auto owner = single ? mathf_type : math_type;
        const auto sig_for = [single](std::uint8_t arity) -> std::string_view {
            if (arity == 1) return single ? "00010c0c" : "00010d0d";
            if (arity == 2) return single ? "00020c0c0c" : "00020d0d0d";
            return single ? "00030c0c0c0c" : "00030d0d0d0d";
        };
        for (const auto& item : all) {
            const auto token = find_method(image, owner, item.name, sig_for(item.arity));
            const types::Definition def{core, token};
            const auto desc = classify_math_intrinsic(scope, def);
            check(desc.op == item.op && desc.single == single && desc.arity == item.arity,
                  "math descriptor mismatch");
            const auto svc = classify_service(scope, def);
            if (!single && item.op == MathOp::Tanh) {
                check(svc == Service::MathTanh, "Math.Tanh must stay Service::MathTanh");
            } else if (!single && item.op == MathOp::Sqrt) {
                check(svc == Service::MathSqrt, "Math.Sqrt must stay Service::MathSqrt");
            } else {
                check(svc == Service::MathIntrinsic, "expected Service::MathIntrinsic");
                check(classify_service(scope, def, {Service::MathIntrinsic}) == Service::MathIntrinsic,
                      "explicit MathIntrinsic grant");
                rejects([&] { (void)classify_service(scope, def, {Service::MathTanh}); });
                rejects([&] { (void)classify_service(scope, def, {Service::MathIntrinsic, token}); });
            }
        }
        // Raw-pointer InternalCalls ModF and private SinCos must stay strictly rejected.
        const auto modf = find_method(image, owner, "ModF", single ? "00020c0c0f0c" : "00020d0d0f0d");
        check(classify_math_intrinsic(scope, {core, modf}).op == MathOp::None, "ModF must not match");
        rejects([&] { (void)classify_service(scope, {core, modf}); });

        const auto sincos_priv = find_method(image, owner, "SinCos",
                                             single ? "0003010c0f0c0f0c" : "0003010d0f0d0f0d");
        check(classify_math_intrinsic(scope, {core, sincos_priv}).op == MathOp::None,
              "private SinCos must not match");
        rejects([&] { (void)classify_service(scope, {core, sincos_priv}); });

        // Managed IL methods stay Service::Managed.
        const auto log2arg = find_method(image, owner, "Log", single ? "00020c0c0c" : "00020d0d0d");
        check(classify_math_intrinsic(scope, {core, log2arg}).op == MathOp::None, "Log(x,b) is managed");
        check(classify_service(scope, {core, log2arg}) == Service::Managed, "Log(x,b) stays managed");

        const auto round1 = find_method(image, owner, "Round", sig_for(1));
        check(classify_math_intrinsic(scope, {core, round1}).op == MathOp::None, "Round is managed");
        check(classify_service(scope, {core, round1}) == Service::Managed, "Round stays managed");
    }

    const auto obj_ctor = find_method(image, scope.find_type(core, "System", "Object").token, ".ctor", {}, 0);
    check(classify_math_intrinsic(scope, {core, obj_ctor}).op == MathOp::None, "Object..ctor");
}

void test_math_eval_and_service(types::InstantiationTable& table, types::LayoutTable& layouts) {
    const auto pack_d = [](double v) { return floating::pack(v); };
    const auto pack_f = [](float v) { return floating::pack(v); };
    const auto eval_d = [](MathOp op, std::uint64_t a, std::uint64_t b = 0, std::uint64_t c = 0) {
        const std::uint64_t args[3]{a, b, c};
        const std::uint8_t arity = op == MathOp::FusedMultiplyAdd ? 3u
            : (op == MathOp::Pow || op == MathOp::Atan2) ? 2u : 1u;
        return execute_math_intrinsic({op, false, arity}, args);
    };
    const auto eval_f = [](MathOp op, std::uint32_t a, std::uint32_t b = 0, std::uint32_t c = 0) {
        const std::uint64_t args[3]{a, b, c};
        const std::uint8_t arity = op == MathOp::FusedMultiplyAdd ? 3u
            : (op == MathOp::Pow || op == MathOp::Atan2) ? 2u : 1u;
        return static_cast<std::uint32_t>(execute_math_intrinsic({op, true, arity}, args));
    };

    // Double IEEE-754 special cases & Pow identities.
    constexpr std::uint64_t d_one = 0x3ff0000000000000ull;
    constexpr std::uint64_t d_neg_zero = 0x8000000000000000ull;
    constexpr std::uint64_t d_pos_inf = 0x7ff0000000000000ull;
    constexpr std::uint64_t d_neg_inf = 0xfff0000000000000ull;
    constexpr std::uint64_t d_qnan = 0x7ff8000000000001ull;
    constexpr std::uint64_t d_snan = 0x7ff0000000000003ull;
    check(eval_d(MathOp::Pow, d_one, d_qnan) == d_one, "Pow(1, qNaN) == 1");
    check(eval_d(MathOp::Pow, d_qnan, 0) == d_one, "Pow(qNaN, +0) == 1");
    check(eval_d(MathOp::Pow, d_qnan, d_neg_zero) == d_one, "Pow(qNaN, -0) == 1");
    check(eval_d(MathOp::Pow, d_one, d_snan) == (d_snan | 0x0008000000000000ull), "Pow(1, sNaN) quiets");
    check(eval_d(MathOp::Pow, d_snan, 0) == (d_snan | 0x0008000000000000ull), "Pow(sNaN, 0) quiets");
    check(eval_d(MathOp::Pow, pack_d(-1.0), d_pos_inf) == d_one, "Pow(-1, +Inf) == 1");
    check(eval_d(MathOp::Pow, pack_d(-1.0), d_neg_inf) == d_one, "Pow(-1, -Inf) == 1");
    check(eval_d(MathOp::Floor, pack_d(-0.5)) == pack_d(-1.0), "Floor(-0.5)");
    check(eval_d(MathOp::Ceiling, pack_d(-0.5)) == d_neg_zero, "Ceiling(-0.5) == -0.0");
    check(eval_d(MathOp::Truncate, pack_d(-0.5)) == d_neg_zero, "Truncate(-0.5) == -0.0");
    check(eval_d(MathOp::Floor, d_snan) == (d_snan | 0x0008000000000000ull), "Floor(sNaN) quiets");
    check(eval_d(MathOp::Truncate, d_snan) == (d_snan | 0x0008000000000000ull), "Truncate(sNaN) quiets");
    check(eval_d(MathOp::ReciprocalEstimate, pack_d(4.0)) == pack_d(0.25), "ReciprocalEstimate(4.0)");
    check(eval_d(MathOp::ReciprocalSqrtEstimate, pack_d(4.0)) == pack_d(0.5), "ReciprocalSqrtEstimate(4.0)");
    // True fused multiply-add (no intermediate rounding): (1 + 2^-52)*(1 - 2^-52) - 1 == -2^-104.
    const double eps = std::ldexp(1.0, -52);
    check(eval_d(MathOp::FusedMultiplyAdd, pack_d(1.0 + eps), pack_d(1.0 - eps), pack_d(-1.0)) ==
          pack_d(-std::ldexp(1.0, -104)), "FMA exact cancellation");

    // Float IEEE-754 special cases & Debug/Release parity guards.
    constexpr std::uint32_t f_one = 0x3f800000u;
    constexpr std::uint32_t f_neg_zero = 0x80000000u;
    constexpr std::uint32_t f_qnan = 0x7fc00001u;
    constexpr std::uint32_t f_snan = 0x7f800003u;
    check(eval_f(MathOp::Log2, static_cast<std::uint32_t>(pack_f(-1.0f))) == 0x7fc00000u,
          "MathF.Log2(-1) exact +qNaN");
    check(eval_f(MathOp::Pow, f_one, f_qnan) == f_one, "PowF(1, qNaN) == 1");
    check(eval_f(MathOp::Pow, f_qnan, 0) == f_one, "PowF(qNaN, 0) == 1");
    check(eval_f(MathOp::Pow, f_one, f_snan) == (f_snan | 0x00400000u), "PowF(1, sNaN) quiets");
    check(eval_f(MathOp::Pow, f_snan, 0) == (f_snan | 0x00400000u), "PowF(sNaN, 0) quiets");
    check(eval_f(MathOp::Truncate, static_cast<std::uint32_t>(pack_f(-0.5f))) == f_neg_zero,
          "TruncateF(-0.5) == -0.0");

    // errno preservation across domain errors.
    errno = ERANGE;
    (void)eval_d(MathOp::Log, pack_d(-1.0));
    check(errno == ERANGE, "errno preserved across Log(-1)");
    errno = 0;
    (void)eval_f(MathOp::Acos, static_cast<std::uint32_t>(pack_f(2.0f)));
    check(errno == 0, "errno preserved across Acosf(2)");

    // Invalid descriptor/null args reject.
    const std::uint64_t zero_args[1]{0};
    rejects([&] { (void)execute_math_intrinsic({}, zero_args); }, Error::InternalError);
    rejects([&] { (void)execute_math_intrinsic({MathOp::Sin, false, 1}, nullptr); }, Error::InternalError);

    // Direct execute_service(Service::MathIntrinsic) positive + tamper checks.
    const auto& scope = table.scope();
    const auto core = scope.core_library().value();
    const auto& image = scope.image(core);
    const auto math_type = scope.find_type(core, "System", "Math").token;
    const auto mathf_type = scope.find_type(core, "System", "MathF").token;
    const auto t_f64 = table.primitive(0x0d);
    const auto t_f32 = table.primitive(0x0c);
    const auto sin_d = table.entry({core, find_method(image, math_type, "Sin", "00010d0d")});
    const auto fma_f = table.entry({core, find_method(image, mathf_type, "FusedMultiplyAdd", "00030c0c0c0c")});
    const auto obj_ctor = table.entry({core, find_method(image, scope.find_type(core, "System", "Object").token,
                                                         ".ctor", {}, 0)});

    vm::ManagedHeap heap(table, layouts);
    vm::CallStack stack(2, 8);
    stack.enter({core, sin_d, 6, 0}, nullptr, 0);
    vm::ManagedValues values(stack, heap.heap());
    values.push();
    values.set_bits(0, pack_d(0.5));
    ir::ManagedSite sin_site;
    sin_site.op = ir::ManagedOp::Call;
    sin_site.source = 0;
    sin_site.destination = 0;
    sin_site.count = 1;
    sin_site.result = {ir::Kind::F64, t_f64};
    sin_site.binding.symbol = sin_d;
    sin_site.binding.service = static_cast<Index>(Service::MathIntrinsic);
    sin_site.binding.value = sin_site.result;
    sin_site.binding.parameters = {sin_site.result};
    execute_service(sin_site, values, heap, layouts);
    check(values.load_bits(0) == eval_d(MathOp::Sin, pack_d(0.5)), "execute_service Math.Sin");

    values.set_bits(3, pack_f(2.0f));
    values.set_bits(4, pack_f(3.0f));
    values.set_bits(5, pack_f(4.0f));
    ir::ManagedSite fma_site;
    fma_site.op = ir::ManagedOp::Call;
    fma_site.source = 3;
    fma_site.destination = 3;
    fma_site.count = 3;
    fma_site.result = {ir::Kind::F32, t_f32};
    fma_site.binding.symbol = fma_f;
    fma_site.binding.service = static_cast<Index>(Service::MathIntrinsic);
    fma_site.binding.value = fma_site.result;
    fma_site.binding.parameters = {fma_site.result, fma_site.result, fma_site.result};
    execute_service(fma_site, values, heap, layouts);
    check(static_cast<std::uint32_t>(values.load_bits(3)) == static_cast<std::uint32_t>(pack_f(10.0f)),
          "execute_service MathF.FMA");

    // Tamper checks on execute_service(Service::MathIntrinsic):
    {
        auto bad = sin_site;
        bad.binding.symbol = 0;
        rejects([&] { execute_service(bad, values, heap, layouts); }, Error::InternalError);
    }
    {
        auto bad = sin_site;
        bad.binding.symbol = obj_ctor;
        rejects([&] { execute_service(bad, values, heap, layouts); }, Error::InternalError);
    }
    {
        auto bad = sin_site;
        bad.binding.parameters[0] = {ir::Kind::F32, t_f32};
        rejects([&] { execute_service(bad, values, heap, layouts); }, Error::InternalError);
    }
    {
        auto bad = fma_site;
        bad.count = 2;
        bad.binding.parameters.pop_back();
        rejects([&] { execute_service(bad, values, heap, layouts); }, Error::InternalError);
    }
    values.discard();
}

void test_unaligned_readable_matrix(types::InstantiationTable& table) {
    const auto& scope = table.scope();
    const auto core = scope.core_library().value();
    const auto& image = scope.image(core);
    const auto obj_ctor = table.entry({core, find_method(image, scope.find_type(core, "System", "Object").token,
                                                         ".ctor", {}, 0)});
    const auto bind = [&](std::string_view ns, std::string_view name) {
        return table.bind_type(obj_ctor, scope.find_type(core, ns, name).token);
    };

    using ir::Kind;
    using ir::ValueType;
    const ValueType allowed[] = {
        {Kind::I32, table.primitive(0x03)}, {Kind::I32, table.primitive(0x04)},
        {Kind::I32, table.primitive(0x05)}, {Kind::I32, table.primitive(0x06)},
        {Kind::I32, table.primitive(0x07)}, {Kind::I32, table.primitive(0x08)},
        {Kind::I32, table.primitive(0x09)}, {Kind::I64, table.primitive(0x0a)},
        {Kind::I64, table.primitive(0x0b)}, {Kind::F32, table.primitive(0x0c)},
        {Kind::F64, table.primitive(0x0d)}, {Kind::NativeInt, table.primitive(0x18)},
        {Kind::NativeInt, table.primitive(0x19)},
        {Kind::Value, bind("System", "Half")},
        {Kind::Value, bind("System", "Int128")},
        {Kind::Value, bind("System", "UInt128")},
    };
    for (const auto vt : allowed) {
        check(unaligned_readable_value(table, vt), "expected readable value type");
    }

    const auto open_span = table.bind_type_token(obj_ctor, scope.find_type(core, "System", "Span`1").token);
    const auto span_byte = table.construct_unary(open_span, table.primitive(0x05));
    const auto open_ros = table.bind_type_token(obj_ctor, scope.find_type(core, "System", "ReadOnlySpan`1").token);
    const auto ros_byte = table.construct_unary(open_ros, table.primitive(0x05));

    const ValueType denied[] = {
        {},
        {Kind::Void, table.primitive(0x01)},
        {Kind::I32, table.primitive(0x02)},  // bool excluded
        {Kind::Ref, table.primitive(0x0e)},  // string
        {Kind::Ref, table.primitive(0x1c)},  // object
        {Kind::Ref, table.szarray(table.primitive(0x05))},
        {Kind::ByRef, table.primitive(0x05)},
        {Kind::I32, table.primitive(0x08), true},  // readonly_byref flag invalid
        {Kind::I32, table.primitive(0x0d)},        // wrong Kind for double
        {Kind::Value, table.primitive(0x08)},      // wrong Kind for int
        {Kind::I64, bind("System", "Int128")},     // wrong Kind for Int128
        {Kind::Value, bind("System", "Decimal")},  // mixed field widths
        {Kind::Value, bind("System", "Guid")},     // mixed field widths
        {Kind::Value, open_span},
        {Kind::Value, span_byte},                  // generic + IsByRefLike + ByRef field
        {Kind::Value, ros_byte},
        {Kind::I32, bind("System", "StringComparison")},
        {Kind::Value, bind("System", "StringComparison")},  // Enum
        {Kind::Value, bind("System", "RuntimeTypeHandle")}, // ref field
        {Kind::Value, bind("System", "ArgIterator")},       // IsByRefLike + IntPtr
        {Kind::Value, bind("System.Runtime.InteropServices", "GCHandle")},  // IntPtr
        {Kind::TypedRef, table.primitive(0x16)},
    };
    for (const auto vt : denied) {
        check(!unaligned_readable_value(table, vt), "expected denied value type");
    }
}

void test_bitconverter_core_plan_and_tamper(types::InstantiationTable& table) {
    const auto& scope = table.scope();
    const auto core = scope.core_library().value();
    const auto& image = scope.image(core);
    const auto bc = scope.find_type(core, "System", "BitConverter").token;
    const auto t_byte = table.primitive(0x05);
    const auto t_byte_arr = table.szarray(t_byte);
    const auto describe_ret = [&](types::TypeId id) -> ir::ValueType {
        const auto elem = table.type(id).element;
        if (elem >= 0x02 && elem <= 0x09) return {ir::Kind::I32, id};
        if (elem == 0x0a || elem == 0x0b) return {ir::Kind::I64, id};
        if (elem == 0x0c) return {ir::Kind::F32, id};
        if (elem == 0x0d) return {ir::Kind::F64, id};
        if (elem == 0x18 || elem == 0x19) return {ir::Kind::NativeInt, id};
        return {ir::Kind::Value, id};
    };

    // 1. Verify all 13 BitConverter::To*(ReadOnlySpan<byte>) pass readonly_bytes::reader,
    //    readonly_bytes::source (on real GetReference<byte>), and unaligned_word_read (on real ReadUnaligned<T>).
    const char* names[] = {
        "ToBoolean", "ToChar", "ToInt16", "ToInt32", "ToInt64", "ToInt128",
        "ToUInt16", "ToUInt32", "ToUInt64", "ToUInt128", "ToHalf", "ToSingle", "ToDouble",
    };
    for (const char* name : names) {
        const auto ros_tok = find_method(image, bc, name, {}, 1);
        const auto ros_id = table.entry({core, ros_tok});
        check(readonly_bytes::reader(table, ros_id), "BitConverter.To*(ROS) must satisfy reader");
        const auto decoded = il::decode(image.body(ros_tok).il);
        bool saw_get_ref = false;
        bool saw_read_unaligned = false;
        for (const auto& ins : decoded) {
            if (ins.code != il::Code::Call || (ins.operand >> 24) != 0x2b) continue;
            const auto callee = table.bind_method(ros_id, ins.operand);
            const auto& cm = table.method(callee);
            if (cm.definition.token == 0x06007baf) {
                ir::ManagedBinding b;
                b.symbol = callee;
                b.parameters = {{ir::Kind::Value, table.method(ros_id).parameters[0]}};
                b.value = {ir::Kind::ByRef, t_byte};
                check(readonly_bytes::source(table, ros_id, b), "BitConverter.To*(ROS) GetReference source");
                saw_get_ref = true;
            } else if (classify_service(scope, cm.definition, {Service::ReadUnaligned}) == Service::ReadUnaligned) {
                ir::ManagedBinding b;
                b.symbol = callee;
                b.parameters = {{ir::Kind::ByRef, t_byte}};
                b.value = describe_ret(cm.result);
                check(unaligned_word_read(table, ros_id, b, ins.il_offset),
                      "BitConverter.To*(ROS) unaligned_word_read");
                saw_read_unaligned = true;
            }
        }
        check(saw_get_ref && saw_read_unaligned, "missing GetReference/ReadUnaligned in BitConverter.To*(ROS)");
    }

    // 2. Verify all 5 ldelema-based BitConverter::To*(byte[], int) pass unaligned_word_read and
    //    project_array_byte_reads -> valid_array_byte_slice on their real CoreLib IL offsets.
    const char* ldelema_names[] = {"ToInt16", "ToInt32", "ToInt64", "ToInt128", "ToUInt128"};
    for (const char* name : ldelema_names) {
        const auto tok = find_method(image, bc, name, {}, 2);
        const auto id = table.entry({core, tok});
        const auto decoded = il::decode(image.body(tok).il);
        Index ldelema_off = UINT32_MAX;
        Index read_off = UINT32_MAX;
        types::MethodId read_sym = 0;
        for (const auto& ins : decoded) {
            if (ins.code == il::Code::Ldelema) ldelema_off = ins.il_offset;
            if (ins.code == il::Code::Call && (ins.operand >> 24) == 0x2b) {
                const auto callee = table.bind_method(id, ins.operand);
                if (classify_service(scope, table.method(callee).definition,
                                     {Service::ReadUnaligned}) == Service::ReadUnaligned) {
                    read_off = ins.il_offset;
                    read_sym = callee;
                }
            }
        }
        check(ldelema_off != UINT32_MAX && read_off == ldelema_off + 5 && read_sym != 0,
              "expected adjacent ldelema + ReadUnaligned in BitConverter::To*(byte[], int)");

        ir::ManagedSite elem_site;
        elem_site.op = ir::ManagedOp::ElementAddress;
        elem_site.source = 2;
        elem_site.destination = 2;
        elem_site.count = 2;
        elem_site.il_offset = ldelema_off;
        elem_site.result = {ir::Kind::ByRef, t_byte};
        elem_site.binding.symbol = t_byte;
        elem_site.binding.owner = {ir::Kind::Ref, t_byte_arr};
        elem_site.binding.value = {ir::Kind::I32, t_byte};
        elem_site.roots = {{2, {ir::Kind::Ref, t_byte_arr}}};

        ir::ManagedSite read_site;
        read_site.op = ir::ManagedOp::Call;
        read_site.source = 2;
        read_site.destination = 2;
        read_site.count = 1;
        read_site.il_offset = read_off;
        read_site.result = describe_ret(table.method(read_sym).result);
        read_site.binding.symbol = read_sym;
        read_site.binding.service = static_cast<Index>(Service::ReadUnaligned);
        read_site.binding.parameters = {{ir::Kind::ByRef, t_byte}};
        read_site.binding.value = read_site.result;
        check(unaligned_word_read(table, id, read_site.binding, read_off),
              "BitConverter.To*(byte[], int) unaligned_word_read");
        check(valid_read_view(table, id, read_site), "BitConverter.To*(byte[], int) valid_read_view");

        ir::CheckedMethod checked;
        checked.sites = {elem_site, read_site};
        checked.instructions = {
            {ir::Op::Managed, 2, 0, 2, ldelema_off},
            {ir::Op::Managed, 2, 1, 1, read_off},
        };
        checked.blocks = {{0, 2}};
        Index work = 1u << 20;
        project_array_byte_reads(table, id, checked, work);
        check(checked.sites[0].binding.service == static_cast<Index>(Service::ArrayByteSlice),
              "project_array_byte_reads must tag ArrayByteSlice");
        check(valid_array_byte_slice(table, id, checked.sites[0]), "single-site valid_array_byte_slice");
        check(valid_array_byte_slice(table, id, checked.sites[0], &checked),
              "full checked valid_array_byte_slice");
        validate_restricted_site(table, id, checked.sites[0]);

        // Run full ArrayByteSlice tamper matrix on BitConverter::ToInt32(byte[], int).
        if (std::string_view(name) == "ToInt32") {
            // Tamper 1: readonly_element flag.
            {
                auto c = checked;
                c.sites[0].binding.readonly_element = true;
                c.sites[0].result.readonly_byref = true;
                check(!valid_array_byte_slice(table, id, c.sites[0], &c), "tamper readonly_element");
                rejects([&] { validate_restricted_site(table, id, c.sites[0]); });
            }
            // Tamper 2: dropped array root.
            {
                auto c = checked;
                c.sites[0].roots.clear();
                check(!valid_array_byte_slice(table, id, c.sites[0], &c), "tamper dropped root");
                rejects([&] { validate_restricted_site(table, id, c.sites[0]); });
            }
            // Tamper 3: extra root on index slot (source + 1).
            {
                auto c = checked;
                c.sites[0].roots.push_back({3, {ir::Kind::Ref, t_byte_arr}});
                check(!valid_array_byte_slice(table, id, c.sites[0], &c), "tamper index root");
                rejects([&] { validate_restricted_site(table, id, c.sites[0]); });
            }
            // Tamper 4: shifted il_offset (no longer Ldelema System.Byte).
            {
                auto c = checked;
                c.sites[0].il_offset += 1;
                check(!valid_array_byte_slice(table, id, c.sites[0]), "tamper il_offset");
                rejects([&] { validate_restricted_site(table, id, c.sites[0]); });
            }
            // Tamper 5: next site service cleared (detaches ReadUnaligned).
            {
                auto c = checked;
                c.sites[1].binding.service = 0;
                check(!valid_array_byte_slice(table, id, c.sites[0], &c), "tamper ReadUnaligned service");
            }
            // Tamper 6: split basic block between ElementAddress and ReadUnaligned.
            {
                auto c = checked;
                c.blocks = {{0, 1}, {1, 1}};
                check(!valid_array_byte_slice(table, id, c.sites[0], &c), "tamper split basic block");
            }
            // Tamper 7: duplicate ins.y referencing the same ArrayByteSlice site.
            {
                auto c = checked;
                c.instructions.push_back(c.instructions[0]);
                c.blocks = {{0, 3}};
                check(!valid_array_byte_slice(table, id, c.sites[0], &c), "tamper duplicate ins.y");
            }
            // Tamper 8: consumer reads different slot (source != destination).
            {
                auto c = checked;
                c.sites[1].source = 3;
                c.instructions[1].x = 3;
                check(!valid_array_byte_slice(table, id, c.sites[0], &c), "tamper consumer slot");
            }
        }
    }

    // 3. Unconstrained CoreLib BitConverter::To* plans clear BitConverter/GetReference/ReadUnaligned
    //    and stop only at the known global ADR-0032 cold throw barrier (0x060039e8 ArrayPoolEventSource).
    for (const char* name : names) {
        for (const Index arity : {1u, 2u}) {
            const auto tok = find_method(image, bc, name, {}, arity);
            const auto entry = table.entry({core, tok});
            try {
                const auto plan = prepare::plan_managed(table, entry);
                check_obligations(table, plan);
            } catch (const Failure& failure) {
                check(failure.code == Error::Unsupported && failure.token == 0x060039e8u,
                      "BitConverter::To* failed before reaching global ADR-0032 throw barrier");
            }
        }
    }
}

void run_core_suite(const types::BindingScope& scope) {
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    test_math_catalog(table);
    test_math_eval_and_service(table, layouts);
    test_unaligned_readable_matrix(table);
    test_bitconverter_core_plan_and_tamper(table);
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
    check(!status.faulted, "managed execution faulted");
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
        return user.resolve_i32("MathBitConverterCases", name, "i32()");
    };

    const struct {
        const char* name;
        std::int32_t expected;
    } positives[] = {
        {"TestMathDoubleCore", 621683171},
        {"TestMathDoubleEdges", 894578978},
        {"TestMathFloatCore", -958196718},
        {"TestMathFloatEdges", -870600661},
        {"TestBitConverterArrayUnaligned", -695609840},
        {"TestBitConverterArrayTail32", 1025692608},
        {"TestBitConverterArrayTail64", -859552700},
        {"TestBitConverterArrayTail128", 276824064},
        {"TestBitConverterArrayBoolFalse", 0},
    };

    for (const auto& c : positives) {
        try {
            const auto token = resolve(c.name);
            const auto normal = run_user_method(table, layouts, token, false);
            if (normal != c.expected) {
                std::fprintf(stderr, "MISMATCH %s (normal): want=%d got=%d\n",
                             c.name, c.expected, normal);
            }
            check(normal == c.expected, c.name);
            const auto stressed = run_user_method(table, layouts, token, true);
            check(stressed == c.expected, c.name);
        } catch (const Failure& failure) {
            std::fprintf(stderr, "FAILED CASE %s: %s token=%08x IL=%08x\n",
                         c.name, failure.reason, failure.token, failure.il_offset);
            throw;
        }
    }

    // Live compile_calls tamper checks on planned ArrayByteSlice (in BitConverter::ToInt32)
    // and planned MathIntrinsic (in TestMathDoubleCore).
    {
        const auto tail_plan = prepare::plan_managed(
            table, table.entry({0, resolve("TestBitConverterArrayTail32")}));
        check_obligations(table, tail_plan);
        vm::StaticState statics;
        std::size_t m_idx = tail_plan.methods.size();
        std::size_t s_idx = 0;
        for (std::size_t i = 0; i < tail_plan.methods.size(); ++i) {
            for (std::size_t j = 0; j < tail_plan.methods[i].checked.sites.size(); ++j) {
                if (tail_plan.methods[i].checked.sites[j].binding.service ==
                    static_cast<Index>(Service::ArrayByteSlice)) {
                    m_idx = i;
                    s_idx = j;
                    break;
                }
            }
            if (m_idx < tail_plan.methods.size()) break;
        }
        check(m_idx < tail_plan.methods.size(), "missing live ArrayByteSlice in Tail32 plan");
        {
            auto p = tail_plan;
            p.instances = nullptr;
            rejects([&] { (void)runtime::compile_calls(p, statics); });
        }
        {
            auto p = tail_plan;
            p.methods[m_idx].checked.sites[s_idx].binding.readonly_element = true;
            p.methods[m_idx].checked.sites[s_idx].result.readonly_byref = true;
            rejects([&] { (void)runtime::compile_calls(p, statics); });
        }
        {
            auto p = tail_plan;
            for (auto& s : p.methods[m_idx].checked.sites) {
                if (s.binding.service == static_cast<Index>(Service::ReadUnaligned)) {
                    s.binding.service = 0;
                    break;
                }
            }
            rejects([&] { (void)runtime::compile_calls(p, statics); });
        }
        const auto math_plan = prepare::plan_managed(
            table, table.entry({0, resolve("TestMathDoubleCore")}));
        check_obligations(table, math_plan);
        {
            auto p = math_plan;
            p.instances = nullptr;
            rejects([&] { (void)runtime::compile_calls(p, statics); });
        }
        {
            auto p = math_plan;
            bool tampered = false;
            for (auto& m : p.methods) {
                for (auto& s : m.checked.sites) {
                    if (s.binding.service == static_cast<Index>(Service::MathIntrinsic)) {
                        s.result.kind = ir::Kind::I64;
                        s.binding.value.kind = ir::Kind::I64;
                        tampered = true;
                        break;
                    }
                }
                if (tampered) break;
            }
            check(tampered, "missing live MathIntrinsic in TestMathDoubleCore plan");
            rejects([&] { (void)runtime::compile_calls(p, statics); });
        }
    }

    // All 13 BitConverter::To*(ReadOnlySpan<byte>) clear GetReference + ReadUnaligned to 0x060039e8.
    try {
        const auto plan = prepare::plan_managed(table, table.entry({0, resolve("TestBitConverterSpanRva")}));
        check_obligations(table, plan);
    } catch (const Failure& failure) {
        check(failure.code == Error::Unsupported && failure.token == 0x060039e8u,
              "TestBitConverterSpanRva failed before global ADR-0032 throw barrier");
    }

    // User structs (even uniform SequentialLayout) must be rejected by unaligned_readable_value.
    const auto entry_id = table.entry({0, resolve("TestBitConverterArrayBoolFalse")});
    for (const char* nested : {"UserUniformStruct", "UserPaddedStruct"}) {
        Index found = 0;
        const auto& tables = user.tables();
        for (Index row = 1; row <= tables.rows(2); ++row) {
            const Index tok = 0x02000000u | row;
            if (tables.string(tables.column(tok, 1)) == nested) {
                found = tok;
                break;
            }
        }
        check(found != 0, "missing user nested struct");
        const auto tid = table.bind_type(entry_id, found);
        check(!unaligned_readable_value(table, {ir::Kind::Value, tid}),
              "user struct must not pass unaligned_readable_value");
    }

    // Negative controls: direct user Unsafe.ReadUnaligned and fake user Math InternalCall must reject.
    for (const char* neg : {"NegUserReadUnaligned", "NegUserReadUnalignedSpan", "NegUserFakeMath"}) {
        const auto token = resolve(neg);
        rejects([&] {
            const auto plan = prepare::plan_managed(table, table.entry({0, token}));
            check_obligations(table, plan);
        });
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 2 || argc == 4,
              "usage: math_bitconverter_test System.Private.CoreLib.dll "
              "[System.Runtime.dll MathBitConverterCases.dll]");
        const loader::FrameworkInput core(view(read_file(argv[1])), "win-x64", loader::FrameworkRole::CoreLib);
        if (argc == 2) {
            run_core_suite(types::BindingScope({&core.image()}, {&core}));
            std::puts("Math and BitConverter CoreLib tests OK");
            return 0;
        }
        const loader::FrameworkInput runtime(view(read_file(argv[2])), "win-x64", loader::FrameworkRole::Runtime);
        const metadata::CliImage user(view(read_file(argv[3])));
        const types::BindingScope scope({&user, &core.image(), &runtime.image()}, {&core, &runtime});
        run_core_suite(scope);
        run_user_suite(scope);
        std::puts("Math and BitConverter CoreLib + user tests OK");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "%s token=%08x IL=%08x\n", failure.reason, failure.token, failure.il_offset);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
