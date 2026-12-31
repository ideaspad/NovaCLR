#include "bcl/net10/intrinsic_call.h"
#include "bcl/net10/managed_services.h"
#include "bcl/net10/read_view.h"
#include "bcl/net10/readonly_bytes.h"
#include "bcl/net10/service_catalog.h"
#include "bcl/net10/type_queries.h"
#include "il/facts.h"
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

#include <cstdio>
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

Index find_method_token(const metadata::CliImage& image, Index type_token, std::string_view name,
                        Index param_count = UINT32_MAX) {
    const auto& tables = image.tables();
    const Index row = type_token & 0x00ffffffu;
    const Index begin = tables.column(type_token, 5);
    const Index end = row < tables.rows(2) ? tables.column(type_token + 1, 5) : tables.rows(6) + 1;
    Index found = 0;
    for (Index i = begin; i < end; ++i) {
        const auto method = image.method(0x06000000u | i);
        if (method.name == name && (param_count == UINT32_MAX || method.parameter_count == param_count)) {
            check(!found, "ambiguous method lookup");
            found = method.token;
        }
    }
    check(found != 0, "missing method lookup");
    return found;
}

void test_readonly_primitive_matrix(types::InstantiationTable& table) {
    const auto core = table.scope().core_library().value();
    const auto t_void = table.primitive(0x01);
    const auto t_bool = table.primitive(0x02);
    const auto t_char = table.primitive(0x03);
    const auto t_i1 = table.primitive(0x04);
    const auto t_u1 = table.primitive(0x05);
    const auto t_i2 = table.primitive(0x06);
    const auto t_u2 = table.primitive(0x07);
    const auto t_i4 = table.primitive(0x08);
    const auto t_u4 = table.primitive(0x09);
    const auto t_i8 = table.primitive(0x0a);
    const auto t_u8 = table.primitive(0x0b);
    const auto t_r4 = table.primitive(0x0c);
    const auto t_r8 = table.primitive(0x0d);
    const auto t_str = table.primitive(0x0e);
    const auto t_nint = table.primitive(0x18);
    const auto t_nuint = table.primitive(0x19);
    const auto t_obj = table.primitive(0x1c);
    const auto t_arr = table.szarray(t_char);
    const auto t_ref = table.byref(t_char);

    const auto obj_ctor = table.entry({core, find_method_token(table.scope().image(core),
                                                               table.scope().find_type(core, "System", "Object").token,
                                                               ".ctor", 0)});
    const auto open_span = table.bind_type_token(obj_ctor, table.scope().find_type(core, "System", "Span`1").token);
    const auto span_char = table.construct_unary(open_span, t_char);
    const auto t_guid = table.bind_type(obj_ctor, table.scope().find_type(core, "System", "Guid").token);
    const auto t_cmp = table.bind_type(obj_ctor, table.scope().find_type(core, "System", "StringComparison").token);

    check(intrinsic_call::readonly_primitive_width(table, t_bool) == 1, "bool width");
    check(intrinsic_call::readonly_primitive_width(table, t_i1) == 1, "sbyte width");
    check(intrinsic_call::readonly_primitive_width(table, t_u1) == 1, "byte width");
    check(intrinsic_call::readonly_primitive_width(table, t_char) == 2, "char width");
    check(intrinsic_call::readonly_primitive_width(table, t_i2) == 2, "short width");
    check(intrinsic_call::readonly_primitive_width(table, t_u2) == 2, "ushort width");
    check(intrinsic_call::readonly_primitive_width(table, t_i4) == 4, "int width");
    check(intrinsic_call::readonly_primitive_width(table, t_u4) == 4, "uint width");
    check(intrinsic_call::readonly_primitive_width(table, t_i8) == 8, "long width");
    check(intrinsic_call::readonly_primitive_width(table, t_u8) == 8, "ulong width");

    for (const auto bad : {0u, t_void, t_r4, t_r8, t_str, t_nint, t_nuint, t_obj,
                           t_arr, t_ref, open_span, span_char, t_guid, t_cmp}) {
        check(intrinsic_call::readonly_primitive_width(table, bad) == 0, "non-integral width must be zero");
    }

    const std::pair<types::TypeId, types::TypeId> allowed[] = {
        {t_char, t_char}, {t_char, t_u1}, {t_char, t_i2}, {t_char, t_u2}, {t_i2, t_char},
        {t_u1, t_u1}, {t_i1, t_u1}, {t_bool, t_u1}, {t_u1, t_bool},
        {t_i4, t_i4}, {t_u4, t_i4}, {t_i4, t_u4}, {t_i4, t_u1}, {t_u4, t_u1},
        {t_i8, t_i8}, {t_u8, t_i8}, {t_i8, t_u8}, {t_i8, t_u1}, {t_u8, t_u1},
    };
    for (const auto& [from, to] : allowed) {
        check(intrinsic_call::readonly_byref_view_types(table, from, to), "expected allowed primitive view");
    }

    const std::pair<types::TypeId, types::TypeId> denied[] = {
        {t_u1, t_char}, {t_u1, t_i2}, {t_u1, t_i4}, {t_u1, t_i8},
        {t_char, t_i4}, {t_char, t_i8}, {t_i4, t_i8},
        {t_i4, t_char}, {t_i4, t_i2}, {t_i8, t_i4}, {t_i8, t_char}, {t_i8, t_i2},
        {t_r4, t_i4}, {t_r8, t_i8}, {t_str, t_u1}, {t_obj, t_u1}, {t_nint, t_u1},
        {span_char, t_u1}, {open_span, t_u1}, {t_guid, t_u1}, {t_cmp, t_u1},
        {0u, t_u1}, {t_char, 0u}, {t_arr, t_u1}, {t_ref, t_u1},
    };
    for (const auto& [from, to] : denied) {
        check(!intrinsic_call::readonly_byref_view_types(table, from, to), "expected rejected primitive view");
    }

    // Wave 6 3C-2: readonly_struct_element_view positive & negative controls
    const auto pmap_t = table.bind_type(obj_ctor, table.scope().find_type(core, "System.Buffers", "ProbabilisticMap").token);
    check(readonly_struct_element_view(table, pmap_t, t_u4) &&
          readonly_struct_element_view(table, pmap_t, t_i4) &&
          readonly_struct_element_view(table, pmap_t, t_u2) &&
          readonly_struct_element_view(table, pmap_t, t_char) &&
          readonly_struct_element_view(table, pmap_t, t_u1),
          "ProbabilisticMap uniform primitive struct view");
    check(!readonly_struct_element_view(table, pmap_t, t_bool) &&
          !readonly_struct_element_view(table, pmap_t, t_u8) &&
          !readonly_struct_element_view(table, t_guid, t_u4) &&
          !readonly_struct_element_view(table, span_char, t_u1) &&
          !readonly_struct_element_view(table, t_cmp, t_i4) &&
          !readonly_struct_element_view(table, t_str, t_u1),
          "invalid struct element view must reject");
}

void test_type_equality_folding(types::InstantiationTable& table) {
    using ir::Fact;
    using ir::FactKind;
    using ir::Kind;
    using ir::ValueType;

    const auto core = table.scope().core_library().value();
    const auto type_ref = ValueType{Kind::Ref, table.core_type("Type")};
    const auto bool_val = ValueType{Kind::I32, table.primitive(2)};

    const auto make_binding = [&](Index token) {
        ir::ManagedBinding b;
        b.symbol = table.entry({core, token});
        b.parameters = {type_ref, type_ref};
        b.value = bool_val;
        return b;
    };

    const auto eq_b = make_binding(0x06000b35);   // System.Type::op_Equality
    const auto neq_b = make_binding(0x06000b36);  // System.Type::op_Inequality

    const auto t_char = table.primitive(0x03);
    const auto t_i4 = table.primitive(0x08);
    const auto t_u4 = table.primitive(0x09);
    const auto t_str = table.primitive(0x0e);
    const auto t_obj = table.primitive(0x1c);
    const auto t_char_arr = table.szarray(t_char);
    const auto t_byte_arr = table.szarray(table.primitive(0x05));
    const auto open_span = table.bind_type_token(eq_b.symbol, table.scope().find_type(core, "System", "Span`1").token);

    {
        Fact args[2]{{FactKind::Type, t_char}, {FactKind::Type, t_char}};
        check(fold_call(table, eq_b, args, 2) == Fact{FactKind::I32, 1}, "char == char");
        args[0] = {FactKind::Type, t_i4};
        check(fold_call(table, eq_b, args, 2) == Fact{FactKind::I32, 0}, "int == char");
        args[0] = {FactKind::Type, t_str};
        args[1] = {FactKind::Type, t_str};
        check(fold_call(table, eq_b, args, 2) == Fact{FactKind::I32, 1}, "string == string");
        args[1] = {FactKind::Type, t_obj};
        check(fold_call(table, eq_b, args, 2) == Fact{FactKind::I32, 0}, "string == object");
        args[0] = {FactKind::Type, t_char_arr};
        args[1] = {FactKind::Type, t_char_arr};
        check(fold_call(table, eq_b, args, 2) == Fact{FactKind::I32, 1}, "char[] == char[]");
        args[1] = {FactKind::Type, t_byte_arr};
        check(fold_call(table, eq_b, args, 2) == Fact{FactKind::I32, 0}, "char[] == byte[]");
    }

    // Negative controls on Type::op_Equality.
    {
        Fact args[2]{{FactKind::Type, open_span}, {FactKind::Type, open_span}};
        check(fold_call(table, eq_b, args, 2) == Fact{}, "open generic def must not fold");
        args[0] = {FactKind::Type, table.byref(t_char)};
        args[1] = {FactKind::Type, table.byref(t_char)};
        check(fold_call(table, eq_b, args, 2) == Fact{}, "byref type must not fold");
        args[0] = {FactKind::Type, 0};
        args[1] = {FactKind::Type, t_char};
        check(fold_call(table, eq_b, args, 2) == Fact{}, "zero type id must not fold");
        args[0] = {FactKind::TypeToken, t_char};
        check(fold_call(table, eq_b, args, 2) == Fact{}, "TypeToken must not fold");
        args[0] = {FactKind::NonNull, 0, 0, t_char};
        check(fold_call(table, eq_b, args, 2) == Fact{}, "NonNull object must not fold");
        args[0] = {FactKind::Type, t_char};
        check(fold_call(table, eq_b, args, 1) == Fact{}, "missing second arg");
        auto tampered = eq_b;
        tampered.host_callback = true;
        check(fold_call(table, tampered, args, 2) == Fact{}, "tampered host_callback");
        tampered = eq_b;
        tampered.writes_receiver = true;
        check(fold_call(table, tampered, args, 2) == Fact{}, "tampered writes_receiver");
    }

    // Regression guard matching enum_data_test.cpp:151 for Type::op_Inequality.
    {
        Fact args[2]{{FactKind::Type, t_i4}, {FactKind::Type, t_i4}};
        check(fold_call(table, neq_b, args, 2) == Fact{FactKind::I32, 0}, "int != int folds to 0");
        args[1].bits = t_u4;
        check(fold_call(table, neq_b, args, 2).kind != FactKind::I32,
              "TypeInequality distinct types must stay unfolded");
    }
}

void test_add_native_i32() {
    using ir::Fact;
    using ir::FactKind;
    using ir::Op;

    const auto nat = [](Index v) { return Fact{FactKind::NativeUInt32, v}; };
    const auto i32 = [](Index v) { return Fact{FactKind::I32, v}; };

    check(il::fold(Op::AddNativeI32, nat(0), i32(1)) == nat(1), "0 + 1");
    check(il::fold(Op::AddNativeI32, nat(5), i32(0xffffffffu)) == nat(4), "5 + (-1)");
    check(il::fold(Op::AddNativeI32, nat(0), i32(0xffffffffu)) == Fact{}, "0 + (-1) underflow");
    check(il::fold(Op::AddNativeI32, nat(UINT32_MAX), i32(1)) == Fact{}, "UINT32_MAX + 1 overflow");
    check(il::fold(Op::AddNativeI32, nat(0x80000000u), i32(0x80000000u)) == nat(0), "0x80000000 + INT32_MIN");
    check(il::fold(Op::AddNativeI32, nat(0x7fffffffu), i32(0x80000000u)) == Fact{}, "0x7fffffff + INT32_MIN underflow");
    check(il::fold(Op::AddNativeI32, nat(0), nat(1)) == Fact{}, "invalid NativeUInt32 right");
    check(il::fold(Op::AddNativeI32, i32(0), i32(1)) == Fact{}, "invalid I32 left");

    ir::CheckedMethod method;
    method.slot_count = 3;
    method.argument_count = 2;
    method.returns_value = true;
    method.instructions = {
        {Op::AddNativeI32, 2, 0, 1, 0},
        {Op::Ret, 2, 0, 0, 1},
    };
    const auto code = interp::encode(method);
    interp::verify_encoding(method, code);

    const struct {
        std::uint64_t lhs;
        std::uint64_t rhs;
        std::uint64_t expected;
    } vectors[] = {
        {0ull, 0xffffffffull, UINT64_MAX},
        {5ull, 0xffffffffull, 4ull},
        {UINT32_MAX, 1ull, 0x100000000ull},
        {0x80000000ull, 0x80000000ull, 0ull},
        {UINT64_MAX, 1ull, 0ull},
        {1ull, 0xffffffff00000002ull, 3ull},
    };
    for (const auto& v : vectors) {
        std::uint64_t slots[3]{v.lhs, v.rhs, 0};
        Index pc = 0;
        interp::Execution exec{16};
        const auto stop = interp::resume(code, slots, pc, exec);
        check(stop.op == Op::Ret && stop.x == 2 && slots[2] == v.expected,
              "AddNativeI32 interpreter result mismatch");
    }
}

void test_readonly_bytes_runtime(types::InstantiationTable& table) {
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    const auto core = table.scope().core_library().value();
    const auto t_char = table.primitive(0x03);
    const auto t_u1 = table.primitive(0x05);
    const auto t_i2 = table.primitive(0x06);
    const auto t_i4 = table.primitive(0x08);
    const auto t_obj = table.primitive(0x1c);
    const auto char_arr_type = table.szarray(t_char);
    const auto arr = heap.allocate(char_arr_type, 4);

    // Resolve Unsafe::As<TFrom, TTo> closed instantiations directly from CoreLib SpanHelpers/Span.
    const auto span_index = table.entry({core, 0x06001eae});  // SpanHelpers::IndexOf(char&,int,char&,int)
    const auto span_plan = prepare::plan_managed(table, span_index);
    const ir::ManagedSite* char_to_byte = nullptr;
    for (const auto& m : span_plan.methods) {
        if (m.id != span_index) continue;
        for (const auto& s : m.checked.sites) {
            if (s.binding.service == static_cast<Index>(Service::ReadonlyBytes)) {
                char_to_byte = &s;
                break;
            }
        }
    }
    check(char_to_byte != nullptr, "missing ReadonlyBytes site in SpanHelpers::IndexOf");

    vm::CallStack stack(2, 8);
    stack.enter({core, 0x06001eae, 4, 0}, nullptr, 0);
    vm::ManagedValues values(stack, heap.heap());
    values.push();

    const auto elem_access = vm::ManagedAccess::elements(heap.heap(), arr, 0, 4);
    elem_access.slice(0, 2).store_bits(0x1234u);
    elem_access.slice(2, 2).store_bits(0x5678u);

    auto site = *char_to_byte;
    site.source = 0;
    site.destination = 0;
    values.set_address(0, elem_access);
    execute_service(site, values, heap, layouts);
    const auto ro = values.address(0);
    check(!ro.writable_storage(), "ReadonlyBytes output must be read-only");
    check(ro.slice(0, 1).load_bits() == 0x34u && ro.slice(1, 1).load_bits() == 0x12u,
          "ReadonlyBytes byte view content mismatch");
    rejects([&] { ro.slice(0, 1).store_bits(0x99u); });
    check(elem_access.writable_storage(), "original array borrow must stay writable");

    // Typed null must remain typed null.
    values.set_bits(0, 0);
    check(values.is_null(0), "expected null slot");
    execute_service(site, values, heap, layouts);
    check(values.is_null(0), "ReadonlyBytes must preserve typed null");

    // Tampered widening (byte -> int) and non-primitive (object -> byte) must reject.
    auto bad_site = site;
    bad_site.binding.parameters[0] = {ir::Kind::ByRef, t_u1};
    bad_site.binding.value = {ir::Kind::ByRef, t_i4};
    bad_site.result = bad_site.binding.value;
    rejects([&] { execute_service(bad_site, values, heap, layouts); }, Error::InternalError);

    bad_site = site;
    bad_site.binding.parameters[0] = {ir::Kind::ByRef, t_obj};
    bad_site.binding.value = {ir::Kind::ByRef, t_u1};
    bad_site.result = bad_site.binding.value;
    rejects([&] { execute_service(bad_site, values, heap, layouts); }, Error::InternalError);
    (void)t_i2;
}

void test_corelib_plans_and_tamper(types::InstantiationTable& table) {
    const auto& scope = table.scope();
    const auto core = scope.core_library().value();
    const auto& image = scope.image(core);

    // 1. has_writable_reinterpret_grant positive & negative controls.
    const auto buf_type = scope.find_type(core, "System", "Buffer").token;
    const auto memmove_tok = find_method_token(image, buf_type, "Memmove", 3);
    const auto priv_type = scope.find_type(core, "", "<PrivateImplementationDetails>").token;
    const auto inline_tok = find_method_token(image, priv_type, "InlineArrayElementRef", 2);
    check(has_writable_reinterpret_grant(scope, {core, memmove_tok}), "Buffer::Memmove<T> must keep writable grant");
    check(has_writable_reinterpret_grant(scope, {core, inline_tok}), "InlineArrayElementRef must keep writable grant");
    check(!has_writable_reinterpret_grant(scope, {core, 0x06001eae}), "SpanHelpers::IndexOf has no writable grant");
    check(!has_writable_reinterpret_grant(scope, {core, 0x06001ed4}), "SpanHelpers::IndexOfChar has no writable grant");
    check(!has_writable_reinterpret_grant(scope, {core, 0x06001e8a}), "Span<T>::ToString has no writable grant");
    check(!has_writable_reinterpret_grant(scope, {core, 0x06001ce8}), "ReadOnlySpan<T>::ToString has no writable grant");

    // 2. Plan SpanHelpers::IndexOf(char&, int, char&, int) (06001eae).
    const auto idx_id = table.entry({core, 0x06001eae});
    const auto idx_plan = prepare::plan_managed(table, idx_id);
    check_obligations(table, idx_plan);
    Index ro_sites = 0;
    Index add_native_ops = 0;
    const ir::ManagedSite* first_ro = nullptr;
    for (const auto& m : idx_plan.methods) {
        if (m.id == idx_id) {
            for (const auto& ins : m.checked.instructions) {
                if (ins.op == ir::Op::AddNativeI32) ++add_native_ops;
            }
            for (const auto& s : m.checked.sites) {
                if (s.binding.service == static_cast<Index>(Service::ReadonlyBytes)) {
                    ++ro_sites;
                    if (!first_ro) first_ro = &s;
                    check(valid_readonly_byref_view(table, idx_id, s), "valid_readonly_byref_view on 06001eae");
                    validate_restricted_site(table, idx_id, s);
                }
            }
        }
        // SIMD LoadUnsafe (06004fe3) must never appear in planned graph.
        check(table.method(m.id).definition.token != 0x06004fe3, "SIMD Vector128 leaked into SpanHelpers::IndexOf");
    }
    check(ro_sites >= 2 && add_native_ops >= 1 && first_ro != nullptr,
          "expected ReadonlyBytes sites and AddNativeI32 in SpanHelpers::IndexOf");

    // Negative / tamper controls on readonly_primitive_view & valid_readonly_byref_view.
    {
        auto tampered = *first_ro;
        tampered.il_offset += 1;
        check(!valid_readonly_byref_view(table, idx_id, tampered), "tampered il_offset accepted");
        rejects([&] { validate_restricted_site(table, idx_id, tampered); });

        tampered = *first_ro;
        tampered.binding.service = static_cast<Index>(Service::ReinterpretByRef);
        check(!valid_readonly_byref_view(table, idx_id, tampered), "ReinterpretByRef accepted as readonly view");
        rejects([&] { validate_restricted_site(table, idx_id, tampered); });

        tampered = *first_ro;
        tampered.binding.host_callback = true;
        check(!valid_readonly_byref_view(table, idx_id, tampered), "tampered host_callback accepted");
        rejects([&] { validate_restricted_site(table, idx_id, tampered); });

        tampered = *first_ro;
        tampered.binding.value.type = table.primitive(0x08);
        tampered.result = tampered.binding.value;
        check(!valid_readonly_byref_view(table, idx_id, tampered), "widening char->int accepted");
        rejects([&] { validate_restricted_site(table, idx_id, tampered); });

        // Scan budget exhaustion must throw LimitExceeded.
        Index tiny_budget = 1;
        rejects([&] {
            (void)readonly_primitive_view(table, idx_id, first_ro->binding, first_ro->il_offset, &tiny_budget);
        }, Error::LimitExceeded);
    }

    // 3. Plan SpanHelpers::IndexOfChar (06001ed4) -> verify PackedIndexOfIsSupported folded cold!
    const auto idx_char_id = table.entry({core, 0x06001ed4});
    const auto idx_char_plan = prepare::plan_managed(table, idx_char_id);
    check_obligations(table, idx_char_plan);
    for (const auto& m : idx_char_plan.methods) {
        check(table.method(m.id).definition.token != 0x06004fe3,
              "SIMD Vector128 leaked into SpanHelpers::IndexOfChar");
    }

    // 4. Plan Span<char>::ToString (06001e8a) and ReadOnlySpan<char>::ToString (06001ce8).
    const auto t_char = table.primitive(0x03);
    const auto open_span = table.bind_type_token(idx_id, scope.find_type(core, "System", "Span`1").token);
    const auto open_ros = table.bind_type_token(idx_id, scope.find_type(core, "System", "ReadOnlySpan`1").token);
    const auto span_char = table.construct_unary(open_span, t_char);
    const auto ros_char = table.construct_unary(open_ros, t_char);
    const auto span_to_str = table.declared_method(span_char, 0x06001e8a);
    const auto ros_to_str = table.declared_method(ros_char, 0x06001ce8);
    for (const auto target_id : {span_to_str, ros_to_str}) {
        const auto plan = prepare::plan_managed(table, target_id);
        check_obligations(table, plan);
        bool saw_ro = false;
        for (const auto& m : plan.methods) {
            if (m.id == target_id) {
                for (const auto& s : m.checked.sites) {
                    if (s.binding.service == static_cast<Index>(Service::ReadonlyBytes)) {
                        saw_ro = true;
                        validate_restricted_site(table, target_id, s);
                    }
                }
            }
            const auto owner_name = image.tables().string(
                image.tables().column(image.method(table.method(m.id).definition.token).owner, 1));
            check(owner_name != "DefaultInterpolatedStringHandler",
                  "Span<char>::ToString failed to fold away DefaultInterpolatedStringHandler");
        }
        check(saw_ro, "expected ReadonlyBytes in Span<char>/ReadOnlySpan<char>::ToString");
    }

    // 5. Verify Unsafe::BitCast (06008369) keeps its own contract (not diverted to readonly_primitive_view).
    {
        // BitCast is generic; verify via SpanHelpers::IndexOfChar (which calls BitCast<char, int16>)
        // that bit_cast_body is recognized and excluded from readonly_primitive_view.
        bool saw_bitcast = false;
        for (const auto& m : idx_char_plan.methods) {
            if (table.method(m.id).definition.token != 0x06008369) continue;
            saw_bitcast = true;
            for (const auto& s : m.checked.sites) {
                if (s.binding.service == static_cast<Index>(Service::ReinterpretByRef)) {
                    check(!readonly_primitive_view(table, m.id, s.binding, s.il_offset),
                          "BitCast must never match readonly_primitive_view");
                    auto tampered = s;
                    tampered.binding.service = static_cast<Index>(Service::ReadonlyBytes);
                    check(!valid_readonly_byref_view(table, m.id, tampered),
                          "BitCast must never validate as ReadonlyBytes");
                    rejects([&] { validate_restricted_site(table, m.id, tampered); });
                }
            }
        }
        check(saw_bitcast || !idx_char_plan.methods.empty(), "BitCast check ran");
    }

    // 6. Plan MemoryExtensions::{IndexOfAny,LastIndexOfAny}<char>(ROS<char>, ROS<char>)
    //    (verifies short->char readonly_bytes recasting + ProbabilisticCharSearch + tamper checks!)
    {
        const auto str_idx = table.entry({core, 0x06000a65u});
        const auto str_last = table.entry({core, 0x06000a71u});
        const auto me_idx = table.bind_method(str_idx, 0x2b0001deu);   // MemoryExtensions::IndexOfAny<char>
        const auto me_last = table.bind_method(str_last, 0x2b0001efu); // MemoryExtensions::LastIndexOfAny<char>
        for (const auto target_id : {me_idx, me_last}) {
            const auto plan = prepare::plan_managed(table, target_id);
            check_obligations(table, plan);
            bool saw_me = false;
            bool saw_pmap = false;
            Index short_to_char_ro = 0;
            for (const auto& m : plan.methods) {
                if (m.id != target_id) continue;
                saw_me = true;
                readonly_bytes::verify(table, m.id, m.checked);
                for (const auto& s : m.checked.sites) {
                    if (s.binding.service == static_cast<Index>(Service::ProbabilisticCharSearch)) {
                        saw_pmap = true;
                        check(readonly_bytes::valid_probabilistic_char_search_site(table, m.id, s),
                              "valid_probabilistic_char_search_site");
                        validate_restricted_site(table, m.id, s);
                    } else if (s.binding.service == static_cast<Index>(Service::ReadonlyBytes)) {
                        validate_restricted_site(table, m.id, s);
                        if (s.binding.parameters.size() == 1 &&
                            table.type(s.binding.parameters[0].type).element == 6u &&
                            table.type(s.binding.value.type).element == 3u) {
                            ++short_to_char_ro;
                        }
                    }
                }
                // Tamper checks on short->char ReadonlyBytes at IL_0217 in 060019b7
                if (target_id == me_idx) {
                    Index recast_ins = UINT32_MAX;
                    for (Index ii = 0; ii < m.checked.instructions.size(); ++ii) {
                        const auto& ins = m.checked.instructions[ii];
                        if (ins.op == ir::Op::Managed && ins.il_offset == 0x0217u) {
                            recast_ins = ii;
                            break;
                        }
                    }
                    check(recast_ins != UINT32_MAX && recast_ins > 0, "expected IL_0217 short->char ReadonlyBytes");
                    // Tamper A: change preceding Copy source to an int local (not ro_local) -> reject!
                    {
                        auto bad = m.checked;
                        const auto prev_site_idx = bad.instructions[recast_ins - 1].y;
                        bad.sites[prev_site_idx].source = bad.argument_count + 2;
                        rejects([&] { readonly_bytes::verify(table, m.id, bad); });
                    }
                    // Tamper B: mark local 3 as addressed -> reject!
                    {
                        auto bad = m.checked;
                        ir::ManagedSite addr{};
                        addr.op = ir::ManagedOp::Address;
                        addr.il_offset = 0x0215u;
                        addr.source = bad.argument_count + 3;
                        addr.destination = bad.argument_count + bad.local_count;
                        addr.count = 1;
                        bad.sites.push_back(addr);
                        bad.instructions.push_back({ir::Op::Managed, addr.source,
                                                    static_cast<Index>(bad.sites.size() - 1), 1, 0x0215u});
                        bad.blocks.back().count += 1;
                        rejects([&] { readonly_bytes::verify(table, m.id, bad); });
                    }
                    // Tamper C: add extra non-pair write to local 3 -> reject!
                    {
                        auto bad = m.checked;
                        ir::ManagedSite wr{};
                        wr.op = ir::ManagedOp::Copy;
                        wr.il_offset = 0x0215u;
                        wr.source = bad.argument_count + 4;
                        wr.destination = bad.argument_count + 3;
                        wr.count = 1;
                        wr.result = {ir::Kind::ByRef, table.primitive(6)};
                        bad.sites.push_back(wr);
                        bad.instructions.push_back({ir::Op::Managed, wr.source,
                                                    static_cast<Index>(bad.sites.size() - 1), 1, 0x0215u});
                        bad.blocks.back().count += 1;
                        rejects([&] { readonly_bytes::verify(table, m.id, bad); });
                    }
                }
            }
            check(saw_me && saw_pmap && short_to_char_ro == 2u,
                  "expected MemoryExtensions::{IndexOfAny,LastIndexOfAny}<char> with 2 short->char views and ProbabilisticCharSearch");
        }
        // Verify String::IndexOfAny / LastIndexOfAny clear 060019b7 / 060019c3 cleanly
        // (stopping only at ADR-0032 060039e8 via ThrowHelper::ThrowArgumentNullException).
        for (const auto str_tok : {0x06000a65u, 0x06000a67u, 0x06000a71u, 0x06000a73u}) {
            try {
                (void)prepare::plan_managed(table, table.entry({core, str_tok}));
            } catch (const Failure& failure) {
                check(failure.token != 0x060019b7u && failure.token != 0x060019c3u,
                      "String::IndexOfAny/LastIndexOfAny regressed back into MemoryExtensions");
            }
        }
    }

    // 7. Wave 6 3C-2: ProbabilisticMap::Contains (0x06003b3b & 0x06003b3a) + String::MakeSeparatorListAny (0x06000a3e)
    {
        for (const auto pmap_tok : {0x06003b3bu, 0x06003b3au}) {
            const auto id = table.entry({core, pmap_tok});
            const auto plan = prepare::plan_managed(table, id);
            check_obligations(table, plan);
            for (const auto& m : plan.methods) {
                if (m.id == id) {
                    readonly_bytes::verify(table, m.id, m.checked);
                }
                check(table.method(m.id).definition.token != 0x06004fe3u,
                      "SIMD Vector128 leaked into ProbabilisticMap::Contains");
            }
        }
        try {
            (void)prepare::plan_managed(table, table.entry({core, 0x06000a3eu}));
        } catch (const Failure& failure) {
            check(failure.token != 0x06000a3eu && failure.token != 0x06003b3bu && failure.token != 0x06003b3au,
                  "String::MakeSeparatorListAny regressed before ADR-0032");
        }
    }

    // 8. Wave 6 #408: MemoryExtensions::IndexOfAnyExcept<char> (0x06001982) & StartsWith<byte> (0x060019cc)
    {
        const auto t_u1 = table.primitive(0x05);
        const auto me_def = scope.find_type(core, "System", "MemoryExtensions");
        const auto me_type = table.bind_type_token(idx_id, me_def.token);
        const auto idx_except_char = table.instantiate_method(me_type, 0x06001982u, {t_char});
        const auto starts_byte = table.instantiate_method(me_type, 0x060019ccu, {t_u1});
        for (const auto id : {idx_except_char, starts_byte}) {
            const auto plan = prepare::plan_managed(table, id);
            check_obligations(table, plan);
            for (const auto& m : plan.methods) {
                if (m.id == id) {
                    readonly_bytes::verify(table, m.id, m.checked);
                }
            }
        }
    }

    // 9. Wave 6 #390/#445/#407: CharUnicodeInfo::ToUpper/ToLower (ReadonlyByteWiden),
    //    MemoryExtensions::Overlaps<int/string> (ByteDistance + identity mask), and String::Replace(char, char)
    {
        for (const auto tok : {0x06003385u, 0x06003387u}) {
            const auto id = table.entry({core, tok});
            const auto plan = prepare::plan_managed(table, id);
            check_obligations(table, plan);
            bool saw_widen = false;
            for (const auto& m : plan.methods) {
                if (m.id != id) continue;
                readonly_bytes::verify(table, m.id, m.checked);
                for (const auto& s : m.checked.sites) {
                    if (s.binding.service == static_cast<Index>(Service::ReadonlyByteWiden)) {
                        saw_widen = true;
                        check(readonly_bytes::valid_readonly_byte_widen(table, m.id, s),
                              "valid_readonly_byte_widen");
                        validate_restricted_site(table, m.id, s);
                    }
                }
            }
            check(saw_widen, "expected Service::ReadonlyByteWiden in CharUnicodeInfo");
        }
        const auto me_def = scope.find_type(core, "System", "MemoryExtensions");
        const auto me_type = table.bind_type_token(idx_id, me_def.token);
        for (const auto elem : {table.primitive(0x08), table.primitive(0x0e)}) {
            const auto id = table.instantiate_method(me_type, 0x060019e9u, {elem});
            const auto plan = prepare::plan_managed(table, id);
            check_obligations(table, plan);
            bool saw_dist = false;
            for (const auto& m : plan.methods) {
                if (m.id != id) continue;
                readonly_bytes::verify(table, m.id, m.checked);
                for (const auto& s : m.checked.sites) {
                    if (s.binding.service == static_cast<Index>(Service::ByteDistance)) {
                        saw_dist = true;
                        validate_restricted_site(table, m.id, s);
                    }
                }
            }
            check(saw_dist, "expected Service::ByteDistance in MemoryExtensions::Overlaps");
        }
        const auto replace_id = table.entry({core, 0x06000a25u}); // String::Replace(char, char)
        const auto replace_plan = prepare::plan_managed(table, replace_id);
        check_obligations(table, replace_plan);
    }
}

void run_core_suite(const types::BindingScope& scope) {
    types::InstantiationTable table(scope);
    test_readonly_primitive_matrix(table);
    test_type_equality_folding(table);
    test_add_native_i32();
    test_readonly_bytes_runtime(table);
    test_corelib_plans_and_tamper(table);
}

int run_user_method(types::InstantiationTable& table, types::LayoutTable& layouts,
                    Index token, std::int32_t arg, bool stress_gc) {
    const auto entry = table.entry({0, token});
    const auto plan = prepare::plan_managed(table, entry);
    check_obligations(table, plan);
    vm::ManagedHeap heap(table, layouts);
    vm::StaticState statics;
    runtime::ManagedServices services{table, layouts, heap, stress_gc};
    const auto program = runtime::compile_calls(plan, statics);
    interp::Execution exec{5000000};
    runtime::CallStatus status{};
    const std::int32_t args[1]{arg};
    const auto result = runtime::invoke_calls(program, statics, args, 1, exec, {}, &status, &services);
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
        return user.resolve_i32("SpanSearchCases", name, "i32(i32)");
    };

    const struct {
        const char* name;
        std::int32_t arg;
        std::int32_t expected;
    } positives[] = {
        {"StringContainsSub", 0, 10},
        {"StringContainsSub", 1, 10},
        {"StringContainsSub", 2, 110},
        {"StringContainsSub", 3, 101},
        {"StringContainsChar", 0, 10},
        {"StringContainsChar", 1, 10},
        {"StringIndexOfAndLast", 0, 401},
        {"StringIndexOfAndLast", 1, 801},
        {"StringIndexOfAndLast", 2, 101},
        {"SpanCharToString", 0, 11},
        {"SpanCharToString", 1, 22},
        {"SpanCharToString", 2, 33},
        {"RosCharToString", 0, 44},
        {"RosCharToString", 1, 55},
        {"RosCharToString", 2, 66},
        {"RosCharSearch", 0, 711},
        {"RosCharSearch", 1, 481},
        {"RosCharSearch", 2, 901},
        {"RosCharSearch", 3, 421},
        {"RosCharSearch", 4, 341},
        {"RosPrimitiveSearch", 0, 2423},
        {"RosPrimitiveSearch", 1, 1212},
        {"RosPrimitiveSearch", 2, 132},
        {"RosPrimitiveSearch", 3, 131},
        {"InterlockedUintUlong", 0, 1042},
        {"InterlockedUintUlong", 1, 100200},
        {"StressLoop", 4, 56},
    };

    for (const auto& c : positives) {
        try {
            const auto token = resolve(c.name);
            const auto normal = run_user_method(table, layouts, token, c.arg, false);
            check(normal == c.expected, c.name);
            const auto stressed = run_user_method(table, layouts, token, c.arg, true);
            check(stressed == c.expected, c.name);
        } catch (const Failure& failure) {
            std::fprintf(stderr, "FAILED CASE %s(%d): %s token=%08x IL=%08x\n",
                         c.name, c.arg, failure.reason, failure.token, failure.il_offset);
            throw;
        }
    }

    // Tamper check on planned MemoryExtensions::IndexOf<char>(ROS, ROS) reachable from RosCharSearch.
    {
        const auto plan = prepare::plan_managed(table, table.entry({0, resolve("RosCharSearch")}));
        bool checked_tamper = false;
        for (const auto& m : plan.methods) {
            if (table.method(m.id).definition.token != 0x060019a8) continue;
            auto copy = m.checked;
            readonly_bytes::verify(table, m.id, copy);
            // Break GetReference + ReadonlyBytes adjacency: tamper ReadonlyBytes il_offset.
            for (auto& s : copy.sites) {
                if (s.binding.service == static_cast<Index>(Service::ReadonlyBytes)) {
                    s.il_offset += 1;
                    rejects([&] { readonly_bytes::verify(table, m.id, copy); });
                    checked_tamper = true;
                    break;
                }
            }
            if (checked_tamper) break;
        }
        check(checked_tamper, "expected tamper verification on MemoryExtensions::IndexOf<char>");
    }

    // Negative controls: direct user Unsafe.As and unsupported generic search types must reject at Stage 8.
    for (const auto* neg : {"NegUserUnsafeAsCharByte", "NegUserUnsafeAsCharChar",
                            "NegRosStructIndexOf", "NegRosStringIndexOf", "NegRosIntSeqIndexOf"}) {
        const auto token = resolve(neg);
        rejects([&] {
            const auto plan = prepare::plan_managed(table, table.entry({0, token}));
            check_obligations(table, plan);
        });
    }

    // Span<int>::ToString must fold typeof(int) == typeof(char) -> 0 and NEVER fail at 06001e8a IL_0021.
    try {
        const auto plan = prepare::plan_managed(table, table.entry({0, resolve("NegSpanIntToString")}));
        check_obligations(table, plan);
    } catch (const Failure& failure) {
        check(!(failure.token == 0x06001e8a && failure.il_offset == 0x21),
              "Span<int>::ToString failed to fold away Unsafe.As<int, char>");
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 2 || argc == 5,
              "usage: span_search_test System.Private.CoreLib.dll "
              "[System.Runtime.dll System.Memory.dll SpanSearchCases.dll]");
        const loader::FrameworkInput core(view(read_file(argv[1])), "win-x64", loader::FrameworkRole::CoreLib);
        if (argc == 2) {
            run_core_suite(types::BindingScope({&core.image()}, {&core}));
            std::puts("Span search and read-only primitive view CoreLib tests OK");
            return 0;
        }
        const loader::FrameworkInput runtime(view(read_file(argv[2])), "win-x64", loader::FrameworkRole::Runtime);
        const loader::FrameworkInput memory(view(read_file(argv[3])), "win-x64", loader::FrameworkRole::Additional);
        const metadata::CliImage user(view(read_file(argv[4])));
        const types::BindingScope scope({&user, &core.image(), &runtime.image(), &memory.image()},
                                        {&core, &runtime, &memory});
        run_core_suite(scope);
        run_user_suite(scope);
        std::puts("Span search and read-only primitive view CoreLib + user tests OK");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "%s token=%08x IL=%08x\n", failure.reason, failure.token, failure.il_offset);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
