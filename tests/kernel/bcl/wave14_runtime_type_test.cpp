#include "aot/mixed_manifest.h"
#include "bcl/net10/core_bootstrap.h"
#include "bcl/net10/service_catalog.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "prepare/runtime_type.h"
#include "runtime/call_driver.h"
#include "types/layout_table.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"
#include "vm/static_state.h"

#include <algorithm>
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
using namespace novaclr::bcl::net10;
using U8 = std::uint8_t;
using U16 = std::uint16_t;
using U32 = std::uint32_t;
using U64 = std::uint64_t;
using Index = std::uint32_t;

void check(bool ok, const char* detail) {
    if (!ok) {
        throw std::runtime_error(detail);
    }
}

std::vector<U8> read_file(const char* path) {
    std::ifstream file(path, std::ios::binary);
    std::vector<U8> data(std::istreambuf_iterator<char>{file}, {});
    check(!data.empty() && data.size() <= UINT32_MAX, "invalid input DLL");
    return data;
}

Bytes view(const std::vector<U8>& data) {
    return {data.data(), static_cast<Index>(data.size())};
}

template<class Action>
void rejects(Action action, const char* detail, Error expected = Error::Unsupported) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == expected) {
            return;
        }
        throw;
    }
    throw std::runtime_error(detail);
}

void push_cu32(std::vector<U8>& out, U32 v) {
    if (v <= 0x7fu) {
        out.push_back(static_cast<U8>(v));
    } else if (v <= 0x3fffu) {
        out.push_back(static_cast<U8>(0x80u | (v >> 8)));
        out.push_back(static_cast<U8>(v & 0xffu));
    } else {
        out.push_back(static_cast<U8>(0xc0u | (v >> 24)));
        out.push_back(static_cast<U8>((v >> 16) & 0xffu));
        out.push_back(static_cast<U8>((v >> 8) & 0xffu));
        out.push_back(static_cast<U8>(v & 0xffu));
    }
}

void push_type_def_or_ref(std::vector<U8>& out, U32 token) {
    const U32 tag = token >> 24;
    const U32 row = token & 0x00ffffffu;
    const U32 code = tag == 0x02u ? 0u : tag == 0x01u ? 1u : 2u;
    push_cu32(out, (row << 2) | code);
}

void put_u32(std::vector<U8>& out, U32 v) {
    for (U32 i = 0; i < 4; ++i) {
        out.push_back(static_cast<U8>(v >> (8u * i)));
    }
}

void put_u64(std::vector<U8>& out, U64 v) {
    for (U32 i = 0; i < 8; ++i) {
        out.push_back(static_cast<U8>(v >> (8u * i)));
    }
}

// Self-contained CLI PE fixture exercising all Wave 14 Track W14-3 A3-RuntimeType-Helpers
// projections against real .NET 10.0.14 CoreLib IL.
struct FixtureImage {
    std::vector<U8> pe;
    // User TypeDefs
    U32 td_pub = 0;
    U32 td_int = 0;
    U32 td_derived = 0;
    U32 td_disp_cls = 0;
    U32 td_nest_pub = 0;
    U32 td_nest_deep = 0;
    U32 td_nest_priv = 0;
    U32 td_nest_fam = 0;
    U32 td_nest_asm = 0;
    U32 td_nest_fam_and = 0;
    U32 td_nest_fam_or = 0;
    U32 td_nest_pub_in_int = 0;
    U32 td_nest_deep_in_asm = 0;
    U32 td_pub_gen_outer = 0;
    U32 td_pub_gen_nest_nongen = 0;
    U32 td_pub_gen_nest_gen = 0;
    U32 td_pub_gen_nest_deep = 0;
    U32 td_int_gen = 0;
    U32 td_user_enum = 0;
    U32 td_user_byte_enum = 0;
    U32 td_mut_struct = 0;
    U32 td_empty_struct = 0;
    U32 td_ref_struct = 0;
    // CoreLib TypeRefs
    U32 tr_object = 0;
    U32 tr_valuetype = 0;
    U32 tr_enum = 0;
    U32 tr_array = 0;
    U32 tr_type = 0;
    U32 tr_rth = 0;
    U32 tr_idisposable = 0;
    U32 tr_day_of_week = 0;
    U32 tr_decimal = 0;
    U32 tr_guid = 0;
    U32 tr_list = 0;
    U32 tr_nullable = 0;
    U32 tr_span = 0;
    U32 tr_ilist_g = 0;
    U32 tr_runtime_helpers = 0;
    U32 tr_bit_converter = 0;
    // TypeSpecs
    U32 ts_list_int = 0;
    U32 ts_list_int_top = 0;
    U32 ts_list_list_int_top = 0;
    U32 ts_list_int_top_arr = 0;
    U32 ts_list_int_arr = 0;
    U32 ts_int_gen_int = 0;
    U32 ts_nullable_int = 0;
    U32 ts_span_int = 0;
    U32 ts_ilist_int = 0;
    U32 ts_ilist_obj = 0;
    U32 ts_int_arr = 0;
    U32 ts_uint_arr = 0;
    U32 ts_str_arr = 0;
    U32 ts_obj_arr = 0;
    U32 ts_pub_arr = 0;
    U32 ts_int_top_arr = 0;
    U32 ts_nest_pub_arr = 0;
    U32 ts_int_ptr = 0;
    U32 ts_int_top_ptr = 0;
    U32 ts_nest_pub_ptr = 0;
    U32 ts_fnptr_pub = 0;
    U32 ts_fnptr_int = 0;
    U32 ts_pgo_int_nongen = 0;
    U32 ts_pgo_int_top_nongen = 0;
    U32 ts_pgo_int_gen_str = 0;
    U32 ts_pgo_int_gen_str_deep = 0;
    // Entry methods
    U32 m_anchor = 0;
    U32 m_gen_args_dyn = 0;
    U32 m_gen_type_args_dyn = 0;
    U32 m_gen_args_fresh_mut = 0;
    U32 m_gen_args_open_fail = 0;
    U32 m_is_visible_dyn = 0;
    U32 m_is_visible_const = 0;
    U32 m_declaring_dyn = 0;
    U32 m_declaring_chain = 0;
    U32 m_is_nested_dyn = 0;
    U32 m_is_instance_dyn = 0;
    U32 m_get_obj_val_dyn = 0;
    U32 m_get_obj_val_null_fold = 0;
    U32 m_get_obj_val_nonnull_fold = 0;
    U32 m_get_obj_val_mut_clone = 0;
    U32 m_rh_equals_dyn = 0;
    U32 m_rh_equals_fold_nn = 0;
    U32 m_rh_equals_fold_nx = 0;
    U32 m_rh_equals_fold_xn = 0;
    U32 m_rh_equals_fold_xx = 0;
    U32 m_rh_equals_floats = 0;
    U32 m_rh_equals_decimals = 0;
    U32 m_rh_equals_structs = 0;
    U32 m_neg_make_generic = 0;
    U32 m_neg_make_array = 0;
    U32 m_neg_make_byref = 0;
    U32 m_neg_make_pointer = 0;

    explicit FixtureImage(const metadata::CliImage& core) {
        const auto& ct = core.tables();
        const U32 c_maj = ct.column(0x20000001u, 1);
        const U32 c_min = ct.column(0x20000001u, 2);
        const U32 c_bld = ct.column(0x20000001u, 3);
        const U32 c_rev = ct.column(0x20000001u, 4);
        const Bytes c_key = ct.blob(ct.column(0x20000001u, 6));
        const std::string_view c_name = ct.string(ct.column(0x20000001u, 7));

        std::vector<U8> strings{0};
        auto add_str = [&](std::string_view s) -> U32 {
            if (s.empty()) return 0;
            const auto off = static_cast<U32>(strings.size());
            strings.insert(strings.end(), s.begin(), s.end());
            strings.push_back(0);
            return off;
        };
        std::vector<U8> blobs{0};
        auto add_blob = [&](const std::vector<U8>& b) -> U32 {
            if (b.empty()) return 0;
            const auto off = static_cast<U32>(blobs.size());
            push_cu32(blobs, static_cast<U32>(b.size()));
            blobs.insert(blobs.end(), b.begin(), b.end());
            return off;
        };

        const U32 s_mod = add_str("Wave14RuntimeTypeUser.dll");
        const U32 s_asm = add_str("Wave14RuntimeTypeUser");
        const U32 s_core = add_str(c_name);
        const U32 s_sys = add_str("System");
        const U32 s_scg = add_str("System.Collections.Generic");
        const U32 s_srcs = add_str("System.Runtime.CompilerServices");
        const U32 s_sref = add_str("System.Reflection");
        const U32 s_ns = add_str("W14Fixture");
        const U32 c_key_blob = add_blob(std::vector<U8>(c_key.data, c_key.data + c_key.size));
        const U32 c_ref_flags = c_key.size ? 1u : 0u;

        struct TypeRefRow { U32 scope, name, ns; };
        std::vector<TypeRefRow> type_refs;
        auto push_tr = [&](U32 ns, const char* name) -> U32 {
            type_refs.push_back({6u, add_str(name), ns});
            return 0x01000000u | static_cast<U32>(type_refs.size());
        };
        tr_object = push_tr(s_sys, "Object");
        tr_valuetype = push_tr(s_sys, "ValueType");
        tr_enum = push_tr(s_sys, "Enum");
        tr_array = push_tr(s_sys, "Array");
        tr_type = push_tr(s_sys, "Type");
        tr_rth = push_tr(s_sys, "RuntimeTypeHandle");
        tr_idisposable = push_tr(s_sys, "IDisposable");
        tr_day_of_week = push_tr(s_sys, "DayOfWeek");
        tr_decimal = push_tr(s_sys, "Decimal");
        tr_guid = push_tr(s_sys, "Guid");
        tr_list = push_tr(s_scg, "List`1");
        tr_nullable = push_tr(s_sys, "Nullable`1");
        tr_span = push_tr(s_sys, "Span`1");
        tr_ilist_g = push_tr(s_scg, "IList`1");
        tr_runtime_helpers = push_tr(s_srcs, "RuntimeHelpers");
        tr_bit_converter = push_tr(s_sys, "BitConverter");
        const U32 tr_member_info = push_tr(s_sref, "MemberInfo");

        const U32 ext_obj = ((tr_object & 0xffffffu) << 2) | 1u;
        const U32 ext_vt = ((tr_valuetype & 0xffffffu) << 2) | 1u;
        const U32 ext_enum = ((tr_enum & 0xffffffu) << 2) | 1u;

        struct MemberRefRow { U32 parent, name, sig; };
        std::vector<MemberRefRow> member_refs;
        auto push_mr = [&](U32 parent_tok, const char* name, const std::vector<U8>& sig) -> U32 {
            const U32 tag = (parent_tok >> 24) == 0x1bu ? 4u : 1u;
            member_refs.push_back({((parent_tok & 0xffffffu) << 3) | tag, add_str(name), add_blob(sig)});
            return 0x0a000000u | static_cast<U32>(member_refs.size());
        };

        auto sig_type_ret = [&](U8 cc, U8 argc) {
            std::vector<U8> s{cc, argc, 0x12u};
            push_type_def_or_ref(s, tr_type);
            return s;
        };
        auto sig_type_arr_ret = [&](U8 cc, U8 argc) {
            std::vector<U8> s{cc, argc, 0x1du, 0x12u};
            push_type_def_or_ref(s, tr_type);
            return s;
        };

        std::vector<U8> sig_from_handle = sig_type_ret(0x00u, 1u);
        sig_from_handle.push_back(0x11u);
        push_type_def_or_ref(sig_from_handle, tr_rth);
        const U32 mr_from_handle = push_mr(tr_type, "GetTypeFromHandle", sig_from_handle);

        std::vector<U8> sig_type_eq{0x00u, 2u, 0x02u, 0x12u};
        push_type_def_or_ref(sig_type_eq, tr_type);
        sig_type_eq.push_back(0x12u);
        push_type_def_or_ref(sig_type_eq, tr_type);
        const U32 mr_type_eq = push_mr(tr_type, "op_Equality", sig_type_eq);

        const U32 mr_get_gen_args = push_mr(tr_type, "GetGenericArguments", sig_type_arr_ret(0x20u, 0u));
        const U32 mr_get_gen_type_args = push_mr(tr_type, "get_GenericTypeArguments", sig_type_arr_ret(0x20u, 0u));
        const U32 mr_is_visible = push_mr(tr_type, "get_IsVisible", {0x20u, 0x00u, 0x02u});
        const U32 mr_declaring_type = push_mr(tr_member_info, "get_DeclaringType", sig_type_ret(0x20u, 0u));
        const U32 mr_is_nested = push_mr(tr_type, "get_IsNested", {0x20u, 0x00u, 0x02u});
        const U32 mr_is_instance_of = push_mr(tr_type, "IsInstanceOfType", {0x20u, 0x01u, 0x02u, 0x1cu});
        const U32 mr_get_obj_val = push_mr(tr_runtime_helpers, "GetObjectValue", {0x00u, 0x01u, 0x1cu, 0x1cu});
        const U32 mr_rh_equals = push_mr(tr_runtime_helpers, "Equals", {0x00u, 0x02u, 0x02u, 0x1cu, 0x1cu});
        const U32 mr_obj_ctor = push_mr(tr_object, ".ctor", {0x20u, 0x00u, 0x01u});
        const U32 mr_i64_to_f64 = push_mr(tr_bit_converter, "Int64BitsToDouble", {0x00u, 0x01u, 0x0du, 0x0au});
        const U32 mr_dec_ctor = push_mr(tr_decimal, ".ctor", {0x20u, 0x05u, 0x01u, 0x08u, 0x08u, 0x08u, 0x02u, 0x05u});
        const U32 mr_guid_ctor = push_mr(tr_guid, ".ctor",
            {0x20u, 0x0bu, 0x01u, 0x08u, 0x06u, 0x06u, 0x05u, 0x05u, 0x05u, 0x05u, 0x05u, 0x05u, 0x05u, 0x05u});

        std::vector<U8> sig_make_gen = sig_type_ret(0x20u, 1u);
        sig_make_gen.push_back(0x1du);
        sig_make_gen.push_back(0x12u);
        push_type_def_or_ref(sig_make_gen, tr_type);
        const U32 mr_make_generic = push_mr(tr_type, "MakeGenericType", sig_make_gen);
        const U32 mr_make_array = push_mr(tr_type, "MakeArrayType", sig_type_ret(0x20u, 0u));
        const U32 mr_make_byref = push_mr(tr_type, "MakeByRefType", sig_type_ret(0x20u, 0u));
        const U32 mr_make_pointer = push_mr(tr_type, "MakePointerType", sig_type_ret(0x20u, 0u));

        struct FieldRow { U32 flags, name, sig; };
        struct MethodRow { U32 rva, impl, flags, name, sig; };
        struct TypeDefRow { U32 flags, name, ns, extends, fl, ml; };
        struct NestedRow { U32 nested, enclosing; };
        struct GenParamRow { U16 number, flags; U32 owner, name; };
        struct IfaceImplRow { U32 cls, iface; };
        struct StandAloneSigRow { U32 sig; };

        std::vector<FieldRow> fields;
        std::vector<MethodRow> methods;
        std::vector<TypeDefRow> types;
        std::vector<NestedRow> nested;
        std::vector<GenParamRow> gen_params;
        std::vector<IfaceImplRow> iface_impls;
        std::vector<StandAloneSigRow> stand_alone_sigs;
        std::vector<U8> body_bytes;

        auto push_local_sig = [&](const std::vector<U8>& sig) -> U32 {
            stand_alone_sigs.push_back({add_blob(sig)});
            return 0x11000000u | static_cast<U32>(stand_alone_sigs.size());
        };
        auto emit_body = [&](const std::vector<U8>& il, U16 max_stack = 8, U32 local_sig = 0) -> U32 {
            while (body_bytes.size() % 4 != 0) body_bytes.push_back(0);
            const U32 rva = 0x2080u + static_cast<U32>(body_bytes.size());
            if (!local_sig && il.size() < 64 && max_stack <= 8) {
                body_bytes.push_back(static_cast<U8>((il.size() << 2) | 0x02u));
            } else {
                const U16 hdr = local_sig ? 0x3013u : 0x3003u;
                body_bytes.push_back(static_cast<U8>(hdr & 0xffu));
                body_bytes.push_back(static_cast<U8>(hdr >> 8));
                body_bytes.push_back(static_cast<U8>(max_stack & 0xffu));
                body_bytes.push_back(static_cast<U8>(max_stack >> 8));
                put_u32(body_bytes, static_cast<U32>(il.size()));
                put_u32(body_bytes, local_sig);
            }
            body_bytes.insert(body_bytes.end(), il.begin(), il.end());
            return rva;
        };
        auto add_field = [&](U32 flags, const char* name, const std::vector<U8>& sig) -> U32 {
            fields.push_back({flags, add_str(name), add_blob(sig)});
            return 0x04000000u | static_cast<U32>(fields.size());
        };
        auto add_method = [&](const char* name, U32 flags, const std::vector<U8>& sig,
                              const std::vector<U8>& il, U16 max_stack = 8, U32 local_sig = 0) -> U32 {
            const U32 rva = il.empty() ? 0u : emit_body(il, max_stack, local_sig);
            methods.push_back({rva, 0u, flags, add_str(name), add_blob(sig)});
            return 0x06000000u | static_cast<U32>(methods.size());
        };
        auto begin_type = [&](U32 flags, U32 ns, const char* name, U32 extends) -> U32 {
            types.push_back({flags, add_str(name), ns, extends,
                             static_cast<U32>(fields.size()) + 1u,
                             static_cast<U32>(methods.size()) + 1u});
            return 0x02000000u | static_cast<U32>(types.size());
        };
        auto emit_default_ctor = [&](U32 base_ctor) -> U32 {
            std::vector<U8> il{0x02u, 0x28u};
            put_u32(il, base_ctor);
            il.push_back(0x2au);
            return add_method(".ctor", 0x1886u, {0x20u, 0x00u, 0x01u}, il);
        };

        // 1: <Module>
        begin_type(0u, 0u, "<Module>", 0u);
        // 2: PubTop (with default ctor)
        td_pub = begin_type(0x00100001u, s_ns, "PubTop", ext_obj);
        const U32 m_pub_ctor = emit_default_ctor(mr_obj_ctor);
        // 3: IntTop (NotPublic)
        td_int = begin_type(0x00100000u, s_ns, "IntTop", ext_obj);
        emit_default_ctor(mr_obj_ctor);
        // 4: Derived : PubTop
        td_derived = begin_type(0x00100001u, s_ns, "Derived", ((td_pub & 0xffffffu) << 2) | 0u);
        const U32 m_derived_ctor = emit_default_ctor(m_pub_ctor);
        // 5: DispClass : IDisposable
        td_disp_cls = begin_type(0x00100001u, s_ns, "DispClass", ext_obj);
        const U32 m_disp_ctor = emit_default_ctor(mr_obj_ctor);
        add_method("Dispose", 0x01e6u, {0x20u, 0x00u, 0x01u}, {0x2au});
        iface_impls.push_back({td_disp_cls & 0xffffffu, ((tr_idisposable & 0xffffffu) << 2) | 1u});
        // 6..13: Nested classes under PubTop and IntTop
        td_nest_pub = begin_type(0x00100002u, 0u, "NestPub", ext_obj);
        td_nest_deep = begin_type(0x00100002u, 0u, "Deep", ext_obj);
        td_nest_priv = begin_type(0x00100003u, 0u, "NestPriv", ext_obj);
        td_nest_fam = begin_type(0x00100004u, 0u, "NestFam", ext_obj);
        td_nest_asm = begin_type(0x00100005u, 0u, "NestAsm", ext_obj);
        td_nest_fam_and = begin_type(0x00100006u, 0u, "NestFamAnd", ext_obj);
        td_nest_fam_or = begin_type(0x00100007u, 0u, "NestFamOr", ext_obj);
        td_nest_pub_in_int = begin_type(0x00100002u, 0u, "NestPubInInt", ext_obj);
        td_nest_deep_in_asm = begin_type(0x00100002u, 0u, "DeepInAsm", ext_obj);
        nested.push_back({td_nest_pub & 0xffffffu, td_pub & 0xffffffu});
        nested.push_back({td_nest_deep & 0xffffffu, td_nest_pub & 0xffffffu});
        nested.push_back({td_nest_priv & 0xffffffu, td_pub & 0xffffffu});
        nested.push_back({td_nest_fam & 0xffffffu, td_pub & 0xffffffu});
        nested.push_back({td_nest_asm & 0xffffffu, td_pub & 0xffffffu});
        nested.push_back({td_nest_fam_and & 0xffffffu, td_pub & 0xffffffu});
        nested.push_back({td_nest_fam_or & 0xffffffu, td_pub & 0xffffffu});
        nested.push_back({td_nest_pub_in_int & 0xffffffu, td_int & 0xffffffu});
        nested.push_back({td_nest_deep_in_asm & 0xffffffu, td_nest_asm & 0xffffffu});
        // 14..17: Generic outer + nested non-gen + nested gen + deep nested
        td_pub_gen_outer = begin_type(0x00100001u, s_ns, "PubGenOuter`1", ext_obj);
        td_pub_gen_nest_nongen = begin_type(0x00100002u, 0u, "NestNonGen", ext_obj);
        td_pub_gen_nest_gen = begin_type(0x00100002u, 0u, "NestGen`1", ext_obj);
        td_pub_gen_nest_deep = begin_type(0x00100002u, 0u, "Deep", ext_obj);
        td_int_gen = begin_type(0x00100000u, s_ns, "IntGen`1", ext_obj);
        nested.push_back({td_pub_gen_nest_nongen & 0xffffffu, td_pub_gen_outer & 0xffffffu});
        nested.push_back({td_pub_gen_nest_gen & 0xffffffu, td_pub_gen_outer & 0xffffffu});
        nested.push_back({td_pub_gen_nest_deep & 0xffffffu, td_pub_gen_nest_gen & 0xffffffu});
        // GenericParam rows must be sorted by coded owner (TypeDef rid << 1)
        gen_params.push_back({0u, 0u, (td_pub_gen_outer & 0xffffffu) << 1, add_str("T")});
        gen_params.push_back({0u, 0u, (td_pub_gen_nest_nongen & 0xffffffu) << 1, add_str("T")});
        gen_params.push_back({0u, 0u, (td_pub_gen_nest_gen & 0xffffffu) << 1, add_str("T")});
        gen_params.push_back({1u, 0u, (td_pub_gen_nest_gen & 0xffffffu) << 1, add_str("U")});
        gen_params.push_back({0u, 0u, (td_pub_gen_nest_deep & 0xffffffu) << 1, add_str("T")});
        gen_params.push_back({1u, 0u, (td_pub_gen_nest_deep & 0xffffffu) << 1, add_str("U")});
        gen_params.push_back({0u, 0u, (td_int_gen & 0xffffffu) << 1, add_str("T")});
        // Enums
        td_user_enum = begin_type(0x00100101u, s_ns, "UserEnum", ext_enum);
        add_field(0x0606u, "value__", {0x06u, 0x08u});
        td_user_byte_enum = begin_type(0x00100101u, s_ns, "UserByteEnum", ext_enum);
        add_field(0x0606u, "value__", {0x06u, 0x05u});
        // Mutable struct with custom Equals returning true unconditionally
        td_mut_struct = begin_type(0x00100109u, s_ns, "MutStruct", ext_vt);
        const U32 f_mut_a = add_field(0x0006u, "A", {0x06u, 0x08u});
        const U32 f_mut_b = add_field(0x0006u, "B", {0x06u, 0x08u});
        add_method("Equals", 0x00c6u, {0x20u, 0x01u, 0x02u, 0x1cu}, {0x17u, 0x2au});
        // Empty struct
        td_empty_struct = begin_type(0x00100109u, s_ns, "EmptyStruct", ext_vt);
        // Struct with reference field (PubTop) + int tag
        td_ref_struct = begin_type(0x00100109u, s_ns, "RefFieldStruct", ext_vt);
        std::vector<U8> sig_f_pub{0x06u, 0x12u};
        push_type_def_or_ref(sig_f_pub, td_pub);
        const U32 f_ref_obj = add_field(0x0006u, "Obj", sig_f_pub);
        const U32 f_ref_tag = add_field(0x0006u, "Tag", {0x06u, 0x08u});

        // TypeSpecs
        std::vector<U32> type_specs;
        auto push_ts = [&](const std::vector<U8>& sig) -> U32 {
            type_specs.push_back(add_blob(sig));
            return 0x1b000000u | static_cast<U32>(type_specs.size());
        };
        auto sig_gen1 = [&](U8 kind, U32 def_tok, const std::vector<U8>& a0) {
            std::vector<U8> s{0x15u, kind};
            push_type_def_or_ref(s, def_tok);
            s.push_back(0x01u);
            s.insert(s.end(), a0.begin(), a0.end());
            return s;
        };
        auto sig_gen2 = [&](U8 kind, U32 def_tok, const std::vector<U8>& a0, const std::vector<U8>& a1) {
            std::vector<U8> s{0x15u, kind};
            push_type_def_or_ref(s, def_tok);
            s.push_back(0x02u);
            s.insert(s.end(), a0.begin(), a0.end());
            s.insert(s.end(), a1.begin(), a1.end());
            return s;
        };
        auto sig_class = [&](U32 tok) {
            std::vector<U8> s{0x12u};
            push_type_def_or_ref(s, tok);
            return s;
        };
        const auto s_list_int = sig_gen1(0x12u, tr_list, {0x08u});
        const auto s_list_int_top = sig_gen1(0x12u, tr_list, sig_class(td_int));
        ts_list_int = push_ts(s_list_int);
        ts_list_int_top = push_ts(s_list_int_top);
        ts_list_list_int_top = push_ts(sig_gen1(0x12u, tr_list, s_list_int_top));
        {
            std::vector<U8> arr_it{0x1du};
            const auto ci = sig_class(td_int);
            arr_it.insert(arr_it.end(), ci.begin(), ci.end());
            ts_list_int_top_arr = push_ts(sig_gen1(0x12u, tr_list, arr_it));
        }
        {
            std::vector<U8> s{0x1du};
            s.insert(s.end(), s_list_int.begin(), s_list_int.end());
            ts_list_int_arr = push_ts(s);
        }
        ts_int_gen_int = push_ts(sig_gen1(0x12u, td_int_gen, {0x08u}));
        ts_nullable_int = push_ts(sig_gen1(0x11u, tr_nullable, {0x08u}));
        ts_span_int = push_ts(sig_gen1(0x11u, tr_span, {0x08u}));
        ts_ilist_int = push_ts(sig_gen1(0x12u, tr_ilist_g, {0x08u}));
        ts_ilist_obj = push_ts(sig_gen1(0x12u, tr_ilist_g, {0x1cu}));
        ts_int_arr = push_ts({0x1du, 0x08u});
        ts_uint_arr = push_ts({0x1du, 0x09u});
        ts_str_arr = push_ts({0x1du, 0x0eu});
        ts_obj_arr = push_ts({0x1du, 0x1cu});
        {
            std::vector<U8> s{0x1du};
            const auto c = sig_class(td_pub);
            s.insert(s.end(), c.begin(), c.end());
            ts_pub_arr = push_ts(s);
        }
        {
            std::vector<U8> s{0x1du};
            const auto c = sig_class(td_int);
            s.insert(s.end(), c.begin(), c.end());
            ts_int_top_arr = push_ts(s);
        }
        {
            std::vector<U8> s{0x1du};
            const auto c = sig_class(td_nest_pub);
            s.insert(s.end(), c.begin(), c.end());
            ts_nest_pub_arr = push_ts(s);
        }
        ts_int_ptr = push_ts({0x0fu, 0x08u});
        {
            std::vector<U8> s{0x0fu};
            const auto c = sig_class(td_int);
            s.insert(s.end(), c.begin(), c.end());
            ts_int_top_ptr = push_ts(s);
        }
        {
            std::vector<U8> s{0x0fu};
            const auto c = sig_class(td_nest_pub);
            s.insert(s.end(), c.begin(), c.end());
            ts_nest_pub_ptr = push_ts(s);
        }
        ts_fnptr_pub = push_ts({0x1bu, 0x00u, 0x01u, 0x01u, 0x08u});
        {
            std::vector<U8> s{0x1bu, 0x00u, 0x01u, 0x01u};
            const auto c = sig_class(td_int);
            s.insert(s.end(), c.begin(), c.end());
            ts_fnptr_int = push_ts(s);
        }
        ts_pgo_int_nongen = push_ts(sig_gen1(0x12u, td_pub_gen_nest_nongen, {0x08u}));
        ts_pgo_int_top_nongen = push_ts(sig_gen1(0x12u, td_pub_gen_nest_nongen, sig_class(td_int)));
        ts_pgo_int_gen_str = push_ts(sig_gen2(0x12u, td_pub_gen_nest_gen, {0x08u}, {0x0eu}));
        ts_pgo_int_gen_str_deep = push_ts(sig_gen2(0x12u, td_pub_gen_nest_deep, {0x08u}, {0x0eu}));

        const U32 mr_list_int_ctor = push_mr(ts_list_int, ".ctor", {0x20u, 0x00u, 0x01u});

        // Helper tokens table for dynamic switch-by-index type selection
        const U32 tr_int32 = push_tr(s_sys, "Int32");
        const U32 tr_int64 = push_tr(s_sys, "Int64");
        const U32 tr_string = push_tr(s_sys, "String");
        const U32 tr_void = push_tr(s_sys, "Void");
        const std::vector<U32> type_cases{
            tr_int32,                 // 0: int
            tr_string,                // 1: string
            tr_object,                // 2: object
            tr_void,                  // 3: void
            tr_valuetype,             // 4: ValueType
            tr_enum,                  // 5: Enum
            tr_array,                 // 6: Array
            tr_idisposable,           // 7: IDisposable
            tr_list,                  // 8: List<>
            ts_list_int,              // 9: List<int>
            ts_list_int_top,          // 10: List<IntTop>
            ts_list_int_arr,          // 11: List<int>[]
            ts_nullable_int,          // 12: int?
            ts_span_int,              // 13: Span<int>
            ts_int_arr,               // 14: int[]
            ts_uint_arr,              // 15: uint[]
            ts_str_arr,               // 16: string[]
            ts_obj_arr,               // 17: object[]
            ts_ilist_int,             // 18: IList<int>
            ts_ilist_obj,             // 19: IList<object>
            td_pub,                   // 20: PubTop
            td_int,                   // 21: IntTop
            td_derived,               // 22: Derived
            td_disp_cls,              // 23: DispClass
            td_nest_pub,              // 24: PubTop.NestPub
            td_nest_deep,             // 25: PubTop.NestPub.Deep
            td_nest_priv,             // 26: PubTop.NestPriv
            td_nest_fam,              // 27: PubTop.NestFam
            td_nest_asm,              // 28: PubTop.NestAsm
            td_nest_fam_or,           // 29: PubTop.NestFamOr
            td_nest_pub_in_int,       // 30: IntTop.NestPubInInt
            td_nest_deep_in_asm,      // 31: PubTop.NestAsm.DeepInAsm
            td_pub_gen_outer,         // 32: PubGenOuter<>
            td_pub_gen_nest_nongen,   // 33: PubGenOuter<>.NestNonGen
            ts_pgo_int_nongen,        // 34: PubGenOuter<int>.NestNonGen
            ts_pgo_int_top_nongen,    // 35: PubGenOuter<IntTop>.NestNonGen
            ts_pgo_int_gen_str,       // 36: PubGenOuter<int>.NestGen<string>
            ts_pub_arr,               // 37: PubTop[]
            ts_int_top_arr,           // 38: IntTop[]
            ts_nest_pub_arr,          // 39: PubTop.NestPub[]
            td_user_enum,             // 40: UserEnum
            tr_int64,                 // 41: long
            ts_int_gen_int,           // 42: IntGen<int>
        };

        auto emit_ldc = [](std::vector<U8>& il, U32 val) {
            if (val <= 8u) {
                il.push_back(static_cast<U8>(0x16u + val));
            } else {
                il.push_back(0x20u);
                put_u32(il, val);
            }
        };
        auto mark_br = [](std::vector<U8>& il, U8 op) -> std::size_t {
            il.push_back(op);
            il.push_back(0u);
            return il.size() - 1u;
        };
        auto patch_br = [](std::vector<U8>& il, std::size_t slot) {
            const std::size_t delta = il.size() - (slot + 1u);
            check(delta <= 127u, "short branch overflow");
            il[slot] = static_cast<U8>(delta);
        };
        auto emit_typeof = [&](std::vector<U8>& il, U32 tok) {
            il.push_back(0xd0u);
            put_u32(il, tok);
            il.push_back(0x28u);
            put_u32(il, mr_from_handle);
        };

        // Runner class
        begin_type(0x00100001u, s_ns, "Runner", ext_obj);

        m_anchor = add_method("Anchor", 0x0096u, {0x00u, 0x00u, 0x08u}, {0x16u, 0x2au});

        // Helper: static Type PickType(int idx)
        U32 m_pick_type = 0;
        {
            std::vector<U8> il;
            for (U32 i = 0; i < type_cases.size(); ++i) {
                il.push_back(0x02u); // ldarg.0
                emit_ldc(il, i);
                il.push_back(0x33u); // bne.un.s +11 (5 ldtoken + 5 call + 1 ret = 11)
                il.push_back(11u);
                emit_typeof(il, type_cases[i]);
                il.push_back(0x2au);
            }
            il.push_back(0x14u);
            il.push_back(0x2au);
            std::vector<U8> sig = sig_type_ret(0x00u, 1u);
            sig.push_back(0x08u);
            m_pick_type = add_method("PickType", 0x0096u, sig, il);
        }

        // Helper: static object PickObject(int idx)
        // 0=null, 1=PubTop, 2=Derived, 3=DispClass, 4=string(""), 5=box int(42),
        // 6=box int(0), 7=box long(42L), 8=box UserEnum(0), 9=box bool(true),
        // 10=box double(1.5), 11=box nint(7), 12=int[2], 13=string[1],
        // 14=List<int>, 15=box MutStruct(10,20), 16=box EmptyStruct,
        // 17=box RefFieldStruct(new PubTop, 99), 18=box decimal(1.0m), 19=box Guid(1,2,3,...)
        U32 m_pick_object = 0;
        {
            // Locals: 0=MutStruct, 1=EmptyStruct, 2=RefFieldStruct, 3=Decimal, 4=Guid
            std::vector<U8> lsig{0x07u, 0x05u, 0x11u};
            push_type_def_or_ref(lsig, td_mut_struct);
            lsig.push_back(0x11u);
            push_type_def_or_ref(lsig, td_empty_struct);
            lsig.push_back(0x11u);
            push_type_def_or_ref(lsig, td_ref_struct);
            lsig.push_back(0x11u);
            push_type_def_or_ref(lsig, tr_decimal);
            lsig.push_back(0x11u);
            push_type_def_or_ref(lsig, tr_guid);
            const U32 ltok = push_local_sig(lsig);

            std::vector<U8> il;
            auto add_case = [&](U32 idx, const std::vector<U8>& body) {
                il.push_back(0x02u);
                emit_ldc(il, idx);
                il.push_back(0x40u); // bne.un (4-byte rel)
                put_u32(il, static_cast<U32>(body.size() + 1u));
                il.insert(il.end(), body.begin(), body.end());
                il.push_back(0x2au);
            };
            add_case(0, {0x14u});
            { std::vector<U8> b{0x73u}; put_u32(b, m_pub_ctor); add_case(1, b); }
            { std::vector<U8> b{0x73u}; put_u32(b, m_derived_ctor); add_case(2, b); }
            { std::vector<U8> b{0x73u}; put_u32(b, m_disp_ctor); add_case(3, b); }
            {
                // string from char[0] or new string? Use empty array of int? Even simpler:
                // box typeof(string).Name? Or ldsfld String.Empty? We can use newarr char?
                // Wait: typeof(int) is a non-null ref; or we can call a 0-arg helper!
                // Actually let's use newobj PubTop for ref class, int[2] for array, and typeof(int) for RuntimeType!
                // Wait: let's return typeof(int) for case 4 (sealed reference type RuntimeType)!
                std::vector<U8> b;
                emit_typeof(b, tr_int32);
                add_case(4, b);
            }
            { std::vector<U8> b{0x1fu, 42u, 0x8cu}; put_u32(b, tr_int32); add_case(5, b); }
            { std::vector<U8> b{0x16u, 0x8cu}; put_u32(b, tr_int32); add_case(6, b); }
            { std::vector<U8> b{0x1fu, 42u, 0x6au, 0x8cu}; put_u32(b, tr_int64); add_case(7, b); }
            { std::vector<U8> b{0x16u, 0x8cu}; put_u32(b, td_user_enum); add_case(8, b); }
            {
                const U32 tr_bool = push_tr(s_sys, "Boolean");
                std::vector<U8> b{0x17u, 0x8cu}; put_u32(b, tr_bool); add_case(9, b);
            }
            {
                const U32 tr_double = push_tr(s_sys, "Double");
                std::vector<U8> b{0x23u};
                put_u64(b, 0x3ff8000000000000ull); // 1.5
                b.push_back(0x8cu); put_u32(b, tr_double); add_case(10, b);
            }
            {
                const U32 tr_intptr = push_tr(s_sys, "IntPtr");
                std::vector<U8> b{0x1du, 0xd3u, 0x8cu}; put_u32(b, tr_intptr); add_case(11, b);
            }
            { std::vector<U8> b{0x18u, 0x8du}; put_u32(b, tr_int32); add_case(12, b); }
            { std::vector<U8> b{0x17u, 0x8du}; put_u32(b, tr_string); add_case(13, b); }
            { std::vector<U8> b{0x73u}; put_u32(b, mr_list_int_ctor); add_case(14, b); }
            {
                std::vector<U8> b{0x12u, 0x00u, 0xfeu, 0x15u}; put_u32(b, td_mut_struct);
                b.push_back(0x12u); b.push_back(0x00u); b.push_back(0x1fu); b.push_back(10u);
                b.push_back(0x7du); put_u32(b, f_mut_a);
                b.push_back(0x12u); b.push_back(0x00u); b.push_back(0x1fu); b.push_back(20u);
                b.push_back(0x7du); put_u32(b, f_mut_b);
                b.push_back(0x06u); b.push_back(0x8cu); put_u32(b, td_mut_struct);
                add_case(15, b);
            }
            {
                std::vector<U8> b{0x12u, 0x01u, 0xfeu, 0x15u}; put_u32(b, td_empty_struct);
                b.push_back(0x07u); b.push_back(0x8cu); put_u32(b, td_empty_struct);
                add_case(16, b);
            }
            {
                std::vector<U8> b{0x12u, 0x02u, 0xfeu, 0x15u}; put_u32(b, td_ref_struct);
                b.push_back(0x12u); b.push_back(0x02u); b.push_back(0x73u); put_u32(b, m_pub_ctor);
                b.push_back(0x7du); put_u32(b, f_ref_obj);
                b.push_back(0x12u); b.push_back(0x02u); b.push_back(0x1fu); b.push_back(99u);
                b.push_back(0x7du); put_u32(b, f_ref_tag);
                b.push_back(0x08u); b.push_back(0x8cu); put_u32(b, td_ref_struct);
                add_case(17, b);
            }
            {
                // new Decimal(10, 0, 0, false, 1) -> 1.0m
                std::vector<U8> b{0x12u, 0x03u, 0x1fu, 10u, 0x16u, 0x16u, 0x16u, 0x17u, 0x28u};
                put_u32(b, mr_dec_ctor);
                b.push_back(0x09u); b.push_back(0x8cu); put_u32(b, tr_decimal);
                add_case(18, b);
            }
            {
                // new Guid(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11)
                std::vector<U8> b{0x12u, 0x04u, 0x17u, 0x18u, 0x19u, 0x1au, 0x1bu, 0x1cu, 0x1du, 0x1eu,
                                  0x1fu, 9u, 0x1fu, 10u, 0x1fu, 11u, 0x28u};
                put_u32(b, mr_guid_ctor);
                b.push_back(0x11u); b.push_back(0x04u); b.push_back(0x8cu); put_u32(b, tr_guid);
                add_case(19, b);
            }
            il.push_back(0x14u);
            il.push_back(0x2au);
            m_pick_object = add_method("PickObject", 0x0096u, {0x00u, 0x01u, 0x1cu, 0x08u}, il, 16, ltok);
        }

        // 1. int GenArgsCheck(int typeIdx, int expectElem0Idx, int expectElem1Idx)
        // Returns len * 100 + match0 * 10 + match1
        {
            std::vector<U8> lsig{0x07u, 0x02u, 0x1du, 0x12u};
            push_type_def_or_ref(lsig, tr_type);
            lsig.push_back(0x08u);
            const U32 ltok = push_local_sig(lsig);
            auto emit_gen_check = [&](U32 call_mr, const char* name) {
                std::vector<U8> il{
                    0x02u, 0x28u
                };
                put_u32(il, m_pick_type);
                il.push_back(0x6fu); put_u32(il, call_mr);
                il.push_back(0x0au); // stloc.0 (Type[])
                il.push_back(0x06u); il.push_back(0x8eu); il.push_back(0x69u);
                il.push_back(0x1fu); il.push_back(100u); il.push_back(0x5au);
                il.push_back(0x0bu); // stloc.1 (score = len * 100)
                // if (arg1 >= 0 && arr.Length > 0 && arr[0] == PickType(arg1)) score += 10
                il.push_back(0x03u); il.push_back(0x16u); const auto b1 = mark_br(il, 0x32u);
                il.push_back(0x06u); il.push_back(0x8eu); il.push_back(0x69u); il.push_back(0x16u);
                const auto b2 = mark_br(il, 0x31u);
                il.push_back(0x06u); il.push_back(0x16u); il.push_back(0x9au); // ldelem.ref
                il.push_back(0x03u); il.push_back(0x28u); put_u32(il, m_pick_type);
                il.push_back(0x28u); put_u32(il, mr_type_eq);
                const auto b3 = mark_br(il, 0x2cu);
                il.push_back(0x07u); il.push_back(0x1fu); il.push_back(10u); il.push_back(0x58u); il.push_back(0x0bu);
                patch_br(il, b1); patch_br(il, b2); patch_br(il, b3);
                // if (arg2 >= 0 && arr.Length > 1 && arr[1] == PickType(arg2)) score += 1
                il.push_back(0x04u); il.push_back(0x16u); const auto b4 = mark_br(il, 0x32u);
                il.push_back(0x06u); il.push_back(0x8eu); il.push_back(0x69u); il.push_back(0x17u);
                const auto b5 = mark_br(il, 0x31u);
                il.push_back(0x06u); il.push_back(0x17u); il.push_back(0x9au);
                il.push_back(0x04u); il.push_back(0x28u); put_u32(il, m_pick_type);
                il.push_back(0x28u); put_u32(il, mr_type_eq);
                const auto b6 = mark_br(il, 0x2cu);
                il.push_back(0x07u); il.push_back(0x17u); il.push_back(0x58u); il.push_back(0x0bu);
                patch_br(il, b4); patch_br(il, b5); patch_br(il, b6);
                il.push_back(0x07u); il.push_back(0x2au);
                return add_method(name, 0x0096u, {0x00u, 0x03u, 0x08u, 0x08u, 0x08u, 0x08u}, il, 8, ltok);
            };
            m_gen_args_dyn = emit_gen_check(mr_get_gen_args, "GenArgsDyn");
            m_gen_type_args_dyn = emit_gen_check(mr_get_gen_type_args, "GenTypeArgsDyn");
        }

        // 2. int GenArgsFreshAndIsolated(): verifies !ReferenceEquals(a1, a2) and mutating a1[0] doesn't affect a2[0]
        {
            std::vector<U8> lsig{0x07u, 0x02u, 0x1du, 0x12u};
            push_type_def_or_ref(lsig, tr_type);
            lsig.push_back(0x1du); lsig.push_back(0x12u);
            push_type_def_or_ref(lsig, tr_type);
            const U32 ltok = push_local_sig(lsig);
            std::vector<U8> il;
            emit_typeof(il, ts_list_int);
            il.push_back(0x6fu); put_u32(il, mr_get_gen_args);
            il.push_back(0x0au); // loc0 = a1
            // a1[0] = typeof(string)
            il.push_back(0x06u); il.push_back(0x16u);
            emit_typeof(il, tr_string);
            il.push_back(0xa2u); // stelem.ref
            emit_typeof(il, ts_list_int);
            il.push_back(0x6fu); put_u32(il, mr_get_gen_args);
            il.push_back(0x0bu); // loc1 = a2
            // check a1 != a2 (ref) -> if eq return 1
            il.push_back(0x06u); il.push_back(0x07u); il.push_back(0x33u); il.push_back(2u);
            il.push_back(0x17u); il.push_back(0x2au);
            // check a2[0] == typeof(int) -> return 10 if ok else 2
            il.push_back(0x07u); il.push_back(0x16u); il.push_back(0x9au);
            emit_typeof(il, tr_int32);
            il.push_back(0x28u); put_u32(il, mr_type_eq);
            il.push_back(0x2cu); il.push_back(3u);
            il.push_back(0x1fu); il.push_back(10u); il.push_back(0x2au);
            il.push_back(0x18u); il.push_back(0x2au);
            m_gen_args_fresh_mut = add_method("GenArgsFreshMut", 0x0096u, {0x00u, 0x00u, 0x08u}, il, 8, ltok);
        }

        // 3. Open generic GetGenericArguments() must fail closed
        {
            std::vector<U8> il;
            emit_typeof(il, tr_list);
            il.push_back(0x6fu); put_u32(il, mr_get_gen_args);
            il.push_back(0x8eu); il.push_back(0x69u); il.push_back(0x2au);
            m_gen_args_open_fail = add_method("GenArgsOpenFail", 0x0096u, {0x00u, 0x00u, 0x08u}, il);
        }

        // 4. IsVisible (dynamic & const typeof)
        {
            std::vector<U8> il{0x02u, 0x28u};
            put_u32(il, m_pick_type);
            il.push_back(0x6fu); put_u32(il, mr_is_visible);
            il.push_back(0x2au);
            m_is_visible_dyn = add_method("IsVisibleDyn", 0x0096u, {0x00u, 0x01u, 0x08u, 0x08u}, il);
        }
        {
            std::vector<U8> il;
            emit_typeof(il, td_nest_pub);
            il.push_back(0x6fu); put_u32(il, mr_is_visible);
            il.push_back(0x1fu); il.push_back(10u); il.push_back(0x5au);
            emit_typeof(il, td_nest_priv);
            il.push_back(0x6fu); put_u32(il, mr_is_visible);
            il.push_back(0x58u);
            il.push_back(0x2au);
            m_is_visible_const = add_method("IsVisibleConst", 0x0096u, {0x00u, 0x00u, 0x08u}, il);
        }

        // 5. DeclaringType (dynamic: calls DeclaringType twice to verify cache hit, compares with PickType(expectIdx))
        {
            std::vector<U8> lsig{0x07u, 0x02u, 0x12u};
            push_type_def_or_ref(lsig, tr_type);
            lsig.push_back(0x12u);
            push_type_def_or_ref(lsig, tr_type);
            const U32 ltok = push_local_sig(lsig);
            std::vector<U8> il{0x02u, 0x28u};
            put_u32(il, m_pick_type);
            il.push_back(0x0au); // loc0 = target
            il.push_back(0x06u); il.push_back(0x6fu); put_u32(il, mr_declaring_type);
            il.push_back(0x0bu); // loc1 = d1
            // second call to hit RuntimeTypeCache.m_enclosingType
            il.push_back(0x06u); il.push_back(0x6fu); put_u32(il, mr_declaring_type);
            il.push_back(0x07u);
            il.push_back(0x28u); put_u32(il, mr_type_eq);
            const auto b_eq = mark_br(il, 0x2du);
            il.push_back(0x1fu); il.push_back(99u); il.push_back(0x2au);
            patch_br(il, b_eq);
            // if expectIdx < 0: return d1 == null ? 1 : 0
            il.push_back(0x03u); il.push_back(0x16u); const auto b_ge = mark_br(il, 0x2fu);
            il.push_back(0x07u); il.push_back(0x14u); il.push_back(0xfeu); il.push_back(0x01u); il.push_back(0x2au);
            patch_br(il, b_ge);
            il.push_back(0x07u); il.push_back(0x03u); il.push_back(0x28u); put_u32(il, m_pick_type);
            il.push_back(0x28u); put_u32(il, mr_type_eq);
            il.push_back(0x2au);
            m_declaring_dyn = add_method("DeclaringDyn", 0x0096u, {0x00u, 0x02u, 0x08u, 0x08u, 0x08u}, il, 8, ltok);
        }

        // 6. DeclaringType chain: Deep -> NestPub -> PubTop -> null
        {
            std::vector<U8> lsig{0x07u, 0x01u, 0x12u};
            push_type_def_or_ref(lsig, tr_type);
            const U32 ltok = push_local_sig(lsig);
            std::vector<U8> il;
            emit_typeof(il, td_nest_deep);
            il.push_back(0x6fu); put_u32(il, mr_declaring_type);
            il.push_back(0x0au); // loc0 = NestPub
            il.push_back(0x06u); emit_typeof(il, td_nest_pub);
            il.push_back(0x28u); put_u32(il, mr_type_eq);
            il.push_back(0x2du); il.push_back(2u); il.push_back(0x17u); il.push_back(0x2au);
            il.push_back(0x06u); il.push_back(0x6fu); put_u32(il, mr_declaring_type);
            il.push_back(0x0au); // loc0 = PubTop
            il.push_back(0x06u); emit_typeof(il, td_pub);
            il.push_back(0x28u); put_u32(il, mr_type_eq);
            il.push_back(0x2du); il.push_back(2u); il.push_back(0x18u); il.push_back(0x2au);
            il.push_back(0x06u); il.push_back(0x6fu); put_u32(il, mr_declaring_type);
            il.push_back(0x14u); il.push_back(0xfeu); il.push_back(0x01u);
            il.push_back(0x2du); il.push_back(2u); il.push_back(0x19u); il.push_back(0x2au);
            il.push_back(0x1fu); il.push_back(42u); il.push_back(0x2au);
            m_declaring_chain = add_method("DeclaringChain", 0x0096u, {0x00u, 0x00u, 0x08u}, il, 8, ltok);
        }

        // 7. IsNested (dynamic)
        {
            std::vector<U8> il{0x02u, 0x28u};
            put_u32(il, m_pick_type);
            il.push_back(0x6fu); put_u32(il, mr_is_nested);
            il.push_back(0x2au);
            m_is_nested_dyn = add_method("IsNestedDyn", 0x0096u, {0x00u, 0x01u, 0x08u, 0x08u}, il);
        }

        // 8. IsInstanceOfType (dynamic type + dynamic object)
        {
            std::vector<U8> il{0x02u, 0x28u};
            put_u32(il, m_pick_type);
            il.push_back(0x03u); il.push_back(0x28u); put_u32(il, m_pick_object);
            il.push_back(0x6fu); put_u32(il, mr_is_instance_of);
            il.push_back(0x2au);
            m_is_instance_dyn = add_method("IsInstanceDyn", 0x0096u, {0x00u, 0x02u, 0x08u, 0x08u, 0x08u}, il);
        }

        // 9. RuntimeHelpers.GetObjectValue (dynamic: returns 0 if null, 1 if same ref, 2 if fresh clone with RuntimeHelpers.Equals == true, 3 if fresh clone unequal)
        {
            const U32 ltok = push_local_sig({0x07u, 0x02u, 0x1cu, 0x1cu});
            std::vector<U8> il{0x02u, 0x28u};
            put_u32(il, m_pick_object);
            il.push_back(0x0au); // loc0 = orig
            il.push_back(0x06u); il.push_back(0x28u); put_u32(il, mr_get_obj_val);
            il.push_back(0x0bu); // loc1 = res
            // if res == null -> return orig == null ? 0 : 99
            il.push_back(0x07u); const auto b_nonnull = mark_br(il, 0x2du);
            il.push_back(0x06u); const auto b_orig_nn = mark_br(il, 0x2du);
            il.push_back(0x16u); il.push_back(0x2au);
            patch_br(il, b_orig_nn);
            il.push_back(0x1fu); il.push_back(99u); il.push_back(0x2au);
            patch_br(il, b_nonnull);
            // if res == orig -> return 1
            il.push_back(0x06u); il.push_back(0x07u); il.push_back(0x33u); il.push_back(2u);
            il.push_back(0x17u); il.push_back(0x2au);
            // distinct ref: check RuntimeHelpers.Equals(orig, res) ? 2 : 3
            il.push_back(0x06u); il.push_back(0x07u); il.push_back(0x28u); put_u32(il, mr_rh_equals);
            il.push_back(0x2cu); il.push_back(2u);
            il.push_back(0x18u); il.push_back(0x2au);
            il.push_back(0x19u); il.push_back(0x2au);
            m_get_obj_val_dyn = add_method("GetObjValDyn", 0x0096u, {0x00u, 0x01u, 0x08u, 0x08u}, il, 8, ltok);
        }

        // 10. GetObjectValue folded-null (EntryFacts: Null)
        {
            std::vector<U8> il{0x14u, 0x28u};
            put_u32(il, mr_get_obj_val);
            il.push_back(0x14u); il.push_back(0xfeu); il.push_back(0x01u); il.push_back(0x2au);
            m_get_obj_val_null_fold = add_method("GetObjValNullFold", 0x0096u, {0x00u, 0x00u, 0x08u}, il);
        }

        // 11. GetObjectValue folded-nonnull (EntryFacts: NonNull)
        {
            const U32 ltok = push_local_sig({0x07u, 0x01u, 0x1cu});
            std::vector<U8> il{0x73u};
            put_u32(il, m_pub_ctor);
            il.push_back(0x0au);
            il.push_back(0x06u); il.push_back(0x28u); put_u32(il, mr_get_obj_val);
            il.push_back(0x06u); il.push_back(0xfeu); il.push_back(0x01u); il.push_back(0x2au);
            m_get_obj_val_nonnull_fold = add_method("GetObjValNonNullFold", 0x0096u, {0x00u, 0x00u, 0x08u}, il, 8, ltok);
        }

        // 12. GetObjectValue mutable struct isolation + RefFieldStruct shallow copy check
        {
            std::vector<U8> lsig{0x07u, 0x05u, 0x1cu, 0x1cu, 0x11u};
            push_type_def_or_ref(lsig, td_mut_struct);
            lsig.push_back(0x11u);
            push_type_def_or_ref(lsig, td_ref_struct);
            lsig.push_back(0x11u);
            push_type_def_or_ref(lsig, td_ref_struct);
            const U32 ltok = push_local_sig(lsig);
            std::vector<U8> il;
            // Create boxed MutStruct(10, 20)
            il.push_back(0x1fu); il.push_back(15u); il.push_back(0x28u); put_u32(il, m_pick_object);
            il.push_back(0x0au); // loc0 = orig
            il.push_back(0x06u); il.push_back(0x28u); put_u32(il, mr_get_obj_val);
            il.push_back(0x0bu); // loc1 = clone
            // Mutate clone in-place via unbox + stfld A = 77
            il.push_back(0x07u); il.push_back(0x79u); put_u32(il, td_mut_struct);
            il.push_back(0x1fu); il.push_back(77u);
            il.push_back(0x7du); put_u32(il, f_mut_a);
            // Verify orig.A == 10 and clone.A == 77
            il.push_back(0x06u); il.push_back(0xa5u); put_u32(il, td_mut_struct);
            il.push_back(0x0cu);
            il.push_back(0x12u); il.push_back(0x02u); il.push_back(0x7bu); put_u32(il, f_mut_a);
            il.push_back(0x1fu); il.push_back(10u); il.push_back(0x2eu); il.push_back(2u);
            il.push_back(0x17u); il.push_back(0x2au);
            il.push_back(0x07u); il.push_back(0xa5u); put_u32(il, td_mut_struct);
            il.push_back(0x0cu);
            il.push_back(0x12u); il.push_back(0x02u); il.push_back(0x7bu); put_u32(il, f_mut_a);
            il.push_back(0x1fu); il.push_back(77u); il.push_back(0x2eu); il.push_back(2u);
            il.push_back(0x18u); il.push_back(0x2au);
            // Now test RefFieldStruct shallow clone: distinct box, SAME Obj ref, equal Tag == 99
            il.push_back(0x1fu); il.push_back(17u); il.push_back(0x28u); put_u32(il, m_pick_object);
            il.push_back(0x0au);
            il.push_back(0x06u); il.push_back(0x28u); put_u32(il, mr_get_obj_val);
            il.push_back(0x0bu);
            il.push_back(0x06u); il.push_back(0x07u); il.push_back(0x33u); il.push_back(2u);
            il.push_back(0x19u); il.push_back(0x2au);
            il.push_back(0x06u); il.push_back(0xa5u); put_u32(il, td_ref_struct); il.push_back(0x0du);
            il.push_back(0x07u); il.push_back(0xa5u); put_u32(il, td_ref_struct); il.push_back(0x13u); il.push_back(0x04u);
            il.push_back(0x12u); il.push_back(0x03u); il.push_back(0x7bu); put_u32(il, f_ref_obj);
            il.push_back(0x12u); il.push_back(0x04u); il.push_back(0x7bu); put_u32(il, f_ref_obj);
            il.push_back(0x2eu); il.push_back(2u); il.push_back(0x1au); il.push_back(0x2au);
            il.push_back(0x12u); il.push_back(0x04u); il.push_back(0x7bu); put_u32(il, f_ref_tag);
            il.push_back(0x1fu); il.push_back(99u); il.push_back(0x2eu); il.push_back(2u);
            il.push_back(0x1bu); il.push_back(0x2au);
            il.push_back(0x1fu); il.push_back(100u); il.push_back(0x2au);
            m_get_obj_val_mut_clone = add_method("GetObjValMutClone", 0x0096u, {0x00u, 0x00u, 0x08u}, il, 8, ltok);
        }

        // 13. RuntimeHelpers.Equals dynamic (int aIdx, int bIdx, int sameRef)
        {
            const U32 ltok = push_local_sig({0x07u, 0x01u, 0x1cu});
            std::vector<U8> il{0x02u, 0x28u};
            put_u32(il, m_pick_object);
            il.push_back(0x0au);
            il.push_back(0x04u); il.push_back(0x2cu); il.push_back(8u); // if sameRef == 0 -> branch
            il.push_back(0x06u); il.push_back(0x06u); il.push_back(0x28u); put_u32(il, mr_rh_equals); il.push_back(0x2au);
            il.push_back(0x06u); il.push_back(0x03u); il.push_back(0x28u); put_u32(il, m_pick_object);
            il.push_back(0x28u); put_u32(il, mr_rh_equals); il.push_back(0x2au);
            m_rh_equals_dyn = add_method("RhEqualsDyn", 0x0096u, {0x00u, 0x03u, 0x08u, 0x08u, 0x08u, 0x08u}, il, 8, ltok);
        }

        // 14..17. RuntimeHelpers.Equals folded proof shapes: (null,null), (null,nonnull), (nonnull,null), (nonnull,nonnull)
        {
            std::vector<U8> il{0x14u, 0x14u, 0x28u};
            put_u32(il, mr_rh_equals); il.push_back(0x2au);
            m_rh_equals_fold_nn = add_method("RhEqFoldNN", 0x0096u, {0x00u, 0x00u, 0x08u}, il);
        }
        {
            std::vector<U8> il{0x14u, 0x73u}; put_u32(il, m_pub_ctor);
            il.push_back(0x28u); put_u32(il, mr_rh_equals); il.push_back(0x2au);
            m_rh_equals_fold_nx = add_method("RhEqFoldNX", 0x0096u, {0x00u, 0x00u, 0x08u}, il);
        }
        {
            std::vector<U8> il{0x73u}; put_u32(il, m_pub_ctor);
            il.push_back(0x14u); il.push_back(0x28u); put_u32(il, mr_rh_equals); il.push_back(0x2au);
            m_rh_equals_fold_xn = add_method("RhEqFoldXN", 0x0096u, {0x00u, 0x00u, 0x08u}, il);
        }
        {
            std::vector<U8> il{0x1fu, 7u, 0x8cu}; put_u32(il, tr_int32);
            il.push_back(0x1fu); il.push_back(7u); il.push_back(0x8cu); put_u32(il, tr_int32);
            il.push_back(0x28u); put_u32(il, mr_rh_equals); il.push_back(0x2au);
            m_rh_equals_fold_xx = add_method("RhEqFoldXX", 0x0096u, {0x00u, 0x00u, 0x08u}, il);
        }

        // 18. RuntimeHelpers.Equals float bitwise parity: +0.0 vs -0.0 (false), NaN vs NaN same bits (true), NaN1 vs NaN2 diff bits (false)
        {
            const U32 tr_double = push_tr(s_sys, "Double");
            std::vector<U8> il;
            auto box_bits = [&](U64 bits) {
                il.push_back(0x21u); put_u64(il, bits);
                il.push_back(0x28u); put_u32(il, mr_i64_to_f64);
                il.push_back(0x8cu); put_u32(il, tr_double);
            };
            // bit 0: +0.0 vs -0.0 (expect 0)
            box_bits(0x0000000000000000ull);
            box_bits(0x8000000000000000ull);
            il.push_back(0x28u); put_u32(il, mr_rh_equals);
            // bit 1: NaN(0x7ff8000000000001) vs NaN(0x7ff8000000000001) (expect 1 -> +2)
            box_bits(0x7ff8000000000001ull);
            box_bits(0x7ff8000000000001ull);
            il.push_back(0x28u); put_u32(il, mr_rh_equals);
            il.push_back(0x18u); il.push_back(0x5au); il.push_back(0x58u);
            // bit 2: NaN(0x7ff8000000000001) vs NaN(0x7ff8000000000002) (expect 0 -> +0)
            box_bits(0x7ff8000000000001ull);
            box_bits(0x7ff8000000000002ull);
            il.push_back(0x28u); put_u32(il, mr_rh_equals);
            il.push_back(0x1au); il.push_back(0x5au); il.push_back(0x58u);
            il.push_back(0x2au);
            m_rh_equals_floats = add_method("RhEqFloats", 0x0096u, {0x00u, 0x00u, 0x08u}, il);
        }

        // 19. RuntimeHelpers.Equals decimal bitwise parity: 1.0m vs 1.00m (false), 1.0m vs 1.0m (true)
        {
            std::vector<U8> lsig{0x07u, 0x03u, 0x11u};
            push_type_def_or_ref(lsig, tr_decimal);
            lsig.push_back(0x11u); push_type_def_or_ref(lsig, tr_decimal);
            lsig.push_back(0x11u); push_type_def_or_ref(lsig, tr_decimal);
            const U32 ltok = push_local_sig(lsig);
            std::vector<U8> il{
                // loc0 = 1.0m (10, scale 1)
                0x12u, 0x00u, 0x1fu, 10u, 0x16u, 0x16u, 0x16u, 0x17u, 0x28u
            };
            put_u32(il, mr_dec_ctor);
            // loc1 = 1.00m (100, scale 2)
            il.insert(il.end(), {0x12u, 0x01u, 0x1fu, 100u, 0x16u, 0x16u, 0x16u, 0x18u, 0x28u});
            put_u32(il, mr_dec_ctor);
            // loc2 = 1.0m (10, scale 1)
            il.insert(il.end(), {0x12u, 0x02u, 0x1fu, 10u, 0x16u, 0x16u, 0x16u, 0x17u, 0x28u});
            put_u32(il, mr_dec_ctor);
            // bit 0: 1.0m vs 1.00m (expect 0)
            il.push_back(0x06u); il.push_back(0x8cu); put_u32(il, tr_decimal);
            il.push_back(0x07u); il.push_back(0x8cu); put_u32(il, tr_decimal);
            il.push_back(0x28u); put_u32(il, mr_rh_equals);
            // bit 1: 1.0m vs 1.0m (expect 1 -> +2)
            il.push_back(0x06u); il.push_back(0x8cu); put_u32(il, tr_decimal);
            il.push_back(0x08u); il.push_back(0x8cu); put_u32(il, tr_decimal);
            il.push_back(0x28u); put_u32(il, mr_rh_equals);
            il.push_back(0x18u); il.push_back(0x5au); il.push_back(0x58u);
            il.push_back(0x2au);
            m_rh_equals_decimals = add_method("RhEqDecimals", 0x0096u, {0x00u, 0x00u, 0x08u}, il, 8, ltok);
        }

        // 20. RuntimeHelpers.Equals structs: MutStruct custom Equals bypassed; RefFieldStruct same vs diff ref
        {
            std::vector<U8> lsig{0x07u, 0x05u, 0x11u};
            push_type_def_or_ref(lsig, td_mut_struct);
            lsig.push_back(0x11u); push_type_def_or_ref(lsig, td_mut_struct);
            lsig.push_back(0x12u); push_type_def_or_ref(lsig, td_pub);
            lsig.push_back(0x11u); push_type_def_or_ref(lsig, td_ref_struct);
            lsig.push_back(0x11u); push_type_def_or_ref(lsig, td_ref_struct);
            const U32 ltok = push_local_sig(lsig);
            std::vector<U8> il;
            // loc0 = MutStruct(1, 2), loc1 = MutStruct(1, 3) -> bit 0 expect 0
            il.insert(il.end(), {0x12u, 0x00u, 0xfeu, 0x15u}); put_u32(il, td_mut_struct);
            il.insert(il.end(), {0x12u, 0x00u, 0x17u, 0x7du}); put_u32(il, f_mut_a);
            il.insert(il.end(), {0x12u, 0x00u, 0x18u, 0x7du}); put_u32(il, f_mut_b);
            il.insert(il.end(), {0x12u, 0x01u, 0xfeu, 0x15u}); put_u32(il, td_mut_struct);
            il.insert(il.end(), {0x12u, 0x01u, 0x17u, 0x7du}); put_u32(il, f_mut_a);
            il.insert(il.end(), {0x12u, 0x01u, 0x19u, 0x7du}); put_u32(il, f_mut_b);
            il.push_back(0x06u); il.push_back(0x8cu); put_u32(il, td_mut_struct);
            il.push_back(0x07u); il.push_back(0x8cu); put_u32(il, td_mut_struct);
            il.push_back(0x28u); put_u32(il, mr_rh_equals);
            // loc1.B = 2 -> equal -> bit 1 expect 1 (+2)
            il.insert(il.end(), {0x12u, 0x01u, 0x18u, 0x7du}); put_u32(il, f_mut_b);
            il.push_back(0x06u); il.push_back(0x8cu); put_u32(il, td_mut_struct);
            il.push_back(0x07u); il.push_back(0x8cu); put_u32(il, td_mut_struct);
            il.push_back(0x28u); put_u32(il, mr_rh_equals);
            il.push_back(0x18u); il.push_back(0x5au); il.push_back(0x58u);
            // loc2 = new PubTop(); loc3 = RefFieldStruct(loc2, 5); loc4 = RefFieldStruct(loc2, 5) -> bit 2 expect 1 (+4)
            il.push_back(0x73u); put_u32(il, m_pub_ctor); il.push_back(0x0cu);
            il.insert(il.end(), {0x12u, 0x03u, 0xfeu, 0x15u}); put_u32(il, td_ref_struct);
            il.insert(il.end(), {0x12u, 0x03u, 0x08u, 0x7du}); put_u32(il, f_ref_obj);
            il.insert(il.end(), {0x12u, 0x03u, 0x1bu, 0x7du}); put_u32(il, f_ref_tag);
            il.insert(il.end(), {0x12u, 0x04u, 0xfeu, 0x15u}); put_u32(il, td_ref_struct);
            il.insert(il.end(), {0x12u, 0x04u, 0x08u, 0x7du}); put_u32(il, f_ref_obj);
            il.insert(il.end(), {0x12u, 0x04u, 0x1bu, 0x7du}); put_u32(il, f_ref_tag);
            il.push_back(0x09u); il.push_back(0x8cu); put_u32(il, td_ref_struct);
            il.insert(il.end(), {0x11u, 0x04u, 0x8cu}); put_u32(il, td_ref_struct);
            il.push_back(0x28u); put_u32(il, mr_rh_equals);
            il.push_back(0x1au); il.push_back(0x5au); il.push_back(0x58u);
            // loc4.Obj = new PubTop() (distinct ref) -> bit 3 expect 0 (+0)
            il.insert(il.end(), {0x12u, 0x04u, 0x73u}); put_u32(il, m_pub_ctor);
            il.push_back(0x7du); put_u32(il, f_ref_obj);
            il.push_back(0x09u); il.push_back(0x8cu); put_u32(il, td_ref_struct);
            il.insert(il.end(), {0x11u, 0x04u, 0x8cu}); put_u32(il, td_ref_struct);
            il.push_back(0x28u); put_u32(il, mr_rh_equals);
            il.push_back(0x1eu); il.push_back(0x5au); il.push_back(0x58u);
            il.push_back(0x2au);
            m_rh_equals_structs = add_method("RhEqStructs", 0x0096u, {0x00u, 0x00u, 0x08u}, il, 8, ltok);
        }

        // 21..24. Dynamic reflection negative controls (must stay refused)
        {
            std::vector<U8> il;
            emit_typeof(il, tr_list);
            il.push_back(0x17u); il.push_back(0x8du); put_u32(il, tr_type);
            il.push_back(0x25u); il.push_back(0x16u);
            emit_typeof(il, tr_int32);
            il.push_back(0xa2u);
            il.push_back(0x6fu); put_u32(il, mr_make_generic);
            il.push_back(0x14u); il.push_back(0xfeu); il.push_back(0x01u); il.push_back(0x2au);
            m_neg_make_generic = add_method("NegMakeGeneric", 0x0096u, {0x00u, 0x00u, 0x08u}, il);
        }
        {
            std::vector<U8> il;
            emit_typeof(il, tr_int32);
            il.push_back(0x6fu); put_u32(il, mr_make_array);
            il.push_back(0x14u); il.push_back(0xfeu); il.push_back(0x01u); il.push_back(0x2au);
            m_neg_make_array = add_method("NegMakeArray", 0x0096u, {0x00u, 0x00u, 0x08u}, il);
        }
        {
            std::vector<U8> il;
            emit_typeof(il, tr_int32);
            il.push_back(0x6fu); put_u32(il, mr_make_byref);
            il.push_back(0x14u); il.push_back(0xfeu); il.push_back(0x01u); il.push_back(0x2au);
            m_neg_make_byref = add_method("NegMakeByRef", 0x0096u, {0x00u, 0x00u, 0x08u}, il);
        }
        {
            std::vector<U8> il;
            emit_typeof(il, tr_int32);
            il.push_back(0x6fu); put_u32(il, mr_make_pointer);
            il.push_back(0x14u); il.push_back(0xfeu); il.push_back(0x01u); il.push_back(0x2au);
            m_neg_make_pointer = add_method("NegMakePointer", 0x0096u, {0x00u, 0x00u, 0x08u}, il);
        }

        // Assemble #~ tables stream
        std::vector<U8> tables;
        auto push32 = [&](U32 v) { put_u32(tables, v); };
        auto push16 = [&](U16 v) {
            tables.push_back(static_cast<U8>(v & 0xffu));
            tables.push_back(static_cast<U8>(v >> 8));
        };
        const U64 valid_mask =
            (1ull << 0) | (1ull << 1) | (1ull << 2) | (1ull << 4) | (1ull << 6) |
            (1ull << 9) | (1ull << 10) | (1ull << 17) | (1ull << 27) |
            (1ull << 32) | (1ull << 35) | (1ull << 41) | (1ull << 42);
        const U64 sorted_mask = (1ull << 9) | (1ull << 41) | (1ull << 42);

        push32(0u);
        tables.push_back(2u); tables.push_back(0u);
        tables.push_back(0u); tables.push_back(1u);
        push32(static_cast<U32>(valid_mask)); push32(static_cast<U32>(valid_mask >> 32));
        push32(static_cast<U32>(sorted_mask)); push32(static_cast<U32>(sorted_mask >> 32));

        push32(1u);                                           // 0: Module
        push32(static_cast<U32>(type_refs.size()));           // 1: TypeRef
        push32(static_cast<U32>(types.size()));               // 2: TypeDef
        push32(static_cast<U32>(fields.size()));              // 4: Field
        push32(static_cast<U32>(methods.size()));             // 6: MethodDef
        push32(static_cast<U32>(iface_impls.size()));         // 9: InterfaceImpl
        push32(static_cast<U32>(member_refs.size()));         // 10: MemberRef
        push32(static_cast<U32>(stand_alone_sigs.size()));    // 17: StandAloneSig
        push32(static_cast<U32>(type_specs.size()));          // 27: TypeSpec
        push32(1u);                                           // 32: Assembly
        push32(1u);                                           // 35: AssemblyRef
        push32(static_cast<U32>(nested.size()));              // 41: NestedClass
        push32(static_cast<U32>(gen_params.size()));          // 42: GenericParam

        // 0: Module
        push16(0u); push16(static_cast<U16>(s_mod)); push16(1u); push16(0u); push16(0u);
        // 1: TypeRef
        for (const auto& r : type_refs) {
            push16(static_cast<U16>(r.scope));
            push16(static_cast<U16>(r.name));
            push16(static_cast<U16>(r.ns));
        }
        // 2: TypeDef
        for (const auto& r : types) {
            push32(r.flags);
            push16(static_cast<U16>(r.name));
            push16(static_cast<U16>(r.ns));
            push16(static_cast<U16>(r.extends));
            push16(static_cast<U16>(r.fl));
            push16(static_cast<U16>(r.ml));
        }
        // 4: Field
        for (const auto& f : fields) {
            push16(static_cast<U16>(f.flags));
            push16(static_cast<U16>(f.name));
            push16(static_cast<U16>(f.sig));
        }
        // 6: MethodDef
        for (const auto& m : methods) {
            push32(m.rva);
            push16(static_cast<U16>(m.impl));
            push16(static_cast<U16>(m.flags));
            push16(static_cast<U16>(m.name));
            push16(static_cast<U16>(m.sig));
            push16(1u);
        }
        // 9: InterfaceImpl
        for (const auto& ii : iface_impls) {
            push16(static_cast<U16>(ii.cls));
            push16(static_cast<U16>(ii.iface));
        }
        // 10: MemberRef
        for (const auto& r : member_refs) {
            push16(static_cast<U16>(r.parent));
            push16(static_cast<U16>(r.name));
            push16(static_cast<U16>(r.sig));
        }
        // 17: StandAloneSig
        for (const auto& ss : stand_alone_sigs) {
            push16(static_cast<U16>(ss.sig));
        }
        // 27: TypeSpec
        for (const U32 b : type_specs) {
            push16(static_cast<U16>(b));
        }
        // 32: Assembly
        push32(0x00008004u);
        push16(1u); push16(0u); push16(0u); push16(0u);
        push32(0u); push16(0u);
        push16(static_cast<U16>(s_asm)); push16(0u);
        // 35: AssemblyRef
        push16(static_cast<U16>(c_maj)); push16(static_cast<U16>(c_min));
        push16(static_cast<U16>(c_bld)); push16(static_cast<U16>(c_rev));
        push32(c_ref_flags);
        push16(static_cast<U16>(c_key_blob));
        push16(static_cast<U16>(s_core));
        push16(0u); push16(0u);
        // 41: NestedClass
        for (const auto& r : nested) {
            push16(static_cast<U16>(r.nested));
            push16(static_cast<U16>(r.enclosing));
        }
        // 42: GenericParam
        for (const auto& g : gen_params) {
            push16(g.number); push16(g.flags);
            push16(static_cast<U16>(g.owner)); push16(static_cast<U16>(g.name));
        }

        auto pad4 = [](std::vector<U8>& v) { while (v.size() % 4 != 0) v.push_back(0); };
        pad4(tables); pad4(strings); pad4(blobs);
        std::vector<U8> guids(16u, 0x7bu);

        std::vector<U8> meta;
        auto m32 = [&](U32 v) { put_u32(meta, v); };
        auto m16 = [&](U16 v) { meta.push_back(static_cast<U8>(v & 0xffu)); meta.push_back(static_cast<U8>(v >> 8)); };
        m32(0x424a5342u); m16(1u); m16(1u); m32(0u); m32(12u);
        const char ver[] = "v4.0.30319\0";
        meta.insert(meta.end(), ver, ver + 12);
        m16(0u); m16(4u);

        struct StreamDef { const char* name; const std::vector<U8>* data; };
        const StreamDef sdefs[4]{{"#~", &tables}, {"#Strings", &strings}, {"#GUID", &guids}, {"#Blob", &blobs}};
        U32 hdr_bytes = static_cast<U32>(meta.size());
        for (const auto& s : sdefs) {
            const U32 nlen = static_cast<U32>(std::strlen(s.name)) + 1u;
            hdr_bytes += 8u + ((nlen + 3u) & ~3u);
        }
        U32 cur_off = hdr_bytes;
        for (const auto& s : sdefs) {
            m32(cur_off); m32(static_cast<U32>(s.data->size()));
            const std::size_t nlen = std::strlen(s.name) + 1u;
            meta.insert(meta.end(), s.name, s.name + nlen);
            while (meta.size() % 4 != 0) meta.push_back(0);
            cur_off += static_cast<U32>(s.data->size());
        }
        for (const auto& s : sdefs) {
            meta.insert(meta.end(), s.data->begin(), s.data->end());
        }

        std::vector<U8> text;
        text.resize(0x80u, 0u);
        text.insert(text.end(), body_bytes.begin(), body_bytes.end());
        while (text.size() % 4 != 0) text.push_back(0);
        const U32 meta_rva = 0x2000u + static_cast<U32>(text.size());
        text.insert(text.end(), meta.begin(), meta.end());
        const U32 text_vsize = static_cast<U32>(text.size());
        const U32 text_rsize = (text_vsize + 0x1ffu) & ~0x1ffu;
        text.resize(text_rsize, 0u);

        auto write32_at = [](std::vector<U8>& buf, std::size_t off, U32 v) {
            for (std::size_t i = 0; i < 4; ++i) buf[off + i] = static_cast<U8>(v >> (8u * i));
        };
        auto write16_at = [](std::vector<U8>& buf, std::size_t off, U16 v) {
            buf[off] = static_cast<U8>(v & 0xffu);
            buf[off + 1] = static_cast<U8>(v >> 8);
        };
        write32_at(text, 0, 72u);
        write16_at(text, 4, 2u);
        write16_at(text, 6, 5u);
        write32_at(text, 8, meta_rva);
        write32_at(text, 12, static_cast<U32>(meta.size()));
        write32_at(text, 16, 1u);

        pe.assign(0x200u, 0u);
        pe[0] = 'M'; pe[1] = 'Z';
        write32_at(pe, 0x3cu, 0x80u);
        pe[0x80] = 'P'; pe[0x81] = 'E';
        write16_at(pe, 0x84, 0x8664u);
        write16_at(pe, 0x86, 1u);
        write16_at(pe, 0x94, 0xf0u);
        write16_at(pe, 0x96, 0x2022u);
        write16_at(pe, 0x98, 0x020bu);
        write32_at(pe, 0xb8, 0x2000u);
        write32_at(pe, 0xbc, 0x200u);
        write32_at(pe, 0xd0, (0x2000u + text_vsize + 0x1fffu) & ~0x1fffu);
        write32_at(pe, 0xd4, 0x200u);
        write16_at(pe, 0xdc, 3u);
        write32_at(pe, 0x104, 16u);
        write32_at(pe, 0x178, 0x2000u);
        write32_at(pe, 0x17c, 72u);
        const std::size_t sh = 0x188u;
        std::memcpy(pe.data() + sh, ".text\0\0\0", 8);
        write32_at(pe, sh + 8, text_vsize);
        write32_at(pe, sh + 12, 0x2000u);
        write32_at(pe, sh + 16, text_rsize);
        write32_at(pe, sh + 20, 0x200u);
        write32_at(pe, sh + 36, 0x60000020u);
        pe.insert(pe.end(), text.begin(), text.end());
    }
};

struct RuntimeHarness {
    types::InstantiationTable& table;
    types::LayoutTable& layouts;
    Index user_img;

    std::uint32_t run_i32(U32 method_tok, const std::vector<std::int32_t>& args,
                          bool gc_stress = false) {
        const auto entry = table.entry({user_img, method_tok});
        const auto plan = prepare::plan_managed(table, entry);
        vm::ManagedHeap heap(table, layouts);
        vm::StaticState statics;
        const auto executable = runtime::compile_calls(plan, statics);
        runtime::ManagedServices services{table, layouts, heap, gc_stress};
        runtime::CallStatus status{};
        interp::Execution exec{500000};
        const std::int32_t res = runtime::invoke_calls(
            executable, statics, args.empty() ? nullptr : args.data(),
            static_cast<Index>(args.size()), exec, {}, &status, &services);
        check(!status.faulted, "unexpected managed fault during Wave 14 RuntimeType execution");
        return static_cast<std::uint32_t>(res);
    }
};

// 1. Direct helper oracle tests against exact .NET 10.0.14 semantics
void test_helper_oracle_matrix(types::InstantiationTable& table, const FixtureImage& fx, Index user_img) {
    const auto anchor = table.entry({user_img, fx.m_anchor});
    const auto t_void = table.primitive(0x01);
    const auto t_bool = table.primitive(0x02);
    const auto t_int = table.primitive(0x08);
    const auto t_double = table.primitive(0x0d);
    const auto t_str = table.primitive(0x0e);
    const auto t_nint = table.primitive(0x18);
    const auto t_nuint = table.primitive(0x19);
    const auto t_obj = table.primitive(0x1c);
    const auto t_day = table.bind_type_token(anchor, fx.tr_day_of_week);
    const auto t_dec = table.bind_type_token(anchor, fx.tr_decimal);
    const auto t_guid = table.bind_type_token(anchor, fx.tr_guid);
    const auto t_list_open = table.bind_type_token(anchor, fx.tr_list);
    const auto t_list_int = table.bind_type_token(anchor, fx.ts_list_int);
    const auto t_list_it = table.bind_type_token(anchor, fx.ts_list_int_top);
    const auto t_list_list_it = table.bind_type_token(anchor, fx.ts_list_list_int_top);
    const auto t_list_it_arr = table.bind_type_token(anchor, fx.ts_list_int_top_arr);
    const auto t_int_gen_int = table.bind_type_token(anchor, fx.ts_int_gen_int);
    const auto t_pub = table.bind_type_token(anchor, fx.td_pub);
    const auto t_int_top = table.bind_type_token(anchor, fx.td_int);
    const auto t_nest_pub = table.bind_type_token(anchor, fx.td_nest_pub);
    const auto t_nest_deep = table.bind_type_token(anchor, fx.td_nest_deep);
    const auto t_nest_priv = table.bind_type_token(anchor, fx.td_nest_priv);
    const auto t_nest_fam = table.bind_type_token(anchor, fx.td_nest_fam);
    const auto t_nest_asm = table.bind_type_token(anchor, fx.td_nest_asm);
    const auto t_nest_fand = table.bind_type_token(anchor, fx.td_nest_fam_and);
    const auto t_nest_for = table.bind_type_token(anchor, fx.td_nest_fam_or);
    const auto t_nest_pub_in_int = table.bind_type_token(anchor, fx.td_nest_pub_in_int);
    const auto t_nest_deep_in_asm = table.bind_type_token(anchor, fx.td_nest_deep_in_asm);
    const auto t_pgo_open = table.bind_type_token(anchor, fx.td_pub_gen_outer);
    const auto t_pgo_nongen_open = table.bind_type_token(anchor, fx.td_pub_gen_nest_nongen);
    const auto t_pgo_gen_open = table.bind_type_token(anchor, fx.td_pub_gen_nest_gen);
    const auto t_pgo_int_nongen = table.bind_type_token(anchor, fx.ts_pgo_int_nongen);
    const auto t_pgo_it_nongen = table.bind_type_token(anchor, fx.ts_pgo_int_top_nongen);
    const auto t_pgo_int_gen_str = table.bind_type_token(anchor, fx.ts_pgo_int_gen_str);
    const auto t_pgo_int_gen_str_deep = table.bind_type_token(anchor, fx.ts_pgo_int_gen_str_deep);
    const auto t_pub_arr = table.bind_type_token(anchor, fx.ts_pub_arr);
    const auto t_it_arr = table.bind_type_token(anchor, fx.ts_int_top_arr);
    const auto t_np_arr = table.bind_type_token(anchor, fx.ts_nest_pub_arr);
    const auto t_int_ptr = table.bind_type_token(anchor, fx.ts_int_ptr);
    const auto t_it_ptr = table.bind_type_token(anchor, fx.ts_int_top_ptr);
    const auto t_np_ptr = table.bind_type_token(anchor, fx.ts_nest_pub_ptr);
    const auto t_it_byref = table.byref(t_int_top);
    const auto t_fnptr_pub = table.bind_type_token(anchor, fx.ts_fnptr_pub);
    const auto t_fnptr_int = table.bind_type_token(anchor, fx.ts_fnptr_int);
    const auto t_enum = table.bind_type_token(anchor, fx.td_user_enum);
    const auto t_benum = table.bind_type_token(anchor, fx.td_user_byte_enum);
    const auto t_mut = table.bind_type_token(anchor, fx.td_mut_struct);
    const auto t_empty = table.bind_type_token(anchor, fx.td_empty_struct);
    const auto t_refs = table.bind_type_token(anchor, fx.td_ref_struct);
    const auto t_int_arr = table.bind_type_token(anchor, fx.ts_int_arr);

    // IsVisible oracle matrix
    check(prepare::runtime_type_is_visible(table, t_int), "int visible");
    check(prepare::runtime_type_is_visible(table, t_str), "string visible");
    check(prepare::runtime_type_is_visible(table, t_obj), "object visible");
    check(prepare::runtime_type_is_visible(table, t_void), "void visible");
    check(prepare::runtime_type_is_visible(table, t_pub), "PubTop visible");
    check(!prepare::runtime_type_is_visible(table, t_int_top), "IntTop not visible");
    check(prepare::runtime_type_is_visible(table, t_nest_pub), "PubTop.NestPub visible");
    check(prepare::runtime_type_is_visible(table, t_nest_deep), "PubTop.NestPub.Deep visible");
    check(!prepare::runtime_type_is_visible(table, t_nest_priv), "NestPriv not visible");
    check(!prepare::runtime_type_is_visible(table, t_nest_fam), "NestFam not visible");
    check(!prepare::runtime_type_is_visible(table, t_nest_asm), "NestAsm not visible");
    check(!prepare::runtime_type_is_visible(table, t_nest_fand), "NestFamAnd not visible");
    check(!prepare::runtime_type_is_visible(table, t_nest_for), "NestFamOr not visible");
    check(!prepare::runtime_type_is_visible(table, t_nest_pub_in_int), "IntTop.NestPubInInt not visible");
    check(!prepare::runtime_type_is_visible(table, t_nest_deep_in_asm), "PubTop.NestAsm.DeepInAsm not visible");
    check(prepare::runtime_type_is_visible(table, t_list_open), "List<> visible");
    check(prepare::runtime_type_is_visible(table, t_list_int), "List<int> visible");
    check(!prepare::runtime_type_is_visible(table, t_list_it), "List<IntTop> not visible");
    check(!prepare::runtime_type_is_visible(table, t_list_list_it), "List<List<IntTop>> not visible");
    check(!prepare::runtime_type_is_visible(table, t_list_it_arr), "List<IntTop[]> not visible");
    check(!prepare::runtime_type_is_visible(table, t_int_gen_int), "IntGen<int> not visible");
    check(prepare::runtime_type_is_visible(table, t_pgo_open), "PubGenOuter<> visible");
    check(prepare::runtime_type_is_visible(table, t_pgo_nongen_open), "PubGenOuter<>.NestNonGen visible");
    check(prepare::runtime_type_is_visible(table, t_pgo_int_nongen), "PubGenOuter<int>.NestNonGen visible");
    check(!prepare::runtime_type_is_visible(table, t_pgo_it_nongen), "PubGenOuter<IntTop>.NestNonGen not visible");
    check(prepare::runtime_type_is_visible(table, t_pub_arr), "PubTop[] visible");
    check(!prepare::runtime_type_is_visible(table, t_it_arr), "IntTop[] not visible");
    check(prepare::runtime_type_is_visible(table, t_int_ptr), "int* visible");
    check(!prepare::runtime_type_is_visible(table, t_it_ptr), "IntTop* not visible");
    check(!prepare::runtime_type_is_visible(table, t_it_byref), "IntTop& not visible");
    check(prepare::runtime_type_is_visible(table, t_fnptr_pub), "delegate*<int,void> visible");
    check(!prepare::runtime_type_is_visible(table, t_fnptr_int), "delegate*<IntTop,void> not visible");

    // DeclaringType oracle matrix
    check(prepare::runtime_type_declaring_type_id(table, t_int) == 0u, "int has no declaring type");
    check(prepare::runtime_type_declaring_type_id(table, t_str) == 0u, "string has no declaring type");
    check(prepare::runtime_type_declaring_type_id(table, t_obj) == 0u, "object has no declaring type");
    check(prepare::runtime_type_declaring_type_id(table, t_void) == 0u, "void has no declaring type");
    check(prepare::runtime_type_declaring_type_id(table, t_pub) == 0u, "PubTop has no declaring type");
    check(prepare::runtime_type_declaring_type_id(table, t_list_int) == 0u, "List<int> has no declaring type");
    check(prepare::runtime_type_declaring_type_id(table, t_list_open) == 0u, "List<> has no declaring type");
    check(prepare::runtime_type_declaring_type_id(table, t_np_arr) == 0u, "NestPub[] has no declaring type");
    check(prepare::runtime_type_declaring_type_id(table, t_np_ptr) == 0u, "NestPub* has no declaring type");
    check(prepare::runtime_type_declaring_type_id(table, t_fnptr_pub) == 0u, "fnptr has no declaring type");
    check(prepare::runtime_type_declaring_type_id(table, t_nest_pub) == t_pub, "NestPub declaring == PubTop");
    check(prepare::runtime_type_declaring_type_id(table, t_nest_deep) == t_nest_pub, "Deep declaring == NestPub");
    check(prepare::runtime_type_declaring_type_id(table, t_pgo_nongen_open) == t_pgo_open,
          "PubGenOuter<>.NestNonGen declaring == PubGenOuter<>");
    check(prepare::runtime_type_declaring_type_id(table, t_pgo_int_nongen) == t_pgo_open,
          "PubGenOuter<int>.NestNonGen declaring == PubGenOuter<>");
    check(prepare::runtime_type_declaring_type_id(table, t_pgo_int_gen_str) == t_pgo_open,
          "PubGenOuter<int>.NestGen<string> declaring == PubGenOuter<>");
    check(prepare::runtime_type_declaring_type_id(table, t_pgo_int_gen_str_deep) == t_pgo_gen_open,
          "PubGenOuter<int>.NestGen<string>.Deep declaring == PubGenOuter<>.NestGen<>");

    // True primitive (MethodTable::get_IsPrimitive includes Enums)
    check(prepare::runtime_object_is_true_primitive(table, t_bool), "bool true primitive");
    check(prepare::runtime_object_is_true_primitive(table, t_int), "int true primitive");
    check(prepare::runtime_object_is_true_primitive(table, t_double), "double true primitive");
    check(prepare::runtime_object_is_true_primitive(table, t_nint), "nint true primitive");
    check(prepare::runtime_object_is_true_primitive(table, t_nuint), "nuint true primitive");
    check(prepare::runtime_object_is_true_primitive(table, t_day), "DayOfWeek true primitive");
    check(prepare::runtime_object_is_true_primitive(table, t_enum), "UserEnum true primitive");
    check(prepare::runtime_object_is_true_primitive(table, t_benum), "UserByteEnum true primitive");
    check(!prepare::runtime_object_is_true_primitive(table, t_dec), "decimal not true primitive");
    check(!prepare::runtime_object_is_true_primitive(table, t_guid), "Guid not true primitive");
    check(!prepare::runtime_object_is_true_primitive(table, t_mut), "MutStruct not true primitive");
    check(!prepare::runtime_object_is_true_primitive(table, t_empty), "EmptyStruct not true primitive");
    check(!prepare::runtime_object_is_true_primitive(table, t_refs), "RefFieldStruct not true primitive");
    check(!prepare::runtime_object_is_true_primitive(table, t_str), "string not true primitive");
    check(!prepare::runtime_object_is_true_primitive(table, t_obj), "object not true primitive");
    check(!prepare::runtime_object_is_true_primitive(table, t_pub), "PubTop not true primitive");
    check(!prepare::runtime_object_is_true_primitive(table, t_int_arr), "int[] not true primitive");
}

// 2. Live .NET 10.0.14 CoreLib IL execution (normal + GC stress)
void test_live_e2e_execution(types::InstantiationTable& table, types::LayoutTable& layouts,
                             const FixtureImage& fx, Index user_img) {
    RuntimeHarness h{table, layouts, user_img};
    for (const bool stress : {false, true}) {
        // GetGenericArguments & GenericTypeArguments
        check(h.run_i32(fx.m_gen_args_dyn, {0, -1, -1}, stress) == 0u, "int.GetGenericArguments()");
        check(h.run_i32(fx.m_gen_args_dyn, {20, -1, -1}, stress) == 0u, "PubTop.GetGenericArguments()");
        check(h.run_i32(fx.m_gen_args_dyn, {9, 0, -1}, stress) == 110u, "List<int>.GetGenericArguments()");
        check(h.run_i32(fx.m_gen_args_dyn, {34, 0, -1}, stress) == 110u, "PubGenOuter<int>.NestNonGen.GetGenericArguments()");
        check(h.run_i32(fx.m_gen_args_dyn, {36, 0, 1}, stress) == 211u, "PubGenOuter<int>.NestGen<string>.GetGenericArguments()");
        // .NET 10.0.14: List<int>[].GetGenericArguments() unwraps root -> [int], whereas GenericTypeArguments -> []
        check(h.run_i32(fx.m_gen_args_dyn, {11, 0, -1}, stress) == 110u, "List<int>[].GetGenericArguments()");
        check(h.run_i32(fx.m_gen_type_args_dyn, {11, -1, -1}, stress) == 0u, "List<int>[].GenericTypeArguments");
        check(h.run_i32(fx.m_gen_type_args_dyn, {9, 0, -1}, stress) == 110u, "List<int>.GenericTypeArguments");
        check(h.run_i32(fx.m_gen_type_args_dyn, {8, -1, -1}, stress) == 0u, "List<>.GenericTypeArguments");
        check(h.run_i32(fx.m_gen_type_args_dyn, {33, -1, -1}, stress) == 0u, "PubGenOuter<>.NestNonGen.GenericTypeArguments");
        check(h.run_i32(fx.m_gen_args_fresh_mut, {}, stress) == 10u, "GetGenericArguments fresh & isolated");
        rejects([&] { (void)h.run_i32(fx.m_gen_args_open_fail, {}, stress); },
                "List<>.GetGenericArguments() must fail closed");

        // IsVisible
        check(h.run_i32(fx.m_is_visible_const, {}, stress) == 10u, "IsVisible const");
        const std::pair<std::int32_t, U32> vis_cases[] = {
            {0, 1u}, {1, 1u}, {2, 1u}, {3, 1u}, {8, 1u}, {9, 1u}, {10, 0u},
            {20, 1u}, {21, 0u}, {24, 1u}, {25, 1u}, {26, 0u}, {27, 0u},
            {28, 0u}, {29, 0u}, {30, 0u}, {31, 0u}, {32, 1u}, {33, 1u},
            {34, 1u}, {35, 0u}, {36, 1u}, {37, 1u}, {38, 0u}, {42, 0u},
        };
        for (const auto& [idx, expected] : vis_cases) {
            check(h.run_i32(fx.m_is_visible_dyn, {idx}, stress) == expected, "IsVisible dynamic mismatch");
        }

        // DeclaringType & IsNested (including cache hit on repeated call)
        check(h.run_i32(fx.m_declaring_dyn, {0, -1}, stress) == 1u, "int DeclaringType == null");
        check(h.run_i32(fx.m_declaring_dyn, {20, -1}, stress) == 1u, "PubTop DeclaringType == null");
        check(h.run_i32(fx.m_declaring_dyn, {9, -1}, stress) == 1u, "List<int> DeclaringType == null");
        check(h.run_i32(fx.m_declaring_dyn, {39, -1}, stress) == 1u, "NestPub[] DeclaringType == null");
        check(h.run_i32(fx.m_declaring_dyn, {24, 20}, stress) == 1u, "NestPub DeclaringType == PubTop");
        check(h.run_i32(fx.m_declaring_dyn, {25, 24}, stress) == 1u, "Deep DeclaringType == NestPub");
        check(h.run_i32(fx.m_declaring_dyn, {33, 32}, stress) == 1u, "PubGenOuter<>.NestNonGen DeclaringType == PubGenOuter<>");
        check(h.run_i32(fx.m_declaring_dyn, {34, 32}, stress) == 1u, "PubGenOuter<int>.NestNonGen DeclaringType == PubGenOuter<>");
        check(h.run_i32(fx.m_declaring_dyn, {36, 32}, stress) == 1u, "PubGenOuter<int>.NestGen<string> DeclaringType == PubGenOuter<>");
        check(h.run_i32(fx.m_declaring_chain, {}, stress) == 42u, "DeclaringType 3-level chain");
        check(h.run_i32(fx.m_is_nested_dyn, {0}, stress) == 0u, "int !IsNested");
        check(h.run_i32(fx.m_is_nested_dyn, {20}, stress) == 0u, "PubTop !IsNested");
        check(h.run_i32(fx.m_is_nested_dyn, {39}, stress) == 0u, "NestPub[] !IsNested");
        check(h.run_i32(fx.m_is_nested_dyn, {24}, stress) == 1u, "NestPub IsNested");
        check(h.run_i32(fx.m_is_nested_dyn, {34}, stress) == 1u, "PubGenOuter<int>.NestNonGen IsNested");

        // IsInstanceOfType
        struct InstCase { std::int32_t t; std::int32_t o; U32 expected; const char* name; };
        const InstCase inst_cases[] = {
            {2, 0, 0u, "object.IsInstanceOfType(null)"},
            {12, 0, 0u, "int?.IsInstanceOfType(null)"},
            {20, 1, 1u, "PubTop <- PubTop"},
            {20, 2, 1u, "PubTop <- Derived"},
            {22, 1, 0u, "Derived <- PubTop"},
            {7, 3, 1u, "IDisposable <- DispClass"},
            {7, 1, 0u, "IDisposable <- PubTop"},
            {0, 5, 1u, "int <- 42"},
            {12, 5, 1u, "int? <- 42"},
            {4, 5, 1u, "ValueType <- 42"},
            {2, 5, 1u, "object <- 42"},
            {41, 5, 0u, "long <- 42"},
            {40, 6, 0u, "UserEnum <- 0"},
            {0, 8, 0u, "int <- UserEnum(0)"},
            {40, 8, 1u, "UserEnum <- UserEnum(0)"},
            {5, 8, 1u, "Enum <- UserEnum(0)"},
            {3, 5, 0u, "void <- 42"},
            {13, 5, 0u, "Span<int> <- 42"},
            {14, 12, 1u, "int[] <- int[]"},
            {15, 12, 1u, "uint[] <- int[]"},
            {6, 12, 1u, "Array <- int[]"},
            {18, 12, 1u, "IList<int> <- int[]"},
            {17, 13, 1u, "object[] <- string[]"},
            {19, 13, 1u, "IList<object> <- string[]"},
            {14, 13, 0u, "int[] <- string[]"},
            {9, 14, 1u, "List<int> <- List<int>"},
            {8, 14, 0u, "List<> <- List<int>"},
        };
        for (const auto& c : inst_cases) {
            check(h.run_i32(fx.m_is_instance_dyn, {c.t, c.o}, stress) == c.expected, c.name);
        }

        // RuntimeHelpers.GetObjectValue
        check(h.run_i32(fx.m_get_obj_val_dyn, {0}, stress) == 0u, "GetObjectValue(null)");
        check(h.run_i32(fx.m_get_obj_val_dyn, {1}, stress) == 1u, "GetObjectValue(PubTop) same ref");
        check(h.run_i32(fx.m_get_obj_val_dyn, {4}, stress) == 1u, "GetObjectValue(RuntimeType) same ref");
        check(h.run_i32(fx.m_get_obj_val_dyn, {12}, stress) == 1u, "GetObjectValue(int[]) same ref");
        check(h.run_i32(fx.m_get_obj_val_dyn, {5}, stress) == 1u, "GetObjectValue(int) same ref");
        check(h.run_i32(fx.m_get_obj_val_dyn, {8}, stress) == 1u, "GetObjectValue(UserEnum) same ref");
        check(h.run_i32(fx.m_get_obj_val_dyn, {9}, stress) == 1u, "GetObjectValue(bool) same ref");
        check(h.run_i32(fx.m_get_obj_val_dyn, {10}, stress) == 1u, "GetObjectValue(double) same ref");
        check(h.run_i32(fx.m_get_obj_val_dyn, {11}, stress) == 1u, "GetObjectValue(nint) same ref");
        check(h.run_i32(fx.m_get_obj_val_dyn, {15}, stress) == 2u, "GetObjectValue(MutStruct) fresh clone");
        check(h.run_i32(fx.m_get_obj_val_dyn, {16}, stress) == 2u, "GetObjectValue(EmptyStruct) fresh clone");
        check(h.run_i32(fx.m_get_obj_val_dyn, {17}, stress) == 2u, "GetObjectValue(RefFieldStruct) fresh clone");
        check(h.run_i32(fx.m_get_obj_val_dyn, {18}, stress) == 2u, "GetObjectValue(Decimal) fresh clone");
        check(h.run_i32(fx.m_get_obj_val_dyn, {19}, stress) == 2u, "GetObjectValue(Guid) fresh clone");
        check(h.run_i32(fx.m_get_obj_val_null_fold, {}, stress) == 1u, "GetObjectValue folded null");
        check(h.run_i32(fx.m_get_obj_val_nonnull_fold, {}, stress) == 1u, "GetObjectValue folded nonnull");
        check(h.run_i32(fx.m_get_obj_val_mut_clone, {}, stress) == 100u, "GetObjectValue mutation & shallow ref check");

        // RuntimeHelpers.Equals
        check(h.run_i32(fx.m_rh_equals_dyn, {0, 0, 0}, stress) == 1u, "Equals(null, null)");
        check(h.run_i32(fx.m_rh_equals_dyn, {0, 1, 0}, stress) == 0u, "Equals(null, obj)");
        check(h.run_i32(fx.m_rh_equals_dyn, {1, 0, 0}, stress) == 0u, "Equals(obj, null)");
        check(h.run_i32(fx.m_rh_equals_dyn, {1, 1, 1}, stress) == 1u, "Equals(same PubTop)");
        check(h.run_i32(fx.m_rh_equals_dyn, {1, 1, 0}, stress) == 0u, "Equals(diff PubTop)");
        check(h.run_i32(fx.m_rh_equals_dyn, {5, 5, 0}, stress) == 1u, "Equals(42, 42)");
        check(h.run_i32(fx.m_rh_equals_dyn, {5, 6, 0}, stress) == 0u, "Equals(42, 0)");
        check(h.run_i32(fx.m_rh_equals_dyn, {5, 7, 0}, stress) == 0u, "Equals(42, 42L)");
        check(h.run_i32(fx.m_rh_equals_dyn, {6, 8, 0}, stress) == 0u, "Equals(0, UserEnum.0)");
        check(h.run_i32(fx.m_rh_equals_dyn, {16, 16, 0}, stress) == 1u, "Equals(EmptyStruct, EmptyStruct)");
        check(h.run_i32(fx.m_rh_equals_dyn, {19, 19, 0}, stress) == 1u, "Equals(Guid, Guid)");
        check(h.run_i32(fx.m_rh_equals_fold_nn, {}, stress) == 1u, "Equals folded (null, null)");
        check(h.run_i32(fx.m_rh_equals_fold_nx, {}, stress) == 0u, "Equals folded (null, nonnull)");
        check(h.run_i32(fx.m_rh_equals_fold_xn, {}, stress) == 0u, "Equals folded (nonnull, null)");
        check(h.run_i32(fx.m_rh_equals_fold_xx, {}, stress) == 1u, "Equals folded (nonnull, nonnull)");
        check(h.run_i32(fx.m_rh_equals_floats, {}, stress) == 2u, "Equals bitwise floats (+0/-0, NaN)");
        check(h.run_i32(fx.m_rh_equals_decimals, {}, stress) == 2u, "Equals bitwise decimals (1.0m vs 1.00m)");
        check(h.run_i32(fx.m_rh_equals_structs, {}, stress) == 6u, "Equals custom struct & RefFieldStruct");
    }
}

// 3. AOT mixed manifest, anti-tamper across all 6 methods & 12 services, and negative controls
void test_tamper_aot_and_negatives(types::InstantiationTable& table, const FixtureImage& fx, Index user_img) {
    const auto find_method = [](prepare::CallPlan& plan, U32 core_token) -> prepare::PlannedMethod& {
        for (auto& m : plan.methods) {
            if (m.definition.token == core_token) return m;
        }
        throw std::runtime_error("missing expected CoreLib method in plan");
    };
    const auto find_service_site = [](const ir::CheckedMethod& cm, Service svc, Index il) -> Index {
        for (Index i = 0; i < cm.sites.size(); ++i) {
            if (cm.sites[i].binding.service == static_cast<Index>(svc) && cm.sites[i].il_offset == il) {
                return i;
            }
        }
        throw std::runtime_error("missing expected service site");
    };
    const auto compile_check = [](const prepare::CallPlan& plan) {
        vm::StaticState statics;
        (void)runtime::compile_calls(plan, statics);
    };

    // AOT describe_mixed succeeds for every Wave 14 entry
    for (const U32 entry_tok : {
        fx.m_gen_args_dyn, fx.m_is_visible_dyn, fx.m_declaring_dyn,
        fx.m_is_instance_dyn, fx.m_get_obj_val_dyn, fx.m_rh_equals_dyn
    }) {
        const auto plan = prepare::plan_managed(table, table.entry({user_img, entry_tok}));
        const auto proof = aot::describe_mixed(plan, table);
        check(!proof.words.empty(), "AOT mixed proof unexpectedly empty");
    }

    const auto check_method_tamper = [&](U32 entry_tok, U32 core_tok, Service svc, Index il) {
        const auto entry = table.entry({user_img, entry_tok});
        const auto clean = prepare::plan_managed(table, entry);
        // Clean plan passes all verifiers
        {
            auto p = clean;
            const auto& pm = find_method(p, core_tok);
            prepare::validate_type_consumers(p, pm);
            for (const auto& s : pm.checked.sites) {
                if (s.binding.service &&
                    prepare::is_runtime_type_service(static_cast<Service>(s.binding.service))) {
                    check(prepare::valid_runtime_type_site(table, pm.id, s),
                          "clean Wave 14 service site rejected");
                }
            }
            compile_check(p);
        }
        // Tamper 1: shift IL offset
        {
            auto p = clean;
            auto& pm = find_method(p, core_tok);
            auto& site = pm.checked.sites[find_service_site(pm.checked, svc, il)];
            site.il_offset += 1u;
            check(!prepare::valid_runtime_type_site(table, pm.id, site),
                  "shifted il_offset accepted");
            rejects([&] { prepare::validate_type_consumers(p, pm); },
                    "shifted il_offset accepted by validate_type_consumers");
            rejects([&] { compile_check(p); },
                    "shifted il_offset accepted by compile_calls");
        }
        // Tamper 2: delete service tag
        {
            auto p = clean;
            auto& pm = find_method(p, core_tok);
            auto& site = pm.checked.sites[find_service_site(pm.checked, svc, il)];
            site.binding.service = 0u;
            rejects([&] { prepare::validate_type_consumers(p, pm); },
                    "deleted service tag accepted");
            rejects([&] { compile_check(p); },
                    "deleted service tag accepted by compile_calls");
        }
        // Tamper 3: strip slot 0 root
        {
            auto p = clean;
            auto& pm = find_method(p, core_tok);
            auto& site = pm.checked.sites[find_service_site(pm.checked, svc, il)];
            check(!site.roots.empty() && site.roots.front().slot == 0u, "expected slot 0 root");
            site.roots.erase(site.roots.begin());
            check(!prepare::valid_runtime_type_site(table, pm.id, site),
                  "stripped slot 0 root accepted");
            rejects([&] { prepare::validate_type_consumers(p, pm); },
                    "stripped slot 0 root accepted by validate_type_consumers");
            rejects([&] { compile_check(p); },
                    "stripped slot 0 root accepted by compile_calls");
        }
        // Tamper 4: forge result type
        {
            auto p = clean;
            auto& pm = find_method(p, core_tok);
            auto& site = pm.checked.sites[find_service_site(pm.checked, svc, il)];
            const auto bogus = table.szarray(table.primitive(0x08));
            site.result = {ir::Kind::Ref, bogus};
            site.binding.value = {ir::Kind::Ref, bogus};
            check(!prepare::valid_runtime_type_site(table, pm.id, site),
                  "forged result type accepted");
            rejects([&] { prepare::validate_type_consumers(p, pm); },
                    "forged result type accepted by validate_type_consumers");
            rejects([&] { compile_check(p); },
                    "forged result type accepted by compile_calls");
        }
        // Tamper 5: Static AOT refusal (!plan.instances)
        {
            auto p = clean;
            p.instances = nullptr;
            const auto& pm = find_method(p, core_tok);
            rejects([&] { prepare::validate_type_consumers(p, pm); },
                    "null plan.instances accepted");
            rejects([&] { compile_check(p); },
                    "null plan.instances accepted by compile_calls");
        }
    };

    check_method_tamper(fx.m_gen_args_dyn, 0x06000754u, Service::RuntimeTypeHandleChecked, 0x03u);
    check_method_tamper(fx.m_gen_args_dyn, 0x06000754u, Service::TypeHandleBorrow, 0x0bu);
    check_method_tamper(fx.m_gen_args_dyn, 0x06000754u, Service::RuntimeTypeArraySlotBorrow, 0x12u);
    check_method_tamper(fx.m_gen_args_dyn, 0x06000754u, Service::RuntimeTypeGetInstantiation, 0x18u);
    check_method_tamper(fx.m_is_visible_dyn, 0x06000747u, Service::RuntimeTypeRefBorrow, 0x02u);
    check_method_tamper(fx.m_is_visible_dyn, 0x06000747u, Service::RuntimeTypeIsVisible, 0x07u);
    check_method_tamper(fx.m_declaring_dyn, 0x0600074fu, Service::RuntimeTypeIsTypeDesc, 0x0fu);
    check_method_tamper(fx.m_declaring_dyn, 0x0600074fu, Service::RuntimeTypeCorElementType, 0x18u);
    check_method_tamper(fx.m_declaring_dyn, 0x0600074fu, Service::RuntimeTypeDeclaringTypeId, 0x46u);
    check_method_tamper(fx.m_declaring_dyn, 0x0600074fu, Service::RuntimeTypeFromDeclaringId, 0x57u);
    check_method_tamper(fx.m_is_instance_dyn, 0x06000877u, Service::RuntimeTypeHandlePointerView, 0x09u);
    check_method_tamper(fx.m_is_instance_dyn, 0x06000877u, Service::RuntimeTypeIsInstanceOf, 0x0fu);
    check_method_tamper(fx.m_get_obj_val_dyn, 0x060080fbu, Service::ObjectTableView, 0x06u);
    check_method_tamper(fx.m_get_obj_val_dyn, 0x060080fbu, Service::ObjectIsValueType, 0x0du);
    check_method_tamper(fx.m_get_obj_val_dyn, 0x060080fbu, Service::ObjectIsPrimitive, 0x15u);
    check_method_tamper(fx.m_rh_equals_dyn, 0x06008109u, Service::ObjectTypeId, 0x0fu);
    check_method_tamper(fx.m_rh_equals_dyn, 0x06008109u, Service::TypeIdIsValueType, 0x16u);
    check_method_tamper(fx.m_rh_equals_dyn, 0x06008109u, Service::ObjectTypeId, 0x21u);
    check_method_tamper(fx.m_rh_equals_dyn, 0x06008109u, Service::RuntimeHelpersContentEquals, 0x2cu);

    // Corrupted folded proofs in GetObjectValue & RuntimeHelpers.Equals must be rejected
    for (const auto& [entry_tok, core_tok] : std::vector<std::pair<U32, U32>>{
        {fx.m_get_obj_val_null_fold, 0x060080fbu},
        {fx.m_get_obj_val_nonnull_fold, 0x060080fbu},
        {fx.m_rh_equals_fold_nn, 0x06008109u},
        {fx.m_rh_equals_fold_nx, 0x06008109u},
        {fx.m_rh_equals_fold_xn, 0x06008109u},
        {fx.m_rh_equals_fold_xx, 0x06008109u},
    }) {
        auto p = prepare::plan_managed(table, table.entry({user_img, entry_tok}));
        auto& pm = find_method(p, core_tok);
        prepare::validate_type_consumers(p, pm);
        compile_check(p);
        check(!pm.checked.proofs.empty(), "expected branch proof in folded method");
        pm.checked.proofs.front().taken = !pm.checked.proofs.front().taken;
        rejects([&] { prepare::validate_type_consumers(p, pm); },
                "corrupted folded proof accepted");
        rejects([&] { compile_check(p); },
                "corrupted folded proof accepted by compile_calls");
    }

    // User-method service injection must be rejected for every new service
    const Service all_new_services[] = {
        Service::RuntimeTypeArraySlotBorrow, Service::RuntimeTypeGetInstantiation,
        Service::RuntimeTypeIsVisible, Service::RuntimeTypeDeclaringTypeId,
        Service::RuntimeTypeFromDeclaringId, Service::RuntimeTypeHandlePointerView,
        Service::RuntimeTypeIsInstanceOf, Service::ObjectTableView,
        Service::ObjectIsValueType, Service::ObjectIsPrimitive,
        Service::TypeIdIsValueType, Service::RuntimeHelpersContentEquals
    };
    const auto user_plan = prepare::plan_managed(table, table.entry({user_img, fx.m_is_visible_const}));
    for (const Service s : all_new_services) {
        check(prepare::is_runtime_type_service(s), "new service missing from is_runtime_type_service");
        auto p = user_plan;
        auto& um = p.methods.front();
        check(!um.checked.sites.empty(), "expected user method site");
        um.checked.sites.front().binding.service = static_cast<Index>(s);
        rejects([&] { prepare::validate_type_consumers(p, um); },
                "user-method service injection accepted");
    }

    // Dynamic reflection must remain refused
    for (const U32 neg_tok : {
        fx.m_neg_make_generic, fx.m_neg_make_array, fx.m_neg_make_byref, fx.m_neg_make_pointer
    }) {
        rejects([&] { (void)prepare::plan_managed(table, table.entry({user_img, neg_tok})); },
                "dynamic reflection unexpectedly admitted");
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc >= 2, "expected CoreLib DLL path");
        const loader::FrameworkInput core(view(read_file(argv[1])), "win-x64",
                                          loader::FrameworkRole::CoreLib);
        const FixtureImage fx(core.image());
        const metadata::CliImage user(view(fx.pe));
        const std::vector<const loader::FrameworkInput*> framework{&core};
        const types::BindingScope scope({&core.image(), &user}, framework);
        types::InstantiationTable table(scope);
        types::LayoutTable layouts(table);

        test_helper_oracle_matrix(table, fx, 1u);
        test_live_e2e_execution(table, layouts, fx, 1u);
        test_tamper_aot_and_negatives(table, fx, 1u);

        std::puts("Wave 14 RuntimeType & RuntimeHelpers E2E + GC stress + AOT + anti-tamper OK");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "unexpected failure %d %s token %08x il %08x file %08x\n",
                     static_cast<int>(failure.code), failure.reason, failure.token,
                     failure.il_offset, failure.file_offset);
    } catch (const std::exception& ex) {
        std::fprintf(stderr, "%s\n", ex.what());
    }
    return 1;
}
