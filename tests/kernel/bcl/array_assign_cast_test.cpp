#include "bcl/net10/array_assignment.h"
#include "bcl/net10/managed_services.h"
#include "bcl/net10/readonly_bytes.h"
#include "bcl/net10/service_catalog.h"
#include "bcl/net10/span_return.h"
#include "bcl/net10/type_queries.h"
#include "il/borrow.h"
#include "il/decode.h"
#include "interp/slot_code.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "metadata/cli_image.h"
#include "prepare/call_plan.h"
#include "prepare/managed_plan.h"
#include "prepare/obligations.h"
#include "runtime/call_driver.h"
#include "types/layout_table.h"
#include "vm/call_stack.h"
#include "vm/managed_access.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"
#include "vm/object_ops.h"
#include "vm/static_state.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#if defined(_M_X64) || defined(__x86_64__)
#include <xmmintrin.h>
#endif

namespace {

using namespace novaclr;
using namespace novaclr::bcl::net10;
using U8 = std::uint8_t;
using U16 = std::uint16_t;
using U32 = std::uint32_t;
using U64 = std::uint64_t;
using ir::Fact;
using ir::FactKind;
using ir::Kind;
using ir::ManagedOp;
using ir::Op;
using ir::ValueType;

constexpr U32 kCanAssignArrayType = 0x06000265u;
constexpr U32 kInternalGetValue = 0x06000266u;
constexpr U32 kInternalSetValue = 0x06000267u;
constexpr U32 kCopyUnboxEach = 0x06000282u;
constexpr U32 kCopyBoxEach = 0x06000283u;
constexpr U32 kCopyCastEach = 0x06000284u;
constexpr U32 kCopyPrimitiveWiden = 0x06000285u;
constexpr U32 kMemoryMarshalCastSpan = 0x06007bb2u;
constexpr U32 kMemoryMarshalCastRo = 0x06007bb3u;

void check(bool ok, const char* msg) {
    if (!ok) {
        throw std::runtime_error(msg);
    }
}

template<class Action>
void expect_failure(Action action, Error expected = Error::Unsupported,
                    const char* detail = "expected failure") {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == expected) {
            return;
        }
        throw std::runtime_error(std::string(detail) + ": wrong error code (" + failure.reason + ")");
    }
    throw std::runtime_error(std::string(detail) + ": unexpectedly succeeded");
}

template<class Action>
void expect_object_fault(Action action, vm::FaultKind expected, const char* detail) {
    try {
        action();
    } catch (const vm::ObjectFault& fault) {
        if (fault.kind == expected) {
            return;
        }
        throw std::runtime_error(std::string(detail) + ": wrong ObjectFault kind");
    }
    throw std::runtime_error(std::string(detail) + ": expected ObjectFault");
}

std::vector<U8> read_file(const char* path) {
    std::ifstream file(path, std::ios::binary);
    check(file.good(), "cannot open CoreLib fixture");
    std::vector<U8> data(std::istreambuf_iterator<char>{file}, {});
    check(!data.empty() && data.size() <= UINT32_MAX, "invalid CoreLib fixture size");
    return data;
}

Bytes view(const std::vector<U8>& data) {
    return {data.data(), static_cast<U32>(data.size())};
}

void push_u16(std::vector<U8>& out, U16 v) {
    out.push_back(static_cast<U8>(v & 0xffu));
    out.push_back(static_cast<U8>(v >> 8));
}

void push_u32(std::vector<U8>& out, U32 v) {
    for (U32 i = 0; i < 4u; ++i) {
        out.push_back(static_cast<U8>(v >> (8u * i)));
    }
}

void push_cu(std::vector<U8>& out, U32 v) {
    if (v < 0x80u) {
        out.push_back(static_cast<U8>(v));
    } else if (v < 0x4000u) {
        out.push_back(static_cast<U8>(0x80u | (v >> 8)));
        out.push_back(static_cast<U8>(v & 0xffu));
    } else {
        check(false, "compressed uint overflow");
    }
}

U32 tdr_coded(U32 tok) {
    const U32 row = tok & 0x00ffffffu;
    const U32 tbl = tok >> 24;
    if (tbl == 0x02u) return (row << 2) | 0u;
    if (tbl == 0x01u) return (row << 2) | 1u;
    if (tbl == 0x1bu) return (row << 2) | 2u;
    check(false, "invalid TypeDefOrRef");
    return 0;
}

U16 mrp_coded(U32 tok) {
    const U32 row = tok & 0x00ffffffu;
    const U32 tbl = tok >> 24;
    if (tbl == 0x02u) return static_cast<U16>((row << 3) | 0u);
    if (tbl == 0x01u) return static_cast<U16>((row << 3) | 1u);
    if (tbl == 0x1bu) return static_cast<U16>((row << 3) | 4u);
    check(false, "invalid MemberRefParent");
    return 0;
}

U16 mdr_coded(U32 tok) {
    const U32 row = tok & 0x00ffffffu;
    const U32 tbl = tok >> 24;
    check(tbl == 0x06u || tbl == 0x0au, "invalid MethodDefOrRef");
    return static_cast<U16>((row << 1) | (tbl == 0x0au ? 1u : 0u));
}

void op_tok(std::vector<U8>& il, U8 op, U32 tok) {
    il.push_back(op);
    push_u32(il, tok);
}

void op_fe_tok(std::vector<U8>& il, U8 op2, U32 tok) {
    il.push_back(0xfeu);
    il.push_back(op2);
    push_u32(il, tok);
}

void op_i4(std::vector<U8>& il, std::int32_t v) {
    if (v >= -1 && v <= 8) {
        il.push_back(static_cast<U8>(0x16 + v));
    } else if (v >= -128 && v <= 127) {
        il.push_back(0x1fu);
        il.push_back(static_cast<U8>(static_cast<std::int8_t>(v)));
    } else {
        il.push_back(0x20u);
        push_u32(il, static_cast<U32>(v));
    }
}

void push_type_sig(std::vector<U8>& out, bool is_value, U32 tok) {
    out.push_back(is_value ? 0x11u : 0x12u);
    push_cu(out, tdr_coded(tok));
}

void push_generic_inst(std::vector<U8>& out, bool is_value, U32 def_tok,
                       const std::vector<std::vector<U8>>& args) {
    out.push_back(0x15u);
    push_type_sig(out, is_value, def_tok);
    push_cu(out, static_cast<U32>(args.size()));
    for (const auto& a : args) {
        out.insert(out.end(), a.begin(), a.end());
    }
}

struct CatchClause {
    U32 try_off = 0;
    U32 try_len = 0;
    U32 handler_off = 0;
    U32 handler_len = 0;
    U32 class_tok = 0;
};

// Self-contained minimal ECMA-335 PE32/CLI test assembly bound directly against
// the authenticated .NET 10.0.14 System.Private.CoreLib image.
struct AssignCastAssembly {
    std::vector<U8> pe;

    U32 t_entry = 0;
    U32 t_pair = 0;
    U32 t_quad = 0;
    U32 t_padded = 0;
    U32 t_auto_pair = 0;
    U32 t_fn_holder = 0;
    U32 t_byref_holder = 0;
    U32 t_small_enum = 0;
    U32 t_ref_and_fn = 0;
    U32 t_fn_holder_b = 0;
    U32 t_seq_wrap_auto = 0;
    U32 t_wrap_null_u1 = 0;
    U32 t_wrap_pair = 0;
    U32 t_harness = 0;
    U32 ts_nullable_i4 = 0;
    U32 ts_nullable_dow = 0;
    U32 ts_nullable_u1 = 0;

    U32 m_twice = 0;
    U32 m_long_id = 0;
    U32 m_copy_struct_array = 0;
    U32 m_copy_enum_same = 0;
    U32 m_copy_enum_widen = 0;
    U32 m_copy_prim_widen = 0;
    U32 m_copy_box_int = 0;
    U32 m_copy_box_entry = 0;
    U32 m_copy_box_nullable = 0;
    U32 m_copy_unbox_int = 0;
    U32 m_copy_unbox_entry = 0;
    U32 m_copy_unbox_nullable = 0;
    U32 m_copy_unbox_bad_type = 0;
    U32 m_copy_unbox_null_int = 0;
    U32 m_copy_unbox_bad_nullable = 0;
    U32 m_copy_unbox_fn_holder = 0;
    U32 m_copy_unbox_ref_and_fn = 0;
    U32 m_copy_unbox_null_fn_holder = 0;
    U32 m_copy_covariance = 0;
    U32 m_list_string_grow = 0;
    U32 m_mismatch_int_nullable = 0;
    U32 m_mismatch_nullable_int = 0;
    U32 m_mismatch_null_icomp = 0;
    U32 m_mismatch_icomp_null = 0;
    U32 m_mismatch_null_enum = 0;
    U32 m_mismatch_enum_null = 0;
    U32 m_mismatch_int_byte = 0;
    U32 m_mismatch_bool_byte = 0;
    U32 m_mismatch_fn_obj = 0;
    U32 m_mismatch_fn_diff = 0;
    U32 m_mismatch_fn_long = 0;
    U32 m_copy_widen_snan = 0;
    U32 m_copy_widen_subnormal = 0;
    U32 m_copy_widen_rn_even = 0;
    U32 m_cast_span_positive = 0;
    U32 m_cast_ro_positive = 0;
    U32 m_neg_cast_span_fn = 0;
    U32 m_neg_cast_ro_fn = 0;
    U32 m_neg_cast_span_entry = 0;
    U32 m_neg_cast_ro_entry = 0;
    U32 m_neg_cast_span_padded = 0;
    U32 m_neg_cast_ro_padded = 0;
    U32 m_neg_cast_span_auto = 0;
    U32 m_neg_cast_ro_auto = 0;
    U32 m_neg_cast_span_wrap_auto = 0;
    U32 m_neg_cast_ro_wrap_auto = 0;
    U32 m_neg_cast_span_wrap_null = 0;
    U32 m_neg_cast_ro_wrap_null = 0;
    // W12-4: Array.SetValue (0x06000267 InternalSetValue)
    U32 m_setval_int_pure = 0;
    U32 m_setval_long_idx_pure = 0;
    U32 m_setval_null_int_pure = 0;
    U32 m_setval_null_pair_pure = 0;
    U32 m_setval_null_entry_pure = 0;
    U32 m_setval_null_str_pure = 0;
    U32 m_setval_null_nullable_pure = 0;
    U32 m_setval_widen_byte_int = 0;
    U32 m_setval_widen_sbyte_int = 0;
    U32 m_setval_widen_senum_int = 0;
    U32 m_setval_same_enum_int = 0;
    U32 m_setval_widen_char_u2 = 0;
    U32 m_setval_widen_u2_char = 0;
    U32 m_setval_widen_u1_char = 0;
    U32 m_setval_widen_enum_i8 = 0;
    U32 m_setval_widen_f32_f64 = 0;
    U32 m_setval_obj_pure = 0;
    U32 m_setval_vt_pure = 0;
    U32 m_setval_icomp_pure = 0;
    U32 m_setval_str_pure = 0;
    U32 m_setval_entry_pure = 0;
    U32 m_setval_padded_pure = 0;
    U32 m_setval_nullable_pure = 0;
    U32 m_setval_rt_int = 0;
    U32 m_setval_rt_entry = 0;
    U32 m_setval_dyn_str = 0;
    U32 m_setval_dyn_int = 0;
    U32 m_setval_dyn_int_null = 0;
    U32 m_setval_dyn_entry_null = 0;
    U32 m_setval_dyn_enum = 0;
    U32 m_setval_widen_snan = 0;
    U32 m_setval_widen_subnormal = 0;
    U32 m_setval_widen_rn_f32 = 0;
    U32 m_setval_widen_rn_f64 = 0;
    U32 m_setval_ex_str_int = 0;
    U32 m_setval_ex_byte_null_i4 = 0;
    U32 m_setval_ex_int_enum = 0;
    U32 m_setval_ex_int_null_enum = 0;
    U32 m_setval_ex_enum_null_i4 = 0;
    U32 m_setval_ex_obj_str = 0;
    U32 m_setval_ex_int_str = 0;
    U32 m_setval_ex_long_int = 0;
    U32 m_setval_ex_sbyte_uint = 0;
    U32 m_setval_ex_bool_int = 0;
    U32 m_setval_ex_double_float = 0;
    U32 m_setval_ex_oob_neg = 0;
    U32 m_setval_ex_oob_hi = 0;
    U32 m_setval_ex_long_oob = 0;
    U32 m_neg_setval_fn_holder = 0;
    U32 m_neg_setval_null_fn = 0;
    U32 m_neg_setval_nullable_fn = 0;

    explicit AssignCastAssembly(const loader::FrameworkInput& core_fx) {
        std::vector<U8> strings(1, 0);
        auto add_str = [&](std::string_view s) -> U16 {
            const auto off = static_cast<U16>(strings.size());
            strings.insert(strings.end(), s.begin(), s.end());
            strings.push_back(0);
            return off;
        };
        std::vector<U8> blobs(1, 0);
        auto add_blob = [&](const std::vector<U8>& data) -> U16 {
            const auto off = static_cast<U16>(blobs.size());
            push_cu(blobs, static_cast<U32>(data.size()));
            blobs.insert(blobs.end(), data.begin(), data.end());
            return off;
        };
        std::vector<U8> us(1, 0);
        auto add_us = [&](std::string_view ascii) -> U32 {
            const auto off = static_cast<U32>(us.size());
            const U32 byte_len = static_cast<U32>(ascii.size() * 2u + 1u);
            push_cu(us, byte_len);
            for (const char ch : ascii) {
                us.push_back(static_cast<U8>(ch));
                us.push_back(0u);
            }
            us.push_back(0u);
            return 0x70000000u | off;
        };

        const auto& core_tables = core_fx.image().tables();
        const U16 c_maj = static_cast<U16>(core_tables.column(0x20000001u, 1));
        const U16 c_min = static_cast<U16>(core_tables.column(0x20000001u, 2));
        const U16 c_bld = static_cast<U16>(core_tables.column(0x20000001u, 3));
        const U16 c_rev = static_cast<U16>(core_tables.column(0x20000001u, 4));
        const auto c_name = core_tables.string(core_tables.column(0x20000001u, 7));
        const auto c_tok = core_fx.token();
        const U16 c_pkt = add_blob({c_tok.begin(), c_tok.end()});

        const U16 s_mod = add_str("ArrayAssignCastFixture.dll");
        const U16 s_asm = add_str("ArrayAssignCastFixture");
        const U16 s_core = add_str(c_name);
        const U16 s_sys = add_str("System");
        const U16 s_cs = add_str("System.Runtime.CompilerServices");
        const U16 s_interop = add_str("System.Runtime.InteropServices");
        const U16 s_gen = add_str("System.Collections.Generic");
        const U16 s_ns = add_str("Nova.AssignCastTests");

        struct TypeRefRow { U16 scope; U16 name; U16 ns; };
        std::vector<TypeRefRow> type_refs;
        auto add_tr = [&](U16 ns, const char* name) -> U32 {
            type_refs.push_back({6u, add_str(name), ns});
            return 0x01000000u | static_cast<U32>(type_refs.size());
        };

        const U32 tr_object = add_tr(s_sys, "Object");
        const U32 tr_valuetype = add_tr(s_sys, "ValueType");
        const U32 tr_enum = add_tr(s_sys, "Enum");
        const U32 tr_array = add_tr(s_sys, "Array");
        const U32 tr_int32 = add_tr(s_sys, "Int32");
        const U32 tr_uint32 = add_tr(s_sys, "UInt32");
        const U32 tr_int64 = add_tr(s_sys, "Int64");
        const U32 tr_byte = add_tr(s_sys, "Byte");
        const U32 tr_sbyte = add_tr(s_sys, "SByte");
        const U32 tr_uint16 = add_tr(s_sys, "UInt16");
        const U32 tr_char = add_tr(s_sys, "Char");
        const U32 tr_single = add_tr(s_sys, "Single");
        const U32 tr_double = add_tr(s_sys, "Double");
        const U32 tr_boolean = add_tr(s_sys, "Boolean");
        const U32 tr_string = add_tr(s_sys, "String");
        const U32 tr_dayofweek = add_tr(s_sys, "DayOfWeek");
        const U32 tr_nullable = add_tr(s_sys, "Nullable`1");
        const U32 tr_icomparable = add_tr(s_sys, "IComparable");
        const U32 tr_invalid_cast = add_tr(s_sys, "InvalidCastException");
        const U32 tr_array_mismatch = add_tr(s_sys, "ArrayTypeMismatchException");
        const U32 tr_span = add_tr(s_sys, "Span`1");
        const U32 tr_ro_span = add_tr(s_sys, "ReadOnlySpan`1");
        const U32 tr_mem_ext = add_tr(s_sys, "MemoryExtensions");
        const U32 tr_mem_marshal = add_tr(s_interop, "MemoryMarshal");
        const U32 tr_list = add_tr(s_gen, "List`1");
        const U32 tr_byref_attr = add_tr(s_cs, "IsByRefLikeAttribute");
        const U32 tr_in_attr = add_tr(s_interop, "InAttribute");
        const U32 tr_uint64 = add_tr(s_sys, "UInt64");
        const U32 tr_bitconverter = add_tr(s_sys, "BitConverter");
        const U32 tr_arg_ex = add_tr(s_sys, "ArgumentException");
        const U32 tr_arg_oor_ex = add_tr(s_sys, "ArgumentOutOfRangeException");
        const U32 tr_idx_oor_ex = add_tr(s_sys, "IndexOutOfRangeException");

        // TypeDef order:
        // 1: <Module>, 2: Entry, 3: Pair, 4: Quad, 5: Padded, 6: AutoPair,
        // 7: FnHolder, 8: ByRefHolder, 9: SmallEnum, 10: RefAndFn,
        // 11: FnHolderB, 12: SeqWrapAuto, 13: WrapNullableByte, 14: WrapPair, 15: Harness
        constexpr U32 td_entry = 0x02000002u;
        constexpr U32 td_pair = 0x02000003u;
        constexpr U32 td_quad = 0x02000004u;
        constexpr U32 td_padded = 0x02000005u;
        constexpr U32 td_auto_pair = 0x02000006u;
        constexpr U32 td_fn_holder = 0x02000007u;
        constexpr U32 td_byref_holder = 0x02000008u;
        constexpr U32 td_small_enum = 0x02000009u;
        constexpr U32 td_ref_and_fn = 0x0200000au;
        constexpr U32 td_fn_holder_b = 0x0200000bu;
        constexpr U32 td_seq_wrap_auto = 0x0200000cu;
        constexpr U32 td_wrap_null_u1 = 0x0200000du;
        constexpr U32 td_wrap_pair = 0x0200000eu;
        constexpr U32 td_harness = 0x0200000fu;
        t_entry = td_entry;
        t_pair = td_pair;
        t_quad = td_quad;
        t_padded = td_padded;
        t_auto_pair = td_auto_pair;
        t_fn_holder = td_fn_holder;
        t_byref_holder = td_byref_holder;
        t_small_enum = td_small_enum;
        t_ref_and_fn = td_ref_and_fn;
        t_fn_holder_b = td_fn_holder_b;
        t_seq_wrap_auto = td_seq_wrap_auto;
        t_wrap_null_u1 = td_wrap_null_u1;
        t_wrap_pair = td_wrap_pair;
        t_harness = td_harness;

        // Reusable type signature blobs
        const std::vector<U8> sig_arr_t = [&] { std::vector<U8> b; push_type_sig(b, false, tr_array); return b; }();
        const std::vector<U8> sig_entry = [&] { std::vector<U8> b; push_type_sig(b, true, td_entry); return b; }();
        const std::vector<U8> sig_pair = [&] { std::vector<U8> b; push_type_sig(b, true, td_pair); return b; }();
        const std::vector<U8> sig_quad = [&] { std::vector<U8> b; push_type_sig(b, true, td_quad); return b; }();
        const std::vector<U8> sig_padded = [&] { std::vector<U8> b; push_type_sig(b, true, td_padded); return b; }();
        const std::vector<U8> sig_auto = [&] { std::vector<U8> b; push_type_sig(b, true, td_auto_pair); return b; }();
        const std::vector<U8> sig_fn_holder = [&] { std::vector<U8> b; push_type_sig(b, true, td_fn_holder); return b; }();
        const std::vector<U8> sig_ref_and_fn = [&] { std::vector<U8> b; push_type_sig(b, true, td_ref_and_fn); return b; }();
        const std::vector<U8> sig_seq_wrap_auto = [&] { std::vector<U8> b; push_type_sig(b, true, td_seq_wrap_auto); return b; }();
        const std::vector<U8> sig_wrap_null_u1 = [&] { std::vector<U8> b; push_type_sig(b, true, td_wrap_null_u1); return b; }();
        const std::vector<U8> sig_dow = [&] { std::vector<U8> b; push_type_sig(b, true, tr_dayofweek); return b; }();
        const std::vector<U8> sig_small_enum = [&] { std::vector<U8> b; push_type_sig(b, true, td_small_enum); return b; }();
        const std::vector<U8> sig_null_i4 = [&] {
            std::vector<U8> b;
            push_generic_inst(b, true, tr_nullable, {{0x08u}});
            return b;
        }();
        const std::vector<U8> sig_null_dow = [&] {
            std::vector<U8> b;
            push_generic_inst(b, true, tr_nullable, {sig_dow});
            return b;
        }();
        const std::vector<U8> sig_null_u1 = [&] {
            std::vector<U8> b;
            push_generic_inst(b, true, tr_nullable, {{0x05u}});
            return b;
        }();
        const std::vector<U8> sig_null_fn = [&] {
            std::vector<U8> b;
            push_generic_inst(b, true, tr_nullable, {sig_fn_holder});
            return b;
        }();
        const std::vector<U8> sig_vt_t = [&] { std::vector<U8> b; push_type_sig(b, false, tr_valuetype); return b; }();
        const std::vector<U8> sig_enum_t = [&] { std::vector<U8> b; push_type_sig(b, false, tr_enum); return b; }();
        const std::vector<U8> sig_icomp_t = [&] { std::vector<U8> b; push_type_sig(b, false, tr_icomparable); return b; }();
        const std::vector<U8> sig_fn_i4_i4 = {0x1bu, 0x00u, 0x01u, 0x08u, 0x08u};
        const std::vector<U8> sig_fn_i8_i8 = {0x1bu, 0x00u, 0x01u, 0x0au, 0x0au};
        const std::vector<U8> sig_list_str = [&] {
            std::vector<U8> b;
            push_generic_inst(b, false, tr_list, {{0x0eu}});
            return b;
        }();
        auto make_span_sig = [&](bool ro, const std::vector<U8>& elem) {
            std::vector<U8> b;
            push_generic_inst(b, true, ro ? tr_ro_span : tr_span, {elem});
            return b;
        };

        std::vector<U16> type_specs;
        auto add_ts = [&](const std::vector<U8>& sig) -> U32 {
            type_specs.push_back(add_blob(sig));
            return 0x1b000000u | static_cast<U32>(type_specs.size());
        };
        const U32 ts_null_i4 = add_ts(sig_null_i4);
        ts_nullable_i4 = ts_null_i4;
        const U32 ts_null_dow = add_ts(sig_null_dow);
        ts_nullable_dow = ts_null_dow;
        const U32 ts_null_u1 = add_ts(sig_null_u1);
        ts_nullable_u1 = ts_null_u1;
        const U32 ts_null_fn = add_ts(sig_null_fn);
        const U32 ts_fn_i4_i4 = add_ts(sig_fn_i4_i4);
        const U32 ts_fn_i8_i8 = add_ts(sig_fn_i8_i8);
        const U32 ts_list_str = add_ts(sig_list_str);
        const U32 ts_span_byte = add_ts(make_span_sig(false, {0x05u}));
        const U32 ts_span_i4 = add_ts(make_span_sig(false, {0x08u}));
        const U32 ts_span_pair = add_ts(make_span_sig(false, sig_pair));
        const U32 ts_span_quad = add_ts(make_span_sig(false, sig_quad));
        const U32 ts_span_fn = add_ts(make_span_sig(false, sig_fn_holder));
        const U32 ts_span_entry = add_ts(make_span_sig(false, sig_entry));
        const U32 ts_span_padded = add_ts(make_span_sig(false, sig_padded));
        const U32 ts_span_auto = add_ts(make_span_sig(false, sig_auto));
        const U32 ts_span_wrap_auto = add_ts(make_span_sig(false, sig_seq_wrap_auto));
        const U32 ts_span_wrap_null = add_ts(make_span_sig(false, sig_wrap_null_u1));
        const U32 ts_ro_byte = add_ts(make_span_sig(true, {0x05u}));
        const U32 ts_ro_i4 = add_ts(make_span_sig(true, {0x08u}));
        const U32 ts_ro_u2 = add_ts(make_span_sig(true, {0x07u}));
        const U32 ts_ro_pair = add_ts(make_span_sig(true, sig_pair));
        const U32 ts_ro_quad = add_ts(make_span_sig(true, sig_quad));
        const U32 ts_ro_fn = add_ts(make_span_sig(true, sig_fn_holder));
        const U32 ts_ro_entry = add_ts(make_span_sig(true, sig_entry));
        const U32 ts_ro_padded = add_ts(make_span_sig(true, sig_padded));
        const U32 ts_ro_auto = add_ts(make_span_sig(true, sig_auto));
        const U32 ts_ro_wrap_auto = add_ts(make_span_sig(true, sig_seq_wrap_auto));
        const U32 ts_ro_wrap_null = add_ts(make_span_sig(true, sig_wrap_null_u1));

        struct MemberRefRow { U16 parent; U16 name; U16 sig; };
        std::vector<MemberRefRow> member_refs;
        auto add_mr = [&](U32 parent, const char* name, const std::vector<U8>& sig) -> U32 {
            member_refs.push_back({mrp_coded(parent), add_str(name), add_blob(sig)});
            return 0x0a000000u | static_cast<U32>(member_refs.size());
        };

        std::vector<U16> method_specs;
        auto add_ms = [&](U32 mr, const std::vector<std::vector<U8>>& args) -> U32 {
            std::vector<U8> sig = {0x0au};
            push_cu(sig, static_cast<U32>(args.size()));
            for (const auto& a : args) sig.insert(sig.end(), a.begin(), a.end());
            method_specs.push_back(add_blob(sig));
            (void)mr;
            return 0x2b000000u | static_cast<U32>(method_specs.size());
        };
        struct MethodSpecRow { U16 method; U16 inst; };
        std::vector<MethodSpecRow> ms_rows;
        auto add_mspec = [&](U32 mr, const std::vector<std::vector<U8>>& args) -> U32 {
            std::vector<U8> sig = {0x0au};
            push_cu(sig, static_cast<U32>(args.size()));
            for (const auto& a : args) sig.insert(sig.end(), a.begin(), a.end());
            ms_rows.push_back({mdr_coded(mr), add_blob(sig)});
            return 0x2b000000u | static_cast<U32>(ms_rows.size());
        };
        (void)add_ms;

        // MemberRefs
        std::vector<U8> sig_arr_copy3 = {0x00u, 0x03u, 0x01u};
        sig_arr_copy3.insert(sig_arr_copy3.end(), sig_arr_t.begin(), sig_arr_t.end());
        sig_arr_copy3.insert(sig_arr_copy3.end(), sig_arr_t.begin(), sig_arr_t.end());
        sig_arr_copy3.push_back(0x08u);
        const U32 mr_array_copy3 = add_mr(tr_array, "Copy", sig_arr_copy3);
        const U32 mr_array_setval_i4 = add_mr(tr_array, "SetValue", {0x20u, 0x02u, 0x01u, 0x1cu, 0x08u});
        const U32 mr_array_setval_i8 = add_mr(tr_array, "SetValue", {0x20u, 0x02u, 0x01u, 0x1cu, 0x0au});
        const U32 mr_array_getval_i4 = add_mr(tr_array, "GetValue", {0x20u, 0x01u, 0x1cu, 0x08u});
        const U32 mr_null_i4_get_def = add_mr(ts_null_i4, "GetValueOrDefault", {0x20u, 0x01u, 0x13u, 0x00u, 0x13u, 0x00u});
        const U32 mr_obj_ctor = add_mr(tr_object, ".ctor", {0x20u, 0x00u, 0x01u});

        const U32 mr_null_i4_ctor = add_mr(ts_null_i4, ".ctor", {0x20u, 0x01u, 0x01u, 0x13u, 0x00u});
        const U32 mr_null_i4_has = add_mr(ts_null_i4, "get_HasValue", {0x20u, 0x00u, 0x02u});
        const U32 mr_null_i4_val = add_mr(ts_null_i4, "get_Value", {0x20u, 0x00u, 0x13u, 0x00u});
        const U32 mr_null_fn_has = add_mr(ts_null_fn, "get_HasValue", {0x20u, 0x00u, 0x02u});
        const U32 mr_null_fn_val = add_mr(ts_null_fn, "get_Value", {0x20u, 0x00u, 0x13u, 0x00u});
        const U32 mr_bc_i322f = add_mr(tr_bitconverter, "Int32BitsToSingle", {0x00u, 0x01u, 0x0cu, 0x08u});
        const U32 mr_bc_f2i32 = add_mr(tr_bitconverter, "SingleToInt32Bits", {0x00u, 0x01u, 0x08u, 0x0cu});
        const U32 mr_bc_d2i64 = add_mr(tr_bitconverter, "DoubleToInt64Bits", {0x00u, 0x01u, 0x0au, 0x0du});
        const U32 mr_str_len = add_mr(tr_string, "get_Length", {0x20u, 0x00u, 0x08u});
        const U32 mr_list_str_ctor = add_mr(ts_list_str, ".ctor", {0x20u, 0x00u, 0x01u});
        const U32 mr_list_str_add = add_mr(ts_list_str, "Add", {0x20u, 0x01u, 0x01u, 0x13u, 0x00u});
        const U32 mr_list_str_count = add_mr(ts_list_str, "get_Count", {0x20u, 0x00u, 0x08u});
        const U32 mr_list_str_get = add_mr(ts_list_str, "get_Item", {0x20u, 0x01u, 0x13u, 0x00u, 0x08u});
        const U32 mr_byref_attr_ctor = add_mr(tr_byref_attr, ".ctor", {0x20u, 0x00u, 0x01u});

        // Span/ReadOnlySpan ctors, get_Length, get_Item
        auto add_span_ctor = [&](U32 ts_s) {
            return add_mr(ts_s, ".ctor", {0x20u, 0x01u, 0x01u, 0x1du, 0x13u, 0x00u});
        };
        auto add_span_len = [&](U32 ts_s) {
            return add_mr(ts_s, "get_Length", {0x20u, 0x00u, 0x08u});
        };
        auto add_span_item = [&](U32 ts_s) {
            return add_mr(ts_s, "get_Item", {0x20u, 0x01u, 0x10u, 0x13u, 0x00u, 0x08u});
        };
        auto add_ro_span_item = [&](U32 ts_s) {
            std::vector<U8> sig = {0x20u, 0x01u, 0x1fu};
            push_cu(sig, tdr_coded(tr_in_attr));
            sig.insert(sig.end(), {0x10u, 0x13u, 0x00u, 0x08u});
            return add_mr(ts_s, "get_Item", sig);
        };
        const U32 mr_span_byte_ctor = add_span_ctor(ts_span_byte);
        const U32 mr_span_i4_ctor = add_span_ctor(ts_span_i4);
        const U32 mr_span_pair_ctor = add_span_ctor(ts_span_pair);
        const U32 mr_span_fn_ctor = add_span_ctor(ts_span_fn);
        const U32 mr_span_entry_ctor = add_span_ctor(ts_span_entry);
        const U32 mr_span_padded_ctor = add_span_ctor(ts_span_padded);
        const U32 mr_span_auto_ctor = add_span_ctor(ts_span_auto);
        const U32 mr_span_wrap_auto_ctor = add_span_ctor(ts_span_wrap_auto);
        const U32 mr_span_wrap_null_ctor = add_span_ctor(ts_span_wrap_null);
        const U32 mr_ro_byte_ctor = add_span_ctor(ts_ro_byte);
        const U32 mr_ro_pair_ctor = add_span_ctor(ts_ro_pair);
        const U32 mr_ro_fn_ctor = add_span_ctor(ts_ro_fn);
        const U32 mr_ro_entry_ctor = add_span_ctor(ts_ro_entry);
        const U32 mr_ro_padded_ctor = add_span_ctor(ts_ro_padded);
        const U32 mr_ro_auto_ctor = add_span_ctor(ts_ro_auto);
        const U32 mr_ro_wrap_auto_ctor = add_span_ctor(ts_ro_wrap_auto);
        const U32 mr_ro_wrap_null_ctor = add_span_ctor(ts_ro_wrap_null);

        const U32 mr_span_i4_len = add_span_len(ts_span_i4);
        const U32 mr_span_i4_item = add_span_item(ts_span_i4);
        const U32 mr_span_byte_len = add_span_len(ts_span_byte);
        const U32 mr_span_byte_item = add_span_item(ts_span_byte);
        const U32 mr_span_quad_len = add_span_len(ts_span_quad);
        const U32 mr_span_quad_item = add_span_item(ts_span_quad);
        const U32 mr_ro_i4_len = add_span_len(ts_ro_i4);
        const U32 mr_ro_i4_item = add_ro_span_item(ts_ro_i4);
        const U32 mr_ro_quad_len = add_span_len(ts_ro_quad);
        const U32 mr_ro_quad_item = add_ro_span_item(ts_ro_quad);
        const U32 mr_ro_u2_len = add_span_len(ts_ro_u2);
        const U32 mr_ro_u2_item = add_ro_span_item(ts_ro_u2);

        // MemoryExtensions.AsSpan(string) -> ReadOnlySpan<char>
        std::vector<U8> sig_as_span_str = {0x00u, 0x01u};
        push_generic_inst(sig_as_span_str, true, tr_ro_span, {{0x03u}});
        sig_as_span_str.push_back(0x0eu);
        const U32 mr_as_span_str = add_mr(tr_mem_ext, "AsSpan", sig_as_span_str);

        // MemoryMarshal.Cast<TFrom, TTo>(Span<TFrom>) -> Span<TTo>
        std::vector<U8> sig_mm_cast_span = {0x10u, 0x02u, 0x01u};
        push_generic_inst(sig_mm_cast_span, true, tr_span, {{0x1eu, 0x01u}});
        push_generic_inst(sig_mm_cast_span, true, tr_span, {{0x1eu, 0x00u}});
        const U32 mr_mm_cast_span = add_mr(tr_mem_marshal, "Cast", sig_mm_cast_span);

        // MemoryMarshal.Cast<TFrom, TTo>(ReadOnlySpan<TFrom>) -> ReadOnlySpan<TTo>
        std::vector<U8> sig_mm_cast_ro = {0x10u, 0x02u, 0x01u};
        push_generic_inst(sig_mm_cast_ro, true, tr_ro_span, {{0x1eu, 0x01u}});
        push_generic_inst(sig_mm_cast_ro, true, tr_ro_span, {{0x1eu, 0x00u}});
        const U32 mr_mm_cast_ro = add_mr(tr_mem_marshal, "Cast", sig_mm_cast_ro);

        // MethodSpecs for MemoryMarshal.Cast
        const U32 ms_cast_s_b_i = add_mspec(mr_mm_cast_span, {{0x05u}, {0x08u}});
        const U32 ms_cast_s_i_b = add_mspec(mr_mm_cast_span, {{0x08u}, {0x05u}});
        const U32 ms_cast_s_p_i = add_mspec(mr_mm_cast_span, {sig_pair, {0x08u}});
        const U32 ms_cast_s_p_q = add_mspec(mr_mm_cast_span, {sig_pair, sig_quad});
        const U32 ms_cast_s_fn_l = add_mspec(mr_mm_cast_span, {sig_fn_holder, {0x0au}});
        const U32 ms_cast_s_ent_i = add_mspec(mr_mm_cast_span, {sig_entry, {0x08u}});
        const U32 ms_cast_s_pad_i = add_mspec(mr_mm_cast_span, {sig_padded, {0x08u}});
        const U32 ms_cast_s_aut_i = add_mspec(mr_mm_cast_span, {sig_auto, {0x08u}});
        const U32 ms_cast_s_waut_i = add_mspec(mr_mm_cast_span, {sig_seq_wrap_auto, {0x08u}});
        const U32 ms_cast_s_wnul_u2 = add_mspec(mr_mm_cast_span, {sig_wrap_null_u1, {0x07u}});

        const U32 ms_cast_r_b_i = add_mspec(mr_mm_cast_ro, {{0x05u}, {0x08u}});
        const U32 ms_cast_r_p_i = add_mspec(mr_mm_cast_ro, {sig_pair, {0x08u}});
        const U32 ms_cast_r_p_q = add_mspec(mr_mm_cast_ro, {sig_pair, sig_quad});
        const U32 ms_cast_r_c_u2 = add_mspec(mr_mm_cast_ro, {{0x03u}, {0x07u}});
        const U32 ms_cast_r_fn_l = add_mspec(mr_mm_cast_ro, {sig_fn_holder, {0x0au}});
        const U32 ms_cast_r_ent_i = add_mspec(mr_mm_cast_ro, {sig_entry, {0x08u}});
        const U32 ms_cast_r_pad_i = add_mspec(mr_mm_cast_ro, {sig_padded, {0x08u}});
        const U32 ms_cast_r_aut_i = add_mspec(mr_mm_cast_ro, {sig_auto, {0x08u}});
        const U32 ms_cast_r_waut_i = add_mspec(mr_mm_cast_ro, {sig_seq_wrap_auto, {0x08u}});
        const U32 ms_cast_r_wnul_u2 = add_mspec(mr_mm_cast_ro, {sig_wrap_null_u1, {0x07u}});

        // Fields
        struct FieldRow { U16 flags; U16 name; U16 sig; };
        std::vector<FieldRow> fields;
        auto add_field = [&](U16 flags, const char* name, const std::vector<U8>& type_sig) -> U32 {
            std::vector<U8> sig = {0x06u};
            sig.insert(sig.end(), type_sig.begin(), type_sig.end());
            fields.push_back({flags, add_str(name), add_blob(sig)});
            return 0x04000000u | static_cast<U32>(fields.size());
        };
        const U32 f_entry_hash = add_field(0x0006u, "Hash", {0x08u});
        const U32 f_entry_next = add_field(0x0006u, "Next", {0x08u});
        const U32 f_entry_key = add_field(0x0006u, "Key", {0x0eu});
        const U32 f_pair_a = add_field(0x0006u, "A", {0x08u});
        const U32 f_pair_b = add_field(0x0006u, "B", {0x08u});
        const U32 f_quad_x = add_field(0x0006u, "X", {0x06u});
        const U32 f_quad_y = add_field(0x0006u, "Y", {0x06u});
        const U32 f_quad_z = add_field(0x0006u, "Z", {0x06u});
        const U32 f_quad_w = add_field(0x0006u, "W", {0x06u});
        const U32 f_padded_tag = add_field(0x0006u, "Tag", {0x05u});
        const U32 f_padded_val = add_field(0x0006u, "Value", {0x08u});
        const U32 f_auto_a = add_field(0x0006u, "A", {0x08u});
        const U32 f_auto_b = add_field(0x0006u, "B", {0x08u});
        const U32 f_fn_holder_fn = add_field(0x0006u, "Fn", sig_fn_i4_i4);
        const U32 f_byref_x = add_field(0x0006u, "X", {0x08u});
        const U32 f_small_enum_val = add_field(0x0606u, "value__", {0x05u});
        const U32 f_ref_fn_key = add_field(0x0006u, "Key", {0x0eu});
        const U32 f_ref_fn_fn = add_field(0x0006u, "Fn", sig_fn_i4_i4);
        const U32 f_fn_holder_b_fn = add_field(0x0006u, "Fn", sig_fn_i8_i8);
        const U32 f_seq_wrap_auto_x = add_field(0x0006u, "X", sig_auto);
        const U32 f_wrap_null_u1_x = add_field(0x0006u, "X", sig_null_u1);
        const U32 f_wrap_pair_a = add_field(0x0006u, "A", sig_pair);
        const U32 f_wrap_pair_b = add_field(0x0006u, "B", sig_quad);
        (void)f_padded_tag; (void)f_padded_val; (void)f_auto_a; (void)f_auto_b;
        (void)f_byref_x; (void)f_small_enum_val; (void)f_fn_holder_b_fn;
        (void)f_seq_wrap_auto_x; (void)f_wrap_null_u1_x; (void)f_wrap_pair_a; (void)f_wrap_pair_b;

        // StandAloneSigs (locals and calli)
        std::vector<U16> local_sigs;
        auto add_locals = [&](const std::vector<std::vector<U8>>& types) -> U32 {
            std::vector<U8> sig = {0x07u};
            push_cu(sig, static_cast<U32>(types.size()));
            for (const auto& t : types) sig.insert(sig.end(), t.begin(), t.end());
            local_sigs.push_back(add_blob(sig));
            return 0x11000000u | static_cast<U32>(local_sigs.size());
        };
        const U32 sig_calli_i4_i4 = [&] {
            local_sigs.push_back(add_blob({0x00u, 0x01u, 0x08u, 0x08u}));
            return 0x11000000u | static_cast<U32>(local_sigs.size());
        }();
        auto sz_sig = [](const std::vector<U8>& el) {
            std::vector<U8> b = {0x1du};
            b.insert(b.end(), el.begin(), el.end());
            return b;
        };

        // User strings
        const U32 us_alpha = add_us("alpha");
        const U32 us_beta = add_us("beta");
        const U32 us_gamma = add_us("gamma");
        const U32 us_delta = add_us("delta");
        const U32 us_bad = add_us("bad");
        const U32 us_abcd = add_us("ABCD");

        // Method body storage (starts at file offset 0x280, RVA 0x2080)
        std::vector<U8> body_bytes;
        struct MethodRow { U32 rva; U16 impl; U16 flags; U16 name; U16 sig; };
        std::vector<MethodRow> methods;
        auto push_method = [&](const char* name, const std::vector<U8>& sig,
                               const std::vector<U8>& il, U32 local_sig = 0,
                               const std::vector<CatchClause>& catches = {}) -> U32 {
            while (body_bytes.size() % 4u != 0u) body_bytes.push_back(0);
            const U32 rva = 0x2080u + static_cast<U32>(body_bytes.size());
            const U16 hdr_flags = static_cast<U16>(0x3013u | (catches.empty() ? 0u : 0x0008u));
            push_u16(body_bytes, hdr_flags);
            push_u16(body_bytes, 8u);  // maxStack
            push_u32(body_bytes, static_cast<U32>(il.size()));
            push_u32(body_bytes, local_sig);
            body_bytes.insert(body_bytes.end(), il.begin(), il.end());
            if (!catches.empty()) {
                while (body_bytes.size() % 4u != 0u) body_bytes.push_back(0);
                const U32 data_size = static_cast<U32>(4u + catches.size() * 24u);
                body_bytes.push_back(0x41u);  // EHTable | FatFormat
                body_bytes.push_back(static_cast<U8>(data_size & 0xffu));
                body_bytes.push_back(static_cast<U8>((data_size >> 8) & 0xffu));
                body_bytes.push_back(static_cast<U8>((data_size >> 16) & 0xffu));
                for (const auto& c : catches) {
                    push_u32(body_bytes, 0u);  // Catch
                    push_u32(body_bytes, c.try_off);
                    push_u32(body_bytes, c.try_len);
                    push_u32(body_bytes, c.handler_off);
                    push_u32(body_bytes, c.handler_len);
                    push_u32(body_bytes, c.class_tok);
                }
            }
            methods.push_back({rva, 0u, 0x0096u, add_str(name), add_blob(sig)});
            return 0x06000000u | static_cast<U32>(methods.size());
        };

        // 1. int Twice(int x) => x + x;
        m_twice = push_method("Twice", {0x00u, 0x01u, 0x08u, 0x08u}, {0x02u, 0x02u, 0x58u, 0x2au});
        // 2. long LongId(long x) => x;
        m_long_id = push_method("LongId", {0x00u, 0x01u, 0x0au, 0x0au}, {0x02u, 0x2au});

        // 3. CopyStructArray(int x): Entry[2] -> Entry[2] via Array.Copy(Array, Array, int)
        {
            const U32 lsig = add_locals({sz_sig(sig_entry), sz_sig(sig_entry)});
            std::vector<U8> il;
            op_i4(il, 2); op_tok(il, 0x8du, td_entry); il.push_back(0x0au);  // loc0 = new Entry[2]
            il.push_back(0x06u); op_i4(il, 0); op_tok(il, 0x8fu, td_entry);
            il.push_back(0x25u); il.push_back(0x02u); op_tok(il, 0x7du, f_entry_hash);
            il.push_back(0x25u); op_i4(il, 11); op_tok(il, 0x7du, f_entry_next);
            op_tok(il, 0x72u, us_alpha); op_tok(il, 0x7du, f_entry_key);
            il.push_back(0x06u); op_i4(il, 1); op_tok(il, 0x8fu, td_entry);
            il.push_back(0x25u); op_i4(il, 22); op_tok(il, 0x7du, f_entry_hash);
            il.push_back(0x25u); op_i4(il, 33); op_tok(il, 0x7du, f_entry_next);
            op_tok(il, 0x72u, us_gamma); op_tok(il, 0x7du, f_entry_key);
            op_i4(il, 2); op_tok(il, 0x8du, td_entry); il.push_back(0x0bu);  // loc1 = new Entry[2]
            il.push_back(0x06u); il.push_back(0x07u); op_i4(il, 2);
            op_tok(il, 0x28u, mr_array_copy3);
            // return dst[0].Hash + dst[1].Next + dst[0].Key.Length + dst[1].Key.Length * 10
            il.push_back(0x07u); op_i4(il, 0); op_tok(il, 0x8fu, td_entry); op_tok(il, 0x7bu, f_entry_hash);
            il.push_back(0x07u); op_i4(il, 1); op_tok(il, 0x8fu, td_entry); op_tok(il, 0x7bu, f_entry_next);
            il.push_back(0x58u);
            il.push_back(0x07u); op_i4(il, 0); op_tok(il, 0x8fu, td_entry); op_tok(il, 0x7bu, f_entry_key);
            op_tok(il, 0x6fu, mr_str_len); il.push_back(0x58u);
            il.push_back(0x07u); op_i4(il, 1); op_tok(il, 0x8fu, td_entry); op_tok(il, 0x7bu, f_entry_key);
            op_tok(il, 0x6fu, mr_str_len); op_i4(il, 10); il.push_back(0x5au); il.push_back(0x58u);
            il.push_back(0x2au);
            m_copy_struct_array = push_method("CopyStructArray", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }

        // 4. CopyEnumSameSize(int x): DayOfWeek[2] -> int[2] -> DayOfWeek[2]
        {
            const U32 lsig = add_locals({sz_sig(sig_dow), sz_sig({0x08u}), sz_sig(sig_dow)});
            std::vector<U8> il;
            op_i4(il, 2); op_tok(il, 0x8du, tr_dayofweek); il.push_back(0x0au);
            il.push_back(0x06u); op_i4(il, 0); il.push_back(0x02u); il.push_back(0x9eu);
            il.push_back(0x06u); op_i4(il, 1); op_i4(il, 5); il.push_back(0x9eu);
            op_i4(il, 2); op_tok(il, 0x8du, tr_int32); il.push_back(0x0bu);
            op_i4(il, 2); op_tok(il, 0x8du, tr_dayofweek); il.push_back(0x0cu);
            il.push_back(0x06u); il.push_back(0x07u); op_i4(il, 2); op_tok(il, 0x28u, mr_array_copy3);
            il.push_back(0x07u); il.push_back(0x08u); op_i4(il, 2); op_tok(il, 0x28u, mr_array_copy3);
            il.push_back(0x08u); op_i4(il, 0); il.push_back(0x94u);
            il.push_back(0x08u); op_i4(il, 1); il.push_back(0x94u);
            il.push_back(0x58u); il.push_back(0x2au);
            m_copy_enum_same = push_method("CopyEnumSameSize", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }

        // 5. CopyEnumWiden(int x): DayOfWeek[2] -> long[2] AND SmallEnum(byte)[2] -> int[2]
        {
            const U32 lsig = add_locals({sz_sig(sig_dow), sz_sig({0x0au}),
                                         sz_sig(sig_small_enum), sz_sig({0x08u})});
            std::vector<U8> il;
            op_i4(il, 2); op_tok(il, 0x8du, tr_dayofweek); il.push_back(0x0au);
            il.push_back(0x06u); op_i4(il, 0); il.push_back(0x02u); il.push_back(0x9eu);
            il.push_back(0x06u); op_i4(il, 1); op_i4(il, 6); il.push_back(0x9eu);
            op_i4(il, 2); op_tok(il, 0x8du, tr_int64); il.push_back(0x0bu);
            il.push_back(0x06u); il.push_back(0x07u); op_i4(il, 2); op_tok(il, 0x28u, mr_array_copy3);
            op_i4(il, 2); op_tok(il, 0x8du, td_small_enum); il.push_back(0x0cu);
            il.push_back(0x08u); op_i4(il, 0); op_i4(il, 200); il.push_back(0x9cu);
            il.push_back(0x08u); op_i4(il, 1); op_i4(il, 55); il.push_back(0x9cu);
            op_i4(il, 2); op_tok(il, 0x8du, tr_int32); il.push_back(0x0du);
            il.push_back(0x08u); il.push_back(0x09u); op_i4(il, 2); op_tok(il, 0x28u, mr_array_copy3);
            il.push_back(0x07u); op_i4(il, 0); il.push_back(0x96u); il.push_back(0x69u);  // (int)dst_long[0]
            il.push_back(0x07u); op_i4(il, 1); il.push_back(0x96u); il.push_back(0x69u); il.push_back(0x58u);
            il.push_back(0x09u); op_i4(il, 0); il.push_back(0x94u); il.push_back(0x58u);
            il.push_back(0x09u); op_i4(il, 1); il.push_back(0x94u); il.push_back(0x58u);
            il.push_back(0x2au);
            m_copy_enum_widen = push_method("CopyEnumWiden", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }

        // 6. CopyPrimitiveWiden(int x): byte->int, sbyte(-42)->double, ushort->char, float(1.5)->double, uint->long
        {
            const U32 lsig = add_locals({
                sz_sig({0x05u}), sz_sig({0x08u}),  // 0: byte[], 1: int[]
                sz_sig({0x04u}), sz_sig({0x0du}),  // 2: sbyte[], 3: double[]
                sz_sig({0x07u}), sz_sig({0x03u}),  // 4: ushort[], 5: char[]
                sz_sig({0x0cu}), sz_sig({0x0du}),  // 6: float[], 7: double[]
                sz_sig({0x09u}), sz_sig({0x0au})   // 8: uint[], 9: long[]
            });
            std::vector<U8> il;
            // byte[2]{250, x} -> int[2]
            op_i4(il, 2); op_tok(il, 0x8du, tr_byte); il.push_back(0x0au);
            il.push_back(0x06u); op_i4(il, 0); op_i4(il, 250); il.push_back(0x9cu);
            il.push_back(0x06u); op_i4(il, 1); il.push_back(0x02u); il.push_back(0x9cu);
            op_i4(il, 2); op_tok(il, 0x8du, tr_int32); il.push_back(0x0bu);
            il.push_back(0x06u); il.push_back(0x07u); op_i4(il, 2); op_tok(il, 0x28u, mr_array_copy3);
            // sbyte[1]{-42} -> double[1]
            op_i4(il, 1); op_tok(il, 0x8du, tr_sbyte); il.push_back(0x0cu);
            il.push_back(0x08u); op_i4(il, 0); op_i4(il, -42); il.push_back(0x9cu);
            op_i4(il, 1); op_tok(il, 0x8du, tr_double); il.push_back(0x0du);
            il.push_back(0x08u); il.push_back(0x09u); op_i4(il, 1); op_tok(il, 0x28u, mr_array_copy3);
            // ushort[1]{65} -> char[1]
            op_i4(il, 1); op_tok(il, 0x8du, tr_uint16); il.push_back(0x13u); il.push_back(4u);
            il.push_back(0x11u); il.push_back(4u); op_i4(il, 0); op_i4(il, 65); il.push_back(0x9du);
            op_i4(il, 1); op_tok(il, 0x8du, tr_char); il.push_back(0x13u); il.push_back(5u);
            il.push_back(0x11u); il.push_back(4u); il.push_back(0x11u); il.push_back(5u);
            op_i4(il, 1); op_tok(il, 0x28u, mr_array_copy3);
            // float[1]{1.5f} -> double[1]
            op_i4(il, 1); op_tok(il, 0x8du, tr_single); il.push_back(0x13u); il.push_back(6u);
            il.push_back(0x11u); il.push_back(6u); op_i4(il, 0);
            il.push_back(0x22u); push_u32(il, 0x3fc00000u);  // ldc.r4 1.5f
            il.push_back(0xa0u);
            op_i4(il, 1); op_tok(il, 0x8du, tr_double); il.push_back(0x13u); il.push_back(7u);
            il.push_back(0x11u); il.push_back(6u); il.push_back(0x11u); il.push_back(7u);
            op_i4(il, 1); op_tok(il, 0x28u, mr_array_copy3);
            // uint[1]{0x80000005u} -> long[1] (zero-extended, NOT sign-extended!)
            op_i4(il, 1); op_tok(il, 0x8du, tr_uint32); il.push_back(0x13u); il.push_back(8u);
            il.push_back(0x11u); il.push_back(8u); op_i4(il, 0);
            il.push_back(0x20u); push_u32(il, 0x80000005u); il.push_back(0x9eu);
            op_i4(il, 1); op_tok(il, 0x8du, tr_int64); il.push_back(0x13u); il.push_back(9u);
            il.push_back(0x11u); il.push_back(8u); il.push_back(0x11u); il.push_back(9u);
            op_i4(il, 1); op_tok(il, 0x28u, mr_array_copy3);
            // Sum: dst_i4[0](250) + dst_i4[1](x) + (int)dst_dbl[0](-42) + dst_char[0](65)
            //      + (int)(dst_dbl2[0] * 2.0)(3) + (int)(dst_long[0] >> 31)(1) + (int)(dst_long[0] & 0xff)(5)
            il.push_back(0x07u); op_i4(il, 0); il.push_back(0x94u);
            il.push_back(0x07u); op_i4(il, 1); il.push_back(0x94u); il.push_back(0x58u);
            il.push_back(0x09u); op_i4(il, 0); il.push_back(0x99u); il.push_back(0x69u); il.push_back(0x58u);
            il.push_back(0x11u); il.push_back(5u); op_i4(il, 0); il.push_back(0x93u); il.push_back(0x58u);
            il.push_back(0x11u); il.push_back(7u); op_i4(il, 0); il.push_back(0x99u);
            il.push_back(0x23u); push_u32(il, 0x00000000u); push_u32(il, 0x40000000u);  // 2.0
            il.push_back(0x5au); il.push_back(0x69u); il.push_back(0x58u);
            il.push_back(0x11u); il.push_back(9u); op_i4(il, 0); il.push_back(0x96u);
            op_i4(il, 31); il.push_back(0x64u); il.push_back(0x69u); il.push_back(0x58u);  // shr.un 31 -> 1
            il.push_back(0x11u); il.push_back(9u); op_i4(il, 0); il.push_back(0x96u);
            il.push_back(0x69u); op_i4(il, 0xff); il.push_back(0x5fu); il.push_back(0x58u);
            il.push_back(0x2au);
            m_copy_prim_widen = push_method("CopyPrimitiveWiden", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }

        // 7. CopyBoxInt(int x): int[2]{x, -7} -> object[2]
        {
            const U32 lsig = add_locals({sz_sig({0x08u}), sz_sig({0x1cu})});
            std::vector<U8> il;
            op_i4(il, 2); op_tok(il, 0x8du, tr_int32); il.push_back(0x0au);
            il.push_back(0x06u); op_i4(il, 0); il.push_back(0x02u); il.push_back(0x9eu);
            il.push_back(0x06u); op_i4(il, 1); op_i4(il, -7); il.push_back(0x9eu);
            op_i4(il, 2); op_tok(il, 0x8du, tr_object); il.push_back(0x0bu);
            il.push_back(0x06u); il.push_back(0x07u); op_i4(il, 2); op_tok(il, 0x28u, mr_array_copy3);
            il.push_back(0x07u); op_i4(il, 0); il.push_back(0x9au); op_tok(il, 0xa5u, tr_int32);
            il.push_back(0x07u); op_i4(il, 1); il.push_back(0x9au); op_tok(il, 0xa5u, tr_int32);
            il.push_back(0x58u); il.push_back(0x2au);
            m_copy_box_int = push_method("CopyBoxInt", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }

        // 8. CopyBoxEntry(int x): Entry[2] -> object[2] (boxes GC-ref structs!)
        {
            const U32 lsig = add_locals({sz_sig(sig_entry), sz_sig({0x1cu}), sig_entry});
            std::vector<U8> il;
            op_i4(il, 2); op_tok(il, 0x8du, td_entry); il.push_back(0x0au);
            il.push_back(0x06u); op_i4(il, 0); op_tok(il, 0x8fu, td_entry);
            il.push_back(0x25u); il.push_back(0x02u); op_tok(il, 0x7du, f_entry_hash);
            op_tok(il, 0x72u, us_beta); op_tok(il, 0x7du, f_entry_key);
            op_i4(il, 2); op_tok(il, 0x8du, tr_object); il.push_back(0x0bu);
            il.push_back(0x06u); il.push_back(0x07u); op_i4(il, 2); op_tok(il, 0x28u, mr_array_copy3);
            il.push_back(0x07u); op_i4(il, 0); il.push_back(0x9au); op_tok(il, 0xa5u, td_entry);
            il.push_back(0x0cu);
            il.push_back(0x12u); il.push_back(2u); op_tok(il, 0x7bu, f_entry_hash);
            il.push_back(0x12u); il.push_back(2u); op_tok(il, 0x7bu, f_entry_key);
            op_tok(il, 0x6fu, mr_str_len); il.push_back(0x58u); il.push_back(0x2au);
            m_copy_box_entry = push_method("CopyBoxEntry", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }

        // 9. CopyBoxNullable(int x): int?[3]{x, null, -3} -> object[3] AND -> ValueType[3]
        //    (Note: Nullable<T> derives from ValueType->Object only, NEVER IComparable!)
        {
            const U32 lsig = add_locals({sz_sig(sig_null_i4), sz_sig({0x1cu}), sz_sig(sig_vt_t)});
            std::vector<U8> il;
            op_i4(il, 3); op_tok(il, 0x8du, ts_null_i4); il.push_back(0x0au);
            il.push_back(0x06u); op_i4(il, 0); op_tok(il, 0x8fu, ts_null_i4);
            il.push_back(0x02u); op_tok(il, 0x28u, mr_null_i4_ctor);
            // element 1 remains default (null)
            il.push_back(0x06u); op_i4(il, 2); op_tok(il, 0x8fu, ts_null_i4);
            op_i4(il, -3); op_tok(il, 0x28u, mr_null_i4_ctor);
            op_i4(il, 3); op_tok(il, 0x8du, tr_object); il.push_back(0x0bu);
            op_i4(il, 3); op_tok(il, 0x8du, tr_valuetype); il.push_back(0x0cu);
            il.push_back(0x06u); il.push_back(0x07u); op_i4(il, 3); op_tok(il, 0x28u, mr_array_copy3);
            il.push_back(0x06u); il.push_back(0x08u); op_i4(il, 3); op_tok(il, 0x28u, mr_array_copy3);
            // result = unbox(obj[0]) + (obj[1]==null ? 100 : 0) + unbox(vt[2]) + (vt[1]==null ? 10 : 0)
            il.push_back(0x07u); op_i4(il, 0); il.push_back(0x9au); op_tok(il, 0xa5u, tr_int32);
            il.push_back(0x07u); op_i4(il, 1); il.push_back(0x9au); il.push_back(0x14u);
            il.push_back(0xfeu); il.push_back(0x01u); op_i4(il, 100); il.push_back(0x5au); il.push_back(0x58u);
            il.push_back(0x08u); op_i4(il, 2); il.push_back(0x9au); op_tok(il, 0xa5u, tr_int32); il.push_back(0x58u);
            il.push_back(0x08u); op_i4(il, 1); il.push_back(0x9au); il.push_back(0x14u);
            il.push_back(0xfeu); il.push_back(0x01u); op_i4(il, 10); il.push_back(0x5au); il.push_back(0x58u);
            il.push_back(0x2au);
            m_copy_box_nullable = push_method("CopyBoxNullable", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }

        // 10. CopyUnboxInt(int x): object[3]{x, -20, 30} -> int[3]
        {
            const U32 lsig = add_locals({sz_sig({0x1cu}), sz_sig({0x08u})});
            std::vector<U8> il;
            op_i4(il, 3); op_tok(il, 0x8du, tr_object); il.push_back(0x0au);
            il.push_back(0x06u); op_i4(il, 0); il.push_back(0x02u); op_tok(il, 0x8cu, tr_int32); il.push_back(0xa2u);
            il.push_back(0x06u); op_i4(il, 1); op_i4(il, -20); op_tok(il, 0x8cu, tr_int32); il.push_back(0xa2u);
            il.push_back(0x06u); op_i4(il, 2); op_i4(il, 30); op_tok(il, 0x8cu, tr_int32); il.push_back(0xa2u);
            op_i4(il, 3); op_tok(il, 0x8du, tr_int32); il.push_back(0x0bu);
            il.push_back(0x06u); il.push_back(0x07u); op_i4(il, 3); op_tok(il, 0x28u, mr_array_copy3);
            il.push_back(0x07u); op_i4(il, 0); il.push_back(0x94u);
            il.push_back(0x07u); op_i4(il, 1); il.push_back(0x94u); il.push_back(0x58u);
            il.push_back(0x07u); op_i4(il, 2); il.push_back(0x94u); il.push_back(0x58u);
            il.push_back(0x2au);
            m_copy_unbox_int = push_method("CopyUnboxInt", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }

        // 11. CopyUnboxEntry(int x): object[2]{boxed Entry, boxed Entry} -> Entry[2] (BulkMoveWithWriteBarrier!)
        {
            const U32 lsig = add_locals({sz_sig({0x1cu}), sz_sig(sig_entry), sig_entry});
            std::vector<U8> il;
            op_i4(il, 2); op_tok(il, 0x8du, tr_object); il.push_back(0x0au);
            il.push_back(0x12u); il.push_back(2u);
            il.push_back(0x25u); il.push_back(0x02u); op_tok(il, 0x7du, f_entry_hash);
            il.push_back(0x25u); op_i4(il, 9); op_tok(il, 0x7du, f_entry_next);
            op_tok(il, 0x72u, us_delta); op_tok(il, 0x7du, f_entry_key);
            il.push_back(0x06u); op_i4(il, 0); il.push_back(0x08u); op_tok(il, 0x8cu, td_entry); il.push_back(0xa2u);
            il.push_back(0x06u); op_i4(il, 1); il.push_back(0x08u); op_tok(il, 0x8cu, td_entry); il.push_back(0xa2u);
            op_i4(il, 2); op_tok(il, 0x8du, td_entry); il.push_back(0x0bu);
            il.push_back(0x06u); il.push_back(0x07u); op_i4(il, 2); op_tok(il, 0x28u, mr_array_copy3);
            il.push_back(0x07u); op_i4(il, 0); op_tok(il, 0x8fu, td_entry); op_tok(il, 0x7bu, f_entry_hash);
            il.push_back(0x07u); op_i4(il, 1); op_tok(il, 0x8fu, td_entry); op_tok(il, 0x7bu, f_entry_next);
            il.push_back(0x58u);
            il.push_back(0x07u); op_i4(il, 1); op_tok(il, 0x8fu, td_entry); op_tok(il, 0x7bu, f_entry_key);
            op_tok(il, 0x6fu, mr_str_len); il.push_back(0x58u); il.push_back(0x2au);
            m_copy_unbox_entry = push_method("CopyUnboxEntry", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }

        // 12. CopyUnboxNullable(int x): object[3]{x, null, 22} -> int?[3] (pre-filled with 999 at [1]!)
        {
            const U32 lsig = add_locals({sz_sig({0x1cu}), sz_sig(sig_null_i4)});
            std::vector<U8> il;
            op_i4(il, 3); op_tok(il, 0x8du, tr_object); il.push_back(0x0au);
            il.push_back(0x06u); op_i4(il, 0); il.push_back(0x02u); op_tok(il, 0x8cu, tr_int32); il.push_back(0xa2u);
            il.push_back(0x06u); op_i4(il, 2); op_i4(il, 22); op_tok(il, 0x8cu, tr_int32); il.push_back(0xa2u);
            op_i4(il, 3); op_tok(il, 0x8du, ts_null_i4); il.push_back(0x0bu);
            // Pre-populate dst[1] = 999 to verify null clears HasValue to false!
            il.push_back(0x07u); op_i4(il, 1); op_tok(il, 0x8fu, ts_null_i4);
            op_i4(il, 999); op_tok(il, 0x28u, mr_null_i4_ctor);
            il.push_back(0x06u); il.push_back(0x07u); op_i4(il, 3); op_tok(il, 0x28u, mr_array_copy3);
            // result = dst[0].Value + (dst[1].HasValue ? 1000 : 0) + dst[2].Value
            il.push_back(0x07u); op_i4(il, 0); op_tok(il, 0x8fu, ts_null_i4); op_tok(il, 0x28u, mr_null_i4_val);
            il.push_back(0x07u); op_i4(il, 1); op_tok(il, 0x8fu, ts_null_i4); op_tok(il, 0x28u, mr_null_i4_has);
            op_i4(il, 1000); il.push_back(0x5au); il.push_back(0x58u);
            il.push_back(0x07u); op_i4(il, 2); op_tok(il, 0x8fu, ts_null_i4); op_tok(il, 0x28u, mr_null_i4_val);
            il.push_back(0x58u); il.push_back(0x2au);
            m_copy_unbox_nullable = push_method("CopyUnboxNullable", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }

        // Helper for building a try { Array.Copy(loc0, loc1, len); loc2 = -1; } catch (Ex) { loc2 = retExpr; }
        auto emit_catch_copy = [&](const char* name, U32 lsig, const std::vector<U8>& setup_il,
                                   U32 copy_len, U32 ex_tok, const std::vector<U8>& catch_ret_il) -> U32 {
            std::vector<U8> il = setup_il;
            const U32 try_off = static_cast<U32>(il.size());
            il.push_back(0x06u); il.push_back(0x07u); op_i4(il, static_cast<std::int32_t>(copy_len));
            op_tok(il, 0x28u, mr_array_copy3);
            op_i4(il, -1); il.push_back(0x0cu);  // loc2 = -1
            il.push_back(0xdeu);
            const std::size_t leave1_pos = il.size();
            il.push_back(0u);
            const U32 try_len = static_cast<U32>(il.size() - try_off);
            const U32 h_off = static_cast<U32>(il.size());
            il.push_back(0x26u);  // pop exception
            il.insert(il.end(), catch_ret_il.begin(), catch_ret_il.end());
            il.push_back(0x0cu);  // stloc.2
            il.push_back(0xdeu);
            const std::size_t leave2_pos = il.size();
            il.push_back(0u);
            const U32 h_len = static_cast<U32>(il.size() - h_off);
            const U32 done_off = static_cast<U32>(il.size());
            il[leave1_pos] = static_cast<U8>(done_off - (leave1_pos + 1));
            il[leave2_pos] = static_cast<U8>(done_off - (leave2_pos + 1));
            il.push_back(0x08u); il.push_back(0x2au);
            return push_method(name, {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig,
                               {{try_off, try_len, h_off, h_len, ex_tok}});
        };

        // 13. CopyUnboxBadType(int x): object[2]{x, "bad"} -> int[2] -> InvalidCastException, dst[0]==x
        {
            const U32 lsig = add_locals({sz_sig({0x1cu}), sz_sig({0x08u}), {0x08u}});
            std::vector<U8> setup;
            op_i4(setup, 2); op_tok(setup, 0x8du, tr_object); setup.push_back(0x0au);
            setup.push_back(0x06u); op_i4(setup, 0); setup.push_back(0x02u); op_tok(setup, 0x8cu, tr_int32); setup.push_back(0xa2u);
            setup.push_back(0x06u); op_i4(setup, 1); op_tok(setup, 0x72u, us_bad); setup.push_back(0xa2u);
            op_i4(setup, 2); op_tok(setup, 0x8du, tr_int32); setup.push_back(0x0bu);
            std::vector<U8> ret_il;
            ret_il.push_back(0x07u); op_i4(ret_il, 0); ret_il.push_back(0x94u);
            op_i4(ret_il, 100); ret_il.push_back(0x58u);
            m_copy_unbox_bad_type = emit_catch_copy("CopyUnboxBadType", lsig, setup, 2u, tr_invalid_cast, ret_il);
        }

        // 14. CopyUnboxNullInt(int x): object[1]{null} -> int[1] -> InvalidCastException
        {
            const U32 lsig = add_locals({sz_sig({0x1cu}), sz_sig({0x08u}), {0x08u}});
            std::vector<U8> setup;
            op_i4(setup, 1); op_tok(setup, 0x8du, tr_object); setup.push_back(0x0au);
            op_i4(setup, 1); op_tok(setup, 0x8du, tr_int32); setup.push_back(0x0bu);
            std::vector<U8> ret_il;
            op_i4(ret_il, 71);
            m_copy_unbox_null_int = emit_catch_copy("CopyUnboxNullInt", lsig, setup, 1u, tr_invalid_cast, ret_il);
        }

        // 15. CopyUnboxBadNullable(int x): object[1]{"bad"} -> int?[1] -> InvalidCastException
        {
            const U32 lsig = add_locals({sz_sig({0x1cu}), sz_sig(sig_null_i4), {0x08u}});
            std::vector<U8> setup;
            op_i4(setup, 1); op_tok(setup, 0x8du, tr_object); setup.push_back(0x0au);
            setup.push_back(0x06u); op_i4(setup, 0); op_tok(setup, 0x72u, us_bad); setup.push_back(0xa2u);
            op_i4(setup, 1); op_tok(setup, 0x8du, ts_null_i4); setup.push_back(0x0bu);
            std::vector<U8> ret_il;
            op_i4(ret_il, 72);
            m_copy_unbox_bad_nullable = emit_catch_copy("CopyUnboxBadNullable", lsig, setup, 1u, tr_invalid_cast, ret_il);
        }

        // 16. CopyCovariance(int x): string[2] -> object[2] -> string[2]
        {
            const U32 lsig = add_locals({sz_sig({0x0eu}), sz_sig({0x1cu}), sz_sig({0x0eu})});
            std::vector<U8> il;
            op_i4(il, 2); op_tok(il, 0x8du, tr_string); il.push_back(0x0au);
            il.push_back(0x06u); op_i4(il, 0); op_tok(il, 0x72u, us_alpha); il.push_back(0xa2u);
            il.push_back(0x06u); op_i4(il, 1); op_tok(il, 0x72u, us_beta); il.push_back(0xa2u);
            op_i4(il, 2); op_tok(il, 0x8du, tr_object); il.push_back(0x0bu);
            op_i4(il, 2); op_tok(il, 0x8du, tr_string); il.push_back(0x0cu);
            il.push_back(0x06u); il.push_back(0x07u); op_i4(il, 2); op_tok(il, 0x28u, mr_array_copy3);
            il.push_back(0x07u); il.push_back(0x08u); op_i4(il, 2); op_tok(il, 0x28u, mr_array_copy3);
            il.push_back(0x08u); op_i4(il, 0); il.push_back(0x9au); op_tok(il, 0x6fu, mr_str_len);
            il.push_back(0x08u); op_i4(il, 1); il.push_back(0x9au); op_tok(il, 0x6fu, mr_str_len);
            il.push_back(0x58u); il.push_back(0x02u); il.push_back(0x58u); il.push_back(0x2au);
            m_copy_covariance = push_method("CopyCovariance", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }

        // 17. ListStringGrowCopy(int x): List<string> Add 5 items (grows 0->4->8 via Array.Copy on string[]),
        //     return Count * 100 + list[0].Length + list[3].Length + list[4].Length + x
        {
            const U32 lsig = add_locals({sig_list_str});
            std::vector<U8> il;
            op_tok(il, 0x73u, mr_list_str_ctor); il.push_back(0x0au);
            il.push_back(0x06u); op_tok(il, 0x72u, us_alpha); op_tok(il, 0x6fu, mr_list_str_add);
            il.push_back(0x06u); op_tok(il, 0x72u, us_beta); op_tok(il, 0x6fu, mr_list_str_add);
            il.push_back(0x06u); op_tok(il, 0x72u, us_gamma); op_tok(il, 0x6fu, mr_list_str_add);
            il.push_back(0x06u); op_tok(il, 0x72u, us_delta); op_tok(il, 0x6fu, mr_list_str_add);
            il.push_back(0x06u); op_tok(il, 0x72u, us_abcd); op_tok(il, 0x6fu, mr_list_str_add);
            il.push_back(0x06u); op_tok(il, 0x6fu, mr_list_str_count);
            op_i4(il, 100); il.push_back(0x5au);
            il.push_back(0x06u); op_i4(il, 0); op_tok(il, 0x6fu, mr_list_str_get);
            op_tok(il, 0x6fu, mr_str_len); il.push_back(0x58u);  // 5
            il.push_back(0x06u); op_i4(il, 3); op_tok(il, 0x6fu, mr_list_str_get);
            op_tok(il, 0x6fu, mr_str_len); il.push_back(0x58u);  // 5
            il.push_back(0x06u); op_i4(il, 4); op_tok(il, 0x6fu, mr_list_str_get);
            op_tok(il, 0x6fu, mr_str_len); il.push_back(0x58u);  // 4
            il.push_back(0x02u); il.push_back(0x58u);
            il.push_back(0x2au);
            m_list_string_grow = push_method("ListStringGrowCopy", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }

        // 18-24. ArrayTypeMismatchException negative controls!
        auto emit_mismatch = [&](const char* name, const std::vector<U8>& src_el, U32 src_tok,
                                 const std::vector<U8>& dst_el, U32 dst_tok, int ok_code) -> U32 {
            const U32 lsig = add_locals({sz_sig(src_el), sz_sig(dst_el), {0x08u}});
            std::vector<U8> setup;
            op_i4(setup, 2); op_tok(setup, 0x8du, src_tok); setup.push_back(0x0au);
            op_i4(setup, 2); op_tok(setup, 0x8du, dst_tok); setup.push_back(0x0bu);
            std::vector<U8> ret_il;
            op_i4(ret_il, ok_code);
            return emit_catch_copy(name, lsig, setup, 2u, tr_array_mismatch, ret_il);
        };
        m_mismatch_int_nullable = emit_mismatch("MismatchIntToNullable", {0x08u}, tr_int32, sig_null_i4, ts_null_i4, 81);
        m_mismatch_nullable_int = emit_mismatch("MismatchNullableToInt", sig_null_i4, ts_null_i4, {0x08u}, tr_int32, 82);
        m_mismatch_null_icomp = emit_mismatch("MismatchNullableToIComparable", sig_null_i4, ts_null_i4, sig_icomp_t, tr_icomparable, 88);
        m_mismatch_icomp_null = emit_mismatch("MismatchIComparableToNullable", sig_icomp_t, tr_icomparable, sig_null_i4, ts_null_i4, 89);
        m_mismatch_null_enum = emit_mismatch("MismatchNullableEnumToEnum", sig_null_dow, ts_nullable_dow, sig_enum_t, tr_enum, 90);
        m_mismatch_enum_null = emit_mismatch("MismatchEnumToNullableEnum", sig_enum_t, tr_enum, sig_null_dow, ts_nullable_dow, 91);
        m_mismatch_int_byte = emit_mismatch("MismatchIntToByte", {0x08u}, tr_int32, {0x05u}, tr_byte, 83);
        m_mismatch_bool_byte = emit_mismatch("MismatchBoolToByte", {0x02u}, tr_boolean, {0x05u}, tr_byte, 84);
        m_mismatch_fn_obj = emit_mismatch("MismatchFnToObject", sig_fn_i4_i4, ts_fn_i4_i4, {0x1cu}, tr_object, 85);
        m_mismatch_fn_diff = emit_mismatch("MismatchFnToDiffFn", sig_fn_i4_i4, ts_fn_i4_i4, sig_fn_i8_i8, ts_fn_i8_i8, 86);
        m_mismatch_fn_long = emit_mismatch("MismatchFnToLong", sig_fn_i4_i4, ts_fn_i4_i4, {0x0au}, tr_int64, 87);

        // 24b. CopyUnboxFnHolder(int x): FnHolder[2] -> object[2] -> FnHolder[2] + calli (DEFECT-W11-3-4!)
        {
            const U32 lsig = add_locals({sz_sig(sig_fn_holder), sz_sig({0x1cu}), sz_sig(sig_fn_holder)});
            std::vector<U8> il;
            op_i4(il, 2); op_tok(il, 0x8du, td_fn_holder); il.push_back(0x0au);
            il.push_back(0x06u); op_i4(il, 0); op_tok(il, 0x8fu, td_fn_holder);
            op_fe_tok(il, 0x06u, m_twice); op_tok(il, 0x7du, f_fn_holder_fn);
            il.push_back(0x06u); op_i4(il, 1); op_tok(il, 0x8fu, td_fn_holder);
            op_fe_tok(il, 0x06u, m_twice); op_tok(il, 0x7du, f_fn_holder_fn);
            op_i4(il, 2); op_tok(il, 0x8du, tr_object); il.push_back(0x0bu);
            op_i4(il, 2); op_tok(il, 0x8du, td_fn_holder); il.push_back(0x0cu);
            il.push_back(0x06u); il.push_back(0x07u); op_i4(il, 2); op_tok(il, 0x28u, mr_array_copy3);
            il.push_back(0x07u); il.push_back(0x08u); op_i4(il, 2); op_tok(il, 0x28u, mr_array_copy3);
            il.push_back(0x02u);
            il.push_back(0x08u); op_i4(il, 0); op_tok(il, 0x8fu, td_fn_holder); op_tok(il, 0x7bu, f_fn_holder_fn);
            op_tok(il, 0x29u, sig_calli_i4_i4);
            op_i4(il, 5);
            il.push_back(0x08u); op_i4(il, 1); op_tok(il, 0x8fu, td_fn_holder); op_tok(il, 0x7bu, f_fn_holder_fn);
            op_tok(il, 0x29u, sig_calli_i4_i4);
            il.push_back(0x58u); il.push_back(0x2au);
            m_copy_unbox_fn_holder = push_method("CopyUnboxFnHolder", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }

        // 24c. CopyUnboxRefAndFn(int x): RefAndFn[2] -> object[2] -> RefAndFn[2] + Key.Length + calli (DEFECT-W11-3-4!)
        {
            const U32 lsig = add_locals({sz_sig(sig_ref_and_fn), sz_sig({0x1cu}), sz_sig(sig_ref_and_fn)});
            std::vector<U8> il;
            op_i4(il, 2); op_tok(il, 0x8du, td_ref_and_fn); il.push_back(0x0au);
            il.push_back(0x06u); op_i4(il, 0); op_tok(il, 0x8fu, td_ref_and_fn);
            il.push_back(0x25u); op_tok(il, 0x72u, us_alpha); op_tok(il, 0x7du, f_ref_fn_key);
            op_fe_tok(il, 0x06u, m_twice); op_tok(il, 0x7du, f_ref_fn_fn);
            il.push_back(0x06u); op_i4(il, 1); op_tok(il, 0x8fu, td_ref_and_fn);
            il.push_back(0x25u); op_tok(il, 0x72u, us_beta); op_tok(il, 0x7du, f_ref_fn_key);
            op_fe_tok(il, 0x06u, m_twice); op_tok(il, 0x7du, f_ref_fn_fn);
            op_i4(il, 2); op_tok(il, 0x8du, tr_object); il.push_back(0x0bu);
            op_i4(il, 2); op_tok(il, 0x8du, td_ref_and_fn); il.push_back(0x0cu);
            il.push_back(0x06u); il.push_back(0x07u); op_i4(il, 2); op_tok(il, 0x28u, mr_array_copy3);
            il.push_back(0x07u); il.push_back(0x08u); op_i4(il, 2); op_tok(il, 0x28u, mr_array_copy3);
            il.push_back(0x08u); op_i4(il, 0); op_tok(il, 0x8fu, td_ref_and_fn); op_tok(il, 0x7bu, f_ref_fn_key);
            op_tok(il, 0x6fu, mr_str_len);
            il.push_back(0x08u); op_i4(il, 1); op_tok(il, 0x8fu, td_ref_and_fn); op_tok(il, 0x7bu, f_ref_fn_key);
            op_tok(il, 0x6fu, mr_str_len); il.push_back(0x58u);
            il.push_back(0x02u);
            il.push_back(0x08u); op_i4(il, 0); op_tok(il, 0x8fu, td_ref_and_fn); op_tok(il, 0x7bu, f_ref_fn_fn);
            op_tok(il, 0x29u, sig_calli_i4_i4); il.push_back(0x58u);
            op_i4(il, 3);
            il.push_back(0x08u); op_i4(il, 1); op_tok(il, 0x8fu, td_ref_and_fn); op_tok(il, 0x7bu, f_ref_fn_fn);
            op_tok(il, 0x29u, sig_calli_i4_i4); il.push_back(0x58u);
            il.push_back(0x2au);
            m_copy_unbox_ref_and_fn = push_method("CopyUnboxRefAndFn", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }

        // 24d. CopyUnboxNullFnHolder(int x): object[2]{boxed FnHolder, null} -> FnHolder?[2]
        {
            const U32 lsig = add_locals({sz_sig({0x1cu}), sz_sig(sig_null_fn), sig_fn_holder});
            std::vector<U8> il;
            op_i4(il, 2); op_tok(il, 0x8du, tr_object); il.push_back(0x0au);
            il.push_back(0x12u); il.push_back(2u); op_fe_tok(il, 0x06u, m_twice); op_tok(il, 0x7du, f_fn_holder_fn);
            il.push_back(0x06u); op_i4(il, 0); il.push_back(0x08u); op_tok(il, 0x8cu, td_fn_holder); il.push_back(0xa2u);
            op_i4(il, 2); op_tok(il, 0x8du, ts_null_fn); il.push_back(0x0bu);
            il.push_back(0x06u); il.push_back(0x07u); op_i4(il, 2); op_tok(il, 0x28u, mr_array_copy3);
            il.push_back(0x07u); op_i4(il, 0); op_tok(il, 0x8fu, ts_null_fn); op_tok(il, 0x28u, mr_null_fn_has);
            op_i4(il, 100); il.push_back(0x5au);
            il.push_back(0x07u); op_i4(il, 1); op_tok(il, 0x8fu, ts_null_fn); op_tok(il, 0x28u, mr_null_fn_has);
            op_i4(il, 1000); il.push_back(0x5au); il.push_back(0x58u);
            il.push_back(0x07u); op_i4(il, 0); op_tok(il, 0x8fu, ts_null_fn); op_tok(il, 0x28u, mr_null_fn_val);
            il.push_back(0x0cu);
            il.push_back(0x02u);
            il.push_back(0x12u); il.push_back(2u); op_tok(il, 0x7bu, f_fn_holder_fn);
            op_tok(il, 0x29u, sig_calli_i4_i4); il.push_back(0x58u);
            il.push_back(0x2au);
            m_copy_unbox_null_fn_holder = push_method("CopyUnboxNullFnHolder", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }

        // 24e-g. MXCSR-isolated primitive widening (DEFECT-W11-3-3!):
        //   CopyWidenSNaN: float[1]{sNaN 0x7f800001} -> double[1] -> quiet NaN 0x7ff8000020000000
        {
            const U32 lsig = add_locals({sz_sig({0x0cu}), sz_sig({0x0du}), {0x0au}});
            std::vector<U8> il;
            op_i4(il, 1); op_tok(il, 0x8du, tr_single); il.push_back(0x0au);
            il.push_back(0x06u); op_i4(il, 0);
            il.push_back(0x20u); push_u32(il, 0x7f800001u); op_tok(il, 0x28u, mr_bc_i322f); il.push_back(0xa0u);
            op_i4(il, 1); op_tok(il, 0x8du, tr_double); il.push_back(0x0bu);
            il.push_back(0x06u); il.push_back(0x07u); op_i4(il, 1); op_tok(il, 0x28u, mr_array_copy3);
            il.push_back(0x07u); op_i4(il, 0); il.push_back(0x99u);
            op_tok(il, 0x28u, mr_bc_d2i64); il.push_back(0x0cu);
            il.push_back(0x08u); il.push_back(0x21u); push_u32(il, 0x20000000u); push_u32(il, 0x7ff80000u);
            il.push_back(0xfeu); il.push_back(0x01u); op_i4(il, 100); il.push_back(0x5au);
            il.push_back(0x02u); il.push_back(0x58u); il.push_back(0x2au);
            m_copy_widen_snan = push_method("CopyWidenSNaN", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }
        //   CopyWidenSubnormal: float[1]{2^-149 = 0x00000001} -> double[1] -> exact 0x36a0000000000000
        {
            const U32 lsig = add_locals({sz_sig({0x0cu}), sz_sig({0x0du}), {0x0au}});
            std::vector<U8> il;
            op_i4(il, 1); op_tok(il, 0x8du, tr_single); il.push_back(0x0au);
            il.push_back(0x06u); op_i4(il, 0);
            op_i4(il, 1); op_tok(il, 0x28u, mr_bc_i322f); il.push_back(0xa0u);
            op_i4(il, 1); op_tok(il, 0x8du, tr_double); il.push_back(0x0bu);
            il.push_back(0x06u); il.push_back(0x07u); op_i4(il, 1); op_tok(il, 0x28u, mr_array_copy3);
            il.push_back(0x07u); op_i4(il, 0); il.push_back(0x99u);
            op_tok(il, 0x28u, mr_bc_d2i64); il.push_back(0x0cu);
            il.push_back(0x08u); il.push_back(0x21u); push_u32(il, 0x00000000u); push_u32(il, 0x36a00000u);
            il.push_back(0xfeu); il.push_back(0x01u); op_i4(il, 100); il.push_back(0x5au);
            il.push_back(0x02u); il.push_back(0x58u); il.push_back(0x2au);
            m_copy_widen_subnormal = push_method("CopyWidenSubnormal", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }
        //   CopyWidenRoundNearest: int[1]{0x01000001} -> float[1] (0x4b800000) AND ulong[1]{2^53+1} -> double[1] (0x4340000000000000)
        {
            const U32 lsig = add_locals({sz_sig({0x08u}), sz_sig({0x0cu}), sz_sig({0x0bu}), sz_sig({0x0du})});
            std::vector<U8> il;
            op_i4(il, 1); op_tok(il, 0x8du, tr_int32); il.push_back(0x0au);
            il.push_back(0x06u); op_i4(il, 0); il.push_back(0x20u); push_u32(il, 0x01000001u); il.push_back(0x9eu);
            op_i4(il, 1); op_tok(il, 0x8du, tr_single); il.push_back(0x0bu);
            il.push_back(0x06u); il.push_back(0x07u); op_i4(il, 1); op_tok(il, 0x28u, mr_array_copy3);
            op_i4(il, 1); op_tok(il, 0x8du, tr_uint64); il.push_back(0x0cu);
            il.push_back(0x08u); op_i4(il, 0);
            il.push_back(0x21u); push_u32(il, 0x00000001u); push_u32(il, 0x00200000u); il.push_back(0x9fu);
            op_i4(il, 1); op_tok(il, 0x8du, tr_double); il.push_back(0x0du);
            il.push_back(0x08u); il.push_back(0x09u); op_i4(il, 1); op_tok(il, 0x28u, mr_array_copy3);
            il.push_back(0x07u); op_i4(il, 0); il.push_back(0x98u);
            op_tok(il, 0x28u, mr_bc_f2i32); il.push_back(0x20u); push_u32(il, 0x4b800000u);
            il.push_back(0xfeu); il.push_back(0x01u); op_i4(il, 50); il.push_back(0x5au);
            il.push_back(0x09u); op_i4(il, 0); il.push_back(0x99u);
            op_tok(il, 0x28u, mr_bc_d2i64);
            il.push_back(0x21u); push_u32(il, 0x00000000u); push_u32(il, 0x43400000u);
            il.push_back(0xfeu); il.push_back(0x01u); op_i4(il, 50); il.push_back(0x5au);
            il.push_back(0x58u); il.push_back(0x02u); il.push_back(0x58u); il.push_back(0x2au);
            m_copy_widen_rn_even = push_method("CopyWidenRoundNearest", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }

        // 25. CastSpanPositive(int x): MemoryMarshal.Cast on Span (widen + odd tail + mutate,
        //     Pair->int, Pair->Quad same-size, int->byte, empty byte[2]->int, default(Span)->int)
        {
            const U32 lsig = add_locals({
                sz_sig({0x05u}),                 // 0: byte[]
                make_span_sig(false, {0x08u}),   // 1: Span<int>
                sz_sig(sig_pair),                // 2: Pair[]
                make_span_sig(false, {0x08u}),   // 3: Span<int> (from Pair)
                make_span_sig(false, sig_quad),  // 4: Span<Quad>
                make_span_sig(false, {0x05u}),   // 5: Span<byte> (default / from int)
                {0x08u}                          // 6: acc
            });
            std::vector<U8> il;
            // byte[6]{0x78,0x56,0x34,0x12,0xAA,0xBB} -> Cast<byte, int> -> len==1, [0]==0x12345678, mutate [0]=0x01020304
            op_i4(il, 6); op_tok(il, 0x8du, tr_byte); il.push_back(0x0au);
            il.push_back(0x06u); op_i4(il, 0); op_i4(il, 0x78); il.push_back(0x9cu);
            il.push_back(0x06u); op_i4(il, 1); op_i4(il, 0x56); il.push_back(0x9cu);
            il.push_back(0x06u); op_i4(il, 2); op_i4(il, 0x34); il.push_back(0x9cu);
            il.push_back(0x06u); op_i4(il, 3); op_i4(il, 0x12); il.push_back(0x9cu);
            il.push_back(0x06u); op_i4(il, 4); op_i4(il, 0xAA); il.push_back(0x9cu);
            il.push_back(0x06u); op_i4(il, 5); op_i4(il, 0xBB); il.push_back(0x9cu);
            il.push_back(0x06u); op_tok(il, 0x73u, mr_span_byte_ctor);
            op_tok(il, 0x28u, ms_cast_s_b_i); il.push_back(0x0bu);  // loc1 = Span<int>
            // acc = (loc1.Length == 1 && loc1[0] == 0x12345678 ? 1 : 0)
            il.push_back(0x12u); il.push_back(1u); op_tok(il, 0x28u, mr_span_i4_len);
            op_i4(il, 1); il.push_back(0xfeu); il.push_back(0x01u);
            il.push_back(0x12u); il.push_back(1u); op_i4(il, 0); op_tok(il, 0x28u, mr_span_i4_item);
            il.push_back(0x4au); op_i4(il, 0x12345678); il.push_back(0xfeu); il.push_back(0x01u);
            il.push_back(0x5fu); il.push_back(0x13u); il.push_back(6u);
            // Mutate loc1[0] = 0x01020304 + x -> verify byte[0] == (4+x)&0xff, byte[3] == 1, byte[4] == 0xAA, byte[5] == 0xBB
            il.push_back(0x12u); il.push_back(1u); op_i4(il, 0); op_tok(il, 0x28u, mr_span_i4_item);
            op_i4(il, 0x01020304); il.push_back(0x02u); il.push_back(0x58u); il.push_back(0x54u);
            il.push_back(0x11u); il.push_back(6u);
            il.push_back(0x06u); op_i4(il, 0); il.push_back(0x91u); op_i4(il, 4); il.push_back(0x02u); il.push_back(0x58u);
            il.push_back(0xfeu); il.push_back(0x01u); op_i4(il, 2); il.push_back(0x5au); il.push_back(0x58u);
            il.push_back(0x06u); op_i4(il, 4); il.push_back(0x91u); op_i4(il, 0xAA);
            il.push_back(0xfeu); il.push_back(0x01u); op_i4(il, 4); il.push_back(0x5au); il.push_back(0x58u);
            il.push_back(0x06u); op_i4(il, 5); il.push_back(0x91u); op_i4(il, 0xBB);
            il.push_back(0xfeu); il.push_back(0x01u); op_i4(il, 8); il.push_back(0x5au); il.push_back(0x58u);
            il.push_back(0x13u); il.push_back(6u);
            // Pair[2] -> Cast<Pair, int> (len 4) AND Cast<Pair, Quad> (len 2, same size!)
            op_i4(il, 2); op_tok(il, 0x8du, td_pair); il.push_back(0x0cu);
            il.push_back(0x08u); op_i4(il, 0); op_tok(il, 0x8fu, td_pair);
            il.push_back(0x25u); op_i4(il, 0x00020001); op_tok(il, 0x7du, f_pair_a);
            op_i4(il, 0x00040003); op_tok(il, 0x7du, f_pair_b);
            il.push_back(0x08u); op_tok(il, 0x73u, mr_span_pair_ctor);
            op_tok(il, 0x28u, ms_cast_s_p_i); il.push_back(0x0du);  // loc3 = Span<int>
            il.push_back(0x08u); op_tok(il, 0x73u, mr_span_pair_ctor);
            op_tok(il, 0x28u, ms_cast_s_p_q); il.push_back(0x13u); il.push_back(4u);  // loc4 = Span<Quad>
            // Check loc3.Length == 4 && loc4.Length == 2 && loc4[0].Y == 2 && loc4[0].W == 4
            il.push_back(0x11u); il.push_back(6u);
            il.push_back(0x12u); il.push_back(3u); op_tok(il, 0x28u, mr_span_i4_len);
            op_i4(il, 4); il.push_back(0xfeu); il.push_back(0x01u); op_i4(il, 16); il.push_back(0x5au); il.push_back(0x58u);
            il.push_back(0x12u); il.push_back(4u); op_tok(il, 0x28u, mr_span_quad_len);
            op_i4(il, 2); il.push_back(0xfeu); il.push_back(0x01u); op_i4(il, 32); il.push_back(0x5au); il.push_back(0x58u);
            il.push_back(0x12u); il.push_back(4u); op_i4(il, 0); op_tok(il, 0x28u, mr_span_quad_item);
            op_tok(il, 0x7bu, f_quad_y); op_i4(il, 2); il.push_back(0xfeu); il.push_back(0x01u);
            op_i4(il, 64); il.push_back(0x5au); il.push_back(0x58u);
            il.push_back(0x12u); il.push_back(4u); op_i4(il, 0); op_tok(il, 0x28u, mr_span_quad_item);
            op_tok(il, 0x7bu, f_quad_w); op_i4(il, 4); il.push_back(0xfeu); il.push_back(0x01u);
            op_i4(il, 128); il.push_back(0x5au); il.push_back(0x58u);
            il.push_back(0x13u); il.push_back(6u);
            // Narrowing Span<int>(len 2) -> Cast<int, byte> -> len == 8, byte[0] == 1
            op_i4(il, 2); op_tok(il, 0x8du, tr_int32);
            il.push_back(0x25u); op_i4(il, 0); op_i4(il, 0x04030201); il.push_back(0x9eu);
            op_tok(il, 0x73u, mr_span_i4_ctor); op_tok(il, 0x28u, ms_cast_s_i_b);
            il.push_back(0x13u); il.push_back(5u);
            il.push_back(0x11u); il.push_back(6u);
            il.push_back(0x12u); il.push_back(5u); op_tok(il, 0x28u, mr_span_byte_len);
            op_i4(il, 8); il.push_back(0xfeu); il.push_back(0x01u); op_i4(il, 256); il.push_back(0x5au); il.push_back(0x58u);
            il.push_back(0x12u); il.push_back(5u); op_i4(il, 0); op_tok(il, 0x28u, mr_span_byte_item);
            il.push_back(0x47u); op_i4(il, 1); il.push_back(0xfeu); il.push_back(0x01u);
            op_i4(il, 512); il.push_back(0x5au); il.push_back(0x58u);
            il.push_back(0x13u); il.push_back(6u);
            // default(Span<byte>) -> Cast<byte, int> -> Length == 0
            il.push_back(0x12u); il.push_back(5u); op_fe_tok(il, 0x15u, ts_span_byte);
            il.push_back(0x11u); il.push_back(5u); op_tok(il, 0x28u, ms_cast_s_b_i); il.push_back(0x0bu);
            il.push_back(0x11u); il.push_back(6u);
            il.push_back(0x12u); il.push_back(1u); op_tok(il, 0x28u, mr_span_i4_len);
            op_i4(il, 0); il.push_back(0xfeu); il.push_back(0x01u); op_i4(il, 1024); il.push_back(0x5au); il.push_back(0x58u);
            // Non-null byte[2] -> Cast<byte, int> -> Length == 0
            op_i4(il, 2); op_tok(il, 0x8du, tr_byte); op_tok(il, 0x73u, mr_span_byte_ctor);
            op_tok(il, 0x28u, ms_cast_s_b_i); il.push_back(0x0bu);
            il.push_back(0x12u); il.push_back(1u); op_tok(il, 0x28u, mr_span_i4_len);
            op_i4(il, 0); il.push_back(0xfeu); il.push_back(0x01u); op_i4(il, 2048); il.push_back(0x5au); il.push_back(0x58u);
            il.push_back(0x2au);  // Expect 0xFFF = 4095!
            m_cast_span_positive = push_method("CastSpanPositive", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }

        // 26. CastReadOnlySpanPositive(int x): MemoryMarshal.Cast on ReadOnlySpan
        //     (6B odd tail byte->int, Pair->int, Pair->Quad, default->int, byte[2]->int, "ABCD"->ushort)
        {
            const U32 lsig = add_locals({
                sz_sig({0x05u}),                 // 0: byte[]
                make_span_sig(true, {0x08u}),    // 1: ReadOnlySpan<int>
                sz_sig(sig_pair),                // 2: Pair[]
                make_span_sig(true, sig_quad),   // 3: ReadOnlySpan<Quad>
                make_span_sig(true, {0x05u}),    // 4: ReadOnlySpan<byte>
                make_span_sig(true, {0x07u}),    // 5: ReadOnlySpan<ushort>
                {0x08u}                          // 6: acc
            });
            std::vector<U8> il;
            op_i4(il, 6); op_tok(il, 0x8du, tr_byte); il.push_back(0x0au);
            il.push_back(0x06u); op_i4(il, 0); op_i4(il, 0x78); il.push_back(0x9cu);
            il.push_back(0x06u); op_i4(il, 1); op_i4(il, 0x56); il.push_back(0x9cu);
            il.push_back(0x06u); op_i4(il, 2); op_i4(il, 0x34); il.push_back(0x9cu);
            il.push_back(0x06u); op_i4(il, 3); op_i4(il, 0x12); il.push_back(0x9cu);
            il.push_back(0x06u); op_tok(il, 0x73u, mr_ro_byte_ctor);
            op_tok(il, 0x28u, ms_cast_r_b_i); il.push_back(0x0bu);
            il.push_back(0x12u); il.push_back(1u); op_tok(il, 0x28u, mr_ro_i4_len);
            op_i4(il, 1); il.push_back(0xfeu); il.push_back(0x01u);
            il.push_back(0x12u); il.push_back(1u); op_i4(il, 0); op_tok(il, 0x28u, mr_ro_i4_item);
            il.push_back(0x4au); op_i4(il, 0x12345678); il.push_back(0xfeu); il.push_back(0x01u);
            il.push_back(0x5fu); il.push_back(0x13u); il.push_back(6u);
            // Pair[1] -> ReadOnlySpan<int> (len 2) & ReadOnlySpan<Quad> (len 1)
            op_i4(il, 1); op_tok(il, 0x8du, td_pair); il.push_back(0x0cu);
            il.push_back(0x08u); op_i4(il, 0); op_tok(il, 0x8fu, td_pair);
            il.push_back(0x25u); op_i4(il, 0x00090007); op_tok(il, 0x7du, f_pair_a);
            il.push_back(0x02u); op_tok(il, 0x7du, f_pair_b);
            il.push_back(0x08u); op_tok(il, 0x73u, mr_ro_pair_ctor);
            op_tok(il, 0x28u, ms_cast_r_p_i); il.push_back(0x0bu);
            il.push_back(0x08u); op_tok(il, 0x73u, mr_ro_pair_ctor);
            op_tok(il, 0x28u, ms_cast_r_p_q); il.push_back(0x0du);
            il.push_back(0x11u); il.push_back(6u);
            il.push_back(0x12u); il.push_back(1u); op_tok(il, 0x28u, mr_ro_i4_len);
            op_i4(il, 2); il.push_back(0xfeu); il.push_back(0x01u); op_i4(il, 2); il.push_back(0x5au); il.push_back(0x58u);
            il.push_back(0x12u); il.push_back(1u); op_i4(il, 1); op_tok(il, 0x28u, mr_ro_i4_item);
            il.push_back(0x4au); il.push_back(0x02u); il.push_back(0xfeu); il.push_back(0x01u);
            op_i4(il, 4); il.push_back(0x5au); il.push_back(0x58u);
            il.push_back(0x12u); il.push_back(3u); op_tok(il, 0x28u, mr_ro_quad_len);
            op_i4(il, 1); il.push_back(0xfeu); il.push_back(0x01u); op_i4(il, 8); il.push_back(0x5au); il.push_back(0x58u);
            il.push_back(0x12u); il.push_back(3u); op_i4(il, 0); op_tok(il, 0x28u, mr_ro_quad_item);
            op_tok(il, 0x71u, td_quad); op_tok(il, 0x7bu, f_quad_y); op_i4(il, 9); il.push_back(0xfeu); il.push_back(0x01u);
            op_i4(il, 16); il.push_back(0x5au); il.push_back(0x58u);
            il.push_back(0x13u); il.push_back(6u);
            // default(ReadOnlySpan<byte>) -> Cast<byte, int> -> Length == 0
            il.push_back(0x12u); il.push_back(4u); op_fe_tok(il, 0x15u, ts_ro_byte);
            il.push_back(0x11u); il.push_back(4u); op_tok(il, 0x28u, ms_cast_r_b_i); il.push_back(0x0bu);
            il.push_back(0x11u); il.push_back(6u);
            il.push_back(0x12u); il.push_back(1u); op_tok(il, 0x28u, mr_ro_i4_len);
            op_i4(il, 0); il.push_back(0xfeu); il.push_back(0x01u); op_i4(il, 32); il.push_back(0x5au); il.push_back(0x58u);
            // byte[2] -> ReadOnlySpan<byte> -> Cast<byte, int> -> Length == 0
            op_i4(il, 2); op_tok(il, 0x8du, tr_byte); op_tok(il, 0x73u, mr_ro_byte_ctor);
            op_tok(il, 0x28u, ms_cast_r_b_i); il.push_back(0x0bu);
            il.push_back(0x12u); il.push_back(1u); op_tok(il, 0x28u, mr_ro_i4_len);
            op_i4(il, 0); il.push_back(0xfeu); il.push_back(0x01u); op_i4(il, 64); il.push_back(0x5au); il.push_back(0x58u);
            il.push_back(0x13u); il.push_back(6u);
            // "ABCD".AsSpan() -> Cast<char, ushort> -> len==4 && [0]=='A'(65) && [3]=='D'(68)
            op_tok(il, 0x72u, us_abcd); op_tok(il, 0x28u, mr_as_span_str);
            op_tok(il, 0x28u, ms_cast_r_c_u2); il.push_back(0x13u); il.push_back(5u);
            il.push_back(0x11u); il.push_back(6u);
            il.push_back(0x12u); il.push_back(5u); op_tok(il, 0x28u, mr_ro_u2_len);
            op_i4(il, 4); il.push_back(0xfeu); il.push_back(0x01u); op_i4(il, 128); il.push_back(0x5au); il.push_back(0x58u);
            il.push_back(0x12u); il.push_back(5u); op_i4(il, 0); op_tok(il, 0x28u, mr_ro_u2_item);
            il.push_back(0x49u); op_i4(il, 65); il.push_back(0xfeu); il.push_back(0x01u);
            op_i4(il, 256); il.push_back(0x5au); il.push_back(0x58u);
            il.push_back(0x12u); il.push_back(5u); op_i4(il, 3); op_tok(il, 0x28u, mr_ro_u2_item);
            il.push_back(0x49u); op_i4(il, 68); il.push_back(0xfeu); il.push_back(0x01u);
            op_i4(il, 512); il.push_back(0x5au); il.push_back(0x58u);
            il.push_back(0x2au);  // Expect 0x3FF = 1023!
            m_cast_ro_positive = push_method("CastReadOnlySpanPositive", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }

        // 27-34. Negative MemoryMarshal.Cast prepare-time rejections!
        auto emit_neg_cast = [&](const char* name, U32 arr_elem_tok, U32 span_ctor, U32 cast_ms,
                                 const std::vector<U8>& dst_span_sig, U32 dst_len_mr) -> U32 {
            const U32 lsig = add_locals({dst_span_sig});
            std::vector<U8> il;
            op_i4(il, 1); op_tok(il, 0x8du, arr_elem_tok);
            op_tok(il, 0x73u, span_ctor);
            op_tok(il, 0x28u, cast_ms); il.push_back(0x0au);
            il.push_back(0x12u); il.push_back(0u); op_tok(il, 0x28u, dst_len_mr);
            il.push_back(0x2au);
            return push_method(name, {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        };
        const U32 ts_span_i8 = add_ts(make_span_sig(false, {0x0au}));
        const U32 ts_ro_i8 = add_ts(make_span_sig(true, {0x0au}));
        const U32 mr_span_i8_len = add_span_len(ts_span_i8);
        const U32 mr_ro_i8_len = add_span_len(ts_ro_i8);
        m_neg_cast_span_fn = emit_neg_cast("NegCastSpanFn", td_fn_holder, mr_span_fn_ctor, ms_cast_s_fn_l,
                                           make_span_sig(false, {0x0au}), mr_span_i8_len);
        m_neg_cast_ro_fn = emit_neg_cast("NegCastRoFn", td_fn_holder, mr_ro_fn_ctor, ms_cast_r_fn_l,
                                         make_span_sig(true, {0x0au}), mr_ro_i8_len);
        m_neg_cast_span_entry = emit_neg_cast("NegCastSpanEntry", td_entry, mr_span_entry_ctor, ms_cast_s_ent_i,
                                              make_span_sig(false, {0x08u}), mr_span_i4_len);
        m_neg_cast_ro_entry = emit_neg_cast("NegCastRoEntry", td_entry, mr_ro_entry_ctor, ms_cast_r_ent_i,
                                            make_span_sig(true, {0x08u}), mr_ro_i4_len);
        m_neg_cast_span_padded = emit_neg_cast("NegCastSpanPadded", td_padded, mr_span_padded_ctor, ms_cast_s_pad_i,
                                               make_span_sig(false, {0x08u}), mr_span_i4_len);
        m_neg_cast_ro_padded = emit_neg_cast("NegCastRoPadded", td_padded, mr_ro_padded_ctor, ms_cast_r_pad_i,
                                             make_span_sig(true, {0x08u}), mr_ro_i4_len);
        m_neg_cast_span_auto = emit_neg_cast("NegCastSpanAuto", td_auto_pair, mr_span_auto_ctor, ms_cast_s_aut_i,
                                             make_span_sig(false, {0x08u}), mr_span_i4_len);
        m_neg_cast_ro_auto = emit_neg_cast("NegCastRoAuto", td_auto_pair, mr_ro_auto_ctor, ms_cast_r_aut_i,
                                           make_span_sig(true, {0x08u}), mr_ro_i4_len);
        const U32 ts_span_u2 = add_ts(make_span_sig(false, {0x07u}));
        const U32 mr_span_u2_len = add_span_len(ts_span_u2);
        m_neg_cast_span_wrap_auto = emit_neg_cast("NegCastSpanSeqWrapAuto", td_seq_wrap_auto, mr_span_wrap_auto_ctor,
                                                  ms_cast_s_waut_i, make_span_sig(false, {0x08u}), mr_span_i4_len);
        m_neg_cast_ro_wrap_auto = emit_neg_cast("NegCastRoSeqWrapAuto", td_seq_wrap_auto, mr_ro_wrap_auto_ctor,
                                                ms_cast_r_waut_i, make_span_sig(true, {0x08u}), mr_ro_i4_len);
        m_neg_cast_span_wrap_null = emit_neg_cast("NegCastSpanWrapNullByte", td_wrap_null_u1, mr_span_wrap_null_ctor,
                                                  ms_cast_s_wnul_u2, make_span_sig(false, {0x07u}), mr_span_u2_len);
        m_neg_cast_ro_wrap_null = emit_neg_cast("NegCastRoWrapNullByte", td_wrap_null_u1, mr_ro_wrap_null_ctor,
                                                ms_cast_r_wnul_u2, make_span_sig(true, {0x07u}), mr_ro_u2_len);

        // 35. W12-4: Array.SetValue (0x06000267 InternalSetValue) live E2E & negative controls
        // 35a. SetValIntPure(int x) & SetValLongIdxPure(int x) & SetValNullEntryPure(int x):
        //      single-shape pure plan_managed (NO lifetime / ADR-0032 frozen!) matching S00049/S00782!
        {
            const U32 lsig = add_locals({sz_sig({0x08u})});
            std::vector<U8> il;
            op_i4(il, 3); op_tok(il, 0x8du, tr_int32); il.push_back(0x0au);
            il.push_back(0x06u); il.push_back(0x02u); op_i4(il, 10); il.push_back(0x58u);
            op_tok(il, 0x8cu, tr_int32); op_i4(il, 1); op_tok(il, 0x28u, mr_array_setval_i4);
            il.push_back(0x06u); op_i4(il, 0); il.push_back(0x94u);
            il.push_back(0x06u); op_i4(il, 1); il.push_back(0x94u); il.push_back(0x58u);
            il.push_back(0x2au);
            m_setval_int_pure = push_method("SetValIntPure", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }
        {
            const U32 lsig = add_locals({sz_sig({0x08u})});
            std::vector<U8> il;
            op_i4(il, 3); op_tok(il, 0x8du, tr_int32); il.push_back(0x0au);
            il.push_back(0x06u); il.push_back(0x02u); op_i4(il, 20); il.push_back(0x58u);
            op_tok(il, 0x8cu, tr_int32); op_i4(il, 2); il.push_back(0x6au); op_tok(il, 0x28u, mr_array_setval_i8);
            il.push_back(0x06u); op_i4(il, 2); il.push_back(0x94u);
            il.push_back(0x2au);
            m_setval_long_idx_pure = push_method("SetValLongIdxPure", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }
        {
            const U32 lsig = add_locals({sz_sig(sig_entry)});
            std::vector<U8> il;
            op_i4(il, 2); op_tok(il, 0x8du, td_entry); il.push_back(0x0au);
            il.push_back(0x06u); op_i4(il, 0); op_tok(il, 0x8fu, td_entry);
            il.push_back(0x25u); op_i4(il, 11); op_tok(il, 0x7du, f_entry_hash);
            op_tok(il, 0x72u, us_alpha); op_tok(il, 0x7du, f_entry_key);
            il.push_back(0x06u); op_i4(il, 1); op_tok(il, 0x8fu, td_entry);
            il.push_back(0x25u); il.push_back(0x02u); op_tok(il, 0x7du, f_entry_hash);
            op_tok(il, 0x72u, us_beta); op_tok(il, 0x7du, f_entry_key);
            il.push_back(0x06u); il.push_back(0x14u); op_i4(il, 0); op_tok(il, 0x28u, mr_array_setval_i4);
            il.push_back(0x06u); op_i4(il, 0); op_tok(il, 0x8fu, td_entry); op_tok(il, 0x7bu, f_entry_key);
            il.push_back(0x14u); il.push_back(0xfeu); il.push_back(0x01u); op_i4(il, 100); il.push_back(0x5au);
            il.push_back(0x06u); op_i4(il, 0); op_tok(il, 0x8fu, td_entry); op_tok(il, 0x7bu, f_entry_hash); il.push_back(0x58u);
            il.push_back(0x06u); op_i4(il, 1); op_tok(il, 0x8fu, td_entry); op_tok(il, 0x7bu, f_entry_hash); il.push_back(0x58u);
            il.push_back(0x06u); op_i4(il, 1); op_tok(il, 0x8fu, td_entry); op_tok(il, 0x7bu, f_entry_key);
            op_tok(il, 0x6fu, mr_str_len); il.push_back(0x58u);
            il.push_back(0x2au);  // Expect 100 + 0 + x + 4 = x + 104
            m_setval_null_entry_pure = push_method("SetValNullEntryPure", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }
        // 35b. Single-type pure plan_managed null clears: int[], Pair[], string[], int?[]
        {
            const U32 lsig = add_locals({sz_sig({0x08u})});
            std::vector<U8> il;
            op_i4(il, 2); op_tok(il, 0x8du, tr_int32); il.push_back(0x0au);
            il.push_back(0x06u); op_i4(il, 0); op_i4(il, 99); il.push_back(0x9eu);
            il.push_back(0x06u); op_i4(il, 1); il.push_back(0x02u); il.push_back(0x9eu);
            il.push_back(0x06u); il.push_back(0x14u); op_i4(il, 0); op_tok(il, 0x28u, mr_array_setval_i4);
            il.push_back(0x06u); op_i4(il, 0); il.push_back(0x94u);
            il.push_back(0x06u); op_i4(il, 1); il.push_back(0x94u); il.push_back(0x58u); il.push_back(0x2au);
            m_setval_null_int_pure = push_method("SetValNullIntPure", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }
        {
            const U32 lsig = add_locals({sz_sig(sig_pair)});
            std::vector<U8> il;
            op_i4(il, 1); op_tok(il, 0x8du, td_pair); il.push_back(0x0au);
            il.push_back(0x06u); op_i4(il, 0); op_tok(il, 0x8fu, td_pair);
            il.push_back(0x25u); op_i4(il, 7); op_tok(il, 0x7du, f_pair_a);
            op_i4(il, 8); op_tok(il, 0x7du, f_pair_b);
            il.push_back(0x06u); il.push_back(0x14u); op_i4(il, 0); op_tok(il, 0x28u, mr_array_setval_i4);
            il.push_back(0x06u); op_i4(il, 0); op_tok(il, 0x8fu, td_pair); op_tok(il, 0x7bu, f_pair_a);
            il.push_back(0x06u); op_i4(il, 0); op_tok(il, 0x8fu, td_pair); op_tok(il, 0x7bu, f_pair_b);
            il.push_back(0x60u); il.push_back(0x02u); il.push_back(0x58u); il.push_back(0x2au);
            m_setval_null_pair_pure = push_method("SetValNullPairPure", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }
        {
            const U32 lsig = add_locals({sz_sig({0x0eu})});
            std::vector<U8> il;
            op_i4(il, 2); op_tok(il, 0x8du, tr_string); il.push_back(0x0au);
            il.push_back(0x06u); op_i4(il, 0); op_tok(il, 0x72u, us_alpha); il.push_back(0xa2u);
            il.push_back(0x06u); op_i4(il, 1); op_tok(il, 0x72u, us_beta); il.push_back(0xa2u);
            il.push_back(0x06u); il.push_back(0x14u); op_i4(il, 0); op_tok(il, 0x28u, mr_array_setval_i4);
            il.push_back(0x06u); op_i4(il, 0); il.push_back(0x9au); il.push_back(0x14u);
            il.push_back(0xfeu); il.push_back(0x01u); op_i4(il, 10); il.push_back(0x5au);
            il.push_back(0x06u); op_i4(il, 1); il.push_back(0x9au); op_tok(il, 0x6fu, mr_str_len); il.push_back(0x58u);
            il.push_back(0x02u); il.push_back(0x58u); il.push_back(0x2au);
            m_setval_null_str_pure = push_method("SetValNullStrPure", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }
        {
            const U32 lsig = add_locals({sz_sig(sig_null_i4)});
            std::vector<U8> il;
            op_i4(il, 1); op_tok(il, 0x8du, ts_null_i4); il.push_back(0x0au);
            il.push_back(0x06u); op_i4(il, 0); op_tok(il, 0x8fu, ts_null_i4);
            op_i4(il, 77); op_tok(il, 0x28u, mr_null_i4_ctor);
            il.push_back(0x06u); il.push_back(0x14u); op_i4(il, 0); op_tok(il, 0x28u, mr_array_setval_i4);
            il.push_back(0x06u); op_i4(il, 0); op_tok(il, 0x8fu, ts_null_i4);
            op_tok(il, 0x28u, mr_null_i4_has); op_i4(il, 0); il.push_back(0xfeu); il.push_back(0x01u);
            op_i4(il, 50); il.push_back(0x5au); il.push_back(0x02u); il.push_back(0x58u); il.push_back(0x2au);
            m_setval_null_nullable_pure = push_method("SetValNullNullablePure", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }
        // 35c. Single-type pure plan_managed widening & enum -> primitive
        auto emit_setval_i4_box = [&](const char* name, U32 arr_tok, const std::vector<U8>& arr_sig,
                                      const std::vector<U8>& push_box, U8 ldelem_op, bool conv_i4_ret) -> U32 {
            const U32 lsig = add_locals({sz_sig(arr_sig)});
            std::vector<U8> il;
            op_i4(il, 1); op_tok(il, 0x8du, arr_tok); il.push_back(0x0au);
            il.push_back(0x06u);
            il.insert(il.end(), push_box.begin(), push_box.end());
            op_i4(il, 0); op_tok(il, 0x28u, mr_array_setval_i4);
            il.push_back(0x06u); op_i4(il, 0); il.push_back(ldelem_op);
            if (conv_i4_ret) il.push_back(0x69u);
            il.push_back(0x02u); il.push_back(0x58u); il.push_back(0x2au);
            return push_method(name, {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        };
        m_setval_widen_byte_int = emit_setval_i4_box("SetValWidenByteInt", tr_int32, {0x08u},
            [&] { std::vector<U8> b; op_i4(b, 200); b.push_back(0xd2u); op_tok(b, 0x8cu, tr_byte); return b; }(),
            0x94u, false);
        m_setval_widen_sbyte_int = emit_setval_i4_box("SetValWidenSByteInt", tr_int32, {0x08u},
            [&] { std::vector<U8> b; op_i4(b, -5); b.push_back(0x67u); op_tok(b, 0x8cu, tr_sbyte); return b; }(),
            0x94u, false);
        m_setval_widen_senum_int = emit_setval_i4_box("SetValWidenSmallEnumInt", tr_int32, {0x08u},
            [&] { std::vector<U8> b; op_i4(b, 12); b.push_back(0xd2u); op_tok(b, 0x8cu, td_small_enum); return b; }(),
            0x94u, false);
        m_setval_same_enum_int = emit_setval_i4_box("SetValSameEnumInt", tr_int32, {0x08u},
            [&] { std::vector<U8> b; op_i4(b, 4); op_tok(b, 0x8cu, tr_dayofweek); return b; }(),
            0x94u, false);
        m_setval_widen_char_u2 = emit_setval_i4_box("SetValWidenCharU2", tr_uint16, {0x07u},
            [&] { std::vector<U8> b; op_i4(b, 65); b.push_back(0xd1u); op_tok(b, 0x8cu, tr_char); return b; }(),
            0x93u, false);
        m_setval_widen_u2_char = emit_setval_i4_box("SetValWidenU2Char", tr_char, {0x03u},
            [&] { std::vector<U8> b; op_i4(b, 66); b.push_back(0xd1u); op_tok(b, 0x8cu, tr_uint16); return b; }(),
            0x93u, false);
        m_setval_widen_u1_char = emit_setval_i4_box("SetValWidenU1Char", tr_char, {0x03u},
            [&] { std::vector<U8> b; op_i4(b, 67); b.push_back(0xd2u); op_tok(b, 0x8cu, tr_byte); return b; }(),
            0x93u, false);
        m_setval_widen_enum_i8 = emit_setval_i4_box("SetValWidenEnumI8", tr_int64, {0x0au},
            [&] { std::vector<U8> b; op_i4(b, 3); op_tok(b, 0x8cu, tr_dayofweek); return b; }(),
            0x96u, true);
        {
            const U32 lsig = add_locals({sz_sig({0x0du})});
            std::vector<U8> il;
            op_i4(il, 1); op_tok(il, 0x8du, tr_double); il.push_back(0x0au);
            il.push_back(0x06u); il.push_back(0x22u); push_u32(il, 0x40200000u);
            op_tok(il, 0x8cu, tr_single); op_i4(il, 0); op_tok(il, 0x28u, mr_array_setval_i4);
            il.push_back(0x06u); op_i4(il, 0); il.push_back(0x99u);
            il.push_back(0x23u); push_u32(il, 0u); push_u32(il, 0x40000000u);
            il.push_back(0x5au); il.push_back(0x69u); il.push_back(0x02u); il.push_back(0x58u); il.push_back(0x2au);
            m_setval_widen_f32_f64 = push_method("SetValWidenF32F64", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }
        // 35d. Single-type pure plan_managed reference & struct stores: object[], ValueType[], IComparable[], string[], Entry[], Padded[]
        {
            const U32 lsig = add_locals({sz_sig({0x1cu})});
            std::vector<U8> il;
            op_i4(il, 1); op_tok(il, 0x8du, tr_object); il.push_back(0x0au);
            il.push_back(0x06u); op_tok(il, 0x72u, us_alpha); op_i4(il, 0); op_tok(il, 0x28u, mr_array_setval_i4);
            il.push_back(0x06u); op_i4(il, 0); il.push_back(0x9au); op_tok(il, 0x74u, tr_string);
            op_tok(il, 0x6fu, mr_str_len); il.push_back(0x02u); il.push_back(0x58u); il.push_back(0x2au);
            m_setval_obj_pure = push_method("SetValObjPure", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }
        {
            const U32 lsig = add_locals({sz_sig(sig_vt_t)});
            std::vector<U8> il;
            op_i4(il, 1); op_tok(il, 0x8du, tr_valuetype); il.push_back(0x0au);
            il.push_back(0x06u); il.push_back(0x02u); op_tok(il, 0x8cu, tr_int32);
            op_i4(il, 0); op_tok(il, 0x28u, mr_array_setval_i4);
            il.push_back(0x06u); op_i4(il, 0); il.push_back(0x9au); op_tok(il, 0xa5u, tr_int32); il.push_back(0x2au);
            m_setval_vt_pure = push_method("SetValVtPure", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }
        {
            const U32 lsig = add_locals({sz_sig(sig_icomp_t)});
            std::vector<U8> il;
            op_i4(il, 1); op_tok(il, 0x8du, tr_icomparable); il.push_back(0x0au);
            il.push_back(0x06u); il.push_back(0x02u); op_tok(il, 0x8cu, tr_int32);
            op_i4(il, 0); op_tok(il, 0x28u, mr_array_setval_i4);
            il.push_back(0x06u); op_i4(il, 0); il.push_back(0x9au); op_tok(il, 0xa5u, tr_int32); il.push_back(0x2au);
            m_setval_icomp_pure = push_method("SetValICompPure", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }
        {
            const U32 lsig = add_locals({sz_sig({0x0eu})});
            std::vector<U8> il;
            op_i4(il, 1); op_tok(il, 0x8du, tr_string); il.push_back(0x0au);
            il.push_back(0x06u); op_tok(il, 0x72u, us_beta); op_i4(il, 0); op_tok(il, 0x28u, mr_array_setval_i4);
            il.push_back(0x06u); op_i4(il, 0); il.push_back(0x9au); op_tok(il, 0x6fu, mr_str_len);
            il.push_back(0x02u); il.push_back(0x58u); il.push_back(0x2au);
            m_setval_str_pure = push_method("SetValStrPure", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }
        {
            const U32 lsig = add_locals({sz_sig(sig_entry), sig_entry});
            std::vector<U8> il;
            op_i4(il, 1); op_tok(il, 0x8du, td_entry); il.push_back(0x0au);
            il.push_back(0x12u); il.push_back(1u); op_fe_tok(il, 0x15u, td_entry);
            il.push_back(0x12u); il.push_back(1u); il.push_back(0x02u); op_tok(il, 0x7du, f_entry_hash);
            il.push_back(0x12u); il.push_back(1u); op_tok(il, 0x72u, us_gamma); op_tok(il, 0x7du, f_entry_key);
            il.push_back(0x06u); il.push_back(0x07u); op_tok(il, 0x8cu, td_entry);
            op_i4(il, 0); op_tok(il, 0x28u, mr_array_setval_i4);
            il.push_back(0x06u); op_i4(il, 0); op_tok(il, 0x8fu, td_entry); op_tok(il, 0x7bu, f_entry_hash);
            il.push_back(0x06u); op_i4(il, 0); op_tok(il, 0x8fu, td_entry); op_tok(il, 0x7bu, f_entry_key);
            op_tok(il, 0x6fu, mr_str_len); il.push_back(0x58u); il.push_back(0x2au);
            m_setval_entry_pure = push_method("SetValEntryPure", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }
        {
            const U32 lsig = add_locals({sz_sig(sig_padded), sig_padded});
            std::vector<U8> il;
            op_i4(il, 1); op_tok(il, 0x8du, td_padded); il.push_back(0x0au);
            il.push_back(0x12u); il.push_back(1u); op_fe_tok(il, 0x15u, td_padded);
            il.push_back(0x12u); il.push_back(1u); op_i4(il, 13); op_tok(il, 0x7du, f_padded_tag);
            il.push_back(0x12u); il.push_back(1u); op_i4(il, 17); op_tok(il, 0x7du, f_padded_val);
            il.push_back(0x06u); il.push_back(0x07u); op_tok(il, 0x8cu, td_padded);
            op_i4(il, 0); op_tok(il, 0x28u, mr_array_setval_i4);
            il.push_back(0x06u); op_i4(il, 0); op_tok(il, 0x8fu, td_padded); op_tok(il, 0x7bu, f_padded_tag);
            il.push_back(0x06u); op_i4(il, 0); op_tok(il, 0x8fu, td_padded); op_tok(il, 0x7bu, f_padded_val);
            il.push_back(0x58u); il.push_back(0x02u); il.push_back(0x58u); il.push_back(0x2au);
            m_setval_padded_pure = push_method("SetValPaddedPure", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }
        // 35e. SetValNullablePure(int x): pure plan_managed int?[1].SetValue(x+5, 0) read via GetValueOrDefault
        {
            const U32 lsig = add_locals({sz_sig(sig_null_i4)});
            std::vector<U8> il;
            op_i4(il, 1); op_tok(il, 0x8du, ts_null_i4); il.push_back(0x0au);
            il.push_back(0x06u); il.push_back(0x02u); op_i4(il, 5); il.push_back(0x58u);
            op_tok(il, 0x8cu, tr_int32); op_i4(il, 0); op_tok(il, 0x28u, mr_array_setval_i4);
            il.push_back(0x06u); op_i4(il, 0); op_tok(il, 0x8fu, ts_null_i4); op_i4(il, -1);
            op_tok(il, 0x28u, mr_null_i4_get_def); il.push_back(0x2au);
            m_setval_nullable_pure = push_method("SetValNullablePure", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }
        // 35f. Symmetric SetValue + GetValue pure plan_managed round-trips (int[] & Entry[])
        {
            const U32 lsig = add_locals({sz_sig({0x08u})});
            std::vector<U8> il;
            op_i4(il, 1); op_tok(il, 0x8du, tr_int32); il.push_back(0x0au);
            il.push_back(0x06u); il.push_back(0x02u); op_i4(il, 31); il.push_back(0x58u);
            op_tok(il, 0x8cu, tr_int32); op_i4(il, 0); op_tok(il, 0x28u, mr_array_setval_i4);
            il.push_back(0x06u); op_i4(il, 0); op_tok(il, 0x28u, mr_array_getval_i4);
            op_tok(il, 0xa5u, tr_int32); il.push_back(0x2au);
            m_setval_rt_int = push_method("SetValRoundTripInt", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }
        {
            const U32 lsig = add_locals({sz_sig(sig_entry), sig_entry});
            std::vector<U8> il;
            op_i4(il, 1); op_tok(il, 0x8du, td_entry); il.push_back(0x0au);
            il.push_back(0x12u); il.push_back(1u); op_fe_tok(il, 0x15u, td_entry);
            il.push_back(0x12u); il.push_back(1u); il.push_back(0x02u); op_tok(il, 0x7du, f_entry_hash);
            il.push_back(0x12u); il.push_back(1u); op_tok(il, 0x72u, us_delta); op_tok(il, 0x7du, f_entry_key);
            il.push_back(0x06u); il.push_back(0x07u); op_tok(il, 0x8cu, td_entry);
            op_i4(il, 0); op_tok(il, 0x28u, mr_array_setval_i4);
            il.push_back(0x06u); op_i4(il, 0); op_tok(il, 0x28u, mr_array_getval_i4);
            op_tok(il, 0xa5u, td_entry); il.push_back(0x0bu);
            il.push_back(0x12u); il.push_back(1u); op_tok(il, 0x7bu, f_entry_hash);
            il.push_back(0x12u); il.push_back(1u); op_tok(il, 0x7bu, f_entry_key);
            op_tok(il, 0x6fu, mr_str_len); il.push_back(0x58u); il.push_back(0x2au);
            m_setval_rt_entry = push_method("SetValRoundTripEntry", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }
        // 35f2. Dynamic single-array entries for [S1]-[S7] tamper matrix (unknown value -> full dynamic branches, 06008117 dead!)
        {
            // string[1].SetValue(x == 0 ? null : (object)"alpha", 0) -> dynamic ref-array null + non-null + cast throw block!
            const U32 lsig = add_locals({sz_sig({0x0eu}), {0x1cu}});
            std::vector<U8> il;
            op_i4(il, 1); op_tok(il, 0x8du, tr_string); il.push_back(0x0au);
            il.push_back(0x02u); il.push_back(0x2cu); const std::size_t br1 = il.size(); il.push_back(0u);
            op_tok(il, 0x72u, us_alpha); il.push_back(0x0bu);
            il.push_back(0x2bu); const std::size_t br2 = il.size(); il.push_back(0u);
            const std::size_t t1 = il.size();
            il.push_back(0x14u); il.push_back(0x0bu);
            const std::size_t t2 = il.size();
            il[br1] = static_cast<U8>(t1 - (br1 + 1));
            il[br2] = static_cast<U8>(t2 - (br2 + 1));
            il.push_back(0x06u); il.push_back(0x07u); op_i4(il, 0); op_tok(il, 0x28u, mr_array_setval_i4);
            il.push_back(0x06u); op_i4(il, 0); il.push_back(0x9au); op_tok(il, 0x6fu, mr_str_len); il.push_back(0x2au);
            m_setval_dyn_str = push_method("SetValDynStr", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }
        {
            // int[1].SetValue(x == 0 ? (object)1 : (object)(byte)2, 0) -> dynamic value-array match + widen + throw blocks!
            const U32 lsig = add_locals({sz_sig({0x08u}), {0x1cu}});
            std::vector<U8> il;
            op_i4(il, 1); op_tok(il, 0x8du, tr_int32); il.push_back(0x0au);
            il.push_back(0x02u); il.push_back(0x2cu); const std::size_t br1 = il.size(); il.push_back(0u);
            op_i4(il, 2); il.push_back(0xd2u); op_tok(il, 0x8cu, tr_byte); il.push_back(0x0bu);
            il.push_back(0x2bu); const std::size_t br2 = il.size(); il.push_back(0u);
            const std::size_t t1 = il.size();
            op_i4(il, 1); op_tok(il, 0x8cu, tr_int32); il.push_back(0x0bu);
            const std::size_t t2 = il.size();
            il[br1] = static_cast<U8>(t1 - (br1 + 1));
            il[br2] = static_cast<U8>(t2 - (br2 + 1));
            il.push_back(0x06u); il.push_back(0x07u); op_i4(il, 0); op_tok(il, 0x28u, mr_array_setval_i4);
            il.push_back(0x06u); op_i4(il, 0); il.push_back(0x94u); il.push_back(0x2au);
            m_setval_dyn_int = push_method("SetValDynInt", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }
        {
            // int[1]{99}.SetValue(x == 0 ? null : (object)(byte)7, 0) -> null Sink 2 + non-null widen!
            const U32 lsig = add_locals({sz_sig({0x08u}), {0x1cu}});
            std::vector<U8> il;
            op_i4(il, 1); op_tok(il, 0x8du, tr_int32); il.push_back(0x0au);
            il.push_back(0x06u); op_i4(il, 0); op_i4(il, 99); il.push_back(0x9eu);
            il.push_back(0x02u); il.push_back(0x2cu); const std::size_t br1 = il.size(); il.push_back(0u);
            op_i4(il, 7); il.push_back(0xd2u); op_tok(il, 0x8cu, tr_byte); il.push_back(0x0bu);
            il.push_back(0x2bu); const std::size_t br2 = il.size(); il.push_back(0u);
            const std::size_t t1 = il.size();
            il.push_back(0x14u); il.push_back(0x0bu);
            const std::size_t t2 = il.size();
            il[br1] = static_cast<U8>(t1 - (br1 + 1));
            il[br2] = static_cast<U8>(t2 - (br2 + 1));
            il.push_back(0x06u); il.push_back(0x07u); op_i4(il, 0); op_tok(il, 0x28u, mr_array_setval_i4);
            il.push_back(0x06u); op_i4(il, 0); il.push_back(0x94u); il.push_back(0x2au);
            m_setval_dyn_int_null = push_method("SetValDynIntNull", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }
        {
            // Entry[1]{{99, "alpha"}}.SetValue(x == 0 ? null : (object)Entry{5, "alpha"}, 0) -> Sink 1 + Sink 6!
            const U32 lsig = add_locals({sz_sig(sig_entry), {0x1cu}, sig_entry});
            std::vector<U8> il;
            op_i4(il, 1); op_tok(il, 0x8du, td_entry); il.push_back(0x0au);
            il.push_back(0x06u); op_i4(il, 0); op_tok(il, 0x8fu, td_entry); op_i4(il, 99); op_tok(il, 0x7du, f_entry_hash);
            il.push_back(0x12u); il.push_back(2u); op_fe_tok(il, 0x15u, td_entry);
            il.push_back(0x12u); il.push_back(2u); op_i4(il, 5); op_tok(il, 0x7du, f_entry_hash);
            il.push_back(0x02u); il.push_back(0x2cu); const std::size_t br1 = il.size(); il.push_back(0u);
            il.push_back(0x08u); op_tok(il, 0x8cu, td_entry); il.push_back(0x0bu);
            il.push_back(0x2bu); const std::size_t br2 = il.size(); il.push_back(0u);
            const std::size_t t1 = il.size();
            il.push_back(0x14u); il.push_back(0x0bu);
            const std::size_t t2 = il.size();
            il[br1] = static_cast<U8>(t1 - (br1 + 1));
            il[br2] = static_cast<U8>(t2 - (br2 + 1));
            il.push_back(0x06u); il.push_back(0x07u); op_i4(il, 0); op_tok(il, 0x28u, mr_array_setval_i4);
            il.push_back(0x06u); op_i4(il, 0); op_tok(il, 0x8fu, td_entry); op_tok(il, 0x7bu, f_entry_hash); il.push_back(0x2au);
            m_setval_dyn_entry_null = push_method("SetValDynEntryNull", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }
        {
            // DayOfWeek[1].SetValue(x == 0 ? (object)42 : (object)DayOfWeek(1), 0) -> IL_0161 folded to Nop!
            const U32 lsig = add_locals({sz_sig(sig_dow), {0x1cu}});
            std::vector<U8> il;
            op_i4(il, 1); op_tok(il, 0x8du, tr_dayofweek); il.push_back(0x0au);
            il.push_back(0x02u); il.push_back(0x2cu); const std::size_t br1 = il.size(); il.push_back(0u);
            op_i4(il, 1); op_tok(il, 0x8cu, tr_dayofweek); il.push_back(0x0bu);
            il.push_back(0x2bu); const std::size_t br2 = il.size(); il.push_back(0u);
            const std::size_t t1 = il.size();
            op_i4(il, 42); op_tok(il, 0x8cu, tr_int32); il.push_back(0x0bu);
            const std::size_t t2 = il.size();
            il[br1] = static_cast<U8>(t1 - (br1 + 1));
            il[br2] = static_cast<U8>(t2 - (br2 + 1));
            il.push_back(0x06u); il.push_back(0x07u); op_i4(il, 0); op_tok(il, 0x28u, mr_array_setval_i4);
            il.push_back(0x06u); op_i4(il, 0); il.push_back(0x94u); il.push_back(0x2au);
            m_setval_dyn_enum = push_method("SetValDynEnum", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }
        // 35g. SetValWidenSNaN / Subnormal / RoundNearest (single-type pure plan_managed + MXCSR isolation!)
        {
            const U32 lsig = add_locals({sz_sig({0x0du}), {0x0au}});
            std::vector<U8> il;
            op_i4(il, 1); op_tok(il, 0x8du, tr_double); il.push_back(0x0au);
            il.push_back(0x06u); il.push_back(0x20u); push_u32(il, 0x7f800001u);
            op_tok(il, 0x28u, mr_bc_i322f); op_tok(il, 0x8cu, tr_single);
            op_i4(il, 0); op_tok(il, 0x28u, mr_array_setval_i4);
            il.push_back(0x06u); op_i4(il, 0); il.push_back(0x99u);
            op_tok(il, 0x28u, mr_bc_d2i64); il.push_back(0x0bu);
            il.push_back(0x07u); il.push_back(0x21u); push_u32(il, 0x20000000u); push_u32(il, 0x7ff80000u);
            il.push_back(0xfeu); il.push_back(0x01u); op_i4(il, 100); il.push_back(0x5au);
            il.push_back(0x02u); il.push_back(0x58u); il.push_back(0x2au);
            m_setval_widen_snan = push_method("SetValWidenSNaN", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }
        {
            const U32 lsig = add_locals({sz_sig({0x0du}), {0x0au}});
            std::vector<U8> il;
            op_i4(il, 1); op_tok(il, 0x8du, tr_double); il.push_back(0x0au);
            il.push_back(0x06u); op_i4(il, 1); op_tok(il, 0x28u, mr_bc_i322f); op_tok(il, 0x8cu, tr_single);
            op_i4(il, 0); op_tok(il, 0x28u, mr_array_setval_i4);
            il.push_back(0x06u); op_i4(il, 0); il.push_back(0x99u);
            op_tok(il, 0x28u, mr_bc_d2i64); il.push_back(0x0bu);
            il.push_back(0x07u); il.push_back(0x21u); push_u32(il, 0x00000000u); push_u32(il, 0x36a00000u);
            il.push_back(0xfeu); il.push_back(0x01u); op_i4(il, 100); il.push_back(0x5au);
            il.push_back(0x02u); il.push_back(0x58u); il.push_back(0x2au);
            m_setval_widen_subnormal = push_method("SetValWidenSubnormal", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }
        {
            const U32 lsig = add_locals({sz_sig({0x0cu})});
            std::vector<U8> il;
            op_i4(il, 1); op_tok(il, 0x8du, tr_single); il.push_back(0x0au);
            il.push_back(0x06u); il.push_back(0x20u); push_u32(il, 0x01000001u);
            op_tok(il, 0x8cu, tr_int32); op_i4(il, 0); op_tok(il, 0x28u, mr_array_setval_i4);
            il.push_back(0x06u); op_i4(il, 0); il.push_back(0x98u);
            op_tok(il, 0x28u, mr_bc_f2i32); il.push_back(0x20u); push_u32(il, 0x4b800000u);
            il.push_back(0xfeu); il.push_back(0x01u); op_i4(il, 100); il.push_back(0x5au);
            il.push_back(0x02u); il.push_back(0x58u); il.push_back(0x2au);
            m_setval_widen_rn_f32 = push_method("SetValWidenRnF32", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }
        {
            const U32 lsig = add_locals({sz_sig({0x0du})});
            std::vector<U8> il;
            op_i4(il, 1); op_tok(il, 0x8du, tr_double); il.push_back(0x0au);
            il.push_back(0x06u); il.push_back(0x21u); push_u32(il, 0x00000001u); push_u32(il, 0x00200000u);
            op_tok(il, 0x8cu, tr_uint64); op_i4(il, 0); op_tok(il, 0x28u, mr_array_setval_i4);
            il.push_back(0x06u); op_i4(il, 0); il.push_back(0x99u);
            op_tok(il, 0x28u, mr_bc_d2i64);
            il.push_back(0x21u); push_u32(il, 0x00000000u); push_u32(il, 0x43400000u);
            il.push_back(0xfeu); il.push_back(0x01u); op_i4(il, 100); il.push_back(0x5au);
            il.push_back(0x02u); il.push_back(0x58u); il.push_back(0x2au);
            m_setval_widen_rn_f64 = push_method("SetValWidenRnF64", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }
        // 35h. Exception differential tests for Array.SetValue (InvalidCast, Argument, IndexOutOfRange, ArgumentOutOfRange)
        auto emit_catch_setval = [&](const char* name, U32 arr_elem_tok, const std::vector<U8>& arr_elem_sig,
                                     const std::vector<U8>& push_val_il, const std::vector<U8>& push_idx_il,
                                     bool long_idx, U32 ex_tok, int ok_code) -> U32 {
            const U32 lsig = add_locals({sz_sig(arr_elem_sig), {0x08u}});
            std::vector<U8> il;
            op_i4(il, 2); op_tok(il, 0x8du, arr_elem_tok); il.push_back(0x0au);
            op_i4(il, -1); il.push_back(0x0bu);  // res = -1
            const U32 try_off = static_cast<U32>(il.size());
            il.push_back(0x06u);
            il.insert(il.end(), push_val_il.begin(), push_val_il.end());
            il.insert(il.end(), push_idx_il.begin(), push_idx_il.end());
            op_tok(il, 0x28u, long_idx ? mr_array_setval_i8 : mr_array_setval_i4);
            il.push_back(0xdeu);
            const std::size_t leave1_pos = il.size();
            il.push_back(0u);
            const U32 try_len = static_cast<U32>(il.size() - try_off);
            const U32 h_off = static_cast<U32>(il.size());
            il.push_back(0x26u);
            op_i4(il, ok_code); il.push_back(0x0bu);
            il.push_back(0xdeu);
            const std::size_t leave2_pos = il.size();
            il.push_back(0u);
            const U32 h_len = static_cast<U32>(il.size() - h_off);
            const U32 done_off = static_cast<U32>(il.size());
            il[leave1_pos] = static_cast<U8>(done_off - (leave1_pos + 1));
            il[leave2_pos] = static_cast<U8>(done_off - (leave2_pos + 1));
            il.push_back(0x07u); il.push_back(0x2au);
            return push_method(name, {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig,
                               {{try_off, try_len, h_off, h_len, ex_tok}});
        };
        auto idx_i4 = [](int v) { std::vector<U8> b; op_i4(b, v); return b; };
        auto box_i4_il = [&](int v, U32 tok) { std::vector<U8> b; op_i4(b, v); op_tok(b, 0x8cu, tok); return b; };
        auto str_il = [&](U32 us_tok) { std::vector<U8> b; op_tok(b, 0x72u, us_tok); return b; };
        m_setval_ex_str_int = emit_catch_setval("SetValExStrToInt", tr_int32, {0x08u}, str_il(us_bad), idx_i4(0), false, tr_invalid_cast, 201);
        m_setval_ex_byte_null_i4 = emit_catch_setval("SetValExByteToNullI4", ts_null_i4, sig_null_i4,
            [&] { std::vector<U8> b; op_i4(b, 7); b.push_back(0xd2u); op_tok(b, 0x8cu, tr_byte); return b; }(),
            idx_i4(0), false, tr_invalid_cast, 202);
        m_setval_ex_int_enum = emit_catch_setval("SetValExIntToEnum", tr_dayofweek, sig_dow, box_i4_il(3, tr_int32), idx_i4(0), false, tr_invalid_cast, 203);
        m_setval_ex_int_null_enum = emit_catch_setval("SetValExIntToNullEnum", ts_null_dow, sig_null_dow, box_i4_il(3, tr_int32), idx_i4(0), false, tr_invalid_cast, 204);
        m_setval_ex_enum_null_i4 = emit_catch_setval("SetValExEnumToNullI4", ts_null_i4, sig_null_i4, box_i4_il(3, tr_dayofweek), idx_i4(0), false, tr_invalid_cast, 205);
        m_setval_ex_obj_str = emit_catch_setval("SetValExObjToStr", tr_string, {0x0eu},
            [&] { std::vector<U8> b; op_tok(b, 0x73u, mr_obj_ctor); return b; }(),
            idx_i4(0), false, tr_invalid_cast, 206);
        m_setval_ex_int_str = emit_catch_setval("SetValExIntToStr", tr_string, {0x0eu}, box_i4_il(1, tr_int32), idx_i4(0), false, tr_invalid_cast, 207);
        m_setval_ex_long_int = emit_catch_setval("SetValExLongToInt", tr_int32, {0x08u},
            [&] { std::vector<U8> b; op_i4(b, 1); b.push_back(0x6au); op_tok(b, 0x8cu, tr_int64); return b; }(),
            idx_i4(0), false, tr_arg_ex, 208);
        m_setval_ex_sbyte_uint = emit_catch_setval("SetValExSByteToUInt", tr_uint32, {0x09u},
            [&] { std::vector<U8> b; op_i4(b, -5); b.push_back(0x67u); op_tok(b, 0x8cu, tr_sbyte); return b; }(),
            idx_i4(0), false, tr_arg_ex, 209);
        m_setval_ex_bool_int = emit_catch_setval("SetValExBoolToInt", tr_int32, {0x08u}, box_i4_il(1, tr_boolean), idx_i4(0), false, tr_arg_ex, 210);
        m_setval_ex_double_float = emit_catch_setval("SetValExDoubleToFloat", tr_single, {0x0cu},
            [&] { std::vector<U8> b; b.push_back(0x23u); push_u32(b, 0u); push_u32(b, 0x3ff80000u); op_tok(b, 0x8cu, tr_double); return b; }(),
            idx_i4(0), false, tr_arg_ex, 211);
        m_setval_ex_oob_neg = emit_catch_setval("SetValExOobNeg", tr_int32, {0x08u}, box_i4_il(1, tr_int32), idx_i4(-1), false, tr_idx_oor_ex, 212);
        m_setval_ex_oob_hi = emit_catch_setval("SetValExOobHi", tr_int32, {0x08u}, box_i4_il(1, tr_int32), idx_i4(2), false, tr_idx_oor_ex, 213);
        m_setval_ex_long_oob = emit_catch_setval("SetValExLongOob", tr_int32, {0x08u}, box_i4_il(1, tr_int32),
            [&] { std::vector<U8> b; b.push_back(0x21u); push_u32(b, 0u); push_u32(b, 0x00000100u); return b; }(),
            true, tr_arg_oor_ex, 214);

        // 35i. Prepare-time negative controls: FnHolder[] & Nullable<FnHolder>[] MUST refuse Array.SetValue!
        {
            const U32 lsig = add_locals({sz_sig(sig_fn_holder), sig_fn_holder});
            std::vector<U8> il;
            op_i4(il, 1); op_tok(il, 0x8du, td_fn_holder); il.push_back(0x0au);
            il.push_back(0x12u); il.push_back(1u); op_fe_tok(il, 0x15u, td_fn_holder);
            il.push_back(0x06u); il.push_back(0x07u); op_tok(il, 0x8cu, td_fn_holder);
            op_i4(il, 0); op_tok(il, 0x28u, mr_array_setval_i4);
            op_i4(il, 0); il.push_back(0x2au);
            m_neg_setval_fn_holder = push_method("NegSetValFnHolder", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }
        {
            const U32 lsig = add_locals({sz_sig(sig_fn_holder)});
            std::vector<U8> il;
            op_i4(il, 1); op_tok(il, 0x8du, td_fn_holder); il.push_back(0x0au);
            il.push_back(0x06u); il.push_back(0x14u); op_i4(il, 0); op_tok(il, 0x28u, mr_array_setval_i4);
            op_i4(il, 0); il.push_back(0x2au);
            m_neg_setval_null_fn = push_method("NegSetValNullFnHolder", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }
        {
            const U32 lsig = add_locals({sz_sig(sig_null_fn)});
            std::vector<U8> il;
            op_i4(il, 1); op_tok(il, 0x8du, ts_null_fn); il.push_back(0x0au);
            il.push_back(0x06u); il.push_back(0x14u); op_i4(il, 0); op_tok(il, 0x28u, mr_array_setval_i4);
            op_i4(il, 0); il.push_back(0x2au);
            m_neg_setval_nullable_fn = push_method("NegSetValNullableFnHolder", {0x00u, 0x01u, 0x08u, 0x08u}, il, lsig);
        }

        // TypeDefs
        struct TypeDefRow { U32 flags; U16 name; U16 ns; U16 extends; U16 fl; U16 ml; };
        const U16 vt_ext = static_cast<U16>(tdr_coded(tr_valuetype));
        const U16 enum_ext = static_cast<U16>(tdr_coded(tr_enum));
        const U16 obj_ext = static_cast<U16>(tdr_coded(tr_object));
        const std::vector<TypeDefRow> types = {
            {0x00000000u, add_str("<Module>"), 0u, 0u, 1u, 1u},
            {0x00000109u, add_str("Entry"), s_ns, vt_ext, 1u, 1u},
            {0x00000109u, add_str("Pair"), s_ns, vt_ext, 4u, 1u},
            {0x00000109u, add_str("Quad"), s_ns, vt_ext, 6u, 1u},
            {0x00000109u, add_str("Padded"), s_ns, vt_ext, 10u, 1u},
            {0x00000101u, add_str("AutoPair"), s_ns, vt_ext, 12u, 1u},
            {0x00000109u, add_str("FnHolder"), s_ns, vt_ext, 14u, 1u},
            {0x00000109u, add_str("ByRefHolder"), s_ns, vt_ext, 15u, 1u},
            {0x00000101u, add_str("SmallEnum"), s_ns, enum_ext, 16u, 1u},
            {0x00000109u, add_str("RefAndFn"), s_ns, vt_ext, 17u, 1u},
            {0x00000109u, add_str("FnHolderB"), s_ns, vt_ext, 19u, 1u},
            {0x00000109u, add_str("SeqWrapAuto"), s_ns, vt_ext, 20u, 1u},
            {0x00000109u, add_str("WrapNullableByte"), s_ns, vt_ext, 21u, 1u},
            {0x00000109u, add_str("WrapPair"), s_ns, vt_ext, 22u, 1u},
            {0x00000181u, add_str("Harness"), s_ns, obj_ext, 24u, 1u},
        };
        (void)f_quad_x; (void)f_quad_z;

        // CustomAttribute: IsByRefLikeAttribute on ByRefHolder (TypeDef row 8 -> HasCustomAttribute = (8<<5)|3)
        const U16 ca_blob = add_blob({0x01u, 0x00u, 0x00u, 0x00u});

        // Metadata stream layout
        std::vector<U8> md;
        auto put = [&](U32 pos, U32 val, U32 width = 4u) {
            for (U32 i = 0; i < width; ++i) md[pos + i] = static_cast<U8>(val >> (8u * i));
        };
        auto app = [&](U32 val, U32 width = 4u) {
            const auto pos = static_cast<U32>(md.size());
            md.resize(pos + width);
            put(pos, val, width);
        };
        auto app64 = [&](U64 val) {
            app(static_cast<U32>(val), 4u);
            app(static_cast<U32>(val >> 32), 4u);
        };
        auto align4 = [&] { while (md.size() % 4u != 0u) md.push_back(0); };

        md.resize(28u, 0u);
        put(0, 0x424a5342u);
        put(4, 1u, 2u);
        put(6, 1u, 2u);
        put(12, 8u);
        md[16] = 'v'; md[17] = '4'; md[18] = '.'; md[19] = '0';
        put(26, 5u, 2u);

        auto add_stream = [&](const char* name) -> U32 {
            const auto pos = static_cast<U32>(md.size());
            md.resize(pos + 8u, 0u);
            while (*name) md.push_back(static_cast<U8>(*name++));
            md.push_back(0u);
            align4();
            return pos;
        };
        const U32 h_til = add_stream("#~");
        const U32 h_str = add_stream("#Strings");
        const U32 h_blb = add_stream("#Blob");
        const U32 h_gds = add_stream("#GUID");
        const U32 h_us = add_stream("#US");
        auto close_stream = [&](U32 hdr, U32 start) {
            align4();
            put(hdr, start);
            put(hdr + 4u, static_cast<U32>(md.size()) - start);
        };

        const U32 til_start = static_cast<U32>(md.size());
        app(0u, 4u);
        app(0x01000002u, 4u);
        constexpr U64 valid_mask = (U64{1} << 0) | (U64{1} << 1) | (U64{1} << 2) |
                                   (U64{1} << 4) | (U64{1} << 6) | (U64{1} << 10) |
                                   (U64{1} << 12) | (U64{1} << 17) | (U64{1} << 27) |
                                   (U64{1} << 32) | (U64{1} << 35) | (U64{1} << 43);
        app64(valid_mask);
        app64(0u);
        app(1u);
        app(static_cast<U32>(type_refs.size()));
        app(static_cast<U32>(types.size()));
        app(static_cast<U32>(fields.size()));
        app(static_cast<U32>(methods.size()));
        app(static_cast<U32>(member_refs.size()));
        app(1u);                                        // 12: CustomAttribute
        app(static_cast<U32>(local_sigs.size()));       // 17: StandAloneSig
        app(static_cast<U32>(type_specs.size()));       // 27: TypeSpec
        app(1u);                                        // 32: Assembly
        app(1u);                                        // 35: AssemblyRef
        app(static_cast<U32>(ms_rows.size()));          // 43: MethodSpec

        // 0: Module
        app(0u, 2u); app(s_mod, 2u); app(1u, 2u); app(0u, 2u); app(0u, 2u);
        // 1: TypeRef
        for (const auto& tr : type_refs) {
            app(tr.scope, 2u); app(tr.name, 2u); app(tr.ns, 2u);
        }
        // 2: TypeDef
        for (const auto& td : types) {
            app(td.flags, 4u); app(td.name, 2u); app(td.ns, 2u);
            app(td.extends, 2u); app(td.fl, 2u); app(td.ml, 2u);
        }
        // 4: Field
        for (const auto& f : fields) {
            app(f.flags, 2u); app(f.name, 2u); app(f.sig, 2u);
        }
        // 6: MethodDef
        for (const auto& m : methods) {
            app(m.rva, 4u); app(m.impl, 2u); app(m.flags, 2u);
            app(m.name, 2u); app(m.sig, 2u); app(1u, 2u);
        }
        // 10: MemberRef
        for (const auto& mr : member_refs) {
            app(mr.parent, 2u); app(mr.name, 2u); app(mr.sig, 2u);
        }
        // 12: CustomAttribute (ByRefHolder -> IsByRefLikeAttribute::.ctor)
        app((8u << 5) | 3u, 2u);
        app(((mr_byref_attr_ctor & 0x00ffffffu) << 3) | 3u, 2u);
        app(ca_blob, 2u);
        // 17: StandAloneSig
        for (const auto sig : local_sigs) app(sig, 2u);
        // 27: TypeSpec
        for (const auto sig : type_specs) app(sig, 2u);
        // 32: Assembly
        app(0x8004u, 4u); app(1u, 2u); app(0u, 2u); app(0u, 2u); app(0u, 2u);
        app(0u, 4u); app(0u, 2u); app(s_asm, 2u); app(0u, 2u);
        // 35: AssemblyRef (System.Private.CoreLib)
        app(c_maj, 2u); app(c_min, 2u); app(c_bld, 2u); app(c_rev, 2u);
        app(0u, 4u); app(c_pkt, 2u); app(s_core, 2u); app(0u, 2u); app(0u, 2u);
        // 43: MethodSpec
        for (const auto& ms : ms_rows) {
            app(ms.method, 2u); app(ms.inst, 2u);
        }
        close_stream(h_til, til_start);

        const U32 str_start = static_cast<U32>(md.size());
        md.insert(md.end(), strings.begin(), strings.end());
        close_stream(h_str, str_start);

        const U32 blb_start = static_cast<U32>(md.size());
        md.insert(md.end(), blobs.begin(), blobs.end());
        close_stream(h_blb, blb_start);

        const U32 guid_start = static_cast<U32>(md.size());
        for (U32 i = 0; i < 16u; ++i) md.push_back(static_cast<U8>(0x51u + i));
        close_stream(h_gds, guid_start);

        const U32 us_start = static_cast<U32>(md.size());
        md.insert(md.end(), us.begin(), us.end());
        close_stream(h_us, us_start);

        // Size .text section cleanly to accommodate all bodies + metadata
        const U32 body_end = 0x280u + static_cast<U32>(body_bytes.size());
        const U32 md_file_off = (body_end + 0x1ffu) & ~0x1ffu;
        const U32 md_rva = 0x2000u + (md_file_off - 0x200u);
        const U32 text_file_size = ((md_file_off - 0x200u + static_cast<U32>(md.size()) + 0x1ffu) & ~0x1ffu);
        const U32 image_size = ((0x2000u + text_file_size + 0x1fffu) & ~0x1fffu);

        pe.assign(0x200u + text_file_size, 0u);
        auto w = [&](U32 off, U32 val, U32 width = 4u) {
            for (U32 i = 0; i < width; ++i) pe[off + i] = static_cast<U8>(val >> (8u * i));
        };
        w(0, 0x5a4du, 2u);
        w(60, 0x80u, 4u);
        w(0x80, 0x4550u, 4u);
        w(0x84, 0x014cu, 2u);
        w(0x86, 1u, 2u);
        w(0x94, 224u, 2u);
        w(0x96, 0x2002u, 2u);
        constexpr U32 opt = 0x98u;
        w(opt + 0, 0x010bu, 2u);
        w(opt + 32, 0x2000u, 4u);
        w(opt + 36, 0x0200u, 4u);
        w(opt + 56, image_size, 4u);
        w(opt + 60, 0x0200u, 4u);
        w(opt + 92, 16u, 4u);
        w(opt + 96 + 14 * 8, 0x2000u, 4u);
        w(opt + 96 + 14 * 8 + 4, 72u, 4u);
        constexpr U32 sec = opt + 224u;
        std::memcpy(pe.data() + sec, ".text", 5);
        w(sec + 8, text_file_size, 4u);
        w(sec + 12, 0x2000u, 4u);
        w(sec + 16, text_file_size, 4u);
        w(sec + 20, 0x0200u, 4u);
        w(sec + 36, 0x60000020u, 4u);
        constexpr U32 cli = 0x200u;
        w(cli + 0, 72u, 4u);
        w(cli + 4, 2u, 2u);
        w(cli + 6, 5u, 2u);
        w(cli + 8, md_rva, 4u);
        w(cli + 12, static_cast<U32>(md.size()), 4u);
        w(cli + 16, 1u, 4u);

        std::memcpy(pe.data() + 0x280u, body_bytes.data(), body_bytes.size());
        std::memcpy(pe.data() + md_file_off, md.data(), md.size());
    }
};

// Section 1: W11-3A element assignability, fold_assignment, prove_assignment (all 6 bodies), 0x1b boxing refusal.
void test_w11_3a_unit_and_tamper(const types::BindingScope& scope, const AssignCastAssembly& fx) {
    types::InstantiationTable table(scope);
    const auto entry_m = table.entry({0, fx.m_twice});
    const auto array_t = table.core_type("Array");
    const auto obj_t = table.primitive(0x1cu);
    const auto str_t = table.primitive(0x0eu);
    const auto i4_t = table.primitive(0x08u);
    const auto u1_t = table.primitive(0x05u);
    const auto i8_t = table.primitive(0x0au);
    const auto vt_t = table.core_type("ValueType");
    const auto enum_t = table.core_type("Enum");
    const auto icomp_t = table.core_type("IComparable");
    const auto dow_t = table.core_type("DayOfWeek");
    const auto null_i4_t = table.bind_type(entry_m, fx.ts_nullable_i4);
    const auto null_dow_t = table.bind_type(entry_m, fx.ts_nullable_dow);
    const auto entry_t = table.bind_type(entry_m, fx.t_entry);
    const auto fn_holder_t = table.bind_type(entry_m, fx.t_fn_holder);
    const auto fn_holder_b_t = table.bind_type(entry_m, fx.t_fn_holder_b);
    const auto fn_a_t = table.function_pointer(i4_t, {i4_t});
    const auto fn_b_t = table.function_pointer(i8_t, {i8_t});

    // 1.1 array_element_can_cast truth table (DEFECT-W11-3-2: Nullable<T> NEVER unwraps to interfaces/Enum!)
    check(array_element_can_cast(table, i4_t, i4_t), "int -> int");
    check(!array_element_can_cast(table, i4_t, null_i4_t), "int -> int? MUST be false");
    check(!array_element_can_cast(table, null_i4_t, i4_t), "int? -> int MUST be false");
    check(array_element_can_cast(table, i4_t, obj_t), "int -> object");
    check(array_element_can_cast(table, i4_t, vt_t), "int -> ValueType");
    check(array_element_can_cast(table, i4_t, icomp_t), "int -> IComparable");
    check(!array_element_can_cast(table, i4_t, str_t), "int -> string false");
    check(array_element_can_cast(table, null_i4_t, obj_t), "int? -> object");
    check(array_element_can_cast(table, null_i4_t, vt_t), "int? -> ValueType");
    check(!array_element_can_cast(table, null_i4_t, icomp_t), "int? -> IComparable MUST be false (.NET 10)");
    check(!array_element_can_cast(table, null_dow_t, enum_t), "DayOfWeek? -> Enum MUST be false (.NET 10)");
    check(array_element_can_cast(table, null_dow_t, vt_t), "DayOfWeek? -> ValueType");
    check(!array_element_can_cast(table, null_i4_t, str_t), "int? -> string false");
    check(!array_element_can_cast(table, obj_t, i4_t), "object -> int false (value target)");
    check(!array_element_can_cast(table, obj_t, null_i4_t), "object -> int? false (value target)");
    check(array_element_can_cast(table, str_t, obj_t), "string -> object");
    check(!array_element_can_cast(table, obj_t, str_t), "object -> string false");
    check(array_element_can_cast(table, fn_a_t, fn_a_t), "fnA -> fnA");
    check(!array_element_can_cast(table, fn_a_t, fn_b_t), "fnA -> fnB false");
    check(!array_element_can_cast(table, fn_a_t, obj_t), "fnA -> object false");
    check(!array_element_can_cast(table, obj_t, fn_a_t), "object -> fnA false");
    check(!array_element_can_cast(table, fn_a_t, i8_t), "fnA -> long false");
    check(maybe_array(table, {Kind::Ref, table.szarray(str_t)}) == Fact{FactKind::MaybeArray, 0u, str_t},
          "maybe_array admits sealed 0x0e System.String[]");
    check(maybe_array(table, {Kind::Ref, table.szarray(obj_t)}).kind == FactKind::Unknown,
          "maybe_array still refuses unsealed object[]");

    // 1.2 fold_assignment truth table on CanAssignArrayType (06000265)
    const auto classify_m = table.declared_method(array_t, kCanAssignArrayType);
    ir::ManagedBinding call{};
    call.symbol = classify_m;
    call.value = {Kind::I32, table.method(classify_m).result};
    call.parameters.assign(2u, {Kind::Ref, array_t});
    auto predict = [&](types::TypeId a, types::TypeId b) {
        const Fact args[2] = {{FactKind::Array, 2, a}, {FactKind::Array, 2, b}};
        return fold_assignment(table, call, args, 2u);
    };
    check(predict(entry_t, entry_t) == Fact{FactKind::I32, 0u}, "Entry[] -> Entry[] == SimpleCopy");
    check(predict(dow_t, i4_t) == Fact{FactKind::I32, 0u}, "DayOfWeek[] -> int[] == SimpleCopy");
    check(predict(i4_t, dow_t) == Fact{FactKind::I32, 0u}, "int[] -> DayOfWeek[] == SimpleCopy");
    check(predict(i4_t, null_i4_t) == Fact{FactKind::I32, 1u}, "int[] -> int?[] MUST be CannotAssign(1)");
    check(predict(null_i4_t, i4_t) == Fact{FactKind::I32, 1u}, "int?[] -> int[] MUST be CannotAssign(1)");
    check(predict(fn_a_t, fn_a_t) == Fact{FactKind::I32, 0u}, "fnA[] -> fnA[] == SimpleCopy");
    check(predict(fn_a_t, fn_b_t) == Fact{FactKind::I32, 1u}, "fnA[] -> fnB[] == CannotAssign(1)");
    check(predict(fn_a_t, obj_t) == Fact{FactKind::I32, 1u}, "fnA[] -> object[] == CannotAssign(1)");
    check(predict(obj_t, fn_a_t) == Fact{FactKind::I32, 1u}, "object[] -> fnA[] == CannotAssign(1)");
    check(predict(obj_t, str_t) == Fact{FactKind::I32, 2u}, "object[] -> string[] == MustCast(2)");
    check(predict(i4_t, obj_t) == Fact{FactKind::I32, 3u}, "int[] -> object[] == MustBox(3)");
    check(predict(null_i4_t, obj_t) == Fact{FactKind::I32, 3u}, "int?[] -> object[] == MustBox(3)");
    check(predict(null_i4_t, vt_t) == Fact{FactKind::I32, 3u}, "int?[] -> ValueType[] == MustBox(3)");
    check(predict(vt_t, null_i4_t) == Fact{FactKind::I32, 4u}, "ValueType[] -> int?[] == MustUnbox(4)");
    check(predict(null_i4_t, icomp_t) == Fact{FactKind::I32, 1u}, "int?[] -> IComparable[] MUST be CannotAssign(1)");
    check(predict(icomp_t, null_i4_t) == Fact{FactKind::I32, 1u}, "IComparable[] -> int?[] MUST be CannotAssign(1)");
    check(predict(null_dow_t, enum_t) == Fact{FactKind::I32, 1u}, "DayOfWeek?[] -> Enum[] MUST be CannotAssign(1)");
    check(predict(enum_t, null_dow_t) == Fact{FactKind::I32, 1u}, "Enum[] -> DayOfWeek?[] MUST be CannotAssign(1)");
    check(predict(obj_t, i4_t) == Fact{FactKind::I32, 4u}, "object[] -> int[] == MustUnbox(4)");
    check(predict(obj_t, null_i4_t) == Fact{FactKind::I32, 4u}, "object[] -> int?[] == MustUnbox(4)");
    check(predict(u1_t, i4_t) == Fact{FactKind::I32, 5u}, "byte[] -> int[] == MustPrimitiveWiden(5)");
    check(predict(dow_t, i8_t) == Fact{FactKind::I32, 5u}, "DayOfWeek[] -> long[] == MustPrimitiveWiden(5)");
    const Fact unk_args[2] = {{FactKind::Array, 2, i4_t}, {}};
    check(!fold_assignment(table, call, unk_args, 2u).has_value(), "unknown array stays dynamic");

    // 1.3 prove_assignment on 0265, 0282, 0283, 0284, 0285 + 0x1b boxing refusal on 0266
    const auto unbox_m = table.declared_method(array_t, kCopyUnboxEach);
    const auto box_m = table.declared_method(array_t, kCopyBoxEach);
    const auto cast_m = table.declared_method(array_t, kCopyCastEach);
    const auto widen_m = table.declared_method(array_t, kCopyPrimitiveWiden);
    const auto getval_m = table.declared_method(array_t, kInternalGetValue);

    const auto p_cls = prove_assignment(table, classify_m, table.locals(classify_m), {{}, {}});
    const auto p_unbox = prove_assignment(table, unbox_m, table.locals(unbox_m), {{}, {}, {}, {}, {}});
    const auto p_box = prove_assignment(table, box_m, table.locals(box_m), {{}, {}, {}, {}, {}});
    const auto p_cast = prove_assignment(table, cast_m, table.locals(cast_m), {{}, {}, {}, {}, {}});
    const auto p_widen = prove_assignment(table, widen_m, table.locals(widen_m), {{}, {}, {}, {}, {}});
    check(p_cls.local(0).has_value() && p_cls.local(3).has_value() && !p_cls.local(4).has_value(), "0265 locals");
    check(p_unbox.local(0) == ValueType{Kind::I32, table.primitive(0x09u)} && !p_unbox.local(1).has_value(),
          "0282 loc.0 projected as TypeId");
    check(p_box.local(0) == ValueType{Kind::Ref, array_t} && !p_box.local(1).has_value(), "0283 loc.0");
    check(p_cast.local(0) == ValueType{Kind::Ref, array_t} && !p_cast.local(1).has_value(), "0284 loc.0");
    check(!p_widen.local(0).has_value(), "0285 has no projected locals");

    expect_failure([&] {
        (void)prove_assignment(table, getval_m, table.locals(getval_m),
                               {{FactKind::Array, 2, fn_a_t}, {}});
    }, Error::Unsupported, "0x1b boxing in 0x06000266 must reject");

    // 1.4 valid_assignment_site + valid_array_get_value_site + validate_restricted_site tamper matrix
    auto build_site = [](ir::ManagedBinding b, U32 off) {
        ir::ManagedSite s{};
        s.op = ManagedOp::Call;
        s.il_offset = off;
        s.binding = std::move(b);
        if (s.binding.owner.kind != Kind::Void) {
            s.binding.parameters.insert(s.binding.parameters.begin(), s.binding.owner);
            s.binding.owner = {};
            s.binding.receiver_type = 0;
        }
        s.result = s.binding.value;
        s.count = static_cast<U32>(s.binding.parameters.size());
        for (U32 i = 0; i < s.count; ++i) {
            if (s.binding.parameters[i].kind == Kind::Ref || s.binding.parameters[i].kind == Kind::ByRef) {
                s.roots.push_back({i, s.binding.parameters[i]});
            }
        }
        return s;
    };

    const auto s_cls_cast = build_site(p_cls.binding(ManagedOp::Call, 0x06008173u, 0x38u).value(), 0x38u);
    const auto s_unbox_null = build_site(p_unbox.binding(ManagedOp::Call, 0x060080a9u, 0x52u).value(), 0x52u);
    const auto s_unbox_raw = build_site(p_unbox.binding(ManagedOp::Call, 0x06008114u, 0x7du).value(), 0x7du);
    const auto s_box_elem = build_site(p_box.binding(ManagedOp::Call, 0x0600811au, 0x3du).value(), 0x3du);
    const auto s_widen_call = build_site(p_widen.binding(ManagedOp::Call, 0x060088aau, 0x55u).value(), 0x55u);

    check(valid_assignment_site(table, classify_m, s_cls_cast), "0265 CanCast valid");
    check(valid_assignment_site(table, unbox_m, s_unbox_null), "0282 UnboxNullable valid");
    check(valid_assignment_site(table, unbox_m, s_unbox_raw), "0282 BoxedRawData valid");
    check(valid_array_get_value_site(table, box_m, s_box_elem), "0283 BoxArrayElement valid");
    check(valid_assignment_site(table, widen_m, s_widen_call), "0285 PrimitiveWiden valid");
    validate_restricted_site(table, classify_m, s_cls_cast);
    validate_restricted_site(table, unbox_m, s_unbox_null);
    validate_restricted_site(table, box_m, s_box_elem);
    validate_restricted_site(table, widen_m, s_widen_call);

    // Tampers: wrong caller, wrong offset, missing root, bad flag, BoxArrayElement offset swap
    check(!valid_assignment_site(table, entry_m, s_cls_cast), "user caller rejected");
    check(!valid_assignment_site(table, cast_m, s_unbox_null), "cross-helper UnboxNullable rejected");
    check(!valid_assignment_site(table, box_m, s_widen_call), "cross-helper PrimitiveWiden rejected");
    check(!valid_array_get_value_site(table, box_m, [&] { auto b = s_box_elem; b.il_offset = 0x4cu; return b; }()),
          "0283 BoxArrayElement at 0x4c rejected");
    check(!valid_array_get_value_site(table, getval_m, s_box_elem),
          "0266 BoxArrayElement at 0x3d rejected");
    {
        auto no_root = s_widen_call;
        no_root.roots.clear();
        check(!valid_assignment_site(table, widen_m, no_root), "missing root rejected");
        expect_failure([&] { validate_restricted_site(table, widen_m, no_root); },
                       Error::Unsupported, "validate_restricted_site rejects missing root");
    }
    {
        auto bad_off = s_unbox_raw;
        bad_off.il_offset = 0x7eu;
        check(!valid_assignment_site(table, unbox_m, bad_off), "wrong offset rejected");
    }
    {
        auto bad_flag = s_cls_cast;
        bad_flag.binding.writes_receiver = true;
        check(!valid_assignment_site(table, classify_m, bad_flag), "bad flag rejected");
    }
    // !plan.instances static AOT refusal for ArrayAssignmentQuery
    {
        prepare::CallPlan plan{};
        plan.entry = classify_m;
        plan.instances = nullptr;
        plan.types = {{array_t, 0, 0, false}};
        prepare::PlannedMethod pm{};
        pm.id = classify_m;
        pm.owner = array_t;
        pm.definition = table.method(classify_m).definition;
        pm.checked.argument_count = 2;
        pm.checked.local_count = 0;
        pm.checked.slot_count = 3;
        pm.checked.returns_value = true;
        auto site_copy = s_cls_cast;
        site_copy.source = 0;
        site_copy.destination = 2;
        site_copy.count = 2;
        pm.checked.sites.push_back(std::move(site_copy));
        pm.checked.instructions.push_back({Op::Managed, 0, 0, 2, 0x38u});
        pm.checked.instructions.push_back({Op::Ret, 2, 0, 0, 0x39u});
        pm.checked.blocks.push_back({0, 2, 0});
        plan.methods.push_back(std::move(pm));
        vm::StaticState statics;
        expect_failure([&] { (void)runtime::compile_calls(plan, statics); },
                       Error::Unsupported, "!plan.instances must refuse ArrayAssignmentQuery");
    }

    // 1.5 DEFECT-W11-3-1 [E3]: source-only Query::ReferenceView (0282 IL_001a, 0284 IL_000d) MUST return .read_only()
    {
        types::LayoutTable layouts(table);
        vm::ManagedHeap heap(table, layouts);
        vm::CallStack stack(1, 4);
        vm::ManagedValues values(stack, heap.heap());
        stack.enter({unbox_m, kCopyUnboxEach, 4, 0}, nullptr, 0);
        values.push();
        const auto str_arr = heap.allocate(table.szarray(str_t), 2);
        const auto full = values.view(vm::ManagedAccess::elements(heap.heap(), str_arr, 0, 2));
        const auto s_unbox_rv = build_site(p_unbox.binding(ManagedOp::Call, 0x2b000029u, 0x1au).value(), 0x1au);
        const auto s_cast_rv_src = build_site(p_cast.binding(ManagedOp::Call, 0x2b000029u, 0x0du).value(), 0x0du);
        for (const auto& rv_site : {s_unbox_rv, s_cast_rv_src}) {
            values.set_address(0, full);
            execute_assignment_query(rv_site, values, heap, layouts);
            const auto out = values.address(0);
            check(!out.writable_storage(), "source-only ReferenceView MUST be read-only");
            expect_failure([&] { out.store_reference(heap.allocate(obj_t)); },
                           Error::Unsupported, "writing through source-only ReferenceView MUST trap");
        }
        auto bad_rv_off = s_unbox_rv;
        bad_rv_off.il_offset = 0x99u;
        values.set_address(0, full);
        expect_failure([&] { execute_assignment_query(bad_rv_off, values, heap, layouts); },
                       Error::Unsupported, "ReferenceView at unrecognized offset MUST reject");

        // DEFECT-W11-3-4: same_typed_function_elements Box -> Array exact-type & negative controls
        const auto fn_arr = heap.allocate(table.szarray(fn_holder_t), 2);
        const auto fn_box_ok = heap.allocate(fn_holder_t);
        const auto fn_box_bad = heap.allocate(fn_holder_b_t);
        const auto dst_elems = values.view(vm::ManagedAccess::elements(heap.heap(), fn_arr, 0, 2));
        const auto src_ok = values.view(vm::ManagedAccess::payload(heap.heap(), fn_box_ok)).read_only();
        const auto src_bad = values.view(vm::ManagedAccess::payload(heap.heap(), fn_box_bad)).read_only();
        const auto stride = layouts.storage(fn_holder_t).size_bytes();
        check(dst_elems.same_typed_function_elements(src_ok, stride),
              "same-type Box(FnHolder) -> aligned Array(FnHolder) allowed");
        check(dst_elems.advance(stride).same_typed_function_elements(src_ok, stride),
              "same-type Box(FnHolder) -> element[1] allowed");
        check(!dst_elems.same_typed_function_elements(src_bad, stride),
              "cross-type Box(FnHolderB) -> Array(FnHolder) MUST reject");
        check(!dst_elems.same_typed_function_elements(src_ok, stride / 2u),
              "partial Box -> Array function move MUST reject");
        check(!dst_elems.advance(1).same_typed_function_elements(src_ok, stride),
              "misaligned Box -> Array function move MUST reject");
    }

    // 1.6 DEFECT-W11-3-1 [E1]/[E2]/[E4]: publication-time consumer-chain anti-tamper on 0284, 0283, 0282!
    {
        // [E1]: Replacing IL_0043 ChkCastAny with ManagedOp::Copy in 0x06000284 MUST be rejected by compile_lifetime
        types::InstantiationTable t2(scope);
        auto plan = prepare::plan_managed_lifetime(t2, t2.entry({0, fx.m_copy_covariance}), {}, {}, {}, {true, false}, false);
        bool found_0284 = false;
        for (auto& pm : plan.methods) {
            if (pm.definition.token != kCopyCastEach) continue;
            found_0284 = true;
            for (auto& s : pm.checked.sites) {
                if (s.il_offset == 0x43u) {
                    s.op = ManagedOp::Copy;
                    s.binding = {};
                    s.input_facts.clear();
                    s.source += 1u;
                    s.count = 1u;
                    for (auto& ins : pm.checked.instructions) {
                        if (ins.op == Op::Managed && ins.il_offset == 0x43u) {
                            ins.x = s.source;
                            ins.z = 1u;
                        }
                    }
                }
            }
        }
        check(found_0284, "0x06000284 present in CopyCovariance plan");
        vm::StaticState statics;
        expect_failure([&] { (void)runtime::compile_lifetime(plan, statics); },
                       Error::Unsupported, "[E1] tampering ChkCastAny in 0x06000284 MUST reject");
    }
    {
        // [E2]: Replacing IL_003d BoxArrayElement with ManagedOp::Copy in 0x06000283 MUST reject
        types::InstantiationTable t2(scope);
        auto plan = prepare::plan_managed_lifetime(t2, t2.entry({0, fx.m_copy_box_int}), {}, {}, {}, {true, false}, false);
        bool found_0283 = false;
        for (auto& pm : plan.methods) {
            if (pm.definition.token != kCopyBoxEach) continue;
            found_0283 = true;
            for (auto& s : pm.checked.sites) {
                if (s.il_offset == 0x3du) {
                    s.op = ManagedOp::Copy;
                    s.binding = {};
                    s.input_facts.clear();
                    s.count = 1u;
                    for (auto& ins : pm.checked.instructions) {
                        if (ins.op == Op::Managed && ins.il_offset == 0x3du) {
                            ins.z = 1u;
                        }
                    }
                }
            }
        }
        check(found_0283, "0x06000283 present in CopyBoxInt plan");
        vm::StaticState statics;
        expect_failure([&] { (void)runtime::compile_lifetime(plan, statics); },
                       Error::Unsupported, "[E2] tampering BoxArrayElement in 0x06000283 MUST reject");
    }
    {
        // [E4]: Tampering IL_0065 Beq / IL_0078 Brfalse in 0x06000282 MUST reject
        types::InstantiationTable t2(scope);
        auto plan = prepare::plan_managed_lifetime(t2, t2.entry({0, fx.m_copy_unbox_int}), {}, {}, {}, {true, false}, false);
        bool found_0282 = false;
        for (auto& pm : plan.methods) {
            if (pm.definition.token != kCopyUnboxEach) continue;
            found_0282 = true;
            for (auto& ins : pm.checked.instructions) {
                if (ins.op == Op::Beq && ins.il_offset == 0x65u) {
                    ins.op = Op::Br;
                    ins.x = 0;
                    ins.y = 0;
                }
            }
        }
        check(found_0282, "0x06000282 present in CopyUnboxInt plan");
        vm::StaticState statics;
        expect_failure([&] { (void)runtime::compile_lifetime(plan, statics); },
                       Error::Unsupported, "[E4] bypassing Beq in 0x06000282 MUST reject");
    }
}

// Section 2: W11-3B MemoryMarshal.Cast layouts, site validators, readonly_bytes::verify, and runtime permissions.
void test_w11_3b_unit_and_tamper(const types::BindingScope& scope, const AssignCastAssembly& fx) {
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    const auto entry_m = table.entry({0, fx.m_twice});
    const auto u1_t = table.primitive(0x05u);
    const auto i4_t = table.primitive(0x08u);
    const auto i8_t = table.primitive(0x0au);
    const auto r8_t = table.primitive(0x0du);
    const auto str_t = table.primitive(0x0eu);
    const auto dow_t = table.core_type("DayOfWeek");
    const auto null_i4_t = table.bind_type(entry_m, fx.ts_nullable_i4);
    const auto null_u1_t = table.bind_type(entry_m, fx.ts_nullable_u1);
    const auto pair_t = table.bind_type(entry_m, fx.t_pair);
    const auto quad_t = table.bind_type(entry_m, fx.t_quad);
    const auto entry_t = table.bind_type(entry_m, fx.t_entry);
    const auto padded_t = table.bind_type(entry_m, fx.t_padded);
    const auto auto_t = table.bind_type(entry_m, fx.t_auto_pair);
    const auto fn_holder_t = table.bind_type(entry_m, fx.t_fn_holder);
    const auto byref_t = table.bind_type(entry_m, fx.t_byref_holder);
    const auto small_enum_t = table.bind_type(entry_m, fx.t_small_enum);
    const auto seq_wrap_auto_t = table.bind_type(entry_m, fx.t_seq_wrap_auto);
    const auto wrap_null_u1_t = table.bind_type(entry_m, fx.t_wrap_null_u1);
    const auto wrap_pair_t = table.bind_type(entry_m, fx.t_wrap_pair);
    const auto fn_ptr_t = table.function_pointer(i4_t, {i4_t});

    // 2.1 valid_span_cast_layouts positive & negative matrix (incl. DEFECT-W11-3-5 recursive checks!)
    check(valid_span_cast_layouts(table, layouts, u1_t, i4_t), "byte -> int valid");
    check(valid_span_cast_layouts(table, layouts, pair_t, i4_t), "Pair -> int valid");
    check(valid_span_cast_layouts(table, layouts, pair_t, quad_t), "Pair -> Quad valid");
    check(valid_span_cast_layouts(table, layouts, wrap_pair_t, i4_t), "nested Sequential WrapPair -> int valid");
    check(valid_span_cast_layouts(table, layouts, dow_t, r8_t), "DayOfWeek -> double valid");
    check(valid_span_cast_layouts(table, layouts, small_enum_t, u1_t), "SmallEnum -> byte valid");
    check(!valid_span_cast_layouts(table, layouts, fn_holder_t, i8_t), "FnHolder MUST reject");
    check(!valid_span_cast_layouts(table, layouts, i8_t, fn_holder_t), "to FnHolder MUST reject");
    check(!valid_span_cast_layouts(table, layouts, entry_t, i4_t), "Entry (GC ref) MUST reject");
    check(!valid_span_cast_layouts(table, layouts, padded_t, i4_t), "Padded struct MUST reject");
    check(!valid_span_cast_layouts(table, layouts, auto_t, i4_t), "AutoLayout struct MUST reject");
    check(!valid_span_cast_layouts(table, layouts, seq_wrap_auto_t, i4_t), "SeqWrapAuto (nested Auto) MUST reject");
    check(!valid_span_cast_layouts(table, layouts, i4_t, seq_wrap_auto_t), "to SeqWrapAuto MUST reject");
    check(!valid_span_cast_layouts(table, layouts, null_u1_t, table.primitive(0x07u)), "Nullable<byte> MUST reject");
    check(!valid_span_cast_layouts(table, layouts, wrap_null_u1_t, table.primitive(0x07u)), "WrapNullableByte MUST reject");
    check(!valid_span_cast_layouts(table, layouts, byref_t, i4_t), "ByRefLike struct MUST reject");
    check(!valid_span_cast_layouts(table, layouts, null_i4_t, i4_t), "Nullable<int> MUST reject");
    check(!valid_span_cast_layouts(table, layouts, str_t, i4_t), "string MUST reject");
    check(!valid_span_cast_layouts(table, layouts, fn_ptr_t, i8_t), "0x1b fnptr MUST reject");

    // 2.2 Instantiate 06007bb2 (Span) and 06007bb3 (ReadOnlySpan) directly & test validators/tampers
    const auto core_img = *scope.core_library();
    const auto mm_def = scope.find_type(core_img, "System.Runtime.InteropServices", "MemoryMarshal");
    const auto mm_owner = table.bind_type_in(table.core_type("Object"), mm_def.token);
    const auto cast_rw = table.instantiate_method(mm_owner, kMemoryMarshalCastSpan, {u1_t, i4_t});
    const auto cast_ro = table.instantiate_method(mm_owner, kMemoryMarshalCastRo, {u1_t, i4_t});
    check(span_cast_caller(table, cast_rw, false) && !span_cast_caller(table, cast_rw, true), "06007bb2 role");
    check(span_cast_caller(table, cast_ro, true) && !span_cast_caller(table, cast_ro, false), "06007bb3 role");
    check(borrowed_span_return_kind(table, cast_ro) == SpanReturnKind::FromEmbedded,
          "06007bb3 returns SpanReturnKind::FromEmbedded");

    const auto as_sym_rw = table.bind_method(cast_rw, 0x2b00010cu);
    const auto as_sym_ro = table.bind_method(cast_ro, 0x2b00010cu);
    const auto getref_sym = table.bind_method(cast_ro, 0x2b00029fu);
    ir::ManagedSite s_rw{};
    s_rw.op = ManagedOp::Call;
    s_rw.il_offset = 0x65u;
    s_rw.count = 1u;
    s_rw.binding.symbol = as_sym_rw;
    s_rw.binding.service = static_cast<U32>(Service::ReinterpretByRef);
    s_rw.binding.parameters = {{Kind::ByRef, u1_t}};
    s_rw.result = s_rw.binding.value = {Kind::ByRef, i4_t};
    s_rw.roots = {{0u, {Kind::ByRef, u1_t}}};

    ir::ManagedSite s_ro{};
    s_ro.op = ManagedOp::Call;
    s_ro.il_offset = 0x64u;
    s_ro.count = 1u;
    s_ro.binding.symbol = as_sym_ro;
    s_ro.binding.service = static_cast<U32>(Service::ReadonlyBytes);
    s_ro.binding.parameters = {{Kind::ByRef, u1_t}};
    s_ro.result = s_ro.binding.value = {Kind::ByRef, i4_t};
    s_ro.roots = {{0u, {Kind::ByRef, u1_t}}};

    check(valid_span_cast_site(table, cast_rw, s_rw), "valid 06007bb2 site");
    check(valid_span_cast_site(table, cast_ro, s_ro), "valid 06007bb3 site");
    validate_restricted_site(table, cast_rw, s_rw);
    validate_restricted_site(table, cast_ro, s_ro);

    // Cross-swap tampers: 06007bb3 service/offset into 06007bb2 and vice versa, missing root, user caller
    check(!valid_span_cast_site(table, cast_ro, s_rw), "06007bb2 site rejected in 06007bb3");
    check(!valid_span_cast_site(table, cast_rw, s_ro), "06007bb3 site rejected in 06007bb2");
    check(!valid_span_cast_site(table, entry_m, s_rw), "user caller rejected");
    // Publication-time defense-in-depth (DEFECT-W11-3-5): forged Cast<FnHolder/SeqWrapAuto/WrapNullableByte, ...>
    // rejected directly by valid_span_cast_site & validate_restricted_site even without LayoutTable!
    for (const auto bad_t : {fn_holder_t, entry_t, auto_t, seq_wrap_auto_t, wrap_null_u1_t, null_u1_t}) {
        const auto bad_cast = table.instantiate_method(mm_owner, kMemoryMarshalCastSpan, {bad_t, i8_t});
        const auto bad_as = table.bind_method(bad_cast, 0x2b00010cu);
        ir::ManagedSite bad_s{};
        bad_s.op = ManagedOp::Call;
        bad_s.il_offset = 0x65u;
        bad_s.count = 1u;
        bad_s.binding.symbol = bad_as;
        bad_s.binding.service = static_cast<U32>(Service::ReinterpretByRef);
        bad_s.binding.parameters = {{Kind::ByRef, bad_t}};
        bad_s.result = bad_s.binding.value = {Kind::ByRef, i8_t};
        bad_s.roots = {{0u, {Kind::ByRef, bad_t}}};
        check(!valid_span_cast_site(table, bad_cast, bad_s),
              "valid_span_cast_site rejects bad type at publication time");
        expect_failure([&] { validate_restricted_site(table, bad_cast, bad_s); },
                       Error::Unsupported, "validate_restricted_site rejects forged bad Span Cast");
    }
    {
        auto bad_svc = s_ro;
        bad_svc.binding.service = static_cast<U32>(Service::ReinterpretByRef);
        check(!valid_span_cast_site(table, cast_ro, bad_svc), "mutable ReinterpretByRef rejected in 06007bb3");
        expect_failure([&] { validate_restricted_site(table, cast_ro, bad_svc); },
                       Error::Unsupported, "validate_restricted_site rejects ReinterpretByRef in 06007bb3");
    }
    {
        auto bad_root = s_ro;
        bad_root.roots.clear();
        check(!valid_span_cast_site(table, cast_ro, bad_root), "missing root rejected");
    }
    // Check readonly_bytes::verify adjacency enforcement on 06007bb3
    {
        ir::CheckedMethod cm{};
        cm.argument_count = 1;
        cm.slot_count = 3;
        ir::ManagedSite s_get{};
        s_get.op = ManagedOp::Call;
        s_get.il_offset = 0x5fu;
        s_get.source = 1;
        s_get.destination = 1;
        s_get.count = 1;
        s_get.binding.symbol = getref_sym;
        s_get.binding.parameters = {{Kind::Value, table.method(cast_ro).parameters[0]}};
        s_get.result = s_get.binding.value = {Kind::ByRef, u1_t};
        auto s_cast = s_ro;
        s_cast.source = 1;
        s_cast.destination = 1;
        s_cast.roots = {{1u, {Kind::ByRef, u1_t}}};
        cm.sites = {s_get, s_cast};
        cm.instructions = {
            {Op::Managed, 1, 0, 1, 0x5fu},
            {Op::Managed, 1, 1, 1, 0x64u},
            {Op::Ret, 1, 0, 0, 0x6fu},
        };
        cm.blocks = {{0, 3, 0}};
        readonly_bytes::verify(table, cast_ro, cm);
        check(valid_span_cast_site(table, cast_ro, s_cast, &cm), "checked 06007bb3 adjacency passes");

        // Break adjacency by putting a block split between 0x5f and 0x64
        auto split_cm = cm;
        split_cm.blocks = {{0, 1, 0}, {1, 2, 0}};
        check(!valid_span_cast_site(table, cast_ro, s_cast, &split_cm), "split block rejected");
        expect_failure([&] { readonly_bytes::verify(table, cast_ro, split_cm); },
                       Error::Unsupported, "readonly_bytes::verify rejects split block");

        // Standalone ReadonlyBytes without GetReference must reject
        auto lonely_cm = cm;
        lonely_cm.sites = {s_cast};
        lonely_cm.instructions = {{Op::Managed, 1, 0, 1, 0x64u}, {Op::Ret, 1, 0, 0, 0x6fu}};
        lonely_cm.blocks = {{0, 2, 0}};
        expect_failure([&] { readonly_bytes::verify(table, cast_ro, lonely_cm); },
                       Error::Unsupported, "standalone ReadonlyBytes in 06007bb3 must reject");
    }

    // 2.3 Runtime permission checks: 06007bb3 forces .read_only(), 06007bb2 never upgrades readonly->writable
    {
        vm::ManagedHeap heap(table, layouts);
        vm::CallStack stack(1, 4);
        vm::ManagedValues values(stack, heap.heap());
        stack.enter({cast_ro, kMemoryMarshalCastRo, 4, 0}, nullptr, 0);
        values.push();
        const auto arr = heap.allocate(table.szarray(u1_t), 8);
        const auto writable_addr = values.view(vm::ManagedAccess::elements(heap.heap(), arr, 0, 8));
        writable_addr.slice(0, 4).store_bits(0x11223344u);
        values.set_address(0, writable_addr);
        execute_service(s_ro, values, heap, layouts, nullptr, cast_ro);
        const auto ro_out = values.address(0);
        check(!ro_out.writable_storage(), "06007bb3 MUST strip write rights");
        check(ro_out.slice(0, 4).load_bits() == 0x11223344u, "06007bb3 preserves contents");
        expect_failure([&] { ro_out.slice(0, 4).store_bits(0x55667788u); },
                       Error::Unsupported, "writing through 06007bb3 ReadOnlySpan cast MUST fail");

        // Passing read-only address into 06007bb2 must NOT upgrade it to writable
        values.set_address(0, ro_out);
        execute_service(s_rw, values, heap, layouts, nullptr, cast_rw);
        check(!values.address(0).writable_storage(), "06007bb2 must never upgrade readonly to writable");

        // Passing a reference-containing array address into 06007bb2 / 06007bb3 must reject!
        const auto obj_arr = heap.allocate(table.szarray(table.primitive(0x1cu)), 2);
        const auto obj_addr = values.view(vm::ManagedAccess::elements(heap.heap(), obj_arr, 0, 2));
        values.set_address(0, obj_addr);
        expect_failure([&] { execute_service(s_rw, values, heap, layouts, nullptr, cast_rw); },
                       Error::Unsupported, "06007bb2 rejects reference-containing storage");
        values.set_address(0, obj_addr);
        expect_failure([&] { execute_service(s_ro, values, heap, layouts, nullptr, cast_ro); },
                       Error::Unsupported, "06007bb3 rejects reference-containing storage");
    }
    // !plan.instances static AOT refusal for ReinterpretByRef
    {
        prepare::CallPlan plan{};
        plan.entry = cast_rw;
        plan.instances = nullptr;
        plan.types = {{mm_owner, 0, 0, false}};
        prepare::PlannedMethod pm{};
        pm.id = cast_rw;
        pm.owner = mm_owner;
        pm.definition = table.method(cast_rw).definition;
        pm.checked.argument_count = 1;
        pm.checked.local_count = 0;
        pm.checked.slot_count = 2;
        pm.checked.returns_value = true;
        auto site_copy = s_rw;
        site_copy.source = 0;
        site_copy.destination = 1;
        site_copy.count = 1;
        pm.checked.sites.push_back(std::move(site_copy));
        pm.checked.instructions.push_back({Op::Managed, 0, 0, 1, 0x65u});
        pm.checked.instructions.push_back({Op::Ret, 1, 0, 0, 0x66u});
        pm.checked.blocks.push_back({0, 2, 0});
        plan.methods.push_back(std::move(pm));
        vm::StaticState statics;
        expect_failure([&] { (void)runtime::compile_calls(plan, statics); },
                       Error::Unsupported, "!plan.instances must refuse ReinterpretByRef");
    }
}

// Section 3: Direct il::verify_borrow_return tests for the 4 new scalar opcodes
// (Code::Sizeof, Code::Mul, Code::DivUn, Code::ConvOvfI4Un).
void test_borrow_scalar_opcodes() {
    il::ManagedInput managed{};
    managed.arguments = {{Kind::ByRef, 1}, {Kind::I32, 2}};
    managed.result = {Kind::ByRef, 1};
    il::VerifyInput input{};
    input.managed = &managed;
    input.max_stack = 4;

    auto make_ins = [](il::Code code, U32 operand, U32 offset) {
        il::Decoded d{};
        d.code = code;
        d.operand = operand;
        d.il_offset = offset;
        return d;
    };

    // Positive: scalar Sizeof, Mul, DivUn, ConvOvfI4Un discarded cleanly while returning arg 0 borrow.
    {
        const std::vector<il::Decoded> code = {
            make_ins(il::Code::Sizeof, 1, 0),
            make_ins(il::Code::ConvU8, 0, 6),
            make_ins(il::Code::Ldarg, 1, 7),
            make_ins(il::Code::ConvU8, 0, 8),
            make_ins(il::Code::Mul, 0, 9),
            make_ins(il::Code::Sizeof, 1, 10),
            make_ins(il::Code::ConvU8, 0, 16),
            make_ins(il::Code::DivUn, 0, 17),
            make_ins(il::Code::ConvOvfI4Un, 0, 18),
            make_ins(il::Code::Pop, 0, 19),
            make_ins(il::Code::Ldarg, 0, 20),
            make_ins(il::Code::Ret, 0, 21),
        };
        const auto origins = il::verify_borrow_return(input, code);
        check(origins.arguments == 1u && !origins.readonly, "scalar Sizeof/Mul/DivUn/ConvOvfI4Un accepted");
    }
    // Negatives: passing a borrow (arg 0) into Mul, DivUn, or ConvOvfI4Un MUST reject!
    for (const auto bad_op : {il::Code::Mul, il::Code::DivUn}) {
        const std::vector<il::Decoded> bad_lhs = {
            make_ins(il::Code::Ldarg, 0, 0),
            make_ins(il::Code::Ldarg, 1, 1),
            make_ins(bad_op, 0, 2),
            make_ins(il::Code::Pop, 0, 3),
            make_ins(il::Code::Ldarg, 0, 4),
            make_ins(il::Code::Ret, 0, 5),
        };
        expect_failure([&] { (void)il::verify_borrow_return(input, bad_lhs); },
                       Error::Unsupported, "Mul/DivUn with borrow lhs MUST reject");
        const std::vector<il::Decoded> bad_rhs = {
            make_ins(il::Code::Ldarg, 1, 0),
            make_ins(il::Code::Ldarg, 0, 1),
            make_ins(bad_op, 0, 2),
            make_ins(il::Code::Pop, 0, 3),
            make_ins(il::Code::Ldarg, 0, 4),
            make_ins(il::Code::Ret, 0, 5),
        };
        expect_failure([&] { (void)il::verify_borrow_return(input, bad_rhs); },
                       Error::Unsupported, "Mul/DivUn with borrow rhs MUST reject");
    }
    {
        const std::vector<il::Decoded> bad_conv = {
            make_ins(il::Code::Ldarg, 0, 0),
            make_ins(il::Code::ConvOvfI4Un, 0, 1),
            make_ins(il::Code::Pop, 0, 2),
            make_ins(il::Code::Ldarg, 0, 3),
            make_ins(il::Code::Ret, 0, 4),
        };
        expect_failure([&] { (void)il::verify_borrow_return(input, bad_conv); },
                       Error::Unsupported, "ConvOvfI4Un with borrow MUST reject");
    }
}

// Section 4: Live .NET 10.0.14 CoreLib E2E execution (normal + GC stress) & negative prepare controls.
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

int run_method(const types::BindingScope& scope, U32 token, int arg,
               bool resource_keys, bool gc_stress) {
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    vm::StaticState statics;
    StubFinalizerRuntime finalizers(heap, statics);
    runtime::ManagedServices services{table, layouts, heap};
    services.collect_at_stops = gc_stress;
    if (resource_keys) {
        services.finalizers = &finalizers;
    }
    const auto entry = table.entry({0, token});
    const auto plan = resource_keys
        ? prepare::plan_managed_lifetime(table, entry, {}, {}, {}, {true, false}, false)
        : prepare::plan_managed(table, entry);
    U32 work = 1u << 22;
    prepare::validate_obligations(table, plan, work);
    const auto program = resource_keys
        ? runtime::compile_lifetime(plan, statics)
        : runtime::compile_calls(plan, statics);
    interp::Execution exec{250000};
    runtime::CallStatus status{};
    const int res = runtime::invoke_calls(program, statics, &arg, 1, exec, {}, &status, &services);
    check(!status.faulted, "managed test method faulted unexpectedly");
    return res;
}

void test_live_e2e(const types::BindingScope& scope, const AssignCastAssembly& fx) {
    struct Case {
        const char* name;
        U32 token;
        int arg;
        int expected;
        bool resource_keys;
    };
    const Case cases[] = {
        // W11-3A: Default plan_managed (no lifetime / no resource_key_experiment!)
        {"CopyStructArray",    fx.m_copy_struct_array, 10, 10 + 33 + 5 + 50, false},
        // W11-3A: Dynamic 0265 + CopySlow (0282/0283/0284/0285) + List<string> Grow + ArrayTypeMismatch
        {"CopyEnumSameSize",   fx.m_copy_enum_same,    3,  3 + 5, true},
        {"CopyEnumWiden",      fx.m_copy_enum_widen,   4,  4 + 6 + 200 + 55, true},
        {"CopyPrimitiveWiden", fx.m_copy_prim_widen,   7,  250 + 7 - 42 + 65 + 3 + 1 + 5, true},
        {"CopyBoxInt",         fx.m_copy_box_int,      19, 19 - 7, true},
        {"CopyBoxEntry",       fx.m_copy_box_entry,    42, 42 + 4, true},
        {"CopyBoxNullable",    fx.m_copy_box_nullable, 15, 15 + 100 - 3 + 10, true},
        {"CopyUnboxNullable",  fx.m_copy_unbox_nullable, 11, 11 + 0 + 22, true},
        {"CopyUnboxBadNullable", fx.m_copy_unbox_bad_nullable, 0, 72, true},
        {"CopyCovariance",     fx.m_copy_covariance,   5,  5 + 4 + 5, true},
        {"CopyUnboxInt",       fx.m_copy_unbox_int,    10, 10 - 20 + 30, true},
        {"CopyUnboxEntry",     fx.m_copy_unbox_entry,  21, 21 + 9 + 5, true},
        {"CopyUnboxBadType",   fx.m_copy_unbox_bad_type, 17, 117, true},
        {"CopyUnboxNullInt",   fx.m_copy_unbox_null_int, 0, 71, true},
        {"CopyUnboxFnHolder",  fx.m_copy_unbox_fn_holder, 16, 32 + 10, true},
        {"CopyUnboxRefAndFn",  fx.m_copy_unbox_ref_and_fn, 13, 5 + 4 + 26 + 6, true},
        {"CopyUnboxNullFnHolder", fx.m_copy_unbox_null_fn_holder, 9, 100 + 18, true},
        {"ListStringGrowCopy", fx.m_list_string_grow,  7,  500 + 5 + 5 + 4 + 7, true},
        {"MismatchIntToNullable", fx.m_mismatch_int_nullable, 0, 81, true},
        {"MismatchNullableToInt", fx.m_mismatch_nullable_int, 0, 82, true},
        {"MismatchNullToIComp", fx.m_mismatch_null_icomp, 0, 88, true},
        {"MismatchICompToNull", fx.m_mismatch_icomp_null, 0, 89, true},
        {"MismatchNullEnumToEnum", fx.m_mismatch_null_enum, 0, 90, true},
        {"MismatchEnumToNullEnum", fx.m_mismatch_enum_null, 0, 91, true},
        {"MismatchIntToByte",  fx.m_mismatch_int_byte, 0, 83, true},
        {"MismatchBoolToByte", fx.m_mismatch_bool_byte, 0, 84, true},
        {"MismatchFnToObject", fx.m_mismatch_fn_obj,   0, 85, true},
        {"MismatchFnToDiffFn", fx.m_mismatch_fn_diff,  0, 86, true},
        {"MismatchFnToLong",   fx.m_mismatch_fn_long,  0, 87, true},
        {"CopyWidenSNaN",      fx.m_copy_widen_snan,   5, 105, true},
        {"CopyWidenSubnormal", fx.m_copy_widen_subnormal, 6, 106, true},
        {"CopyWidenRoundNearest", fx.m_copy_widen_rn_even, 7, 107, true},
        // W11-3B: MemoryMarshal.Cast<TFrom, TTo> on Span & ReadOnlySpan
        {"CastSpanPositive",   fx.m_cast_span_positive, 3, 4095, true},
        {"CastRoSpanPositive", fx.m_cast_ro_positive,   9, 1023, true},
        // W12-4: Array.SetValue (0x06000267 InternalSetValue) — pure plan_managed (NO lifetime / ADR-0032!)
        {"SetValIntPure",          fx.m_setval_int_pure,          15, 15 + 10, false},
        {"SetValLongIdxPure",      fx.m_setval_long_idx_pure,     15, 15 + 20, false},
        {"SetValNullIntPure",      fx.m_setval_null_int_pure,     11, 11, false},
        {"SetValNullPairPure",     fx.m_setval_null_pair_pure,    12, 12, false},
        {"SetValNullEntryPure",    fx.m_setval_null_entry_pure,   17, 17 + 104, false},
        {"SetValNullStrPure",      fx.m_setval_null_str_pure,     13, 13 + 14, false},
        {"SetValNullNullablePure", fx.m_setval_null_nullable_pure, 9, 9 + 50, false},
        {"SetValWidenByteInt",     fx.m_setval_widen_byte_int,    4,  204, false},
        {"SetValWidenSByteInt",    fx.m_setval_widen_sbyte_int,   10, 5, false},
        {"SetValWidenSmallEnum",   fx.m_setval_widen_senum_int,   3,  15, false},
        {"SetValSameEnumInt",      fx.m_setval_same_enum_int,     7,  11, false},
        {"SetValWidenCharU2",      fx.m_setval_widen_char_u2,     2,  67, false},
        {"SetValWidenU2Char",      fx.m_setval_widen_u2_char,     2,  68, false},
        {"SetValWidenU1Char",      fx.m_setval_widen_u1_char,     2,  69, false},
        {"SetValWidenEnumI8",      fx.m_setval_widen_enum_i8,     8,  11, false},
        {"SetValWidenF32F64",      fx.m_setval_widen_f32_f64,     6,  11, false},
        {"SetValObjPure",          fx.m_setval_obj_pure,          10, 15, false},
        {"SetValVtPure",           fx.m_setval_vt_pure,           42, 42, false},
        {"SetValICompPure",        fx.m_setval_icomp_pure,        37, 37, false},
        {"SetValStrPure",          fx.m_setval_str_pure,          8,  12, false},
        {"SetValEntryPure",        fx.m_setval_entry_pure,        21, 26, false},
        {"SetValPaddedPure",       fx.m_setval_padded_pure,       5,  35, false},
        {"SetValNullablePure",     fx.m_setval_nullable_pure,     7,  12, false},
        {"SetValRoundTripInt",     fx.m_setval_rt_int,            19, 50, false},
        {"SetValRoundTripEntry",   fx.m_setval_rt_entry,          19, 24, false},
        {"SetValWidenSNaN",        fx.m_setval_widen_snan,        5,  105, false},
        {"SetValWidenSubnormal",   fx.m_setval_widen_subnormal,   6,  106, false},
        {"SetValWidenRnF32",       fx.m_setval_widen_rn_f32,      7,  107, false},
        {"SetValWidenRnF64",       fx.m_setval_widen_rn_f64,      8,  108, false},
        // W12-4: Dynamic single-array & multi-array paths (arg 1 / elem unknown -> unfolded branches live)
        {"SetValDynStr",           fx.m_setval_dyn_str,           1,  5, true},
        {"SetValDynInt0",          fx.m_setval_dyn_int,           0,  1, true},
        {"SetValDynInt1",          fx.m_setval_dyn_int,           1,  2, true},
        {"SetValDynIntNull0",      fx.m_setval_dyn_int_null,      0,  0, true},
        {"SetValDynIntNull1",      fx.m_setval_dyn_int_null,      1,  7, true},
        {"SetValDynEntryNull0",    fx.m_setval_dyn_entry_null,    0,  0, true},
        {"SetValDynEntryNull1",    fx.m_setval_dyn_entry_null,    1,  5, true},
        {"SetValDynEnum1",         fx.m_setval_dyn_enum,          1,  1, true},
        // W12-4: Array.SetValue .NET 10.0.14 exception differential matrix
        {"SetValExStrToInt",      fx.m_setval_ex_str_int,      0, 201, true},
        {"SetValExByteToNullI4",  fx.m_setval_ex_byte_null_i4, 0, 202, true},
        {"SetValExIntToEnum",     fx.m_setval_ex_int_enum,     0, 203, true},
        {"SetValExIntToNullEnum", fx.m_setval_ex_int_null_enum, 0, 204, true},
        {"SetValExEnumToNullI4",  fx.m_setval_ex_enum_null_i4, 0, 205, true},
        {"SetValExObjToStr",      fx.m_setval_ex_obj_str,      0, 206, true},
        {"SetValExIntToStr",      fx.m_setval_ex_int_str,      0, 207, true},
        {"SetValExLongToInt",     fx.m_setval_ex_long_int,     0, 208, true},
        {"SetValExSByteToUInt",   fx.m_setval_ex_sbyte_uint,   0, 209, true},
        {"SetValExBoolToInt",     fx.m_setval_ex_bool_int,     0, 210, true},
        {"SetValExDoubleToFloat", fx.m_setval_ex_double_float, 0, 211, true},
        {"SetValExOobNeg",        fx.m_setval_ex_oob_neg,      0, 212, true},
        {"SetValExOobHi",         fx.m_setval_ex_oob_hi,       0, 213, true},
        {"SetValExLongOob",       fx.m_setval_ex_long_oob,     0, 214, true},
    };
    for (const auto& c : cases) {
        for (const bool stress : {false, true}) {
            try {
                const int got = run_method(scope, c.token, c.arg, c.resource_keys, stress);
                if (got != c.expected) {
                    throw std::runtime_error(std::string(c.name) + (stress ? " [GC-stress]" : " [normal]") +
                                             ": expected " + std::to_string(c.expected) +
                                             ", got " + std::to_string(got));
                }
            } catch (const Failure& f) {
                std::fprintf(stderr, "CASE %s%s FAILED: %s (code=%u token=%08x il=%08x)\n",
                             c.name, stress ? " [GC-stress]" : " [normal]",
                             f.reason, static_cast<unsigned>(f.code), f.token, f.il_offset);
                throw;
            }
        }
    }

#if defined(_M_X64) || defined(__x86_64__)
    // DEFECT-W11-3-3: Host MXCSR isolation for widen_primitive_bits (IM/DM unmasked, DAZ+FTZ, RC=+Inf)!
    {
        struct MxcsrGuard {
            unsigned saved = _mm_getcsr();
            explicit MxcsrGuard(unsigned next) noexcept { _mm_setcsr(next); }
            ~MxcsrGuard() noexcept { _mm_setcsr(saved); }
        };
        {
            const MxcsrGuard g(0x1f00u);  // Unmasked IM (Invalid Operation)
            check(run_method(scope, fx.m_copy_widen_snan, 11, true, false) == 111,
                  "MXCSR=0x1f00 sNaN widen must not trap");
            check(_mm_getcsr() == 0x1f00u, "MXCSR=0x1f00 restored after call");
        }
        {
            const MxcsrGuard g(0x1e80u);  // Unmasked DM (Denormal)
            check(run_method(scope, fx.m_copy_widen_subnormal, 12, true, false) == 112,
                  "MXCSR=0x1e80 subnormal widen must not trap");
        }
        {
            const MxcsrGuard g(0x9fc0u);  // DAZ + FTZ
            check(run_method(scope, fx.m_copy_widen_subnormal, 13, true, false) == 113,
                  "MXCSR=0x9fc0 DAZ+FTZ must not flush subnormal to 0");
        }
        {
            const MxcsrGuard g(0x5f80u);  // RC = +Inf
            check(run_method(scope, fx.m_copy_widen_rn_even, 14, true, false) == 114,
                  "MXCSR=0x5f80 RC=+Inf must still round-to-nearest-even");
        }
        // W12-4: Same hostile host MXCSR isolation through Array.SetValue (0x06000267 IL_01bb)!
        {
            const MxcsrGuard g(0x1f00u);
            check(run_method(scope, fx.m_setval_widen_snan, 21, false, false) == 121,
                  "SetValue MXCSR=0x1f00 sNaN widen must not trap");
        }
        {
            const MxcsrGuard g(0x1e80u);
            check(run_method(scope, fx.m_setval_widen_subnormal, 22, false, false) == 122,
                  "SetValue MXCSR=0x1e80 subnormal widen must not trap");
        }
        {
            const MxcsrGuard g(0x9fc0u);
            check(run_method(scope, fx.m_setval_widen_subnormal, 23, false, false) == 123,
                  "SetValue MXCSR=0x9fc0 DAZ+FTZ must not flush subnormal");
        }
        {
            const MxcsrGuard g(0x5f80u);
            check(run_method(scope, fx.m_setval_widen_rn_f32, 24, false, false) == 124 &&
                  run_method(scope, fx.m_setval_widen_rn_f64, 25, false, false) == 125,
                  "SetValue MXCSR=0x5f80 RC=+Inf must round-to-nearest-even");
        }
    }
#endif

    // Negative prepare-time controls for MemoryMarshal.Cast<TFrom, TTo> and Array.SetValue on 0x1b/FnHolder[]
    for (const auto neg_tok : {
             fx.m_neg_cast_span_fn, fx.m_neg_cast_ro_fn,
             fx.m_neg_cast_span_entry, fx.m_neg_cast_ro_entry,
             fx.m_neg_cast_span_padded, fx.m_neg_cast_ro_padded,
             fx.m_neg_cast_span_auto, fx.m_neg_cast_ro_auto,
             fx.m_neg_cast_span_wrap_auto, fx.m_neg_cast_ro_wrap_auto,
             fx.m_neg_cast_span_wrap_null, fx.m_neg_cast_ro_wrap_null,
             fx.m_neg_setval_fn_holder, fx.m_neg_setval_null_fn,
             fx.m_neg_setval_nullable_fn}) {
        expect_failure([&] {
            types::InstantiationTable table(scope);
            (void)prepare::plan_managed_lifetime(table, table.entry({0, neg_tok}),
                                                 {}, {}, {}, {true, false}, false);
        }, Error::Unsupported, "Negative prepare-time control MUST reject");
    }
}

// Section 5: W12-4 0x06000267 (Array::InternalSetValue) unit, 0x1b refusal, Static-AOT refusal,
//            runtime defense-in-depth, and publication-time tamper matrix.
void test_w12_4_unit_and_tamper(const types::BindingScope& scope, const AssignCastAssembly& fx) {
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    const auto array_t = table.core_type("Array");
    const auto str_t = table.primitive(0x0eu);
    const auto i4_t = table.primitive(0x08u);
    const auto r4_t = table.primitive(0x0cu);
    const auto u1_t = table.primitive(0x05u);
    const auto u32_t = table.primitive(0x09u);
    const auto entry_m = table.entry({0, fx.m_twice});
    const auto entry_t = table.bind_type(entry_m, fx.t_entry);
    const auto fn_holder_t = table.bind_type(entry_m, fx.t_fn_holder);
    const auto ref_and_fn_t = table.bind_type(entry_m, fx.t_ref_and_fn);
    const auto fn_ptr_t = table.field(table.instance_fields(fn_holder_t).front()).value;
    const auto null_fn_t = table.bind_type(entry_m, fx.t_fn_holder);
    (void)null_fn_t;
    const auto setval_m = table.declared_method(array_t, kInternalSetValue);
    const auto setval_locals = table.locals(setval_m);

    // 5.1 prove_assignment local projections & strict 0x1b / FnHolder / RefAndFn refusal
    const auto p_set = prove_assignment(table, setval_m, setval_locals, {{}, {}, {}});
    check(p_set.local(0) == ValueType{Kind::Ref, array_t} &&
          p_set.local(1) == ValueType{Kind::Ref, array_t} &&
          !p_set.local(2).has_value() &&
          p_set.local(3) == ValueType{Kind::I32, u32_t} &&
          p_set.local(7) == ValueType{Kind::I32, u32_t} &&
          !p_set.local(4).has_value() && !p_set.local(12).has_value(),
          "0x06000267 projected local masks");

    for (const auto bad_elem : {fn_ptr_t, fn_holder_t, ref_and_fn_t}) {
        expect_failure([&] {
            (void)prove_assignment(table, setval_m, setval_locals,
                                   {{FactKind::Array, 2, bad_elem}, {}, {}});
        }, Error::Unsupported, "0x1b / FnHolder[] / RefAndFn[] MUST refuse in 0x06000267");
    }

    // 5.2 valid_assignment_site & validate_restricted_site positive + forged-site rejections
    auto build_site = [](ir::ManagedBinding b, U32 off) {
        ir::ManagedSite s{};
        s.op = ManagedOp::Call;
        s.il_offset = off;
        s.binding = std::move(b);
        s.result = s.binding.value;
        s.count = static_cast<U32>(s.binding.parameters.size());
        for (U32 i = 0; i < s.count; ++i) {
            if (s.binding.parameters[i].kind == Kind::Ref || s.binding.parameters[i].kind == Kind::ByRef) {
                s.roots.push_back({i, s.binding.parameters[i]});
            }
        }
        return s;
    };
    const auto s_tv1 = build_site(p_set.binding(ManagedOp::Call, 0x0600816eu, 0x27u).value(), 0x27u);
    const auto s_zw = build_site(p_set.binding(ManagedOp::Call, 0x2b00002bu, 0x5cu).value(), 0x5cu);
    const auto s_rv1 = build_site(p_set.binding(ManagedOp::Call, 0x2b000029u, 0x8cu).value(), 0x8cu);
    const auto s_oh = build_site(p_set.binding(ManagedOp::Call, 0x2b00002cu, 0xa7u).value(), 0xa7u);
    const auto s_iia = build_site(p_set.binding(ManagedOp::Call, 0x06008092u, 0xb9u).value(), 0xb9u);
    const auto s_rv2 = build_site(p_set.binding(ManagedOp::Call, 0x2b000029u, 0xccu).value(), 0xccu);
    const auto s_raw_gc = build_site(p_set.binding(ManagedOp::Call, 0x06008114u, 0x122u).value(), 0x122u);
    const auto s_raw_plain = build_site(p_set.binding(ManagedOp::Call, 0x06008114u, 0x13fu).value(), 0x13fu);
    const auto s_raw_same = build_site(p_set.binding(ManagedOp::Call, 0x06008114u, 0x19cu).value(), 0x19cu);
    const auto s_cpw = build_site(p_set.binding(ManagedOp::Call, 0x0600812eu, 0x181u).value(), 0x181u);
    const auto s_pw = build_site(p_set.binding(ManagedOp::Call, 0x060088aau, 0x1bbu).value(), 0x1bbu);

    for (const auto* sp : {&s_tv1, &s_zw, &s_rv1, &s_oh, &s_iia, &s_rv2,
                           &s_raw_gc, &s_raw_plain, &s_raw_same, &s_cpw, &s_pw}) {
        check(valid_assignment_site(table, setval_m, *sp), "valid 0x06000267 site accepted");
        validate_restricted_site(table, setval_m, *sp);
        check(!valid_assignment_site(table, entry_m, *sp), "forged caller rejected for 0x06000267");
        auto bad_off = *sp;
        bad_off.il_offset += 1u;
        check(!valid_assignment_site(table, setval_m, bad_off), "forged offset rejected for 0x06000267");
        if (!sp->roots.empty()) {
            auto no_root = *sp;
            no_root.roots.clear();
            check(!valid_assignment_site(table, setval_m, no_root), "missing root rejected for 0x06000267");
        }
    }

    // 5.3 Static AOT (!plan.instances) refusal on 0x06000267
    {
        types::InstantiationTable t2(scope);
        auto plan = prepare::plan_managed(t2, t2.entry({0, fx.m_setval_int_pure}));
        plan.instances = nullptr;
        vm::StaticState statics;
        expect_failure([&] { (void)runtime::compile_calls(plan, statics); },
                       Error::Unsupported, "0x06000267 MUST refuse static AOT (!plan.instances)");
    }

    // 5.4 Runtime defense-in-depth checks on execute_assignment_query for 0x06000267
    {
        vm::ManagedHeap heap(table, layouts);
        vm::CallStack stack(1, 8);
        vm::ManagedValues vals(stack, heap.heap());
        stack.enter({setval_m, kInternalSetValue, 8, 0}, nullptr, 0);
        vals.push();
        const auto fn_arr = heap.allocate(table.szarray(fn_holder_t), 2u);
        const auto i4_arr = heap.allocate(table.szarray(i4_t), 2u);
        const auto str_arr = heap.allocate(table.szarray(str_t), 2u);
        const auto ent_arr = heap.allocate(table.szarray(entry_t), 2u);
        const auto box_i4 = heap.allocate(i4_t);
        const auto box_r4 = heap.allocate(r4_t);
        const auto box_fn = heap.allocate(fn_holder_t);

        // TableView(0x27) on FnHolder[] MUST throw Unsupported at runtime even if called polymorphically!
        vals.set_reference(0u, fn_arr);
        vals.set_address(3u, vals.local(0u, layouts.storage(array_t)));
        auto rt_tv1 = s_tv1;
        rt_tv1.source = 3u; rt_tv1.destination = 3u;
        expect_failure([&] { execute_assignment_query(rt_tv1, vals, heap, layouts); },
                       Error::Unsupported, "runtime TableView(0x27) on FnHolder[] MUST refuse");

        // ReferenceView(0xcc) with incompatible arg 1 (boxed int into string[]) MUST refuse!
        vals.set_reference(0u, str_arr);
        vals.set_reference(1u, box_i4);
        vals.set_address(3u, vals.view(vm::ManagedAccess::elements(heap.heap(), str_arr, 0u, 2u)));
        auto rt_rv2 = s_rv2;
        rt_rv2.source = 3u; rt_rv2.destination = 3u;
        expect_failure([&] { execute_assignment_query(rt_rv2, vals, heap, layouts); },
                       Error::Unsupported, "runtime ReferenceView(0xcc) incompatible covariant store MUST refuse");

        // ReferenceView(0x8c) with non-null arg 1 MUST refuse!
        auto rt_rv1 = s_rv1;
        rt_rv1.source = 3u; rt_rv1.destination = 3u;
        expect_failure([&] { execute_assignment_query(rt_rv1, vals, heap, layouts); },
                       Error::Unsupported, "runtime ReferenceView(0x8c) with non-null arg 1 MUST refuse");

        // ZeroWindowView(0x5c) with non-null arg 1, ref-free int[], or FnHolder[] MUST refuse!
        vals.set_reference(0u, ent_arr);
        vals.set_reference(1u, box_i4);
        vals.set_address(3u, vals.view(vm::ManagedAccess::elements(heap.heap(), ent_arr, 0u, 2u)));
        auto rt_zw = s_zw;
        rt_zw.source = 3u; rt_zw.destination = 3u;
        expect_failure([&] { execute_assignment_query(rt_zw, vals, heap, layouts); },
                       Error::Unsupported, "runtime ZeroWindowView(0x5c) with non-null arg 1 MUST refuse");
        vals.set_reference(1u, {});
        vals.set_reference(0u, i4_arr);
        vals.set_address(3u, vals.view(vm::ManagedAccess::elements(heap.heap(), i4_arr, 0u, 2u)));
        expect_failure([&] { execute_assignment_query(rt_zw, vals, heap, layouts); },
                       Error::Unsupported, "runtime ZeroWindowView(0x5c) on ref-free int[] MUST refuse");
        vals.set_reference(0u, fn_arr);
        vals.set_address(3u, vals.view(vm::ManagedAccess::elements(heap.heap(), fn_arr, 0u, 2u)));
        expect_failure([&] { execute_assignment_query(rt_zw, vals, heap, layouts); },
                       Error::Unsupported, "runtime ZeroWindowView(0x5c) on FnHolder[] MUST refuse");

        // BoxedRawData(0x13f) with float box into int[] MUST refuse!
        vals.set_reference(0u, i4_arr);
        vals.set_reference(1u, box_r4);
        vals.set_reference(3u, box_r4);
        auto rt_raw_plain = s_raw_plain;
        rt_raw_plain.source = 3u; rt_raw_plain.destination = 3u;
        expect_failure([&] { execute_assignment_query(rt_raw_plain, vals, heap, layouts); },
                       Error::Unsupported, "runtime BoxedRawData(0x13f) float->int[] MUST refuse");

        // BoxedRawData(0x122) with FnHolder box into FnHolder[] MUST refuse!
        vals.set_reference(0u, fn_arr);
        vals.set_reference(1u, box_fn);
        vals.set_reference(3u, box_fn);
        auto rt_raw_gc = s_raw_gc;
        rt_raw_gc.source = 3u; rt_raw_gc.destination = 3u;
        expect_failure([&] { execute_assignment_query(rt_raw_gc, vals, heap, layouts); },
                       Error::Unsupported, "runtime BoxedRawData(0x122) FnHolder[] MUST refuse");

        // BoxedRawData(0x19c) with mismatched primitive (byte vs int[]) MUST refuse!
        const auto box_u1 = heap.allocate(u1_t);
        vals.set_reference(0u, i4_arr);
        vals.set_reference(1u, box_u1);
        vals.set_reference(3u, box_u1);
        auto rt_raw_same = s_raw_same;
        rt_raw_same.source = 3u; rt_raw_same.destination = 3u;
        expect_failure([&] { execute_assignment_query(rt_raw_same, vals, heap, layouts); },
                       Error::Unsupported, "runtime BoxedRawData(0x19c) byte->int[] MUST refuse");
    }

    // 5.5 Publication-time consumer-chain tamper matrix ([S1]-[S8]) on real dynamic 0x06000267 plans
    auto run_tamper = [&](const char* label, U32 entry_tok, auto mutate) {
        types::InstantiationTable t2(scope);
        auto plan = prepare::plan_managed_lifetime(t2, t2.entry({0, entry_tok}), {}, {}, {}, {true, false}, false);
        bool found = false;
        bool mutated = false;
        for (auto& pm : plan.methods) {
            if (pm.definition.token != kInternalSetValue) continue;
            found = true;
            mutated = mutate(pm.checked);
        }
        check(found && mutated, label);
        vm::StaticState statics;
        expect_failure([&] { (void)runtime::compile_lifetime(plan, statics); },
                       Error::Unsupported, label);
    };
    run_tamper("[S1] bypass IL_00b5 Beq/Nop -> Br in 0x06000267 MUST reject", fx.m_setval_dyn_str, [](ir::CheckedMethod& cm) {
        U32 target_cb = 0;
        for (U32 k = 0; k < cm.instructions.size(); ++k) {
            if (cm.instructions[k].il_offset == 0xcbu) { target_cb = k; break; }
        }
        bool hit = false;
        for (auto& ins : cm.instructions) {
            if (ins.il_offset == 0xb5u && (ins.op == Op::Beq || ins.op == Op::Nop)) {
                ins.op = Op::Br; ins.x = 0; ins.y = 0; ins.z = target_cb; hit = true;
            }
        }
        cm.proofs.erase(std::remove_if(cm.proofs.begin(), cm.proofs.end(),
                                       [](const ir::BranchProof& p) { return p.il_offset == 0xb5u; }),
                        cm.proofs.end());
        return hit && target_cb != 0u;
    });
    run_tamper("[S2] tamper IL_00b9 IsInstanceOfAny -> Copy MUST reject", fx.m_setval_dyn_str, [](ir::CheckedMethod& cm) {
        bool hit = false;
        for (auto& s : cm.sites) {
            if (s.il_offset == 0xb9u) {
                s.op = ManagedOp::Copy; s.binding = {}; s.input_facts.clear(); s.source += 1u; s.count = 1u;
                for (auto& ins : cm.instructions) {
                    if (ins.op == Op::Managed && ins.il_offset == 0xb9u) { ins.x = s.source; ins.z = 1u; hit = true; }
                }
            }
        }
        return hit;
    });
    run_tamper("[S3] bypass IL_00be Brtrue -> Br MUST reject", fx.m_setval_dyn_str, [](ir::CheckedMethod& cm) {
        bool hit = false;
        for (auto& ins : cm.instructions) {
            if (ins.il_offset == 0xbeu && ins.op == Op::Brtrue) { ins.op = Op::Br; ins.x = 0; ins.y = 0; hit = true; }
        }
        return hit;
    });
    run_tamper("[S4] tamper IL_00f1 IsInstanceOfAny -> Copy MUST reject", fx.m_setval_dyn_int, [](ir::CheckedMethod& cm) {
        bool hit = false;
        for (auto& s : cm.sites) {
            if (s.il_offset == 0xf1u) {
                s.op = ManagedOp::Copy; s.binding = {}; s.input_facts.clear(); s.source += 1u; s.count = 1u;
                for (auto& ins : cm.instructions) {
                    if (ins.op == Op::Managed && ins.il_offset == 0xf1u) { ins.x = s.source; ins.z = 1u; hit = true; }
                }
            }
        }
        return hit;
    });
    run_tamper("[S5] bypass IL_00f6 Brfalse -> Nop MUST reject", fx.m_setval_dyn_int, [](ir::CheckedMethod& cm) {
        bool hit = false;
        for (auto& ins : cm.instructions) {
            if (ins.il_offset == 0xf6u && ins.op == Op::Brfalse) { ins.op = Op::Nop; ins.x = 0; ins.y = 0; ins.z = 0; hit = true; }
        }
        return hit;
    });
    run_tamper("[S6] tamper IL_0097 Null -> Copy(arg 1) MUST reject", fx.m_setval_dyn_str, [](ir::CheckedMethod& cm) {
        bool hit = false;
        for (auto& s : cm.sites) {
            if (s.il_offset == 0x97u) {
                s.op = ManagedOp::Copy; s.source = 1u; s.count = 1u;
                for (auto& ins : cm.instructions) {
                    if (ins.op == Op::Managed && ins.il_offset == 0x97u) { ins.x = 1u; ins.z = 1u; hit = true; }
                }
            }
        }
        return hit;
    });
    run_tamper("[S7] bypass IL_0186 CanPrimitiveWiden Brtrue -> Br MUST reject", fx.m_setval_dyn_int, [](ir::CheckedMethod& cm) {
        bool hit = false;
        for (auto& ins : cm.instructions) {
            if (ins.il_offset == 0x186u && ins.op == Op::Brtrue) { ins.op = Op::Br; ins.x = 0; ins.y = 0; hit = true; }
        }
        return hit;
    });
    run_tamper("[S8] tamper IL_0063 ClearWithReferences divisor 8 -> 4 MUST reject", fx.m_setval_null_entry_pure, [](ir::CheckedMethod& cm) {
        bool hit = false;
        for (auto& ins : cm.instructions) {
            if (ins.il_offset == 0x63u && ins.op == Op::ConstI32 && ins.y == 8u) {
                ins.y = 4u; hit = true;
            }
        }
        return hit;
    });
    // W12-4 Stage 12.2B (#1057) live compile_lifetime tamper regressions: [A2],[A3],[A4],[A6],[A11],[A12],[A13],[A14]
    auto run_tamper_direct = [&](const char* label, auto mutate) {
        types::InstantiationTable t2(scope);
        const auto arr_t = t2.core_type("Array");
        const auto sv_m = t2.declared_method(arr_t, kInternalSetValue);
        auto plan = prepare::plan_managed_lifetime(t2, sv_m, {}, {}, {}, {true, false}, false);
        bool found = false;
        bool mutated = false;
        for (auto& pm : plan.methods) {
            if (pm.definition.token != kInternalSetValue) continue;
            found = true;
            const ir::ManagedSite* query_site = nullptr;
            for (const auto& s : pm.checked.sites) {
                if (s.binding.service == static_cast<U32>(bcl::net10::Service::ArrayAssignmentQuery)) {
                    query_site = &s;
                    break;
                }
            }
            check(query_site != nullptr && valid_assignment_site(t2, sv_m, *query_site, &pm.checked),
                  "unmutated full dynamic 0x06000267 must pass valid_assignment_site");
            mutated = mutate(pm.checked, t2);
            check(!valid_assignment_site(t2, sv_m, *query_site, &pm.checked), label);
        }
        check(found && mutated, label);
    };
    run_tamper("[A2] tautological IL_00b5 Beq(dst, dst, i_rv2-1) on string[] MUST reject", fx.m_setval_dyn_str, [](ir::CheckedMethod& cm) {
        U32 target_cb = 0, tv_dst = 0;
        for (U32 k = 0; k < cm.instructions.size(); ++k) {
            if (cm.instructions[k].il_offset == 0xcbu) target_cb = k;
        }
        for (const auto& s : cm.sites) {
            if (s.il_offset == 0xb0u) tv_dst = s.destination;
        }
        bool hit = false;
        for (auto& ins : cm.instructions) {
            if (ins.il_offset == 0xb5u && (ins.op == Op::Nop || ins.op == Op::Beq)) {
                ins.op = Op::Beq; ins.x = tv_dst; ins.y = tv_dst; ins.z = target_cb; hit = true;
            }
        }
        cm.proofs.erase(std::remove_if(cm.proofs.begin(), cm.proofs.end(),
                                       [](const ir::BranchProof& p) { return p.il_offset == 0xb5u; }),
                        cm.proofs.end());
        return hit && target_cb != 0u && tv_dst != 0u;
    });
    run_tamper_direct("[A2b] unfolded IL_00b5 Beq(dst, dst) operand spoof on full dynamic 0x06000267 MUST reject", [](ir::CheckedMethod& cm, types::InstantiationTable&) {
        bool hit = false;
        for (auto& ins : cm.instructions) {
            if (ins.il_offset == 0xb5u && ins.op == Op::Beq) {
                ins.x = ins.y; hit = true;
            }
        }
        return hit;
    });
    run_tamper("[A3] spoof IL_0186 CanPrimitiveWiden Brtrue.x = 6u MUST reject", fx.m_setval_dyn_int, [](ir::CheckedMethod& cm) {
        bool hit = false;
        for (auto& ins : cm.instructions) {
            if (ins.il_offset == 0x186u && ins.op == Op::Brtrue) {
                ins.x = 6u; hit = true;
            }
        }
        return hit;
    });
    run_tamper("[A3b] redirect IL_0186 Brtrue.z past IL_0193 MUST reject", fx.m_setval_dyn_int, [](ir::CheckedMethod& cm) {
        U32 target_af = 0;
        for (U32 k = 0; k < cm.instructions.size(); ++k) {
            if (cm.instructions[k].il_offset == 0x1afu) target_af = k;
        }
        bool hit = false;
        for (auto& ins : cm.instructions) {
            if (ins.il_offset == 0x186u && ins.op == Op::Brtrue) {
                ins.z = target_af; hit = true;
            }
        }
        return hit && target_af != 0u;
    });
    run_tamper("[A4] spoof IL_0159 IsPrimitive Brfalse.x = 6u MUST reject", fx.m_setval_dyn_int, [](ir::CheckedMethod& cm) {
        bool hit = false;
        for (auto& ins : cm.instructions) {
            if (ins.il_offset == 0x159u && ins.op == Op::Brfalse) {
                ins.x = 6u; hit = true;
            }
        }
        return hit;
    });
    run_tamper("[A4b] redirect IL_0159 Brfalse.z past IL_0163 MUST reject", fx.m_setval_dyn_int, [](ir::CheckedMethod& cm) {
        U32 target_c0 = 0;
        for (U32 k = 0; k < cm.instructions.size(); ++k) {
            if (cm.instructions[k].il_offset == 0x1c0u) target_c0 = k;
        }
        bool hit = false;
        for (auto& ins : cm.instructions) {
            if (ins.il_offset == 0x159u && ins.op == Op::Brfalse) {
                ins.z = target_c0; hit = true;
            }
        }
        return hit && target_c0 != 0u;
    });
    run_tamper("[A6] bypass IL_002e Brtrue -> Nop on DynIntNull MUST reject", fx.m_setval_dyn_int_null, [](ir::CheckedMethod& cm) {
        bool hit = false;
        for (auto& ins : cm.instructions) {
            if (ins.il_offset == 0x2eu && ins.op == Op::Brtrue) {
                ins.op = Op::Nop; ins.x = 0; ins.y = 0; ins.z = 0; hit = true;
            }
        }
        return hit;
    });
    run_tamper("[A11] bypass IL_0197 BneUn -> Nop on DynInt MUST reject", fx.m_setval_dyn_int, [](ir::CheckedMethod& cm) {
        bool hit = false;
        for (auto& ins : cm.instructions) {
            if (ins.il_offset == 0x197u && ins.op == Op::BneUn) {
                ins.op = Op::Nop; ins.x = 0; ins.y = 0; ins.z = 0; hit = true;
            }
        }
        return hit;
    });
    run_tamper("[A11b] bypass IL_0197 BneUn -> Br(IL_01af) when Sink 8 live MUST reject", fx.m_setval_dyn_int, [](ir::CheckedMethod& cm) {
        bool hit = false;
        for (auto& ins : cm.instructions) {
            if (ins.il_offset == 0x197u && ins.op == Op::BneUn) {
                ins.op = Op::Br; ins.x = 0; ins.y = 0; hit = true;
            }
        }
        return hit;
    });
    run_tamper("[A12] flip IL_002e Brtrue -> Br(IL_009e) on DynStr MUST reject", fx.m_setval_dyn_str, [](ir::CheckedMethod& cm) {
        bool hit = false;
        for (auto& ins : cm.instructions) {
            if (ins.il_offset == 0x2eu && ins.op == Op::Brtrue) {
                ins.op = Op::Br; ins.x = 0; ins.y = 0; hit = true;
            }
        }
        return hit;
    });
    run_tamper("[A13] redirect IL_004f Br -> IL_007d skipping IL_0075 FieldBytes MUST reject", fx.m_setval_dyn_int_null, [](ir::CheckedMethod& cm) {
        U32 target_7d = 0;
        for (U32 k = 0; k < cm.instructions.size(); ++k) {
            if (cm.instructions[k].il_offset == 0x7du) target_7d = k;
        }
        bool hit = false;
        for (auto& ins : cm.instructions) {
            if (ins.il_offset == 0x4fu && ins.op == Op::Br) {
                ins.z = target_7d; hit = true;
            }
        }
        cm.proofs.erase(std::remove_if(cm.proofs.begin(), cm.proofs.end(),
                                       [](const ir::BranchProof& p) { return p.il_offset == 0x4fu; }),
                        cm.proofs.end());
        return hit && target_7d != 0u;
    });
    run_tamper("[A13b] redirect IL_0114 Br -> IL_013c skipping IL_0134 FieldBytes MUST reject", fx.m_setval_dyn_int_null, [](ir::CheckedMethod& cm) {
        U32 target_13c = 0;
        for (U32 k = 0; k < cm.instructions.size(); ++k) {
            if (cm.instructions[k].il_offset == 0x13cu) target_13c = k;
        }
        bool hit = false;
        for (auto& ins : cm.instructions) {
            if (ins.il_offset == 0x114u && ins.op == Op::Br) {
                ins.z = target_13c; hit = true;
            }
        }
        cm.proofs.erase(std::remove_if(cm.proofs.begin(), cm.proofs.end(),
                                       [](const ir::BranchProof& p) { return p.il_offset == 0x114u; }),
                        cm.proofs.end());
        return hit && target_13c != 0u;
    });
    run_tamper("[A13c] mutate IL_004f Nop -> Br(IL_005a) skipping IL_0052 GcFieldBytes MUST reject", fx.m_setval_dyn_entry_null, [](ir::CheckedMethod& cm) {
        U32 target_5a = 0;
        for (U32 k = 0; k < cm.instructions.size(); ++k) {
            if (cm.instructions[k].il_offset == 0x5au) target_5a = k;
        }
        bool hit = false;
        for (auto& ins : cm.instructions) {
            if (ins.il_offset == 0x4fu && ins.op == Op::Nop) {
                ins.op = Op::Br; ins.x = 0; ins.y = 0; ins.z = target_5a; hit = true;
            }
        }
        cm.proofs.erase(std::remove_if(cm.proofs.begin(), cm.proofs.end(),
                                       [](const ir::BranchProof& p) { return p.il_offset == 0x4fu; }),
                        cm.proofs.end());
        return hit && target_5a != 0u;
    });
    run_tamper("[A13d] mutate IL_0114 Nop -> Br(IL_011f) skipping IL_0117 GcFieldBytes MUST reject", fx.m_setval_dyn_entry_null, [](ir::CheckedMethod& cm) {
        U32 target_11f = 0;
        for (U32 k = 0; k < cm.instructions.size(); ++k) {
            if (cm.instructions[k].il_offset == 0x11fu) target_11f = k;
        }
        bool hit = false;
        for (auto& ins : cm.instructions) {
            if (ins.il_offset == 0x114u && ins.op == Op::Nop) {
                ins.op = Op::Br; ins.x = 0; ins.y = 0; ins.z = target_11f; hit = true;
            }
        }
        cm.proofs.erase(std::remove_if(cm.proofs.begin(), cm.proofs.end(),
                                       [](const ir::BranchProof& p) { return p.il_offset == 0x114u; }),
                        cm.proofs.end());
        return hit && target_11f != 0u;
    });
    run_tamper_direct("[A14] mutate IL_0161 Brtrue -> Br(IL_016e) without proof MUST reject", [](ir::CheckedMethod& cm, types::InstantiationTable&) {
        bool hit = false;
        for (auto& ins : cm.instructions) {
            if (ins.il_offset == 0x161u && ins.op == Op::Brtrue) {
                ins.op = Op::Br; ins.x = 0; ins.y = 0; hit = true;
            }
        }
        return hit;
    });
    run_tamper("[A14b] mutate IL_0161 Nop -> Br on DayOfWeek[] MUST reject", fx.m_setval_dyn_enum, [](ir::CheckedMethod& cm) {
        U32 target_c0 = 0;
        for (U32 k = 0; k < cm.instructions.size(); ++k) {
            if (cm.instructions[k].il_offset == 0x1c0u) target_c0 = k;
        }
        bool hit = false;
        for (auto& ins : cm.instructions) {
            if (ins.il_offset == 0x161u && ins.op == Op::Nop) {
                ins.op = Op::Br; ins.x = 0; ins.y = 0; ins.z = target_c0; hit = true;
            }
        }
        cm.proofs.erase(std::remove_if(cm.proofs.begin(), cm.proofs.end(),
                                       [](const ir::BranchProof& p) { return p.il_offset == 0x161u; }),
                        cm.proofs.end());
        return hit && target_c0 != 0u;
    });
    run_tamper_direct("[A14c] spoof IL_0161 Brtrue.x = 6u MUST reject", [](ir::CheckedMethod& cm, types::InstantiationTable&) {
        bool hit = false;
        for (auto& ins : cm.instructions) {
            if (ins.il_offset == 0x161u && ins.op == Op::Brtrue) {
                ins.x = 6u; hit = true;
            }
        }
        return hit;
    });
    run_tamper_direct("[A14d] forged IL_0161 BranchProof on DayOfWeek input_facts -> Br(IL_016e) MUST reject", [](ir::CheckedMethod& cm, types::InstantiationTable& t2) {
        const U32 dow_t = t2.core_type("DayOfWeek");
        U32 target_16e = 0;
        for (U32 k = 0; k < cm.instructions.size(); ++k) {
            if (cm.instructions[k].il_offset == 0x16eu) target_16e = k;
        }
        bool hit_ins = false, hit_site = false;
        for (auto& s : cm.sites) {
            if (s.il_offset == 0x15cu) {
                s.input_facts = {ir::Fact{ir::FactKind::I32, dow_t}};
                hit_site = true;
            }
        }
        for (auto& ins : cm.instructions) {
            if (ins.il_offset == 0x161u && ins.op == Op::Brtrue) {
                ins.op = Op::Br; ins.x = 0; ins.y = 0; ins.z = target_16e; hit_ins = true;
            }
        }
        cm.proofs.push_back(ir::BranchProof{0x161u, Op::Brtrue, ir::Fact{ir::FactKind::I32, 1u}, {}, true, 0x16eu, 0x163u});
        std::sort(cm.proofs.begin(), cm.proofs.end(),
                  [](const ir::BranchProof& a, const ir::BranchProof& b) { return a.il_offset < b.il_offset; });
        return hit_ins && hit_site && target_16e != 0u;
    });
    run_tamper("[A14e] live compile_lifetime IL_0161 Br(IL_016e) without BranchProof MUST reject", fx.m_setval_dyn_int, [](ir::CheckedMethod& cm) {
        const auto before = cm.proofs.size();
        cm.proofs.erase(std::remove_if(cm.proofs.begin(), cm.proofs.end(),
                                       [](const ir::BranchProof& p) { return p.il_offset == 0x161u; }),
                        cm.proofs.end());
        return cm.proofs.size() < before;
    });
    run_tamper("[A14f] live compile_lifetime IL_0161 Br(IL_016e) with unknown input_facts MUST reject", fx.m_setval_dyn_int, [](ir::CheckedMethod& cm) {
        bool hit = false;
        for (auto& s : cm.sites) {
            if (s.il_offset == 0x15cu && s.input_facts.size() == 1u) {
                s.input_facts[0] = ir::Fact{ir::FactKind::Unknown};
                hit = true;
            }
        }
        return hit;
    });
    run_tamper("[A14g] live compile_lifetime IL_0161 spoofed Brtrue(x=6u, z=IL_016e) MUST reject", fx.m_setval_dyn_int, [](ir::CheckedMethod& cm) {
        bool hit = false;
        for (auto& ins : cm.instructions) {
            if (ins.il_offset == 0x161u && ins.op == Op::Br) {
                ins.op = Op::Brtrue; ins.x = 6u; ins.y = 0u; hit = true;
            }
        }
        cm.proofs.erase(std::remove_if(cm.proofs.begin(), cm.proofs.end(),
                                       [](const ir::BranchProof& p) { return p.il_offset == 0x161u; }),
                        cm.proofs.end());
        return hit;
    });
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 2, "usage: array_assign_cast_test System.Private.CoreLib.dll");
        const loader::FrameworkInput core(view(read_file(argv[1])), "win-x64",
                                          loader::FrameworkRole::CoreLib);
        const AssignCastAssembly fx(core);
        const metadata::CliImage user(view(fx.pe));
        const types::BindingScope scope({&user, &core.image()}, {&core});

        test_w11_3a_unit_and_tamper(scope, fx);
        test_w11_3b_unit_and_tamper(scope, fx);
        test_w12_4_unit_and_tamper(scope, fx);
        test_borrow_scalar_opcodes();
        test_live_e2e(scope, fx);

        std::puts("W11-3 + W12-4 Array assignment/SetValue/CopySlow (0265-0267/0281-0285) and MemoryMarshal.Cast (7bb2/7bb3) tests passed");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "FAILURE: %s (code=%u token=%08x il=%08x)\n",
                     failure.reason, static_cast<unsigned>(failure.code),
                     failure.token, failure.il_offset);
    } catch (const std::exception& ex) {
        std::fprintf(stderr, "EXCEPTION: %s\n", ex.what());
    }
    return 1;
}
