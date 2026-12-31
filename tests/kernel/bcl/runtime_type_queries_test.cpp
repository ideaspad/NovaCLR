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

// Self-contained CLI PE fixture exercising all closed System.Type metadata queries
// against real .NET 10.0.14 CoreLib IL.
struct FixtureImage {
    std::vector<U8> pe;
    // User TypeDefs
    U32 td_pub = 0;
    U32 td_notpub = 0;
    U32 td_sealed = 0;
    U32 td_abstract = 0;
    U32 td_derived = 0;
    U32 td_iface = 0;
    U32 td_struct = 0;
    U32 td_explicit = 0;
    U32 td_enum = 0;
    U32 td_nested_pub = 0;
    U32 td_nested_priv = 0;
    U32 td_nested_fam = 0;
    U32 td_nested_asm = 0;
    U32 td_nested_fam_and = 0;
    U32 td_nested_fam_or = 0;
    U32 td_gen_outer = 0;
    U32 td_gen_inner = 0;
    U32 td_ref_struct = 0;
    U32 td_user_gen_iface = 0;
    U32 td_closed_from_list_int = 0;
    U32 td_open_sub_closed = 0;
    U32 td_open_sub_nongen_closed = 0;
    U32 td_open_sub_open = 0;
    U32 td_gen_nested_sub_list_int = 0;
    // CoreLib TypeRefs
    U32 tr_object = 0;
    U32 tr_valuetype = 0;
    U32 tr_enum = 0;
    U32 tr_array = 0;
    U32 tr_idisposable = 0;
    U32 tr_day_of_week = 0;
    U32 tr_list = 0;
    U32 tr_nullable = 0;
    U32 tr_span = 0;
    U32 tr_com_object = 0;
    U32 tr_ienum_g = 0;
    U32 tr_icomp_g = 0;
    U32 tr_ilist_g = 0;
    U32 tr_eq_cmp_g = 0;
    // TypeSpecs
    U32 ts_int_arr = 0;
    U32 ts_uint_arr = 0;
    U32 ts_str_arr = 0;
    U32 ts_obj_arr = 0;
    U32 ts_nested_priv_arr = 0;
    U32 ts_int_md2 = 0;
    U32 ts_list_int = 0;
    U32 ts_list_str = 0;
    U32 ts_list_var0 = 0;
    U32 ts_list_int_arr = 0;
    U32 ts_nullable_int = 0;
    U32 ts_span_int = 0;
    U32 ts_int_ptr = 0;
    U32 ts_fnptr_void = 0;
    U32 ts_gen_outer_int_inner = 0;
    U32 ts_eq_int = 0;
    U32 ts_eq_byte = 0;
    U32 ts_eq_str = 0;
    U32 ts_eq_obj = 0;
    // Entry methods
    U32 m_anchor = 0;
    U32 m_attr_dyn = 0;
    U32 m_is_value_dyn = 0;
    U32 m_is_class_dyn = 0;
    U32 m_is_gp_dyn = 0;
    U32 m_is_gtp_dyn = 0;
    U32 m_is_gmp_dyn = 0;
    U32 m_assignable_from_dyn = 0;
    U32 m_assignable_from_null = 0;
    U32 m_assignable_to_dyn = 0;
    U32 m_is_com_dyn = 0;
    U32 m_is_equiv_dyn = 0;
    U32 m_is_equiv_null = 0;
    U32 m_is_cgt_dyn = 0;
    U32 m_is_tdef_dyn = 0;
    U32 m_base_eq_dyn = 0;
    U32 m_base_iface_const = 0;
    U32 m_base_class_const = 0;
    U32 m_is_subclass_dyn = 0;
    U32 m_is_byref_like_dyn = 0;
    U32 m_is_unmanaged_fn_dyn = 0;
    U32 m_contains_gp_dyn = 0;
    U32 m_get_elem_dyn = 0;
    U32 m_null_rth_cgp = 0;
    U32 m_eq_multi_int_str = 0;
    U32 m_eq_multi_all_four = 0;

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

        const U32 s_mod = add_str("TypeQueriesUser.dll");
        const U32 s_asm = add_str("TypeQueriesUser");
        const U32 s_core = add_str(c_name);
        const U32 s_sys = add_str("System");
        const U32 s_scg = add_str("System.Collections.Generic");
        const U32 s_srcs = add_str("System.Runtime.CompilerServices");
        const U32 s_sref = add_str("System.Reflection");
        const U32 s_ns = add_str("QueryFixture");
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
        const U32 tr_type = push_tr(s_sys, "Type");
        const U32 tr_rth = push_tr(s_sys, "RuntimeTypeHandle");
        const U32 tr_type_attrs = push_tr(s_sref, "TypeAttributes");
        const U32 tr_byref_attr = push_tr(s_srcs, "IsByRefLikeAttribute");
        tr_idisposable = push_tr(s_sys, "IDisposable");
        tr_day_of_week = push_tr(s_sys, "DayOfWeek");
        tr_list = push_tr(s_scg, "List`1");
        tr_nullable = push_tr(s_sys, "Nullable`1");
        tr_span = push_tr(s_sys, "Span`1");
        tr_com_object = push_tr(s_sys, "__ComObject");
        const U32 tr_int32 = push_tr(s_sys, "Int32");
        const U32 tr_string = push_tr(s_sys, "String");
        const U32 tr_member_info = push_tr(s_sref, "MemberInfo");
        tr_ienum_g = push_tr(s_scg, "IEnumerable`1");
        tr_icomp_g = push_tr(s_sys, "IComparable`1");
        tr_ilist_g = push_tr(s_scg, "IList`1");
        tr_eq_cmp_g = push_tr(s_scg, "EqualityComparer`1");

        const U32 ext_obj = ((tr_object & 0xffffffu) << 2) | 1u;
        const U32 ext_vt = ((tr_valuetype & 0xffffffu) << 2) | 1u;
        const U32 ext_enum = ((tr_enum & 0xffffffu) << 2) | 1u;

        struct MemberRefRow { U32 parent, name, sig; };
        std::vector<MemberRefRow> member_refs;
        auto push_mr = [&](U32 type_ref_tok, const char* name, const std::vector<U8>& sig) -> U32 {
            member_refs.push_back({((type_ref_tok & 0xffffffu) << 3) | 1u, add_str(name), add_blob(sig)});
            return 0x0a000000u | static_cast<U32>(member_refs.size());
        };
        std::vector<U8> sig_from_handle{0x00u, 0x01u, 0x12u};
        push_type_def_or_ref(sig_from_handle, tr_type);
        sig_from_handle.push_back(0x11u);
        push_type_def_or_ref(sig_from_handle, tr_rth);
        const U32 mr_from_handle = push_mr(tr_type, "GetTypeFromHandle", sig_from_handle);

        std::vector<U8> sig_get_attrs{0x20u, 0x00u, 0x11u};
        push_type_def_or_ref(sig_get_attrs, tr_type_attrs);
        const U32 mr_get_attrs = push_mr(tr_type, "get_Attributes", sig_get_attrs);
        const U32 mr_is_vt = push_mr(tr_type, "get_IsValueType", {0x20u, 0x00u, 0x02u});
        const U32 mr_is_class = push_mr(tr_type, "get_IsClass", {0x20u, 0x00u, 0x02u});
        const U32 mr_is_gp = push_mr(tr_type, "get_IsGenericParameter", {0x20u, 0x00u, 0x02u});
        const U32 mr_is_gtp = push_mr(tr_type, "get_IsGenericTypeParameter", {0x20u, 0x00u, 0x02u});
        const U32 mr_is_gmp = push_mr(tr_type, "get_IsGenericMethodParameter", {0x20u, 0x00u, 0x02u});
        const U32 mr_is_com = push_mr(tr_type, "get_IsCOMObject", {0x20u, 0x00u, 0x02u});
        const U32 mr_is_cgt = push_mr(tr_type, "get_IsConstructedGenericType", {0x20u, 0x00u, 0x02u});
        const U32 mr_is_tdef = push_mr(tr_type, "get_IsTypeDefinition", {0x20u, 0x00u, 0x02u});
        const U32 mr_is_brl = push_mr(tr_type, "get_IsByRefLike", {0x20u, 0x00u, 0x02u});
        const U32 mr_is_ufn = push_mr(tr_type, "get_IsUnmanagedFunctionPointer", {0x20u, 0x00u, 0x02u});
        const U32 mr_contains_gp = push_mr(tr_type, "get_ContainsGenericParameters", {0x20u, 0x00u, 0x02u});

        std::vector<U8> sig_type_bool{0x20u, 0x01u, 0x02u, 0x12u};
        push_type_def_or_ref(sig_type_bool, tr_type);
        const U32 mr_assignable_from = push_mr(tr_type, "IsAssignableFrom", sig_type_bool);
        const U32 mr_assignable_to = push_mr(tr_type, "IsAssignableTo", sig_type_bool);
        const U32 mr_is_equiv = push_mr(tr_type, "IsEquivalentTo", sig_type_bool);
        const U32 mr_is_subclass = push_mr(tr_type, "IsSubclassOf", sig_type_bool);

        std::vector<U8> sig_ret_type{0x20u, 0x00u, 0x12u};
        push_type_def_or_ref(sig_ret_type, tr_type);
        const U32 mr_get_base = push_mr(tr_type, "get_BaseType", sig_ret_type);
        const U32 mr_get_elem = push_mr(tr_type, "GetElementType", sig_ret_type);

        std::vector<U8> sig_op_eq{0x00u, 0x02u, 0x02u, 0x12u};
        push_type_def_or_ref(sig_op_eq, tr_type);
        sig_op_eq.push_back(0x12u);
        push_type_def_or_ref(sig_op_eq, tr_type);
        const U32 mr_type_eq = push_mr(tr_type, "op_Equality", sig_op_eq);
        const U32 mr_byref_ctor = push_mr(tr_byref_attr, ".ctor", {0x20u, 0x00u, 0x01u});
        const U32 mr_rth_cgv = push_mr(tr_rth, "ContainsGenericVariables", {0x20u, 0x00u, 0x02u});
        const U32 mr_mi_name = push_mr(tr_member_info, "get_Name", {0x20u, 0x00u, 0x0eu});
        auto push_mr_ts = [&](U32 ts_tok, const char* name, const std::vector<U8>& sig) -> U32 {
            member_refs.push_back({((ts_tok & 0xffffffu) << 3) | 4u, add_str(name), add_blob(sig)});
            return 0x0a000000u | static_cast<U32>(member_refs.size());
        };

        struct FieldRow { U32 flags, name, sig; };
        std::vector<FieldRow> fields;
        struct MethodRow { U32 rva, impl, flags, name, sig; };
        std::vector<MethodRow> methods;
        struct StandAloneSigRow { U32 sig; };
        std::vector<StandAloneSigRow> stand_alone_sigs;
        auto push_lsig = [&](const std::vector<U8>& sig) -> U32 {
            stand_alone_sigs.push_back({add_blob(sig)});
            return 0x11000000u | static_cast<U32>(stand_alone_sigs.size());
        };
        std::vector<U8> body_bytes;
        auto push_method = [&](const char* name, const std::vector<U8>& sig,
                               const std::vector<U8>& il, U32 lsig = 0, U16 max_stack = 8) -> U32 {
            while (body_bytes.size() % 4 != 0) body_bytes.push_back(0);
            const U32 rva = 0x2080u + static_cast<U32>(body_bytes.size());
            if (!lsig && il.size() < 64u && max_stack <= 8u) {
                body_bytes.push_back(static_cast<U8>((il.size() << 2) | 2u));
            } else {
                const U16 flags = static_cast<U16>(0x3003u | (lsig ? 0x0010u : 0u));
                body_bytes.push_back(static_cast<U8>(flags & 0xffu));
                body_bytes.push_back(static_cast<U8>(flags >> 8));
                body_bytes.push_back(static_cast<U8>(max_stack & 0xffu));
                body_bytes.push_back(static_cast<U8>(max_stack >> 8));
                put_u32(body_bytes, static_cast<U32>(il.size()));
                put_u32(body_bytes, lsig);
            }
            body_bytes.insert(body_bytes.end(), il.begin(), il.end());
            methods.push_back({rva, 0u, 0x0096u, add_str(name), add_blob(sig)});
            return 0x06000000u | static_cast<U32>(methods.size());
        };

        struct TypeDefRow { U32 flags, name, ns, extends, fl, ml; };
        std::vector<TypeDefRow> types;
        auto push_td = [&](U32 flags, const char* name, U32 ns, U32 ext) -> U32 {
            types.push_back({flags, add_str(name), ns, ext,
                             static_cast<U32>(fields.size() + 1u),
                             static_cast<U32>(methods.size() + 1u)});
            return 0x02000000u | static_cast<U32>(types.size());
        };

        // Build TypeSpecs first so methods can reference their tokens!
        std::vector<U32> type_specs;
        auto push_ts = [&](const std::vector<U8>& sig) -> U32 {
            type_specs.push_back(add_blob(sig));
            return 0x1b000000u | static_cast<U32>(type_specs.size());
        };

        // Reserve TypeDef layout order (1..19):
        // 1: <Module>
        (void)push_td(0x0000u, "<Module>", 0u, 0u);
        // 2: PublicClass
        td_pub = push_td(0x00100001u, "PublicClass", s_ns, ext_obj);
        // 3: NotPublicClass
        td_notpub = push_td(0x00100000u, "NotPublicClass", s_ns, ext_obj);
        // 4: SealedClass
        td_sealed = push_td(0x00100101u, "SealedClass", s_ns, ext_obj);
        // 5: AbstractClass
        td_abstract = push_td(0x00100081u, "AbstractClass", s_ns, ext_obj);
        // 6: DerivedClass : PublicClass (implements IUser)
        const U32 ext_pub = ((td_pub & 0xffffffu) << 2) | 0u;
        td_derived = push_td(0x00100001u, "DerivedClass", s_ns, ext_pub);
        // 7: IUser
        td_iface = push_td(0x001000a1u, "IUser", s_ns, 0u);
        // 8: UserStruct
        td_struct = push_td(0x00100109u, "UserStruct", s_ns, ext_vt);
        fields.push_back({0x0006u, add_str("Value"), add_blob({0x06, 0x08})});
        // 9: ExplicitStruct
        td_explicit = push_td(0x00100111u, "ExplicitStruct", s_ns, ext_vt);
        fields.push_back({0x0006u, add_str("X"), add_blob({0x06, 0x08})});
        // 10: UserEnum
        td_enum = push_td(0x00100101u, "UserEnum", s_ns, ext_enum);
        fields.push_back({0x0606u, add_str("value__"), add_blob({0x06, 0x08})});
        // 11..16: Nested visibilities under PublicClass
        td_nested_pub = push_td(0x00100002u, "NestedPub", 0u, ext_obj);
        td_nested_priv = push_td(0x00100003u, "NestedPriv", 0u, ext_obj);
        td_nested_fam = push_td(0x00100004u, "NestedFam", 0u, ext_obj);
        td_nested_asm = push_td(0x00100005u, "NestedAsm", 0u, ext_obj);
        td_nested_fam_and = push_td(0x00100006u, "NestedFamAND", 0u, ext_obj);
        td_nested_fam_or = push_td(0x00100007u, "NestedFamOR", 0u, ext_obj);
        // 17..18: GenOuter`1 & GenOuter`1+Inner
        td_gen_outer = push_td(0x00100001u, "GenOuter`1", s_ns, ext_obj);
        td_gen_inner = push_td(0x00100002u, "Inner", 0u, ext_obj);
        // 19: MyRefStruct (IsByRefLikeAttribute)
        td_ref_struct = push_td(0x00100109u, "MyRefStruct", s_ns, ext_vt);
        fields.push_back({0x0006u, add_str("Len"), add_blob({0x06, 0x08})});

        // Pre-create List<int>, List<string>, List<!0>, EqualityComparer<T> TypeSpecs so
        // derived open-generic TypeDefs and multi-type EqualityComparer tests can reference them.
        {
            std::vector<U8> s{0x15u, 0x12u};
            push_type_def_or_ref(s, tr_list);
            s.push_back(0x01u);
            s.push_back(0x08u);
            ts_list_int = push_ts(s);
            std::vector<U8> a{0x1du};
            a.insert(a.end(), s.begin(), s.end());
            ts_list_int_arr = push_ts(a);
        }
        {
            std::vector<U8> s{0x15u, 0x12u};
            push_type_def_or_ref(s, tr_list);
            s.push_back(0x01u);
            s.push_back(0x0eu);
            ts_list_str = push_ts(s);
        }
        {
            std::vector<U8> s{0x15u, 0x12u};
            push_type_def_or_ref(s, tr_list);
            s.push_back(0x01u);
            s.push_back(0x13u);
            s.push_back(0x00u);
            ts_list_var0 = push_ts(s);
        }
        auto push_eq_ts = [&](U8 elem_sig) -> U32 {
            std::vector<U8> s{0x15u, 0x12u};
            push_type_def_or_ref(s, tr_eq_cmp_g);
            s.push_back(0x01u);
            s.push_back(elem_sig);
            return push_ts(s);
        };
        ts_eq_int = push_eq_ts(0x08u);
        ts_eq_byte = push_eq_ts(0x05u);
        ts_eq_str = push_eq_ts(0x0eu);
        ts_eq_obj = push_eq_ts(0x1cu);

        const U32 ext_list_int = ((ts_list_int & 0xffffffu) << 2) | 2u;
        const U32 ext_list_var0 = ((ts_list_var0 & 0xffffffu) << 2) | 2u;

        // 20: IUserGen`1<T> (open generic interface)
        td_user_gen_iface = push_td(0x001000a1u, "IUserGen`1", s_ns, 0u);
        // 21: ClosedDerivedFromListInt : List<int>
        td_closed_from_list_int = push_td(0x00100001u, "ClosedDerivedFromListInt", s_ns, ext_list_int);
        const U32 ext_closed_from_list_int = ((td_closed_from_list_int & 0xffffffu) << 2) | 0u;
        // 22: OpenSubClosedBase`1<T> : List<int>
        td_open_sub_closed = push_td(0x00100001u, "OpenSubClosedBase`1", s_ns, ext_list_int);
        // 23: OpenSubNonGenOfClosedBase`1<T> : ClosedDerivedFromListInt
        td_open_sub_nongen_closed = push_td(0x00100001u, "OpenSubNonGenOfClosedBase`1", s_ns, ext_closed_from_list_int);
        // 24: OpenSubOpenBase`1<T> : List<T>
        td_open_sub_open = push_td(0x00100001u, "OpenSubOpenBase`1", s_ns, ext_list_var0);
        // 25: GenOuter`1+NestedSubListInt : List<int>
        td_gen_nested_sub_list_int = push_td(0x00100002u, "NestedSubListInt", 0u, ext_list_int);

        // Build remaining TypeSpecs now that all TypeDefs have tokens
        ts_int_arr = push_ts({0x1du, 0x08u});
        ts_uint_arr = push_ts({0x1du, 0x09u});
        ts_str_arr = push_ts({0x1du, 0x0eu});
        ts_obj_arr = push_ts({0x1du, 0x1cu});
        {
            std::vector<U8> s{0x1du, 0x12u};
            push_type_def_or_ref(s, td_nested_priv);
            ts_nested_priv_arr = push_ts(s);
        }
        ts_int_md2 = push_ts({0x14u, 0x08u, 0x02u, 0x00u, 0x00u});
        {
            std::vector<U8> s{0x15u, 0x11u};
            push_type_def_or_ref(s, tr_nullable);
            s.push_back(0x01u);
            s.push_back(0x08u);
            ts_nullable_int = push_ts(s);
        }
        {
            std::vector<U8> s{0x15u, 0x11u};
            push_type_def_or_ref(s, tr_span);
            s.push_back(0x01u);
            s.push_back(0x08u);
            ts_span_int = push_ts(s);
        }
        ts_int_ptr = push_ts({0x0fu, 0x08u});
        ts_fnptr_void = push_ts({0x1bu, 0x00u, 0x00u, 0x01u});
        {
            std::vector<U8> s{0x15u, 0x12u};
            push_type_def_or_ref(s, td_gen_inner);
            s.push_back(0x01u);
            s.push_back(0x08u);
            ts_gen_outer_int_inner = push_ts(s);
        }

        std::vector<U8> sig_eq_get_def{0x00u, 0x00u, 0x15u, 0x12u};
        push_type_def_or_ref(sig_eq_get_def, tr_eq_cmp_g);
        sig_eq_get_def.push_back(0x01u);
        sig_eq_get_def.push_back(0x13u);
        sig_eq_get_def.push_back(0x00u);
        const std::vector<U8> sig_eq_equals{0x20u, 0x02u, 0x02u, 0x13u, 0x00u, 0x13u, 0x00u};
        const U32 mr_eq_int_def = push_mr_ts(ts_eq_int, "get_Default", sig_eq_get_def);
        const U32 mr_eq_int_eq = push_mr_ts(ts_eq_int, "Equals", sig_eq_equals);
        const U32 mr_eq_byte_def = push_mr_ts(ts_eq_byte, "get_Default", sig_eq_get_def);
        const U32 mr_eq_byte_eq = push_mr_ts(ts_eq_byte, "Equals", sig_eq_equals);
        const U32 mr_eq_str_def = push_mr_ts(ts_eq_str, "get_Default", sig_eq_get_def);
        const U32 mr_eq_str_eq = push_mr_ts(ts_eq_str, "Equals", sig_eq_equals);
        const U32 mr_eq_obj_def = push_mr_ts(ts_eq_obj, "get_Default", sig_eq_get_def);
        const U32 mr_eq_obj_eq = push_mr_ts(ts_eq_obj, "Equals", sig_eq_equals);

        // 26: Runner class holding all test entry methods
        (void)push_td(0x00100001u, "Runner", s_ns, ext_obj);
        m_anchor = push_method("Anchor", {0x00, 0x00, 0x01}, {0x2a});

        // Helper: emit dynamic selector `Type Select(int k)` as inline IL fragment:
        // Given arg 0 == k, pushes Type for tok_a (if k==0) else tok_b (if k!=0),
        // or supports 3-way/N-way via helper below.
        auto emit_typeof = [&](std::vector<U8>& il, U32 tok) {
            il.push_back(0xd0u); put_u32(il, tok);
            il.push_back(0x28u); put_u32(il, mr_from_handle);
        };
        // Emit: Type t = (arg0 == 0) ? typeof(tok0) : (arg0 == 1) ? typeof(tok1) : ...
        // Using simple branch chain onto stack (guaranteed merge via meet_fact!).
        auto emit_pick_type = [&](std::vector<U8>& il, const std::vector<U32>& toks, bool null_default = false) {
            // For N items: for i in 0..N-1:
            //   ldarg.0; ldc.i4 i; bne.un.s next; typeof(toks[i]); br end
            //   next: ...
            //   default: typeof(toks.back()) or ldnull
            // We patch 4-byte branch offsets (br/bne.un).
            std::vector<std::size_t> end_jumps;
            const std::size_t count = null_default ? toks.size() : toks.size() - 1u;
            for (std::size_t i = 0; i < count; ++i) {
                il.push_back(0x02u);  // ldarg.0
                il.push_back(0x20u); put_u32(il, static_cast<U32>(i));
                il.push_back(0x40u);  // bne.un <rel32>
                const std::size_t next_pos = il.size();
                put_u32(il, 0u);
                emit_typeof(il, toks[i]);
                il.push_back(0x38u);  // br <rel32>
                end_jumps.push_back(il.size());
                put_u32(il, 0u);
                const auto rel_next = static_cast<U32>(il.size() - (next_pos + 4u));
                std::memcpy(il.data() + next_pos, &rel_next, 4u);
            }
            if (null_default) {
                il.push_back(0x14u);  // ldnull
            } else {
                emit_typeof(il, toks.back());
            }
            const std::size_t end_off = il.size();
            for (std::size_t jp : end_jumps) {
                const auto rel = static_cast<U32>(end_off - (jp + 4u));
                std::memcpy(il.data() + jp, &rel, 4u);
            }
        };
        auto emit_unary_query = [&](const std::vector<U32>& toks, U32 prop_mr) {
            std::vector<U8> il;
            emit_pick_type(il, toks);
            il.push_back(0x6fu); put_u32(il, prop_mr);
            il.push_back(0x2au);
            return il;
        };
        auto emit_binary_query = [&](const std::vector<U32>& left_toks, const std::vector<U32>& right_toks,
                                     U32 method_mr, bool right_null_default = false) {
            // arg0 selects left, arg1 selects right!
            std::vector<U8> il;
            emit_pick_type(il, left_toks);
            // Pick right using arg1 (ldarg.1 = 0x03)
            std::vector<std::size_t> end_jumps;
            const std::size_t count = right_null_default ? right_toks.size() : right_toks.size() - 1u;
            for (std::size_t i = 0; i < count; ++i) {
                il.push_back(0x03u);  // ldarg.1
                il.push_back(0x20u); put_u32(il, static_cast<U32>(i));
                il.push_back(0x40u);  // bne.un
                const std::size_t next_pos = il.size();
                put_u32(il, 0u);
                emit_typeof(il, right_toks[i]);
                il.push_back(0x38u);  // br
                end_jumps.push_back(il.size());
                put_u32(il, 0u);
                const auto rel_next = static_cast<U32>(il.size() - (next_pos + 4u));
                std::memcpy(il.data() + next_pos, &rel_next, 4u);
            }
            if (right_null_default) {
                il.push_back(0x14u);
            } else {
                emit_typeof(il, right_toks.back());
            }
            const std::size_t end_off = il.size();
            for (std::size_t jp : end_jumps) {
                const auto rel = static_cast<U32>(end_off - (jp + 4u));
                std::memcpy(il.data() + jp, &rel, 4u);
            }
            il.push_back(0x6fu); put_u32(il, method_mr);
            il.push_back(0x2au);
            return il;
        };

        const std::vector<U32> all_query_types{
            tr_int32,          // 0: int
            tr_string,         // 1: string
            tr_object,         // 2: object
            tr_valuetype,      // 3: ValueType
            tr_enum,           // 4: Enum
            tr_day_of_week,    // 5: DayOfWeek
            tr_idisposable,    // 6: IDisposable
            ts_int_arr,        // 7: int[]
            ts_nested_priv_arr,// 8: NestedPriv[]
            ts_list_int,       // 9: List<int>
            tr_list,           // 10: List<>
            ts_span_int,       // 11: Span<int>
            tr_span,           // 12: Span<>
            td_ref_struct,     // 13: MyRefStruct
            td_pub,            // 14: PublicClass
            td_notpub,         // 15: NotPublicClass
            td_sealed,         // 16: SealedClass
            td_abstract,       // 17: AbstractClass
            td_derived,        // 18: DerivedClass
            td_iface,          // 19: IUser
            td_struct,         // 20: UserStruct
            td_explicit,       // 21: ExplicitStruct
            td_nested_pub,     // 22: NestedPub
            td_nested_priv,    // 23: NestedPriv
            td_nested_fam,     // 24: NestedFam
            td_nested_asm,     // 25: NestedAsm
            td_nested_fam_and, // 26: NestedFamAND
            td_nested_fam_or,  // 27: NestedFamOR
            ts_list_int_arr,   // 28: List<int>[]
        };
        const std::vector<U8> sig_i32_to_i32{0x00u, 0x01u, 0x08u, 0x08u};
        const std::vector<U8> sig_i32_i32_to_i32{0x00u, 0x02u, 0x08u, 0x08u, 0x08u};
        const std::vector<U8> sig_void_to_i32{0x00u, 0x00u, 0x08u};

        m_attr_dyn = push_method("AttrDyn", sig_i32_to_i32, emit_unary_query(all_query_types, mr_get_attrs));
        m_is_value_dyn = push_method("IsValueDyn", sig_i32_to_i32, emit_unary_query(all_query_types, mr_is_vt));
        m_is_class_dyn = push_method("IsClassDyn", sig_i32_to_i32, emit_unary_query(all_query_types, mr_is_class));
        m_is_gp_dyn = push_method("IsGpDyn", sig_i32_to_i32, emit_unary_query(all_query_types, mr_is_gp));
        m_is_gtp_dyn = push_method("IsGtpDyn", sig_i32_to_i32, emit_unary_query(all_query_types, mr_is_gtp));
        m_is_gmp_dyn = push_method("IsGmpDyn", sig_i32_to_i32, emit_unary_query(all_query_types, mr_is_gmp));
        m_is_com_dyn = push_method("IsComDyn", sig_i32_to_i32, emit_unary_query(all_query_types, mr_is_com));
        m_is_cgt_dyn = push_method("IsCgtDyn", sig_i32_to_i32, emit_unary_query(all_query_types, mr_is_cgt));
        m_is_tdef_dyn = push_method("IsTdefDyn", sig_i32_to_i32, emit_unary_query(all_query_types, mr_is_tdef));
        m_is_byref_like_dyn = push_method("IsByRefLikeDyn", sig_i32_to_i32, emit_unary_query(all_query_types, mr_is_brl));
        m_is_unmanaged_fn_dyn = push_method("IsUfnDyn", sig_i32_to_i32, emit_unary_query(all_query_types, mr_is_ufn));
        m_contains_gp_dyn = push_method("ContainsGpDyn", sig_i32_to_i32, emit_unary_query(all_query_types, mr_contains_gp));

        const std::vector<U32> rel_types{
            tr_object,        // 0: object
            tr_valuetype,     // 1: ValueType
            tr_enum,          // 2: Enum
            tr_int32,         // 3: int
            tr_string,        // 4: string
            td_pub,           // 5: PublicClass
            td_derived,       // 6: DerivedClass
            td_iface,         // 7: IUser
            ts_nullable_int,  // 8: Nullable<int>
            ts_int_arr,       // 9: int[]
            ts_uint_arr,      // 10: uint[]
            ts_str_arr,       // 11: string[]
            ts_obj_arr,       // 12: object[]
            ts_span_int,      // 13: Span<int>
            tr_list,          // 14: List<>
            ts_list_int,      // 15: List<int>
            tr_array,                 // 16: Array
            tr_day_of_week,           // 17: DayOfWeek
            tr_ienum_g,               // 18: IEnumerable<>
            tr_icomp_g,               // 19: IComparable<>
            tr_ilist_g,               // 20: IList<>
            td_user_gen_iface,        // 21: IUserGen<>
            td_open_sub_closed,       // 22: OpenSubClosedBase<>
            td_open_sub_nongen_closed,// 23: OpenSubNonGenOfClosedBase<>
            td_gen_nested_sub_list_int,// 24: GenOuter<>.NestedSubListInt
            td_closed_from_list_int,  // 25: ClosedDerivedFromListInt
            tr_span,                  // 26: Span<>
            ts_list_str,              // 27: List<string>
        };
        m_assignable_from_dyn = push_method("AssignableFromDyn", sig_i32_i32_to_i32,
                                            emit_binary_query(rel_types, rel_types, mr_assignable_from, true));
        {
            std::vector<U8> il;
            emit_typeof(il, tr_object);
            il.push_back(0x14u);  // null
            il.push_back(0x6fu); put_u32(il, mr_assignable_from);
            il.push_back(0x2au);
            m_assignable_from_null = push_method("AssignableFromNull", sig_void_to_i32, il);
        }
        m_assignable_to_dyn = push_method("AssignableToDyn", sig_i32_i32_to_i32,
                                          emit_binary_query(rel_types, rel_types, mr_assignable_to, true));
        m_is_equiv_dyn = push_method("IsEquivDyn", sig_i32_i32_to_i32,
                                     emit_binary_query(rel_types, rel_types, mr_is_equiv, true));
        {
            std::vector<U8> il;
            emit_typeof(il, tr_int32);
            il.push_back(0x14u);
            il.push_back(0x6fu); put_u32(il, mr_is_equiv);
            il.push_back(0x2au);
            m_is_equiv_null = push_method("IsEquivNull", sig_void_to_i32, il);
        }
        m_is_subclass_dyn = push_method("IsSubclassDyn", sig_i32_i32_to_i32,
                                        emit_binary_query(rel_types, rel_types, mr_is_subclass, false));
        // BaseEqDyn(int k, int expected): return pick(k).BaseType == (expected < N ? pick(expected) : null)
        {
            std::vector<U8> il;
            emit_pick_type(il, rel_types);
            il.push_back(0x6fu); put_u32(il, mr_get_base);
            // Push expected using arg1 (null if >= rel_types.size())
            std::vector<std::size_t> end_jumps;
            for (std::size_t i = 0; i < rel_types.size(); ++i) {
                il.push_back(0x03u);
                il.push_back(0x20u); put_u32(il, static_cast<U32>(i));
                il.push_back(0x40u);
                const std::size_t next_pos = il.size();
                put_u32(il, 0u);
                emit_typeof(il, rel_types[i]);
                il.push_back(0x38u);
                end_jumps.push_back(il.size());
                put_u32(il, 0u);
                const auto rel_next = static_cast<U32>(il.size() - (next_pos + 4u));
                std::memcpy(il.data() + next_pos, &rel_next, 4u);
            }
            il.push_back(0x14u);
            const std::size_t end_off = il.size();
            for (std::size_t jp : end_jumps) {
                const auto rel = static_cast<U32>(end_off - (jp + 4u));
                std::memcpy(il.data() + jp, &rel, 4u);
            }
            il.push_back(0x28u); put_u32(il, mr_type_eq);
            il.push_back(0x2au);
            m_base_eq_dyn = push_method("BaseEqDyn", sig_i32_i32_to_i32, il);
        }
        // Constant interface & non-interface BaseType entries to exercise all 3 CFG shapes of 0x060008E0!
        {
            std::vector<U8> il;
            emit_typeof(il, td_iface);
            il.push_back(0x6fu); put_u32(il, mr_get_base);
            il.push_back(0x14u);
            il.push_back(0xfeu); il.push_back(0x01u);
            il.push_back(0x2au);
            m_base_iface_const = push_method("BaseIfaceConst", sig_void_to_i32, il);
        }
        {
            std::vector<U8> il;
            emit_typeof(il, td_derived);
            il.push_back(0x6fu); put_u32(il, mr_get_base);
            emit_typeof(il, td_pub);
            il.push_back(0x28u); put_u32(il, mr_type_eq);
            il.push_back(0x2au);
            m_base_class_const = push_method("BaseClassConst", sig_void_to_i32, il);
        }
        // GetElemDyn(int k, int expected): pick(k).GetElementType() == (expected < N ? pick(expected) : null)
        {
            std::vector<U8> il;
            emit_pick_type(il, rel_types);
            il.push_back(0x6fu); put_u32(il, mr_get_elem);
            std::vector<std::size_t> end_jumps;
            for (std::size_t i = 0; i < rel_types.size(); ++i) {
                il.push_back(0x03u);
                il.push_back(0x20u); put_u32(il, static_cast<U32>(i));
                il.push_back(0x40u);
                const std::size_t next_pos = il.size();
                put_u32(il, 0u);
                emit_typeof(il, rel_types[i]);
                il.push_back(0x38u);
                end_jumps.push_back(il.size());
                put_u32(il, 0u);
                const auto rel_next = static_cast<U32>(il.size() - (next_pos + 4u));
                std::memcpy(il.data() + next_pos, &rel_next, 4u);
            }
            il.push_back(0x14u);
            const std::size_t end_off = il.size();
            for (std::size_t jp : end_jumps) {
                const auto rel = static_cast<U32>(end_off - (jp + 4u));
                std::memcpy(il.data() + jp, &rel, 4u);
            }
            il.push_back(0x28u); put_u32(il, mr_type_eq);
            il.push_back(0x2au);
            m_get_elem_dyn = push_method("GetElemDyn", sig_i32_i32_to_i32, il);
        }
        // Null RuntimeTypeHandle.ContainsGenericVariables() fail-closed test:
        // local 0: RuntimeTypeHandle (zero-init); ldloca 0; call ContainsGenericVariables; ret
        {
            std::vector<U8> lsig_b{0x07u, 0x01u, 0x11u};
            push_type_def_or_ref(lsig_b, tr_rth);
            const U32 lsig_tok = push_lsig(lsig_b);
            std::vector<U8> il{0x12u, 0x00u, 0x28u};
            put_u32(il, mr_rth_cgv);
            il.push_back(0x2au);
            m_null_rth_cgp = push_method("NullRthCgp", sig_void_to_i32, il, lsig_tok, 2);
        }
        // DEFECT-W12-2-1 regression 1: EqualityComparer<int>.Default + EqualityComparer<string>.Default
        // in one method -> meet_fact(Type{int}, Type{string}) == Type{0} must NOT mis-fold
        // Type::op_Equality(type, typeof(string)) in CreateDefaultEqualityComparer(0x0600a2bd).
        // Returns (eq_int ? 1 : 0) | (eq_str ? 2 : 0) -> 3 for arg0==0, 0 for arg0!=0.
        {
            std::vector<U8> il;
            // EqualityComparer<int>.Default.Equals(42, 42 + arg0)
            il.push_back(0x28u); put_u32(il, mr_eq_int_def);
            il.push_back(0x1fu); il.push_back(42u);
            il.push_back(0x1fu); il.push_back(42u);
            il.push_back(0x02u);  // ldarg.0
            il.push_back(0x58u);  // add
            il.push_back(0x6fu); put_u32(il, mr_eq_int_eq);
            // EqualityComparer<string>.Default.Equals(typeof(int).Name, (arg0==0 ? typeof(int) : typeof(string)).Name)
            il.push_back(0x28u); put_u32(il, mr_eq_str_def);
            emit_typeof(il, tr_int32);
            il.push_back(0x6fu); put_u32(il, mr_mi_name);
            emit_pick_type(il, {tr_int32, tr_string});
            il.push_back(0x6fu); put_u32(il, mr_mi_name);
            il.push_back(0x6fu); put_u32(il, mr_eq_str_eq);
            il.push_back(0x17u);  // ldc.i4.1
            il.push_back(0x62u);  // shl
            il.push_back(0x60u);  // or
            il.push_back(0x2au);  // ret
            m_eq_multi_int_str = push_method("EqMultiIntStr", sig_i32_to_i32, il, 0u, 8u);
        }
        // DEFECT-W12-2-1 regression 2: byte + int + object + string in one method -> tests both
        // Type{0} == typeof(string) non-folding AND uniform IsGenericType/IsEnum folding over {byte,int,object}.
        // Returns bitmask b0(byte) | b1(int) | b2(obj) | b3(str) -> 15 for arg0==0, 0 for arg0!=0.
        {
            std::vector<U8> il;
            // byte: Equals(7, 7 + arg0)
            il.push_back(0x28u); put_u32(il, mr_eq_byte_def);
            il.push_back(0x1fu); il.push_back(7u);
            il.push_back(0x1fu); il.push_back(7u);
            il.push_back(0x02u); il.push_back(0x58u);
            il.push_back(0xd2u);  // conv.u1
            il.push_back(0x6fu); put_u32(il, mr_eq_byte_eq);
            // int: Equals(42, 42 + arg0) << 1
            il.push_back(0x28u); put_u32(il, mr_eq_int_def);
            il.push_back(0x1fu); il.push_back(42u);
            il.push_back(0x1fu); il.push_back(42u);
            il.push_back(0x02u); il.push_back(0x58u);
            il.push_back(0x6fu); put_u32(il, mr_eq_int_eq);
            il.push_back(0x17u); il.push_back(0x62u); il.push_back(0x60u);
            // object: Equals(typeof(int), arg0==0 ? typeof(int) : typeof(string)) << 2
            il.push_back(0x28u); put_u32(il, mr_eq_obj_def);
            emit_typeof(il, tr_int32);
            emit_pick_type(il, {tr_int32, tr_string});
            il.push_back(0x6fu); put_u32(il, mr_eq_obj_eq);
            il.push_back(0x18u); il.push_back(0x62u); il.push_back(0x60u);
            // string: Equals(typeof(int).Name, (arg0==0 ? typeof(int) : typeof(string)).Name) << 3
            il.push_back(0x28u); put_u32(il, mr_eq_str_def);
            emit_typeof(il, tr_int32);
            il.push_back(0x6fu); put_u32(il, mr_mi_name);
            emit_pick_type(il, {tr_int32, tr_string});
            il.push_back(0x6fu); put_u32(il, mr_mi_name);
            il.push_back(0x6fu); put_u32(il, mr_eq_str_eq);
            il.push_back(0x19u); il.push_back(0x62u); il.push_back(0x60u);
            il.push_back(0x2au);
            m_eq_multi_all_four = push_method("EqMultiAllFour", sig_i32_to_i32, il, 0u, 8u);
        }

        // InterfaceImpl (table 9): DerivedClass implements IUser
        struct IfaceImplRow { U32 cls, iface; };
        std::vector<IfaceImplRow> iface_impls{
            {td_derived & 0xffffffu, ((td_iface & 0xffffffu) << 2) | 0u}
        };

        // CustomAttribute (table 12): MyRefStruct has [IsByRefLikeAttribute]
        // HasCustomAttribute: TypeDef = tag 3 -> (row << 5) | 3
        // CustomAttributeType: MemberRef = tag 3 -> (row << 3) | 3
        struct CustomAttrRow { U32 parent, type, value; };
        const U32 ca_blob = add_blob({0x01u, 0x00u, 0x00u, 0x00u});
        std::vector<CustomAttrRow> custom_attrs{
            {((td_ref_struct & 0xffffffu) << 5) | 3u,
             ((mr_byref_ctor & 0xffffffu) << 3) | 3u,
             ca_blob}
        };

        // FieldLayout (table 16): ExplicitStruct.X at offset 0
        struct FieldLayoutRow { U32 offset, field_rid; };
        std::vector<FieldLayoutRow> field_layouts{{0u, 2u}};

        // NestedClass (table 41) sorted by nested_row
        struct NestedRow { U32 nested, enclosing; };
        std::vector<NestedRow> nested{
            {td_nested_pub & 0xffffffu, td_pub & 0xffffffu},
            {td_nested_priv & 0xffffffu, td_pub & 0xffffffu},
            {td_nested_fam & 0xffffffu, td_pub & 0xffffffu},
            {td_nested_asm & 0xffffffu, td_pub & 0xffffffu},
            {td_nested_fam_and & 0xffffffu, td_pub & 0xffffffu},
            {td_nested_fam_or & 0xffffffu, td_pub & 0xffffffu},
            {td_gen_inner & 0xffffffu, td_gen_outer & 0xffffffu},
            {td_gen_nested_sub_list_int & 0xffffffu, td_gen_outer & 0xffffffu},
        };

        // GenericParam (table 42) sorted by owner coded index
        struct GenParamRow { U16 number, flags; U32 owner, name; };
        const U32 s_T = add_str("T");
        std::vector<GenParamRow> gen_params{
            {0u, 0u, ((td_gen_outer & 0xffffffu) << 1) | 0u, s_T},
            {0u, 0u, ((td_gen_inner & 0xffffffu) << 1) | 0u, s_T},
            {0u, 0u, ((td_user_gen_iface & 0xffffffu) << 1) | 0u, s_T},
            {0u, 0u, ((td_open_sub_closed & 0xffffffu) << 1) | 0u, s_T},
            {0u, 0u, ((td_open_sub_nongen_closed & 0xffffffu) << 1) | 0u, s_T},
            {0u, 0u, ((td_open_sub_open & 0xffffffu) << 1) | 0u, s_T},
            {0u, 0u, ((td_gen_nested_sub_list_int & 0xffffffu) << 1) | 0u, s_T},
        };

        // Emit #~ tables stream
        std::vector<U8> tables;
        auto push16 = [&](U16 v) {
            tables.push_back(static_cast<U8>(v & 0xffu));
            tables.push_back(static_cast<U8>(v >> 8));
        };
        auto push32 = [&](U32 v) { put_u32(tables, v); };

        const U64 valid_mask =
            (U64{1} << 0) | (U64{1} << 1) | (U64{1} << 2) | (U64{1} << 4) | (U64{1} << 6) |
            (U64{1} << 9) | (U64{1} << 10) | (U64{1} << 12) | (U64{1} << 16) | (U64{1} << 17) |
            (U64{1} << 27) | (U64{1} << 32) | (U64{1} << 35) | (U64{1} << 41) | (U64{1} << 42);
        const U64 sorted_mask = (U64{1} << 9) | (U64{1} << 12) | (U64{1} << 16) |
                                (U64{1} << 41) | (U64{1} << 42);
        push32(0u);
        tables.push_back(2u); tables.push_back(0u);
        tables.push_back(0u); tables.push_back(1u);
        push32(static_cast<U32>(valid_mask)); push32(static_cast<U32>(valid_mask >> 32));
        push32(static_cast<U32>(sorted_mask)); push32(static_cast<U32>(sorted_mask >> 32));

        // Row counts
        push32(1u);                                           // 0: Module
        push32(static_cast<U32>(type_refs.size()));           // 1: TypeRef
        push32(static_cast<U32>(types.size()));               // 2: TypeDef
        push32(static_cast<U32>(fields.size()));              // 4: Field
        push32(static_cast<U32>(methods.size()));             // 6: MethodDef
        push32(static_cast<U32>(iface_impls.size()));         // 9: InterfaceImpl
        push32(static_cast<U32>(member_refs.size()));         // 10: MemberRef
        push32(static_cast<U32>(custom_attrs.size()));        // 12: CustomAttribute
        push32(static_cast<U32>(field_layouts.size()));       // 16: FieldLayout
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
        // 12: CustomAttribute
        for (const auto& ca : custom_attrs) {
            push16(static_cast<U16>(ca.parent));
            push16(static_cast<U16>(ca.type));
            push16(static_cast<U16>(ca.value));
        }
        // 16: FieldLayout
        for (const auto& fl : field_layouts) {
            push32(fl.offset);
            push16(static_cast<U16>(fl.field_rid));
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
        std::vector<U8> guids(16u, 0x5au);

        // Metadata root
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

        // .text section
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

        // PE32+ image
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
        check(!status.faulted, "unexpected managed fault during RuntimeType query execution");
        return static_cast<std::uint32_t>(res);
    }
};

// 1. Direct helper oracle matrix against exact .NET 10.0.14 semantics across 27+ type shapes
void test_helper_oracle_matrix(types::InstantiationTable& table, const FixtureImage& fx, Index user_img) {
    const auto anchor = table.entry({user_img, fx.m_anchor});
    const auto t_void = table.primitive(0x01);
    const auto t_int = table.primitive(0x08);
    const auto t_uint = table.primitive(0x09);
    const auto t_str = table.primitive(0x0e);
    const auto t_typedref = table.primitive(0x16);
    const auto t_obj = table.primitive(0x1c);
    const auto t_vt = table.core_type("ValueType");
    const auto t_enum = table.core_type("Enum");
    const auto t_array = table.core_type("Array");
    const auto t_day = table.bind_type_token(anchor, fx.tr_day_of_week);
    const auto t_idisp = table.bind_type_token(anchor, fx.tr_idisposable);
    const auto t_com = table.bind_type_token(anchor, fx.tr_com_object);
    const auto t_list_open = table.bind_type_token(anchor, fx.tr_list);
    const auto t_list_int = table.bind_type_token(anchor, fx.ts_list_int);
    const auto t_null_open = table.bind_type_token(anchor, fx.tr_nullable);
    const auto t_null_int = table.bind_type_token(anchor, fx.ts_nullable_int);
    const auto t_span_open = table.bind_type_token(anchor, fx.tr_span);
    const auto t_span_int = table.bind_type_token(anchor, fx.ts_span_int);
    const auto t_int_arr = table.bind_type_token(anchor, fx.ts_int_arr);
    const auto t_uint_arr = table.bind_type_token(anchor, fx.ts_uint_arr);
    const auto t_str_arr = table.bind_type_token(anchor, fx.ts_str_arr);
    const auto t_obj_arr = table.bind_type_token(anchor, fx.ts_obj_arr);
    const auto t_npriv_arr = table.bind_type_token(anchor, fx.ts_nested_priv_arr);
    rejects([&] { (void)table.bind_type_token(anchor, fx.ts_int_md2); },
            "MD array 0x14 unexpectedly bound");
    const auto t_int_ptr = table.bind_type_token(anchor, fx.ts_int_ptr);
    const auto t_int_byref = table.byref(t_int);
    const auto t_fnptr = table.bind_type_token(anchor, fx.ts_fnptr_void);
    const auto t_pub = table.bind_type_token(anchor, fx.td_pub);
    const auto t_notpub = table.bind_type_token(anchor, fx.td_notpub);
    const auto t_sealed = table.bind_type_token(anchor, fx.td_sealed);
    const auto t_abstract = table.bind_type_token(anchor, fx.td_abstract);
    const auto t_derived = table.bind_type_token(anchor, fx.td_derived);
    const auto t_iface = table.bind_type_token(anchor, fx.td_iface);
    const auto t_struct = table.bind_type_token(anchor, fx.td_struct);
    const auto t_explicit = table.bind_type_token(anchor, fx.td_explicit);
    const auto t_npriv = table.bind_type_token(anchor, fx.td_nested_priv);
    const auto t_ref_struct = table.bind_type_token(anchor, fx.td_ref_struct);
    const auto t_go_open = table.bind_type_token(anchor, fx.td_gen_outer);
    const auto t_gi_open = table.bind_type_token(anchor, fx.td_gen_inner);
    const auto t_gi_closed = table.bind_type_token(anchor, fx.ts_gen_outer_int_inner);
    const auto t_ienum_open = table.bind_type_token(anchor, fx.tr_ienum_g);
    const auto t_icomp_open = table.bind_type_token(anchor, fx.tr_icomp_g);
    const auto t_ilist_open = table.bind_type_token(anchor, fx.tr_ilist_g);
    const auto t_user_gen_iface = table.bind_type_token(anchor, fx.td_user_gen_iface);
    const auto t_closed_from_list_int = table.bind_type_token(anchor, fx.td_closed_from_list_int);
    const auto t_open_sub_closed = table.bind_type_token(anchor, fx.td_open_sub_closed);
    const auto t_open_sub_nongen_closed = table.bind_type_token(anchor, fx.td_open_sub_nongen_closed);
    const auto t_open_sub_open = table.bind_type_token(anchor, fx.td_open_sub_open);
    const auto t_gen_nested_sub_list_int = table.bind_type_token(anchor, fx.td_gen_nested_sub_list_int);
    const auto t_list_str = table.bind_type_token(anchor, fx.ts_list_str);

    // Exact .NET 10.0.14 TypeAttributes values
    check(prepare::runtime_type_attributes(table, t_int) == 0x00102109u, "int attributes");
    check(prepare::runtime_type_attributes(table, t_str) == 0x00102101u, "string attributes");
    check(prepare::runtime_type_attributes(table, t_obj) == 0x00102001u, "object attributes");
    check(prepare::runtime_type_attributes(table, t_void) == 0x00100109u, "void attributes");
    check(prepare::runtime_type_attributes(table, t_vt) == 0x00102081u, "ValueType attributes");
    check(prepare::runtime_type_attributes(table, t_idisp) == 0x001000a1u, "IDisposable attributes");
    check(prepare::runtime_type_attributes(table, t_list_open) == 0x00102001u, "List<> attributes");
    check(prepare::runtime_type_attributes(table, t_list_int) == 0x00102001u, "List<int> attributes");
    check(prepare::runtime_type_attributes(table, t_int_arr) == 0x00002101u, "int[] attributes");
    check(prepare::runtime_type_attributes(table, t_npriv_arr) == 0x00002101u, "NestedPriv[] attributes");
    check(prepare::runtime_type_attributes(table, t_int_ptr) == 0x00000001u, "int* attributes");
    check(prepare::runtime_type_attributes(table, t_int_byref) == 0x00000001u, "int& attributes");
    check(prepare::runtime_type_attributes(table, t_fnptr) == 0x00000001u, "delegate* attributes");
    check(prepare::runtime_type_attributes(table, t_pub) == 0x00100001u, "PublicClass attributes");
    check(prepare::runtime_type_attributes(table, t_notpub) == 0x00100000u, "NotPublicClass attributes");
    check(prepare::runtime_type_attributes(table, t_sealed) == 0x00100101u, "SealedClass attributes");
    check(prepare::runtime_type_attributes(table, t_abstract) == 0x00100081u, "AbstractClass attributes");
    check(prepare::runtime_type_attributes(table, t_explicit) == 0x00100111u, "ExplicitStruct attributes");
    check(prepare::runtime_type_attributes(table, t_npriv) == 0x00100003u, "NestedPriv attributes");

    // IsValueType
    check(prepare::runtime_type_is_value_type(table, t_void), "void is value type");
    check(prepare::runtime_type_is_value_type(table, t_int), "int is value type");
    check(prepare::runtime_type_is_value_type(table, t_day), "DayOfWeek is value type");
    check(prepare::runtime_type_is_value_type(table, t_span_int), "Span<int> is value type");
    check(prepare::runtime_type_is_value_type(table, t_span_open), "Span<> is value type");
    check(prepare::runtime_type_is_value_type(table, t_ref_struct), "MyRefStruct is value type");
    check(prepare::runtime_type_is_value_type(table, t_typedref), "TypedReference is value type");
    check(!prepare::runtime_type_is_value_type(table, t_vt), "ValueType is not value type");
    check(!prepare::runtime_type_is_value_type(table, t_enum), "Enum is not value type");
    check(!prepare::runtime_type_is_value_type(table, t_obj), "object is not value type");
    check(!prepare::runtime_type_is_value_type(table, t_str), "string is not value type");
    check(!prepare::runtime_type_is_value_type(table, t_int_arr), "int[] is not value type");

    // IsConstructedGenericType / IsByRefLike / IsUnmanagedFunctionPointer / IsGenericVariable
    check(prepare::runtime_type_is_constructed_generic_type(table, t_list_int), "List<int> cgt");
    check(prepare::runtime_type_is_constructed_generic_type(table, t_null_int), "Nullable<int> cgt");
    check(prepare::runtime_type_is_constructed_generic_type(table, t_span_int), "Span<int> cgt");
    check(prepare::runtime_type_is_constructed_generic_type(table, t_gi_closed), "GenOuter<int>.Inner cgt");
    check(!prepare::runtime_type_is_constructed_generic_type(table, t_list_open), "List<> not cgt");
    check(!prepare::runtime_type_is_constructed_generic_type(table, t_go_open), "GenOuter<> not cgt");
    check(!prepare::runtime_type_is_constructed_generic_type(table, t_gi_open), "GenOuter<>.Inner not cgt");
    check(!prepare::runtime_type_is_constructed_generic_type(table, t_int), "int not cgt");
    check(!prepare::runtime_type_is_constructed_generic_type(table, t_int_arr), "int[] not cgt");

    check(prepare::runtime_type_is_byref_like(table, t_span_int), "Span<int> byref-like");
    check(prepare::runtime_type_is_byref_like(table, t_span_open), "Span<> byref-like");
    check(prepare::runtime_type_is_byref_like(table, t_ref_struct), "MyRefStruct byref-like");
    check(prepare::runtime_type_is_byref_like(table, t_typedref), "TypedReference byref-like");
    check(!prepare::runtime_type_is_byref_like(table, t_int), "int not byref-like");
    check(!prepare::runtime_type_is_byref_like(table, t_struct), "UserStruct not byref-like");
    check(!prepare::runtime_type_is_byref_like(table, t_str), "string not byref-like");

    check(!prepare::runtime_type_is_generic_variable(table, t_int), "int not gvar");
    check(!prepare::runtime_type_is_generic_variable(table, t_list_open), "List<> not gvar");
    check(!prepare::runtime_type_is_unmanaged_function_pointer(table, t_int), "int not ufnptr");
    check(!prepare::runtime_type_is_unmanaged_function_pointer(table, t_fnptr), "managed fnptr not ufnptr");

    // ParentTypeId & ElementTypeId
    check(prepare::runtime_type_parent_type_id(table, t_obj) == 0u, "object parent 0");
    check(prepare::runtime_type_parent_type_id(table, t_idisp) == 0u, "IDisposable parent 0");
    check(prepare::runtime_type_parent_type_id(table, t_iface) == 0u, "IUser parent 0");
    check(prepare::runtime_type_parent_type_id(table, t_int) == t_vt, "int parent ValueType");
    check(prepare::runtime_type_parent_type_id(table, t_void) == t_vt, "void parent ValueType");
    check(prepare::runtime_type_parent_type_id(table, t_vt) == t_obj, "ValueType parent object");
    check(prepare::runtime_type_parent_type_id(table, t_enum) == t_vt, "Enum parent ValueType");
    check(prepare::runtime_type_parent_type_id(table, t_day) == t_enum, "DayOfWeek parent Enum");
    check(prepare::runtime_type_parent_type_id(table, t_derived) == t_pub, "Derived parent PublicClass");
    check(prepare::runtime_type_parent_type_id(table, t_int_arr) == t_array, "int[] parent Array");
    check(prepare::runtime_type_parent_type_id(table, t_list_open) == t_obj, "List<> parent object");
    check(prepare::runtime_type_parent_type_id(table, t_span_open) == t_vt, "Span<> parent ValueType");
    check(prepare::runtime_type_parent_type_id(table, t_null_open) == t_vt, "Nullable<> parent ValueType");

    check(prepare::runtime_type_element_type_id(table, t_int_arr) == t_int, "int[] elem int");
    check(prepare::runtime_type_element_type_id(table, t_int_ptr) == t_int, "int* elem int");
    check(prepare::runtime_type_element_type_id(table, t_int_byref) == t_int, "int& elem int");
    check(prepare::runtime_type_element_type_id(table, t_int) == 0u, "int elem 0");
    check(prepare::runtime_type_element_type_id(table, t_fnptr) == 0u, "fnptr elem 0");

    // CanCastTo matrix matching .NET 10.0.14 oracle
    check(prepare::runtime_type_can_cast_to(table, t_int, t_int), "int -> int");
    check(prepare::runtime_type_can_cast_to(table, t_void, t_void), "void -> void");
    check(prepare::runtime_type_can_cast_to(table, t_void, t_obj), "void -> object");
    check(prepare::runtime_type_can_cast_to(table, t_void, t_vt), "void -> ValueType");
    check(!prepare::runtime_type_can_cast_to(table, t_int, t_void), "int !-> void");
    check(prepare::runtime_type_can_cast_to(table, t_int_ptr, t_int_ptr), "int* -> int*");
    check(!prepare::runtime_type_can_cast_to(table, t_int_ptr, t_obj), "int* !-> object");
    check(prepare::runtime_type_can_cast_to(table, t_int_byref, t_int_byref), "int& -> int&");
    check(!prepare::runtime_type_can_cast_to(table, t_int_byref, t_obj), "int& !-> object");
    check(prepare::runtime_type_can_cast_to(table, t_fnptr, t_fnptr), "fnptr -> fnptr");
    check(!prepare::runtime_type_can_cast_to(table, t_fnptr, t_obj), "fnptr !-> object");
    check(prepare::runtime_type_can_cast_to(table, t_int, t_null_int), "int -> int?");
    check(!prepare::runtime_type_can_cast_to(table, t_null_int, t_int), "int? !-> int");
    check(prepare::runtime_type_can_cast_to(table, t_span_int, t_span_int), "Span<int> -> Span<int>");
    check(prepare::runtime_type_can_cast_to(table, t_span_int, t_obj), "Span<int> -> object");
    check(prepare::runtime_type_can_cast_to(table, t_span_int, t_vt), "Span<int> -> ValueType");
    check(prepare::runtime_type_can_cast_to(table, t_int_arr, t_uint_arr), "int[] -> uint[]");
    check(prepare::runtime_type_can_cast_to(table, t_str_arr, t_obj_arr), "string[] -> object[]");
    check(!prepare::runtime_type_can_cast_to(table, t_obj_arr, t_str_arr), "object[] !-> string[]");
    check(prepare::runtime_type_can_cast_to(table, t_derived, t_pub), "Derived -> Public");
    check(prepare::runtime_type_can_cast_to(table, t_derived, t_iface), "Derived -> IUser");
    check(!prepare::runtime_type_can_cast_to(table, t_pub, t_derived), "Public !-> Derived");
    check(prepare::runtime_type_can_cast_to(table, t_list_open, t_list_open), "List<> -> List<>");
    check(prepare::runtime_type_can_cast_to(table, t_list_open, t_obj), "List<> -> object");
    check(!prepare::runtime_type_can_cast_to(table, t_list_int, t_list_open), "List<int> !-> List<>");
    check(!prepare::runtime_type_can_cast_to(table, t_int, t_com), "int !-> __ComObject");
    check(!prepare::runtime_type_can_cast_to(table, t_pub, t_com), "PublicClass !-> __ComObject");
    // Open generic interface assignability fails closed cleanly.
    rejects([&] { (void)prepare::runtime_type_can_cast_to(table, t_list_open, t_idisp); },
            "open generic interface assignability must fail closed");

    // DEFECT-W12-2-2 regressions: open generic interfaces & Span<> assignable to object / ValueType
    check(prepare::runtime_type_can_cast_to(table, t_ienum_open, t_obj), "IEnumerable<> -> object");
    check(prepare::runtime_type_can_cast_to(table, t_icomp_open, t_obj), "IComparable<> -> object");
    check(prepare::runtime_type_can_cast_to(table, t_ilist_open, t_obj), "IList<> -> object");
    check(prepare::runtime_type_can_cast_to(table, t_user_gen_iface, t_obj), "IUserGen<> -> object");
    check(!prepare::runtime_type_can_cast_to(table, t_ienum_open, t_vt), "IEnumerable<> !-> ValueType");
    check(prepare::runtime_type_can_cast_to(table, t_span_open, t_obj), "Span<> -> object");
    check(prepare::runtime_type_can_cast_to(table, t_span_open, t_vt), "Span<> -> ValueType");

    // DEFECT-W12-2-3 regressions: open generic subclass of closed generic base (direct, indirect, nested)
    check(prepare::runtime_type_parent_type_id(table, t_open_sub_closed) == t_list_int,
          "OpenSubClosedBase<> parent == List<int>");
    check(prepare::runtime_type_parent_type_id(table, t_open_sub_nongen_closed) == t_closed_from_list_int,
          "OpenSubNonGenOfClosedBase<> parent == ClosedDerivedFromListInt");
    check(prepare::runtime_type_parent_type_id(table, t_gen_nested_sub_list_int) == t_list_int,
          "GenOuter<>.NestedSubListInt parent == List<int>");
    check(prepare::runtime_type_can_cast_to(table, t_open_sub_closed, t_list_int),
          "OpenSubClosedBase<> -> List<int>");
    check(prepare::runtime_type_can_cast_to(table, t_open_sub_closed, t_obj),
          "OpenSubClosedBase<> -> object");
    check(!prepare::runtime_type_can_cast_to(table, t_open_sub_closed, t_list_str),
          "OpenSubClosedBase<> !-> List<string>");
    check(!prepare::runtime_type_can_cast_to(table, t_open_sub_closed, t_list_open),
          "OpenSubClosedBase<> !-> List<>");
    check(prepare::runtime_type_can_cast_to(table, t_open_sub_nongen_closed, t_closed_from_list_int),
          "OpenSubNonGenOfClosedBase<> -> ClosedDerivedFromListInt");
    check(prepare::runtime_type_can_cast_to(table, t_open_sub_nongen_closed, t_list_int),
          "OpenSubNonGenOfClosedBase<> -> List<int>");
    check(prepare::runtime_type_can_cast_to(table, t_open_sub_nongen_closed, t_obj),
          "OpenSubNonGenOfClosedBase<> -> object");
    check(!prepare::runtime_type_can_cast_to(table, t_open_sub_nongen_closed, t_list_str),
          "OpenSubNonGenOfClosedBase<> !-> List<string>");
    check(prepare::runtime_type_can_cast_to(table, t_gen_nested_sub_list_int, t_list_int),
          "GenOuter<>.NestedSubListInt -> List<int>");
    check(prepare::runtime_type_can_cast_to(table, t_gen_nested_sub_list_int, t_obj),
          "GenOuter<>.NestedSubListInt -> object");
    check(!prepare::runtime_type_can_cast_to(table, t_gen_nested_sub_list_int, t_list_str),
          "GenOuter<>.NestedSubListInt !-> List<string>");
    // Open generic extending open generic (List<T>) allows object, fails closed on List<int> / BaseType.
    check(prepare::runtime_type_can_cast_to(table, t_open_sub_open, t_obj),
          "OpenSubOpenBase<> -> object");
    rejects([&] { (void)prepare::runtime_type_parent_type_id(table, t_open_sub_open); },
            "OpenSubOpenBase<> BaseType (List<T>) must fail closed");
    rejects([&] { (void)prepare::runtime_type_can_cast_to(table, t_open_sub_open, t_list_int); },
            "OpenSubOpenBase<> -> List<int> must fail closed");
    (void)t_uint;
}

// 2. End-to-end live execution through .NET 10.0.14 CoreLib IL (normal + GC stress)
void test_live_e2e_execution(types::InstantiationTable& table, types::LayoutTable& layouts,
                             const FixtureImage& fx, Index user_img) {
    RuntimeHarness rt{table, layouts, user_img};
    for (const bool gc_stress : {false, true}) {
        // Attributes across nominal, nested visibilities, layouts, generics, arrays
        check(rt.run_i32(fx.m_attr_dyn, {0}, gc_stress) == 0x00102109u, "live int.Attributes");
        check(rt.run_i32(fx.m_attr_dyn, {1}, gc_stress) == 0x00102101u, "live string.Attributes");
        check(rt.run_i32(fx.m_attr_dyn, {2}, gc_stress) == 0x00102001u, "live object.Attributes");
        check(rt.run_i32(fx.m_attr_dyn, {3}, gc_stress) == 0x00102081u, "live ValueType.Attributes");
        check(rt.run_i32(fx.m_attr_dyn, {6}, gc_stress) == 0x001000a1u, "live IDisposable.Attributes");
        check(rt.run_i32(fx.m_attr_dyn, {7}, gc_stress) == 0x00002101u, "live int[].Attributes");
        check(rt.run_i32(fx.m_attr_dyn, {8}, gc_stress) == 0x00002101u, "live NestedPriv[].Attributes");
        check(rt.run_i32(fx.m_attr_dyn, {9}, gc_stress) == 0x00102001u, "live List<int>.Attributes");
        check(rt.run_i32(fx.m_attr_dyn, {10}, gc_stress) == 0x00102001u, "live List<>.Attributes");
        check(rt.run_i32(fx.m_attr_dyn, {15}, gc_stress) == 0x00100000u, "live NotPublic.Attributes");
        check(rt.run_i32(fx.m_attr_dyn, {16}, gc_stress) == 0x00100101u, "live Sealed.Attributes");
        check(rt.run_i32(fx.m_attr_dyn, {17}, gc_stress) == 0x00100081u, "live Abstract.Attributes");
        check(rt.run_i32(fx.m_attr_dyn, {21}, gc_stress) == 0x00100111u, "live Explicit.Attributes");
        check(rt.run_i32(fx.m_attr_dyn, {22}, gc_stress) == 0x00100002u, "live NestedPub.Attributes");
        check(rt.run_i32(fx.m_attr_dyn, {23}, gc_stress) == 0x00100003u, "live NestedPriv.Attributes");
        check(rt.run_i32(fx.m_attr_dyn, {24}, gc_stress) == 0x00100004u, "live NestedFam.Attributes");
        check(rt.run_i32(fx.m_attr_dyn, {25}, gc_stress) == 0x00100005u, "live NestedAsm.Attributes");
        check(rt.run_i32(fx.m_attr_dyn, {26}, gc_stress) == 0x00100006u, "live NestedFamAND.Attributes");
        check(rt.run_i32(fx.m_attr_dyn, {27}, gc_stress) == 0x00100007u, "live NestedFamOR.Attributes");

        // IsValueType & IsClass (0x06000880 + 0x060008C5)
        check(rt.run_i32(fx.m_is_value_dyn, {0}, gc_stress) == 1u, "live int.IsValueType");
        check(rt.run_i32(fx.m_is_value_dyn, {3}, gc_stress) == 0u, "live ValueType.IsValueType");
        check(rt.run_i32(fx.m_is_value_dyn, {4}, gc_stress) == 0u, "live Enum.IsValueType");
        check(rt.run_i32(fx.m_is_value_dyn, {5}, gc_stress) == 1u, "live DayOfWeek.IsValueType");
        check(rt.run_i32(fx.m_is_value_dyn, {11}, gc_stress) == 1u, "live Span<int>.IsValueType");
        check(rt.run_i32(fx.m_is_value_dyn, {12}, gc_stress) == 1u, "live Span<>.IsValueType");
        check(rt.run_i32(fx.m_is_value_dyn, {13}, gc_stress) == 1u, "live MyRefStruct.IsValueType");
        check(rt.run_i32(fx.m_is_value_dyn, {1}, gc_stress) == 0u, "live string.IsValueType");
        check(rt.run_i32(fx.m_is_value_dyn, {7}, gc_stress) == 0u, "live int[].IsValueType");

        check(rt.run_i32(fx.m_is_class_dyn, {0}, gc_stress) == 0u, "live int.IsClass");
        check(rt.run_i32(fx.m_is_class_dyn, {1}, gc_stress) == 1u, "live string.IsClass");
        check(rt.run_i32(fx.m_is_class_dyn, {2}, gc_stress) == 1u, "live object.IsClass");
        check(rt.run_i32(fx.m_is_class_dyn, {3}, gc_stress) == 1u, "live ValueType.IsClass");
        check(rt.run_i32(fx.m_is_class_dyn, {4}, gc_stress) == 1u, "live Enum.IsClass");
        check(rt.run_i32(fx.m_is_class_dyn, {6}, gc_stress) == 0u, "live IDisposable.IsClass");
        check(rt.run_i32(fx.m_is_class_dyn, {7}, gc_stress) == 1u, "live int[].IsClass");
        check(rt.run_i32(fx.m_is_class_dyn, {19}, gc_stress) == 0u, "live IUser.IsClass");

        // IsGenericParameter / IsGenericTypeParameter / IsGenericMethodParameter (0x060008B7)
        check(rt.run_i32(fx.m_is_gp_dyn, {0}, gc_stress) == 0u, "live int.IsGenericParameter");
        check(rt.run_i32(fx.m_is_gp_dyn, {10}, gc_stress) == 0u, "live List<>.IsGenericParameter");
        check(rt.run_i32(fx.m_is_gtp_dyn, {0}, gc_stress) == 0u, "live int.IsGenericTypeParameter");
        check(rt.run_i32(fx.m_is_gmp_dyn, {1}, gc_stress) == 0u, "live string.IsGenericMethodParameter");

        // IsConstructedGenericType / IsTypeDefinition (0x06000887 + 0x060008B8)
        check(rt.run_i32(fx.m_is_cgt_dyn, {9}, gc_stress) == 1u, "live List<int>.IsConstructedGenericType");
        check(rt.run_i32(fx.m_is_cgt_dyn, {10}, gc_stress) == 0u, "live List<>.IsConstructedGenericType");
        check(rt.run_i32(fx.m_is_cgt_dyn, {11}, gc_stress) == 1u, "live Span<int>.IsConstructedGenericType");
        check(rt.run_i32(fx.m_is_cgt_dyn, {0}, gc_stress) == 0u, "live int.IsConstructedGenericType");
        check(rt.run_i32(fx.m_is_tdef_dyn, {0}, gc_stress) == 1u, "live int.IsTypeDefinition");
        check(rt.run_i32(fx.m_is_tdef_dyn, {10}, gc_stress) == 1u, "live List<>.IsTypeDefinition");
        check(rt.run_i32(fx.m_is_tdef_dyn, {9}, gc_stress) == 0u, "live List<int>.IsTypeDefinition");
        check(rt.run_i32(fx.m_is_tdef_dyn, {7}, gc_stress) == 0u, "live int[].IsTypeDefinition");

        // IsByRefLike / IsUnmanagedFunctionPointer / IsCOMObject
        check(rt.run_i32(fx.m_is_byref_like_dyn, {11}, gc_stress) == 1u, "live Span<int>.IsByRefLike");
        check(rt.run_i32(fx.m_is_byref_like_dyn, {12}, gc_stress) == 1u, "live Span<>.IsByRefLike");
        check(rt.run_i32(fx.m_is_byref_like_dyn, {13}, gc_stress) == 1u, "live MyRefStruct.IsByRefLike");
        check(rt.run_i32(fx.m_is_byref_like_dyn, {0}, gc_stress) == 0u, "live int.IsByRefLike");
        check(rt.run_i32(fx.m_is_unmanaged_fn_dyn, {0}, gc_stress) == 0u, "live int.IsUnmanagedFunctionPointer");
        check(rt.run_i32(fx.m_is_com_dyn, {1}, gc_stress) == 0u, "live string.IsCOMObject");
        check(rt.run_i32(fx.m_is_com_dyn, {14}, gc_stress) == 0u, "live PublicClass.IsCOMObject");

        // ContainsGenericParameters (0x06000892 -> 0x06000b42 -> 0x06000729 + 0x06000766)
        check(rt.run_i32(fx.m_contains_gp_dyn, {10}, gc_stress) == 1u, "live List<>.ContainsGenericParameters");
        check(rt.run_i32(fx.m_contains_gp_dyn, {12}, gc_stress) == 1u, "live Span<>.ContainsGenericParameters");
        check(rt.run_i32(fx.m_contains_gp_dyn, {9}, gc_stress) == 0u, "live List<int>.ContainsGenericParameters");
        check(rt.run_i32(fx.m_contains_gp_dyn, {7}, gc_stress) == 0u, "live int[].ContainsGenericParameters");
        check(rt.run_i32(fx.m_contains_gp_dyn, {28}, gc_stress) == 0u, "live List<int>[].ContainsGenericParameters");
        check(rt.run_i32(fx.m_contains_gp_dyn, {0}, gc_stress) == 0u, "live int.ContainsGenericParameters");

        // IsAssignableFrom / IsAssignableTo / IsEquivalentTo (including null arg!)
        check(rt.run_i32(fx.m_assignable_from_dyn, {0, 3}, gc_stress) == 1u, "object.IsAssignableFrom(int)");
        check(rt.run_i32(fx.m_assignable_from_dyn, {5, 6}, gc_stress) == 1u, "PublicClass.IsAssignableFrom(Derived)");
        check(rt.run_i32(fx.m_assignable_from_dyn, {7, 6}, gc_stress) == 1u, "IUser.IsAssignableFrom(Derived)");
        check(rt.run_i32(fx.m_assignable_from_dyn, {6, 5}, gc_stress) == 0u, "Derived.IsAssignableFrom(PublicClass)");
        check(rt.run_i32(fx.m_assignable_from_dyn, {8, 3}, gc_stress) == 1u, "int?.IsAssignableFrom(int)");
        check(rt.run_i32(fx.m_assignable_from_dyn, {3, 8}, gc_stress) == 0u, "int.IsAssignableFrom(int?)");
        check(rt.run_i32(fx.m_assignable_from_dyn, {10, 9}, gc_stress) == 1u, "uint[].IsAssignableFrom(int[])");
        check(rt.run_i32(fx.m_assignable_from_dyn, {12, 11}, gc_stress) == 1u, "object[].IsAssignableFrom(string[])");
        check(rt.run_i32(fx.m_assignable_from_dyn, {0, 13}, gc_stress) == 1u, "object.IsAssignableFrom(Span<int>)");
        check(rt.run_i32(fx.m_assignable_from_dyn, {0, 99}, gc_stress) == 0u, "object.IsAssignableFrom(null)");
        check(rt.run_i32(fx.m_assignable_from_null, {}, gc_stress) == 0u, "const object.IsAssignableFrom(null)");

        check(rt.run_i32(fx.m_assignable_to_dyn, {6, 5}, gc_stress) == 1u, "Derived.IsAssignableTo(PublicClass)");
        check(rt.run_i32(fx.m_assignable_to_dyn, {13, 0}, gc_stress) == 1u, "Span<int>.IsAssignableTo(object)");
        check(rt.run_i32(fx.m_assignable_to_dyn, {3, 99}, gc_stress) == 0u, "int.IsAssignableTo(null)");

        check(rt.run_i32(fx.m_is_equiv_dyn, {3, 3}, gc_stress) == 1u, "int.IsEquivalentTo(int)");
        check(rt.run_i32(fx.m_is_equiv_dyn, {3, 4}, gc_stress) == 0u, "int.IsEquivalentTo(string)");
        check(rt.run_i32(fx.m_is_equiv_dyn, {3, 99}, gc_stress) == 0u, "int.IsEquivalentTo(null)");
        check(rt.run_i32(fx.m_is_equiv_null, {}, gc_stress) == 0u, "const int.IsEquivalentTo(null)");

        // BaseType (all 3 CFG shapes of 0x060008E0 + 0x06000837) & IsSubclassOf & GetElementType
        check(rt.run_i32(fx.m_base_eq_dyn, {0, 99}, gc_stress) == 1u, "object.BaseType == null");
        check(rt.run_i32(fx.m_base_eq_dyn, {7, 99}, gc_stress) == 1u, "IUser.BaseType == null");
        check(rt.run_i32(fx.m_base_eq_dyn, {3, 1}, gc_stress) == 1u, "int.BaseType == ValueType");
        check(rt.run_i32(fx.m_base_eq_dyn, {1, 0}, gc_stress) == 1u, "ValueType.BaseType == object");
        check(rt.run_i32(fx.m_base_eq_dyn, {17, 2}, gc_stress) == 1u, "DayOfWeek.BaseType == Enum");
        check(rt.run_i32(fx.m_base_eq_dyn, {6, 5}, gc_stress) == 1u, "Derived.BaseType == PublicClass");
        check(rt.run_i32(fx.m_base_eq_dyn, {9, 16}, gc_stress) == 1u, "int[].BaseType == Array");
        check(rt.run_i32(fx.m_base_eq_dyn, {14, 0}, gc_stress) == 1u, "List<>.BaseType == object");
        check(rt.run_i32(fx.m_base_iface_const, {}, gc_stress) == 1u, "const IUser.BaseType == null");
        check(rt.run_i32(fx.m_base_class_const, {}, gc_stress) == 1u, "const Derived.BaseType == PublicClass");

        check(rt.run_i32(fx.m_is_subclass_dyn, {6, 5}, gc_stress) == 1u, "Derived.IsSubclassOf(PublicClass)");
        check(rt.run_i32(fx.m_is_subclass_dyn, {6, 0}, gc_stress) == 1u, "Derived.IsSubclassOf(object)");
        check(rt.run_i32(fx.m_is_subclass_dyn, {5, 5}, gc_stress) == 0u, "PublicClass.IsSubclassOf(PublicClass)");
        check(rt.run_i32(fx.m_is_subclass_dyn, {6, 7}, gc_stress) == 0u, "Derived.IsSubclassOf(IUser)");
        check(rt.run_i32(fx.m_is_subclass_dyn, {17, 2}, gc_stress) == 1u, "DayOfWeek.IsSubclassOf(Enum)");

        check(rt.run_i32(fx.m_get_elem_dyn, {9, 3}, gc_stress) == 1u, "int[].GetElementType() == int");
        check(rt.run_i32(fx.m_get_elem_dyn, {11, 4}, gc_stress) == 1u, "string[].GetElementType() == string");
        check(rt.run_i32(fx.m_get_elem_dyn, {3, 99}, gc_stress) == 1u, "int.GetElementType() == null");

        // DEFECT-W12-2-2 live E2E: open generic interfaces & Span<> assignable to object / ValueType
        check(rt.run_i32(fx.m_assignable_from_dyn, {0, 18}, gc_stress) == 1u, "object.IsAssignableFrom(IEnumerable<>)");
        check(rt.run_i32(fx.m_assignable_from_dyn, {0, 19}, gc_stress) == 1u, "object.IsAssignableFrom(IComparable<>)");
        check(rt.run_i32(fx.m_assignable_from_dyn, {0, 20}, gc_stress) == 1u, "object.IsAssignableFrom(IList<>)");
        check(rt.run_i32(fx.m_assignable_from_dyn, {0, 21}, gc_stress) == 1u, "object.IsAssignableFrom(IUserGen<>)");
        check(rt.run_i32(fx.m_assignable_to_dyn, {18, 0}, gc_stress) == 1u, "IEnumerable<>.IsAssignableTo(object)");
        check(rt.run_i32(fx.m_assignable_from_dyn, {1, 18}, gc_stress) == 0u, "ValueType.IsAssignableFrom(IEnumerable<>)");
        check(rt.run_i32(fx.m_assignable_from_dyn, {0, 26}, gc_stress) == 1u, "object.IsAssignableFrom(Span<>)");
        check(rt.run_i32(fx.m_assignable_from_dyn, {1, 26}, gc_stress) == 1u, "ValueType.IsAssignableFrom(Span<>)");

        // DEFECT-W12-2-3 live E2E: open generic subclass of closed generic base (IsAssignableFrom/To/IsSubclassOf/BaseType)
        check(rt.run_i32(fx.m_assignable_from_dyn, {15, 22}, gc_stress) == 1u, "List<int>.IsAssignableFrom(OpenSubClosed<>)");
        check(rt.run_i32(fx.m_assignable_to_dyn, {22, 15}, gc_stress) == 1u, "OpenSubClosed<>.IsAssignableTo(List<int>)");
        check(rt.run_i32(fx.m_is_subclass_dyn, {22, 15}, gc_stress) == 1u, "OpenSubClosed<>.IsSubclassOf(List<int>)");
        check(rt.run_i32(fx.m_base_eq_dyn, {22, 15}, gc_stress) == 1u, "OpenSubClosed<>.BaseType == List<int>");
        check(rt.run_i32(fx.m_assignable_from_dyn, {27, 22}, gc_stress) == 0u, "List<string>.IsAssignableFrom(OpenSubClosed<>)");
        check(rt.run_i32(fx.m_assignable_from_dyn, {14, 22}, gc_stress) == 0u, "List<>.IsAssignableFrom(OpenSubClosed<>)");

        check(rt.run_i32(fx.m_assignable_from_dyn, {15, 23}, gc_stress) == 1u, "List<int>.IsAssignableFrom(OpenSubNonGen<>)");
        check(rt.run_i32(fx.m_assignable_to_dyn, {23, 15}, gc_stress) == 1u, "OpenSubNonGen<>.IsAssignableTo(List<int>)");
        check(rt.run_i32(fx.m_is_subclass_dyn, {23, 15}, gc_stress) == 1u, "OpenSubNonGen<>.IsSubclassOf(List<int>)");
        check(rt.run_i32(fx.m_base_eq_dyn, {23, 25}, gc_stress) == 1u, "OpenSubNonGen<>.BaseType == ClosedDerivedFromListInt");

        check(rt.run_i32(fx.m_assignable_from_dyn, {15, 24}, gc_stress) == 1u, "List<int>.IsAssignableFrom(NestedSubListInt)");
        check(rt.run_i32(fx.m_assignable_to_dyn, {24, 15}, gc_stress) == 1u, "NestedSubListInt.IsAssignableTo(List<int>)");
        check(rt.run_i32(fx.m_is_subclass_dyn, {24, 15}, gc_stress) == 1u, "NestedSubListInt.IsSubclassOf(List<int>)");
        check(rt.run_i32(fx.m_base_eq_dyn, {24, 15}, gc_stress) == 1u, "NestedSubListInt.BaseType == List<int>");

        // DEFECT-W12-2-1 live E2E: multi-type EqualityComparer<int|byte|object>.Default + EqualityComparer<string>.Default
        check(rt.run_i32(fx.m_eq_multi_int_str, {0}, gc_stress) == 3u, "EqMultiIntStr(0) == 3");
        check(rt.run_i32(fx.m_eq_multi_int_str, {1}, gc_stress) == 0u, "EqMultiIntStr(1) == 0");
        check(rt.run_i32(fx.m_eq_multi_all_four, {0}, gc_stress) == 15u, "EqMultiAllFour(0) == 15");
        check(rt.run_i32(fx.m_eq_multi_all_four, {1}, gc_stress) == 0u, "EqMultiAllFour(1) == 0");
    }

    // DEFECT-W12-2-1 Stage-8 proof + AOT manifest checks on multi-type EqualityComparer plans
    for (const U32 eq_entry : {fx.m_eq_multi_int_str, fx.m_eq_multi_all_four}) {
        const auto entry = table.entry({user_img, eq_entry});
        const auto plan = prepare::plan_managed(table, entry);
        bool saw_factory = false;
        bool saw_string_ctor = false;
        for (const auto& pm : plan.methods) {
            if (pm.definition.token == 0x0600a2bdu) {
                saw_factory = true;
                for (const auto& proof : pm.checked.proofs) {
                    check(!(proof.il_offset == 0x19u && proof.taken),
                          "CreateDefaultEqualityComparer wrongly folded away StringEqualityComparer branch");
                }
            }
            if (pm.definition.token == 0x0600a3a4u) {
                saw_string_ctor = true;
            }
        }
        check(saw_factory, "expected CreateDefaultEqualityComparer in multi-type plan");
        check(saw_string_ctor, "StringEqualityComparer::.ctor missing from multi-type plan");
        const auto desc = aot::describe_mixed(plan, table);
        check(!desc.words.empty(), "aot::describe_mixed returned empty manifest for multi-type EqualityComparer");
    }

    // Null RuntimeTypeHandle.ContainsGenericVariables() MUST fail closed with Error::Unsupported
    rejects([&] { (void)rt.run_i32(fx.m_null_rth_cgp, {}, false); },
            "null RuntimeTypeHandle.ContainsGenericVariables must fail closed");
}

// 3. Publication-time tamper matrix + !plan.instances Static AOT refusal for all 12 methods / 15 services
void test_tamper_and_static_aot(types::InstantiationTable& table, const FixtureImage& fx, Index user_img) {
    const auto compile_check = [](const prepare::CallPlan& plan) {
        vm::StaticState statics;
        (void)runtime::compile_calls(plan, statics);
    };
    const auto find_method = [](prepare::CallPlan& plan, U32 tok) -> prepare::PlannedMethod& {
        for (auto& m : plan.methods) {
            if (m.definition.token == tok) return m;
        }
        throw std::runtime_error("planned core method not found");
    };
    const auto find_service_site = [](ir::CheckedMethod& body, Service svc, Index il) -> Index {
        for (Index i = 0; i < static_cast<Index>(body.sites.size()); ++i) {
            if (static_cast<Service>(body.sites[i].binding.service) == svc &&
                body.sites[i].il_offset == il) {
                return i;
            }
        }
        throw std::runtime_error("expected service site not found");
    };

    const auto check_method_tamper = [&](U32 entry_tok, U32 core_tok, Service svc, Index il) {
        const auto entry = table.entry({user_img, entry_tok});
        const auto clean = prepare::plan_managed(table, entry);
        // Clean plan passes consumer validation, valid_runtime_type_site, and compile_calls.
        {
            auto p = clean;
            const auto& pm = find_method(p, core_tok);
            prepare::validate_type_consumers(p, pm);
            for (const auto& s : pm.checked.sites) {
                if (s.binding.service) {
                    check(prepare::valid_runtime_type_site(table, pm.id, s),
                          "clean new RuntimeType service site rejected");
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
                  "shifted il_offset accepted by valid_runtime_type_site");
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
                    "deleted service tag accepted by validate_type_consumers");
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
                  "stripped slot 0 root accepted by valid_runtime_type_site");
            rejects([&] { prepare::validate_type_consumers(p, pm); },
                    "stripped slot 0 root accepted by validate_type_consumers");
            rejects([&] { compile_check(p); },
                    "stripped slot 0 root accepted by compile_calls");
        }
        // Tamper 4: forge result type to Int32[]
        {
            auto p = clean;
            auto& pm = find_method(p, core_tok);
            auto& site = pm.checked.sites[find_service_site(pm.checked, svc, il)];
            const auto bogus = table.szarray(table.primitive(0x08));
            site.result = {ir::Kind::Ref, bogus};
            site.binding.value = {ir::Kind::Ref, bogus};
            check(!prepare::valid_runtime_type_site(table, pm.id, site),
                  "forged result type accepted by valid_runtime_type_site");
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
                    "null plan.instances accepted by validate_type_consumers");
            rejects([&] { compile_check(p); },
                    "null plan.instances accepted by compile_calls");
        }
    };

    check_method_tamper(fx.m_attr_dyn, 0x060008c5u, Service::RuntimeTypeAttributes, 0x01u);
    check_method_tamper(fx.m_is_value_dyn, 0x06000880u, Service::RuntimeTypeIsValueType, 0x28u);
    check_method_tamper(fx.m_is_gp_dyn, 0x060008b7u, Service::RuntimeTypeIsGenericVariable, 0x01u);
    check_method_tamper(fx.m_assignable_from_dyn, 0x0600074cu, Service::RuntimeTypeCanCastTo, 0x0cu);
    check_method_tamper(fx.m_is_equiv_dyn, 0x0600076du, Service::RuntimeTypeRefBorrow, 0x02u);
    check_method_tamper(fx.m_is_equiv_dyn, 0x0600076du, Service::RuntimeTypeIsEquivalentTo, 0x0eu);
    check_method_tamper(fx.m_is_cgt_dyn, 0x06000887u, Service::RuntimeTypeIsConstructedGenericType, 0x17u);
    check_method_tamper(fx.m_is_byref_like_dyn, 0x06000885u, Service::RuntimeTypeIsByRefLike, 0x17u);
    check_method_tamper(fx.m_base_eq_dyn, 0x06000837u, Service::RuntimeTypeParentTypeId, 0x19u);
    check_method_tamper(fx.m_base_eq_dyn, 0x06000837u, Service::RuntimeTypeFromParentId, 0x27u);
    check_method_tamper(fx.m_base_eq_dyn, 0x060008e0u, Service::RuntimeTypeIsGenericVariable, 0x0bu);
    check_method_tamper(fx.m_is_unmanaged_fn_dyn, 0x0600089fu, Service::RuntimeTypeIsUnmanagedFunctionPointer, 0x01u);
    check_method_tamper(fx.m_contains_gp_dyn, 0x06000766u, Service::RuntimeTypeHandleToType, 0x01u);
    check_method_tamper(fx.m_contains_gp_dyn, 0x06000766u, Service::RuntimeTypeContainsGenericVariables, 0x06u);
    check_method_tamper(fx.m_get_elem_dyn, 0x06000729u, Service::RuntimeTypeElementTypeId, 0x06u);
    check_method_tamper(fx.m_get_elem_dyn, 0x06000729u, Service::RuntimeTypeFromElementId, 0x17u);

    // Extra tamper: forged TypeToken in IsValueTypeImpl (ValueType -> String)
    {
        const auto entry = table.entry({user_img, fx.m_is_value_dyn});
        auto p = prepare::plan_managed(table, entry);
        auto& pm = find_method(p, 0x06000880u);
        pm.checked.sites[6].binding.symbol = table.primitive(0x0e);
        rejects([&] { prepare::validate_type_consumers(p, pm); },
                "forged ValueType token in IsValueTypeImpl accepted");
        rejects([&] { compile_check(p); },
                "forged ValueType token in IsValueTypeImpl accepted by compile_calls");
    }

    // Extra tamper: verify all 3 GetBaseType (0x060008E0) shapes pass clean and reject corrupted proofs
    for (const U32 entry_tok : {fx.m_base_eq_dyn, fx.m_base_iface_const, fx.m_base_class_const}) {
        const auto entry = table.entry({user_img, entry_tok});
        auto p = prepare::plan_managed(table, entry);
        auto& pm = find_method(p, 0x060008e0u);
        prepare::validate_type_consumers(p, pm);
        compile_check(p);
        check(!pm.checked.proofs.empty(), "expected branch proof in GetBaseType");
        pm.checked.proofs.front().taken = !pm.checked.proofs.front().taken;
        rejects([&] { prepare::validate_type_consumers(p, pm); },
                "corrupted GetBaseType proof accepted by validate_type_consumers");
        rejects([&] { compile_check(p); },
                "corrupted GetBaseType proof accepted by compile_calls");
    }

    // Verify is_runtime_type_service recognizes every new service
    for (const Service s : {
        Service::RuntimeTypeAttributes, Service::RuntimeTypeIsValueType,
        Service::RuntimeTypeIsGenericVariable, Service::RuntimeTypeCanCastTo,
        Service::RuntimeTypeRefBorrow, Service::RuntimeTypeIsEquivalentTo,
        Service::RuntimeTypeIsConstructedGenericType, Service::RuntimeTypeIsByRefLike,
        Service::RuntimeTypeParentTypeId, Service::RuntimeTypeFromParentId,
        Service::RuntimeTypeIsUnmanagedFunctionPointer, Service::RuntimeTypeHandleToType,
        Service::RuntimeTypeContainsGenericVariables, Service::RuntimeTypeElementTypeId,
        Service::RuntimeTypeFromElementId
    }) {
        check(prepare::is_runtime_type_service(s), "new RuntimeType service missing from is_runtime_type_service");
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
        test_tamper_and_static_aot(table, fx, 1u);

        std::puts("RuntimeType metadata queries E2E + GC stress + anti-tamper OK");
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
