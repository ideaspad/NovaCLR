#include "bcl/net10/core_bootstrap.h"
#include "bcl/net10/generic_factory.h"
#include "bcl/net10/service_catalog.h"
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

std::string utf16_to_utf8(const std::vector<U16>& units) {
    std::string out;
    for (std::size_t i = 0; i < units.size(); ++i) {
        U32 cp = units[i];
        if (cp >= 0xd800u && cp <= 0xdbffu && i + 1 < units.size() &&
            units[i + 1] >= 0xdc00u && units[i + 1] <= 0xdfffu) {
            cp = 0x10000u + (((cp - 0xd800u) << 10) | (units[++i] - 0xdc00u));
        }
        if (cp < 0x80u) {
            out.push_back(static_cast<char>(cp));
        } else if (cp < 0x800u) {
            out.push_back(static_cast<char>(0xc0u | (cp >> 6)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3fu)));
        } else if (cp < 0x10000u) {
            out.push_back(static_cast<char>(0xe0u | (cp >> 12)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3fu)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3fu)));
        } else {
            out.push_back(static_cast<char>(0xf0u | (cp >> 18)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3fu)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3fu)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3fu)));
        }
    }
    return out;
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

// Minimal self-contained CLI PE fixture containing global, nested, generic nested,
// UTF-8 non-ASCII namespace, plain struct, user enum, and TypeSpec test tokens.
struct FixtureImage {
    std::vector<U8> pe;
    U32 m_anchor = 0;
    U32 m_get_ns_entry = 0;
    U32 m_get_fn_entry = 0;
    // User TypeDefs
    U32 td_global_top = 0;
    U32 td_global_nested = 0;
    U32 td_global_deep = 0;
    U32 td_plain = 0;
    U32 td_outer = 0;
    U32 td_inner = 0;
    U32 td_deep = 0;
    U32 td_gen_outer = 0;
    U32 td_gen_inner = 0;
    U32 td_gen_plain_inner = 0;
    U32 td_utf8 = 0;
    U32 td_plain_struct = 0;
    U32 td_user_enum = 0;
    // TypeRefs into CoreLib
    U32 tr_list = 0;
    U32 tr_dict = 0;
    U32 tr_nullable = 0;
    U32 tr_span = 0;
    U32 tr_ro_span = 0;
    U32 tr_icomparable = 0;
    U32 tr_iequatable = 0;
    U32 tr_type_code = 0;
    // TypeSpecs
    U32 ts_list_i4 = 0;
    U32 ts_list_i4_arr = 0;
    U32 ts_list_list_i4 = 0;
    U32 ts_dict_str_i4arr = 0;
    U32 ts_list_global_arr = 0;
    U32 ts_list_plain = 0;
    U32 ts_gen_outer_inner_closed = 0;
    U32 ts_gen_outer_plain_closed = 0;
    U32 ts_global_deep_arr = 0;
    U32 ts_outer_deep_arr = 0;
    U32 ts_i4_arr = 0;
    U32 ts_i4_jagged = 0;
    U32 ts_str_arr = 0;
    U32 ts_str_md2 = 0;
    U32 ts_i4_ptr = 0;
    U32 ts_nullable_i4 = 0;
    U32 ts_span_i4 = 0;
    U32 ts_ro_span_char = 0;
    U32 ts_fnptr_void = 0;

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

        const U32 s_mod = add_str("UserTypes.dll");
        const U32 s_asm = add_str("UserTypes");
        const U32 s_core = add_str(c_name);
        const U32 s_sys = add_str("System");
        const U32 s_scg = add_str("System.Collections.Generic");
        const U32 s_outer_ns = add_str("Outer.Ns");
        const U32 s_utf8_ns = add_str("U8.\xce\xb1\xce\xb2\xce\xb3");
        const U32 c_key_blob = add_blob(std::vector<U8>(c_key.data, c_key.data + c_key.size));
        const U32 c_ref_flags = c_key.size ? 1u : 0u;

        struct TypeRefRow { U32 scope, name, ns; };
        std::vector<TypeRefRow> type_refs;
        auto push_tr = [&](U32 ns, const char* name) -> U32 {
            // ResolutionScope coded index: AssemblyRef (tag 2) row 1 -> (1 << 2) | 2 = 6
            type_refs.push_back({6u, add_str(name), ns});
            return 0x01000000u | static_cast<U32>(type_refs.size());
        };
        const U32 tr_object = push_tr(s_sys, "Object");
        const U32 tr_valuetype = push_tr(s_sys, "ValueType");
        const U32 tr_enum = push_tr(s_sys, "Enum");
        const U32 tr_type = push_tr(s_sys, "Type");
        const U32 tr_rth = push_tr(s_sys, "RuntimeTypeHandle");
        tr_list = push_tr(s_scg, "List`1");
        tr_dict = push_tr(s_scg, "Dictionary`2");
        tr_nullable = push_tr(s_sys, "Nullable`1");
        tr_span = push_tr(s_sys, "Span`1");
        tr_ro_span = push_tr(s_sys, "ReadOnlySpan`1");
        tr_icomparable = push_tr(s_sys, "IComparable`1");
        tr_iequatable = push_tr(s_sys, "IEquatable`1");
        tr_type_code = push_tr(s_sys, "TypeCode");

        const U32 ext_obj = ((tr_object & 0xffffffu) << 2) | 1u;
        const U32 ext_vt = ((tr_valuetype & 0xffffffu) << 2) | 1u;
        const U32 ext_enum = ((tr_enum & 0xffffffu) << 2) | 1u;

        struct FieldRow { U32 flags, name, sig; };
        std::vector<FieldRow> fields;
        struct MethodRow { U32 rva, impl, flags, name, sig; };
        std::vector<MethodRow> methods;
        std::vector<U8> body_bytes;
        auto push_method = [&](const char* name, const std::vector<U8>& sig,
                               const std::vector<U8>& il) -> U32 {
            while (body_bytes.size() % 4 != 0) body_bytes.push_back(0);
            const U32 rva = 0x2080u + static_cast<U32>(body_bytes.size());
            body_bytes.push_back(static_cast<U8>((il.size() << 2) | 2u));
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

        struct MemberRefRow { U32 parent, name, sig; };
        std::vector<MemberRefRow> member_refs;
        auto push_mr = [&](U32 type_ref_tok, const char* name, const std::vector<U8>& sig) -> U32 {
            // MemberRefParent coded index: TypeRef = tag 1 -> (row << 3) | 1
            member_refs.push_back({((type_ref_tok & 0xffffffu) << 3) | 1u, add_str(name), add_blob(sig)});
            return 0x0a000000u | static_cast<U32>(member_refs.size());
        };
        std::vector<U8> sig_from_handle{0x00u, 0x01u, 0x12u};
        push_type_def_or_ref(sig_from_handle, tr_type);
        sig_from_handle.push_back(0x11u);
        push_type_def_or_ref(sig_from_handle, tr_rth);
        const U32 mr_from_handle = push_mr(tr_type, "GetTypeFromHandle", sig_from_handle);
        const U32 mr_get_ns = push_mr(tr_type, "get_Namespace", {0x20u, 0x00u, 0x0eu});
        const U32 mr_get_fn = push_mr(tr_type, "get_FullName", {0x20u, 0x00u, 0x0eu});
        auto make_type_prop_il = [&](U32 td_tok, U32 prop_mr) {
            std::vector<U8> il;
            auto put32 = [&](U32 v) {
                for (U32 i = 0; i < 4; ++i) il.push_back(static_cast<U8>(v >> (8u * i)));
            };
            il.push_back(0xd0u); put32(td_tok);
            il.push_back(0x28u); put32(mr_from_handle);
            il.push_back(0x6fu); put32(prop_mr);
            il.push_back(0x14u);
            il.push_back(0xfeu); il.push_back(0x01u);
            il.push_back(0x2au);
            return il;
        };

        // 1: <Module>
        (void)push_td(0x0000u, "<Module>", 0u, 0u);
        // 2..4: GlobalTop, GlobalTop+Nested, GlobalTop+Nested+Deep (empty namespace!)
        td_global_top = push_td(0x00100001u, "GlobalTop", 0u, ext_obj);
        m_anchor = push_method("Anchor", {0x00, 0x00, 0x01}, {0x2a});
        td_global_nested = push_td(0x00100002u, "Nested", 0u, ext_obj);
        td_global_deep = push_td(0x00100002u, "Deep", 0u, ext_obj);
        // 5..8: Outer.Ns.Plain, Outer.Ns.OuterCls, +Inner, +Deep
        td_plain = push_td(0x00100001u, "Plain", s_outer_ns, ext_obj);
        m_get_ns_entry = push_method("GetNsEntry", {0x00u, 0x00u, 0x08u},
                                     make_type_prop_il(td_plain, mr_get_ns));
        m_get_fn_entry = push_method("GetFnEntry", {0x00u, 0x00u, 0x08u},
                                     make_type_prop_il(td_plain, mr_get_fn));
        td_outer = push_td(0x00100001u, "OuterCls", s_outer_ns, ext_obj);
        td_inner = push_td(0x00100002u, "Inner", 0u, ext_obj);
        td_deep = push_td(0x00100002u, "Deep", 0u, ext_obj);
        // 9..11: Outer.Ns.GenOuter`1, +GenInner`1, +PlainInner
        td_gen_outer = push_td(0x00100001u, "GenOuter`1", s_outer_ns, ext_obj);
        td_gen_inner = push_td(0x00100002u, "GenInner`1", 0u, ext_obj);
        td_gen_plain_inner = push_td(0x00100002u, "PlainInner", 0u, ext_obj);
        // 12: U8.αβγ.Utf8Type
        td_utf8 = push_td(0x00100001u, "Utf8Type", s_utf8_ns, ext_obj);
        // 13: Outer.Ns.PlainStruct (non-IComparable / non-IEquatable struct)
        td_plain_struct = push_td(0x00100109u, "PlainStruct", s_outer_ns, ext_vt);
        fields.push_back({0x0006u, add_str("Value"), add_blob({0x06, 0x08})});
        // 14: Outer.Ns.UserEnum (inherits System.Enum)
        td_user_enum = push_td(0x00100101u, "UserEnum", s_outer_ns, ext_enum);
        fields.push_back({0x0606u, add_str("value__"), add_blob({0x06, 0x08})});

        // Table 41: NestedClass (nested_row, enclosing_row) sorted by nested_row!
        struct NestedRow { U32 nested, enclosing; };
        std::vector<NestedRow> nested{
            {td_global_nested & 0xffffffu, td_global_top & 0xffffffu},
            {td_global_deep & 0xffffffu, td_global_nested & 0xffffffu},
            {td_inner & 0xffffffu, td_outer & 0xffffffu},
            {td_deep & 0xffffffu, td_inner & 0xffffffu},
            {td_gen_inner & 0xffffffu, td_gen_outer & 0xffffffu},
            {td_gen_plain_inner & 0xffffffu, td_gen_outer & 0xffffffu},
        };

        // Table 42: GenericParam (number, flags, owner TypeOrMethodDef, name)
        // TypeDef coded index: (row << 1) | 0
        struct GenericParamRow { U32 number, flags, owner, name; };
        const U32 s_T = add_str("T");
        const U32 s_U = add_str("U");
        std::vector<GenericParamRow> generic_params{
            {0u, 0u, (td_gen_outer & 0xffffffu) << 1, s_T},
            {0u, 0u, (td_gen_inner & 0xffffffu) << 1, s_T},
            {1u, 0u, (td_gen_inner & 0xffffffu) << 1, s_U},
            {0u, 0u, (td_gen_plain_inner & 0xffffffu) << 1, s_T},
        };

        // Table 27: TypeSpecs
        std::vector<U32> type_specs;
        auto push_ts = [&](const std::vector<U8>& sig) -> U32 {
            type_specs.push_back(add_blob(sig));
            return 0x1b000000u | static_cast<U32>(type_specs.size());
        };
        auto sig_class = [&](U32 tok) {
            std::vector<U8> s{0x12};
            push_type_def_or_ref(s, tok);
            return s;
        };
        auto sig_generic1 = [&](U8 kind, U32 def_tok, const std::vector<U8>& a0) {
            std::vector<U8> s{0x15, kind};
            push_type_def_or_ref(s, def_tok);
            s.push_back(1u);
            s.insert(s.end(), a0.begin(), a0.end());
            return s;
        };
        auto sig_generic2 = [&](U8 kind, U32 def_tok,
                                const std::vector<U8>& a0, const std::vector<U8>& a1) {
            std::vector<U8> s{0x15, kind};
            push_type_def_or_ref(s, def_tok);
            s.push_back(2u);
            s.insert(s.end(), a0.begin(), a0.end());
            s.insert(s.end(), a1.begin(), a1.end());
            return s;
        };
        auto sig_szarr = [](const std::vector<U8>& elem) {
            std::vector<U8> s{0x1d};
            s.insert(s.end(), elem.begin(), elem.end());
            return s;
        };

        const auto list_i4 = sig_generic1(0x12u, tr_list, {0x08u});
        ts_list_i4 = push_ts(list_i4);
        ts_list_i4_arr = push_ts(sig_szarr(list_i4));
        ts_list_list_i4 = push_ts(sig_generic1(0x12u, tr_list, list_i4));
        ts_dict_str_i4arr = push_ts(sig_generic2(0x12u, tr_dict, {0x0eu}, {0x1du, 0x08u}));
        ts_list_global_arr = push_ts(sig_generic1(0x12u, tr_list, sig_szarr(sig_class(td_global_top))));
        ts_list_plain = push_ts(sig_generic1(0x12u, tr_list, sig_class(td_plain)));
        ts_gen_outer_inner_closed = push_ts(sig_generic2(0x12u, td_gen_inner, {0x08u}, {0x0eu}));
        ts_gen_outer_plain_closed = push_ts(sig_generic1(0x12u, td_gen_plain_inner, {0x08u}));
        ts_global_deep_arr = push_ts(sig_szarr(sig_class(td_global_deep)));
        ts_outer_deep_arr = push_ts(sig_szarr(sig_class(td_deep)));
        ts_i4_arr = push_ts({0x1du, 0x08u});
        ts_i4_jagged = push_ts({0x1du, 0x1du, 0x08u});
        ts_str_arr = push_ts({0x1du, 0x0eu});
        // ELEMENT_TYPE_ARRAY (0x14), element=string(0x0e), rank=2, numSizes=0, numLoBounds=0
        ts_str_md2 = push_ts({0x14u, 0x0eu, 0x02u, 0x00u, 0x00u});
        ts_i4_ptr = push_ts({0x0fu, 0x08u});
        ts_nullable_i4 = push_ts(sig_generic1(0x11u, tr_nullable, {0x08u}));
        ts_span_i4 = push_ts(sig_generic1(0x11u, tr_span, {0x08u}));
        ts_ro_span_char = push_ts(sig_generic1(0x11u, tr_ro_span, {0x03u}));
        // ELEMENT_TYPE_FNPTR (0x1b), default cc(0x00), paramCount=0, ret=void(0x01)
        ts_fnptr_void = push_ts({0x1bu, 0x00u, 0x00u, 0x01u});

        // Build metadata root
        std::vector<U8> md;
        auto put = [&](U32 pos, U32 val, U32 width = 4) {
            for (U32 i = 0; i < width; ++i) md[pos + i] = static_cast<U8>(val >> (8u * i));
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
        auto align4 = [&] { while (md.size() % 4 != 0) md.push_back(0); };

        md.resize(28, 0);
        put(0, 0x424a5342u);
        put(4, 1, 2);
        put(6, 1, 2);
        put(12, 8);
        md[16] = 'v'; md[17] = '4'; md[18] = '.'; md[19] = '0';
        put(26, 5, 2);

        auto add_stream = [&](const char* name) -> U32 {
            const auto pos = static_cast<U32>(md.size());
            md.resize(pos + 8, 0);
            while (*name) md.push_back(static_cast<U8>(*name++));
            md.push_back(0);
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
            put(hdr + 4, static_cast<U32>(md.size()) - start);
        };

        const U32 til_start = static_cast<U32>(md.size());
        app(0, 4);
        app(0x01000002u, 4);
        constexpr U64 valid_mask = (U64{1} << 0) | (U64{1} << 1) | (U64{1} << 2) |
                                   (U64{1} << 4) | (U64{1} << 6) | (U64{1} << 10) |
                                   (U64{1} << 27) | (U64{1} << 32) | (U64{1} << 35) |
                                   (U64{1} << 41) | (U64{1} << 42);
        app64(valid_mask);
        app64((U64{1} << 41) | (U64{1} << 42));
        app(1u);                                         // 0: Module
        app(static_cast<U32>(type_refs.size()));         // 1: TypeRef
        app(static_cast<U32>(types.size()));             // 2: TypeDef
        app(static_cast<U32>(fields.size()));            // 4: Field
        app(static_cast<U32>(methods.size()));           // 6: MethodDef
        app(static_cast<U32>(member_refs.size()));       // 10: MemberRef
        app(static_cast<U32>(type_specs.size()));        // 27: TypeSpec
        app(1u);                                         // 32: Assembly
        app(1u);                                         // 35: AssemblyRef
        app(static_cast<U32>(nested.size()));            // 41: NestedClass
        app(static_cast<U32>(generic_params.size()));    // 42: GenericParam

        // 0: Module
        app(0, 2); app(s_mod, 2); app(1, 2); app(0, 2); app(0, 2);
        // 1: TypeRef
        for (const auto& tr : type_refs) {
            app(tr.scope, 2); app(tr.name, 2); app(tr.ns, 2);
        }
        // 2: TypeDef
        for (const auto& td : types) {
            app(td.flags, 4); app(td.name, 2); app(td.ns, 2);
            app(td.extends, 2); app(td.fl, 2); app(td.ml, 2);
        }
        // 4: Field
        for (const auto& f : fields) {
            app(f.flags, 2); app(f.name, 2); app(f.sig, 2);
        }
        // 6: MethodDef
        for (const auto& m : methods) {
            app(m.rva, 4); app(m.impl, 2); app(m.flags, 2);
            app(m.name, 2); app(m.sig, 2); app(1, 2);
        }
        // 10: MemberRef
        for (const auto& mr : member_refs) {
            app(mr.parent, 2); app(mr.name, 2); app(mr.sig, 2);
        }
        // 27: TypeSpec
        for (const auto sig : type_specs) {
            app(sig, 2);
        }
        // 32: Assembly (UserTypes, Version=1.0.0.0, Culture=neutral, PublicKeyToken=null)
        app(0x8004u, 4); app(1, 2); app(0, 2); app(0, 2); app(0, 2);
        app(0, 4); app(0, 2); app(s_asm, 2); app(0, 2);
        // 35: AssemblyRef (System.Private.CoreLib)
        app(c_maj, 2); app(c_min, 2); app(c_bld, 2); app(c_rev, 2);
        app(c_ref_flags, 4); app(c_key_blob, 2); app(s_core, 2); app(0, 2); app(0, 2);
        // 41: NestedClass
        for (const auto& n : nested) {
            app(n.nested, 2); app(n.enclosing, 2);
        }
        // 42: GenericParam
        for (const auto& g : generic_params) {
            app(g.number, 2); app(g.flags, 2); app(g.owner, 2); app(g.name, 2);
        }
        close_stream(h_til, til_start);

        const U32 str_start = static_cast<U32>(md.size());
        md.insert(md.end(), strings.begin(), strings.end());
        close_stream(h_str, str_start);

        const U32 blb_start = static_cast<U32>(md.size());
        md.insert(md.end(), blobs.begin(), blobs.end());
        close_stream(h_blb, blb_start);

        const U32 guid_start = static_cast<U32>(md.size());
        for (U32 i = 0; i < 16; ++i) md.push_back(static_cast<U8>(0x51u + i));
        close_stream(h_gds, guid_start);

        const U32 us_start = static_cast<U32>(md.size());
        md.push_back(0);
        close_stream(h_us, us_start);

        check(body_bytes.size() <= 0x0700u && md.size() <= 0x1600u, "fixture layout overflow");
        pe.assign(0x2200u, 0);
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
        w(opt + 56, 0x4000u, 4);
        w(opt + 60, 0x0200u, 4);
        w(opt + 92, 16, 4);
        w(opt + 96 + 14 * 8, 0x2000u, 4);
        w(opt + 96 + 14 * 8 + 4, 72, 4);
        constexpr U32 sec = opt + 224;
        std::memcpy(pe.data() + sec, ".text", 5);
        w(sec + 8, 0x2000u, 4);
        w(sec + 12, 0x2000u, 4);
        w(sec + 16, 0x2000u, 4);
        w(sec + 20, 0x0200u, 4);
        w(sec + 36, 0x60000020u, 4);
        constexpr U32 cli = 0x200;
        w(cli + 0, 72, 4);
        w(cli + 4, 2, 2);
        w(cli + 6, 5, 2);
        w(cli + 8, 0x2800u, 4);
        w(cli + 12, static_cast<U32>(md.size()), 4);
        w(cli + 16, 1, 4);
        std::memcpy(pe.data() + 0x280u, body_bytes.data(), body_bytes.size());
        std::memcpy(pe.data() + 0xa00u, md.data(), md.size());
    }
};

void test_cache_identity_and_gc_caching(types::InstantiationTable& table,
                                        types::LayoutTable& layouts,
                                        const types::BindingScope& scope,
                                        const metadata::CliImage& core_img,
                                        const metadata::CliImage& user_img) {
    const auto cache_id = bcl::CoreBootstrap::runtime_type_cache_identity(table);
    const auto str = table.primitive(0x0e);
    check(cache_id.full_name && table.field(cache_id.full_name).owner == cache_id.cache &&
          table.field(cache_id.full_name).value == str &&
          table.field(cache_id.full_name).definition.token == 0x0400033au,
          "m_fullName field identity mismatch");
    check(cache_id.name_space && table.field(cache_id.name_space).owner == cache_id.cache &&
          table.field(cache_id.name_space).value == str &&
          table.field(cache_id.name_space).definition.token == 0x0400033du,
          "m_namespace field identity mismatch");

    const auto checked_id = prepare::prepare_type_cache_identity(table, layouts);
    check(checked_id.full_name == cache_id.full_name &&
          checked_id.name_space == cache_id.name_space,
          "prepare_type_cache_identity mismatch");
    const auto& cache_layout = layouts.object_data(cache_id.cache);
    const auto& refs = cache_layout.reference_offsets();
    const auto fn_off = layouts.field_offset(cache_id.full_name);
    const auto ns_off = layouts.field_offset(cache_id.name_space);
    check(std::find(refs.begin(), refs.end(), fn_off) != refs.end() &&
          std::find(refs.begin(), refs.end(), ns_off) != refs.end() &&
          fn_off != ns_off,
          "m_fullName/m_namespace missing from GC reference offsets");

    // Negative controls: foreign layout table, non-x64 target, untrusted scope.
    types::InstantiationTable foreign_table(scope);
    types::LayoutTable foreign_layouts(foreign_table);
    rejects([&] { (void)prepare::prepare_type_cache_identity(table, foreign_layouts); },
            "foreign LayoutTable accepted");
    rejects([&] {
        types::LayoutTable narrow(table, {4, 4});
        (void)prepare::prepare_type_cache_identity(table, narrow);
    }, "narrow LayoutTable accepted");
    const types::BindingScope untrusted({&user_img, &core_img});
    types::InstantiationTable untrusted_table(untrusted);
    rejects([&] { (void)bcl::CoreBootstrap::runtime_type_cache_identity(untrusted_table); },
            "untrusted scope accepted", Error::ResolutionFailed);

    // Repeated-call caching identity on RuntimeTypeCache across GC cycle.
    prepare::prepare_type_identity(table, layouts);
    vm::ManagedHeap heap(table, layouts, 1u << 20);
    const auto i32 = table.primitive(0x08);
    const auto rt_obj = heap.runtime_type(i32);
    const auto cache1 = heap.runtime_type_cache(rt_obj, cache_id.cache,
                                                cache_id.runtime_type, cache_id.is_global);
    const auto cache2 = heap.runtime_type_cache(rt_obj, cache_id.cache,
                                                cache_id.runtime_type, cache_id.is_global);
    check(cache1 == cache2 && cache1.address != 0, "RuntimeTypeCache identity unstable");

    const auto ns_u16 = prepare::format_runtime_type_namespace(table, i32);
    check(ns_u16.has_value(), "expected System namespace");
    const Bytes ns_bytes{reinterpret_cast<const U8*>(ns_u16->data()),
                         static_cast<Index>(ns_u16->size() * 2u)};
    const auto ns_str = heap.allocate_string(str, ns_bytes);
    const auto fn_u16 = prepare::format_runtime_type_name(table, i32, 3u);
    const Bytes fn_bytes{reinterpret_cast<const U8*>(fn_u16.data()),
                         static_cast<Index>(fn_u16.size() * 2u)};
    const auto fn_str = heap.allocate_string(str, fn_bytes);

    vm::ManagedAccess::payload(heap.heap(), cache1).slice(ns_off, 8u).store_reference(ns_str);
    vm::ManagedAccess::payload(heap.heap(), cache1).slice(fn_off, 8u).store_reference(fn_str);

    // Collect with cache1 rooted solely through ManagedHeap's permanent RuntimeType table.
    heap.collect_from([](auto&&) {}, gc::CollectionPhase::Full);
    const auto cache3 = heap.runtime_type_cache(heap.runtime_type(i32),
                                                cache_id.cache, cache_id.runtime_type,
                                                cache_id.is_global);
    check(cache3 == cache1, "RuntimeTypeCache lost identity across GC");
    const auto cached_ns =
        vm::ManagedAccess::payload(heap.heap(), cache3).slice(ns_off, 8u).load_reference();
    const auto cached_fn =
        vm::ManagedAccess::payload(heap.heap(), cache3).slice(fn_off, 8u).load_reference();
    check(cached_ns == ns_str && cached_fn == fn_str,
          "m_namespace / m_fullName cached string references did not survive GC");
}

void test_namespace_and_fullname(types::InstantiationTable& table,
                                 const FixtureImage& fx,
                                 Index core_img_idx,
                                 Index user_img_idx) {
    const auto anchor = table.entry({user_img_idx, fx.m_anchor});
    const auto core_asm = utf16_to_utf8(prepare::format_runtime_assembly_full_name(table, core_img_idx));
    const auto user_asm = utf16_to_utf8(prepare::format_runtime_assembly_full_name(table, user_img_idx));
    check(core_asm == "System.Private.CoreLib, Version=10.0.0.0, Culture=neutral, PublicKeyToken=7cec85d7bea7798e",
          "unexpected CoreLib assembly full name");
    check(user_asm == "UserTypes, Version=1.0.0.0, Culture=neutral, PublicKeyToken=null",
          "unexpected UserTypes assembly full name");

    const auto ns_of = [&](types::TypeId t) -> std::optional<std::string> {
        const auto u16 = prepare::format_runtime_type_namespace(table, t);
        if (!u16) return std::nullopt;
        return utf16_to_utf8(*u16);
    };
    const auto fn_of = [&](types::TypeId t) -> std::string {
        return utf16_to_utf8(prepare::format_runtime_type_name(table, t, 3u));
    };
    const auto ts_of = [&](types::TypeId t) -> std::string {
        return utf16_to_utf8(prepare::format_runtime_type_name(table, t, 1u));
    };
    const auto name_of = [&](types::TypeId t) -> std::string {
        return utf16_to_utf8(prepare::format_runtime_type_name(table, t, 0u));
    };

    const auto t_void = table.primitive(0x01);
    const auto t_i32 = table.primitive(0x08);
    const auto t_str = table.primitive(0x0e);
    const auto t_obj = table.primitive(0x1c);
    const auto t_module = table.module_type(user_img_idx);
    const auto t_global = table.bind_type_token(anchor, fx.td_global_top);
    const auto t_global_nested = table.bind_type_token(anchor, fx.td_global_nested);
    const auto t_global_deep = table.bind_type_token(anchor, fx.td_global_deep);
    const auto t_global_deep_arr = table.bind_type_token(anchor, fx.ts_global_deep_arr);
    const auto t_plain = table.bind_type_token(anchor, fx.td_plain);
    const auto t_outer = table.bind_type_token(anchor, fx.td_outer);
    const auto t_inner = table.bind_type_token(anchor, fx.td_inner);
    const auto t_deep = table.bind_type_token(anchor, fx.td_deep);
    const auto t_deep_arr = table.bind_type_token(anchor, fx.ts_outer_deep_arr);
    const auto t_gen_outer_open = table.bind_type_token(anchor, fx.td_gen_outer);
    const auto t_gen_inner_open = table.bind_type_token(anchor, fx.td_gen_inner);
    const auto t_gen_plain_open = table.bind_type_token(anchor, fx.td_gen_plain_inner);
    const auto t_gen_inner_closed = table.bind_type_token(anchor, fx.ts_gen_outer_inner_closed);
    const auto t_gen_plain_closed = table.bind_type_token(anchor, fx.ts_gen_outer_plain_closed);
    const auto t_utf8 = table.bind_type_token(anchor, fx.td_utf8);
    const auto t_list_open = table.bind_type_token(anchor, fx.tr_list);
    const auto t_dict_open = table.bind_type_token(anchor, fx.tr_dict);
    const auto t_list_i4 = table.bind_type_token(anchor, fx.ts_list_i4);
    const auto t_list_i4_arr = table.bind_type_token(anchor, fx.ts_list_i4_arr);
    const auto t_list_list_i4 = table.bind_type_token(anchor, fx.ts_list_list_i4);
    const auto t_dict_str_i4arr = table.bind_type_token(anchor, fx.ts_dict_str_i4arr);
    const auto t_list_global_arr = table.bind_type_token(anchor, fx.ts_list_global_arr);
    const auto t_list_plain = table.bind_type_token(anchor, fx.ts_list_plain);
    const auto t_i4_arr = table.bind_type_token(anchor, fx.ts_i4_arr);
    const auto t_i4_jagged = table.bind_type_token(anchor, fx.ts_i4_jagged);
    const auto t_str_arr = table.bind_type_token(anchor, fx.ts_str_arr);
    const auto t_i4_ptr = table.bind_type_token(anchor, fx.ts_i4_ptr);
    const auto t_i4_byref = table.byref(t_i32);
    const auto t_fnptr = table.bind_type_token(anchor, fx.ts_fnptr_void);
    const auto t_fnptr_arr = table.szarray(t_fnptr);
    const auto cache_id = bcl::CoreBootstrap::runtime_type_cache_identity(table);

    // 1. Type.Namespace exact checks
    check(ns_of(t_i32) == std::optional<std::string>{"System"}, "Int32.Namespace");
    check(ns_of(t_str) == std::optional<std::string>{"System"}, "String.Namespace");
    check(ns_of(t_void) == std::optional<std::string>{"System"}, "Void.Namespace");
    check(ns_of(t_obj) == std::optional<std::string>{"System"}, "Object.Namespace");
    check(ns_of(cache_id.cache) == std::optional<std::string>{"System"}, "RuntimeTypeCache.Namespace");
    check(ns_of(t_plain) == std::optional<std::string>{"Outer.Ns"}, "Outer.Ns.Plain.Namespace");
    check(ns_of(t_outer) == std::optional<std::string>{"Outer.Ns"}, "OuterCls.Namespace");
    check(ns_of(t_inner) == std::optional<std::string>{"Outer.Ns"}, "OuterCls+Inner.Namespace");
    check(ns_of(t_deep) == std::optional<std::string>{"Outer.Ns"}, "OuterCls+Inner+Deep.Namespace");
    check(ns_of(t_deep_arr) == std::optional<std::string>{"Outer.Ns"}, "OuterCls+Inner+Deep[].Namespace");
    check(ns_of(t_utf8) == std::optional<std::string>{"U8.\xce\xb1\xce\xb2\xce\xb3"}, "UTF-8 Namespace");
    check(ns_of(t_list_open) == std::optional<std::string>{"System.Collections.Generic"}, "List<>.Namespace");
    check(ns_of(t_list_i4) == std::optional<std::string>{"System.Collections.Generic"}, "List<int>.Namespace");
    check(ns_of(t_list_i4_arr) == std::optional<std::string>{"System.Collections.Generic"}, "List<int>[].Namespace");
    check(ns_of(t_dict_str_i4arr) == std::optional<std::string>{"System.Collections.Generic"}, "Dictionary.Namespace");
    check(ns_of(t_gen_outer_open) == std::optional<std::string>{"Outer.Ns"}, "GenOuter<>.Namespace");
    check(ns_of(t_gen_inner_open) == std::optional<std::string>{"Outer.Ns"}, "GenOuter<>.GenInner<>.Namespace");
    check(ns_of(t_gen_inner_closed) == std::optional<std::string>{"Outer.Ns"}, "GenOuter<int>.GenInner<string>.Namespace");
    check(ns_of(t_gen_plain_closed) == std::optional<std::string>{"Outer.Ns"}, "GenOuter<int>.PlainInner.Namespace");
    check(ns_of(t_i4_arr) == std::optional<std::string>{"System"}, "int[].Namespace");
    check(ns_of(t_i4_jagged) == std::optional<std::string>{"System"}, "int[][].Namespace");
    check(ns_of(t_str_arr) == std::optional<std::string>{"System"}, "string[].Namespace");
    check(ns_of(t_i4_ptr) == std::optional<std::string>{"System"}, "int*.Namespace");
    check(ns_of(t_i4_byref) == std::optional<std::string>{"System"}, "int&.Namespace");
    // Global / empty namespace, <Module>, and function pointers -> null (std::nullopt)
    check(!ns_of(t_module).has_value(), "<Module>.Namespace must be null");
    check(!ns_of(t_global).has_value(), "GlobalTop.Namespace must be null");
    check(!ns_of(t_global_nested).has_value(), "GlobalTop+Nested.Namespace must be null");
    check(!ns_of(t_global_deep).has_value(), "GlobalTop+Nested+Deep.Namespace must be null");
    check(!ns_of(t_global_deep_arr).has_value(), "GlobalTop+Nested+Deep[].Namespace must be null");
    check(!ns_of(t_fnptr).has_value(), "fnptr.Namespace must be null");
    check(!ns_of(t_fnptr_arr).has_value(), "fnptr[].Namespace must be null");

    // Outermost enclosing TypeDef token checks
    check(prepare::runtime_type_outer_metadata_token(table, t_deep_arr) == fx.td_outer,
          "OuterCls+Inner+Deep[] outer metadata token");
    check(prepare::runtime_type_outer_metadata_token(table, t_global_deep_arr) == fx.td_global_top,
          "GlobalTop+Nested+Deep[] outer metadata token");
    check(prepare::runtime_type_outer_metadata_token(table, cache_id.cache) ==
          table.type(table.core_type("RuntimeType")).definition.token,
          "RuntimeTypeCache outer metadata token");

    // 2. Type.FullName exact .NET 10.0.14 checks
    check(fn_of(t_i32) == "System.Int32", "Int32.FullName");
    check(fn_of(t_str) == "System.String", "String.FullName");
    check(fn_of(t_void) == "System.Void", "Void.FullName");
    check(fn_of(t_global) == "GlobalTop", "GlobalTop.FullName");
    check(fn_of(t_global_deep) == "GlobalTop+Nested+Deep" && name_of(t_global_deep) == "Deep",
          "GlobalTop+Nested+Deep.FullName");
    check(fn_of(t_global_deep_arr) == "GlobalTop+Nested+Deep[]" && name_of(t_global_deep_arr) == "Deep[]",
          "GlobalTop+Nested+Deep[].FullName");
    check(fn_of(t_plain) == "Outer.Ns.Plain", "Outer.Ns.Plain.FullName");
    check(fn_of(t_deep) == "Outer.Ns.OuterCls+Inner+Deep", "OuterCls+Inner+Deep.FullName");
    check(fn_of(t_deep_arr) == "Outer.Ns.OuterCls+Inner+Deep[]", "OuterCls+Inner+Deep[].FullName");
    check(fn_of(t_utf8) == "U8.\xce\xb1\xce\xb2\xce\xb3.Utf8Type", "UTF-8 FullName");
    check(fn_of(t_i4_arr) == "System.Int32[]", "int[].FullName");
    check(fn_of(t_i4_jagged) == "System.Int32[][]", "int[][].FullName");
    check(fn_of(t_str_arr) == "System.String[]", "string[].FullName");
    check(fn_of(t_i4_ptr) == "System.Int32*", "int*.FullName");
    check(fn_of(t_i4_byref) == "System.Int32&", "int&.FullName");

    // Open & closed generics (matching .NET 10.0.14 oracle byte-for-byte)
    check(fn_of(t_list_open) == "System.Collections.Generic.List`1" &&
          ts_of(t_list_open) == "System.Collections.Generic.List`1[T]",
          "List<>.FullName/ToString");
    check(fn_of(t_dict_open) == "System.Collections.Generic.Dictionary`2",
          "Dictionary<,>.FullName");
    const std::string expect_list_i4 =
        "System.Collections.Generic.List`1[[System.Int32, " + core_asm + "]]";
    check(fn_of(t_list_i4) == expect_list_i4 &&
          ts_of(t_list_i4) == "System.Collections.Generic.List`1[System.Int32]",
          "List<int>.FullName/ToString");
    check(fn_of(t_list_i4_arr) == expect_list_i4 + "[]", "List<int>[].FullName");
    const std::string expect_list_list_i4 =
        "System.Collections.Generic.List`1[[" + expect_list_i4 + ", " + core_asm + "]]";
    check(fn_of(t_list_list_i4) == expect_list_list_i4, "List<List<int>>.FullName");
    const std::string expect_dict_str_i4arr =
        "System.Collections.Generic.Dictionary`2[[System.String, " + core_asm +
        "],[System.Int32[], " + core_asm + "]]";
    check(fn_of(t_dict_str_i4arr) == expect_dict_str_i4arr, "Dictionary<string, int[]>.FullName");
    const std::string expect_list_global_arr =
        "System.Collections.Generic.List`1[[GlobalTop[], " + user_asm + "]]";
    check(fn_of(t_list_global_arr) == expect_list_global_arr, "List<GlobalTop[]>.FullName");
    const std::string expect_list_plain =
        "System.Collections.Generic.List`1[[Outer.Ns.Plain, " + user_asm + "]]";
    check(fn_of(t_list_plain) == expect_list_plain, "List<Outer.Ns.Plain>.FullName");
    check(fn_of(t_gen_inner_open) == "Outer.Ns.GenOuter`1+GenInner`1" &&
          ts_of(t_gen_inner_open) == "Outer.Ns.GenOuter`1+GenInner`1[T,U]",
          "GenOuter<>.GenInner<>.FullName");
    check(fn_of(t_gen_plain_open) == "Outer.Ns.GenOuter`1+PlainInner",
          "GenOuter<>.PlainInner.FullName");
    const std::string expect_gen_inner_closed =
        "Outer.Ns.GenOuter`1+GenInner`1[[System.Int32, " + core_asm +
        "],[System.String, " + core_asm + "]]";
    check(fn_of(t_gen_inner_closed) == expect_gen_inner_closed, "GenOuter<int>.GenInner<string>.FullName");
    const std::string expect_gen_plain_closed =
        "Outer.Ns.GenOuter`1+PlainInner[[System.Int32, " + core_asm + "]]";
    check(fn_of(t_gen_plain_closed) == expect_gen_plain_closed, "GenOuter<int>.PlainInner.FullName");

    // 3. Classification helpers (IsGenericType, IsGenericTypeDefinition, ContainsGenericParameters,
    //    IsFullNameRoundtripCompatible, RootElement, IsFunctionPointer)
    check(prepare::runtime_type_root_element(table, t_i4_jagged) == t_i32 &&
          prepare::runtime_type_root_element(table, t_list_i4_arr) == t_list_i4 &&
          prepare::runtime_type_root_element(table, t_i4_ptr) == t_i32 &&
          prepare::runtime_type_root_element(table, t_i4_byref) == t_i32,
          "runtime_type_root_element mismatch");
    check(!prepare::runtime_type_has_instantiation(table, t_i32) &&
          !prepare::runtime_type_has_instantiation(table, t_obj) &&
          !prepare::runtime_type_has_instantiation(table, t_i4_arr) &&
          !prepare::runtime_type_has_instantiation(table, t_list_i4_arr) &&
          !prepare::runtime_type_has_instantiation(table, t_i4_ptr) &&
          prepare::runtime_type_has_instantiation(table, t_list_open) &&
          prepare::runtime_type_has_instantiation(table, t_list_i4) &&
          prepare::runtime_type_has_instantiation(table, t_gen_plain_open) &&
          prepare::runtime_type_has_instantiation(table, t_gen_plain_closed),
          "runtime_type_has_instantiation mismatch");
    check(prepare::runtime_type_is_generic_type_definition(table, t_list_open) &&
          prepare::runtime_type_is_generic_type_definition(table, t_gen_inner_open) &&
          prepare::runtime_type_is_generic_type_definition(table, t_gen_plain_open) &&
          !prepare::runtime_type_is_generic_type_definition(table, t_list_i4) &&
          !prepare::runtime_type_is_generic_type_definition(table, t_list_i4_arr) &&
          !prepare::runtime_type_is_generic_type_definition(table, t_i32),
          "runtime_type_is_generic_type_definition mismatch");
    check(prepare::runtime_type_contains_generic_parameters(table, t_list_open) &&
          prepare::runtime_type_contains_generic_parameters(table, t_gen_inner_open) &&
          !prepare::runtime_type_contains_generic_parameters(table, t_list_i4) &&
          !prepare::runtime_type_contains_generic_parameters(table, t_list_i4_arr) &&
          !prepare::runtime_type_contains_generic_parameters(table, t_i32),
          "runtime_type_contains_generic_parameters mismatch");
    check(prepare::runtime_type_is_full_name_roundtrip_compatible(table, t_i32) &&
          prepare::runtime_type_is_full_name_roundtrip_compatible(table, t_list_open) &&
          prepare::runtime_type_is_full_name_roundtrip_compatible(table, t_list_i4) &&
          prepare::runtime_type_is_full_name_roundtrip_compatible(table, t_list_i4_arr) &&
          prepare::runtime_type_is_full_name_roundtrip_compatible(table, t_dict_str_i4arr) &&
          prepare::runtime_type_is_full_name_roundtrip_compatible(table, t_global_deep_arr) &&
          !prepare::runtime_type_is_full_name_roundtrip_compatible(table, t_fnptr) &&
          !prepare::runtime_type_is_full_name_roundtrip_compatible(table, t_fnptr_arr) &&
          !prepare::runtime_type_is_function_pointer(table, t_i32) &&
          prepare::runtime_type_is_function_pointer(table, t_fnptr) &&
          !prepare::runtime_type_is_function_pointer(table, t_fnptr_arr) &&
          prepare::runtime_type_is_function_pointer(table, prepare::runtime_type_root_element(table, t_fnptr_arr)),
          "IsFullNameRoundtripCompatible / IsFunctionPointer mismatch");

    // 4. Negative controls: MD array string[,] (0x14) is cleanly rejected by InstantiationTable;
    //    unsupported format flags and zero TypeId reject cleanly.
    rejects([&] { (void)table.bind_type_token(anchor, fx.ts_str_md2); },
            "MD array 0x14 unexpectedly bound", Error::Unsupported);
    for (const Index bad_flags : {2u, 4u, 7u, 64u, 256u}) {
        rejects([&] { (void)prepare::format_runtime_type_name(table, t_i32, bad_flags); },
                "bad format_flags accepted");
    }
    rejects([&] { (void)prepare::format_runtime_type_namespace(table, 0); },
            "zero TypeId namespace accepted", Error::InternalError);
    rejects([&] { (void)prepare::runtime_type_is_full_name_roundtrip_compatible(table, 0); },
            "zero TypeId roundtrip accepted", Error::InternalError);
}

void test_matchers_and_folding(types::InstantiationTable& table,
                               const FixtureImage& fx,
                               Index core_img_idx,
                               Index user_img_idx,
                               const metadata::CliImage& core_img,
                               const metadata::CliImage& user_img) {
    const auto anchor = table.entry({user_img_idx, fx.m_anchor});
    const auto rt = table.core_type("RuntimeType");
    const auto type_t = table.core_type("Type");
    const auto cache_id = bcl::CoreBootstrap::runtime_type_cache_identity(table);
    const auto m_get_ns = table.declared_method(cache_id.cache, 0x06000909u);
    const auto m_get_fn = table.declared_method(cache_id.cache, 0x06000906u);
    const auto m_is_rt_compat = table.declared_method(rt, 0x060008cau);
    const auto m_rt_is_gen = table.declared_method(rt, 0x06000888u);
    const auto m_rt_is_gtd = table.declared_method(rt, 0x06000889u);
    const auto m_type_is_gen = table.declared_method(type_t, 0x06000a9bu);
    const auto m_type_is_gtd = table.declared_method(type_t, 0x06000a9cu);
    const auto m_type_is_fn = table.declared_method(type_t, 0x06000aa0u);
    const auto m_rt_is_fn = table.declared_method(rt, 0x0600089eu);
    const auto m_get_name = table.declared_method(cache_id.cache, 0x06000905u);
    const auto m_obj_ctor = table.entry({core_img_idx, 0x060006f1u});

    // Positive matcher authentication
    check(prepare::matches_runtime_type_get_namespace_body(table, m_get_ns),
          "matches_runtime_type_get_namespace_body failed on 0x06000909");
    check(prepare::matches_runtime_type_get_full_name_body(table, m_get_fn),
          "matches_runtime_type_get_full_name_body failed on 0x06000906");
    check(prepare::matches_runtime_type_is_full_name_roundtrip_body(table, m_is_rt_compat),
          "matches_runtime_type_is_full_name_roundtrip_body failed on 0x060008ca");
    check(prepare::matches_runtime_type_is_generic_type_body(table, m_rt_is_gen),
          "matches_runtime_type_is_generic_type_body failed on 0x06000888");
    check(prepare::matches_runtime_type_is_generic_type_definition_body(table, m_rt_is_gtd),
          "matches_runtime_type_is_generic_type_definition_body failed on 0x06000889");

    // Cross-token negative controls
    check(!prepare::matches_runtime_type_get_namespace_body(table, m_get_name) &&
          !prepare::matches_runtime_type_get_namespace_body(table, m_obj_ctor) &&
          !prepare::matches_runtime_type_get_full_name_body(table, m_get_ns) &&
          !prepare::matches_runtime_type_get_full_name_body(table, m_get_name) &&
          !prepare::matches_runtime_type_is_full_name_roundtrip_body(table, m_rt_is_gen) &&
          !prepare::matches_runtime_type_is_generic_type_body(table, m_rt_is_gtd) &&
          !prepare::matches_runtime_type_is_generic_type_definition_body(table, m_rt_is_gen),
          "cross-token matcher false positive");

    // Untrusted scope negative controls (duplicate CoreLib without FrameworkInput)
    const types::BindingScope untrusted({&user_img, &core_img});
    types::InstantiationTable ut(untrusted);
    const auto u_rt = ut.bind_type_in(ut.module_type(1u), 0x020000b5u);
    check(!prepare::matches_runtime_type_is_generic_type_body(ut, ut.declared_method(u_rt, 0x06000888u)) &&
          !prepare::matches_runtime_type_is_generic_type_definition_body(ut, ut.declared_method(u_rt, 0x06000889u)) &&
          !prepare::matches_runtime_type_is_full_name_roundtrip_body(ut, ut.declared_method(u_rt, 0x060008cau)),
          "untrusted CoreLib image matched authenticated RuntimeType body");

    // RuntimeTypeView::fold checks
    const auto t_obj = table.primitive(0x1c);
    const auto t_i32 = table.primitive(0x08);
    const auto t_list_open = table.bind_type_token(anchor, fx.tr_list);
    const auto t_list_i4 = table.bind_type_token(anchor, fx.ts_list_i4);
    const auto t_list_i4_arr = table.bind_type_token(anchor, fx.ts_list_i4_arr);
    const auto t_fnptr = table.bind_type_token(anchor, fx.ts_fnptr_void);
    const auto t_fnptr_arr = table.szarray(t_fnptr);
    const auto bool_t = table.primitive(0x02);
    const auto fold_inst = [&](types::MethodId target, types::TypeId rep) {
        ir::ManagedBinding b;
        b.symbol = target;
        b.owner = {ir::Kind::Ref, table.method(target).owner};
        b.value = {ir::Kind::I32, bool_t};
        const ir::Fact arg{ir::FactKind::Type, rep};
        return prepare::RuntimeTypeView::fold(table, anchor, b, 1u, &arg);
    };
    const auto fold_static = [&](types::MethodId target, types::TypeId rep) {
        ir::ManagedBinding b;
        b.symbol = target;
        b.value = {ir::Kind::I32, bool_t};
        b.parameters = {{ir::Kind::Ref, rt}};
        const ir::Fact arg{ir::FactKind::Type, rep};
        return prepare::RuntimeTypeView::fold(table, anchor, b, 1u, &arg);
    };

    for (const auto m : {m_rt_is_gen, m_type_is_gen}) {
        check(fold_inst(m, t_obj) == ir::Fact{ir::FactKind::I32, 0u} &&
              fold_inst(m, t_i32) == ir::Fact{ir::FactKind::I32, 0u} &&
              fold_inst(m, t_list_i4_arr) == ir::Fact{ir::FactKind::I32, 0u} &&
              fold_inst(m, t_list_open) == ir::Fact{ir::FactKind::I32, 1u} &&
              fold_inst(m, t_list_i4) == ir::Fact{ir::FactKind::I32, 1u},
              "IsGenericType fold mismatch");
    }
    for (const auto m : {m_rt_is_gtd, m_type_is_gtd}) {
        check(fold_inst(m, t_obj) == ir::Fact{ir::FactKind::I32, 0u} &&
              fold_inst(m, t_list_i4) == ir::Fact{ir::FactKind::I32, 0u} &&
              fold_inst(m, t_list_open) == ir::Fact{ir::FactKind::I32, 1u},
              "IsGenericTypeDefinition fold mismatch");
    }
    for (const auto m : {m_rt_is_fn, m_type_is_fn}) {
        check(fold_inst(m, t_obj) == ir::Fact{ir::FactKind::I32, 0u} &&
              fold_inst(m, t_list_i4) == ir::Fact{ir::FactKind::I32, 0u} &&
              fold_inst(m, t_fnptr) == ir::Fact{ir::FactKind::I32, 1u} &&
              fold_inst(m, t_fnptr_arr) == ir::Fact{ir::FactKind::I32, 0u},
              "IsFunctionPointer fold mismatch");
    }
    check(fold_static(m_is_rt_compat, t_obj) == ir::Fact{ir::FactKind::I32, 1u} &&
          fold_static(m_is_rt_compat, t_list_open) == ir::Fact{ir::FactKind::I32, 1u} &&
          fold_static(m_is_rt_compat, t_list_i4) == ir::Fact{ir::FactKind::I32, 1u} &&
          fold_static(m_is_rt_compat, t_list_i4_arr) == ir::Fact{ir::FactKind::I32, 1u} &&
          fold_static(m_is_rt_compat, t_fnptr) == ir::Fact{ir::FactKind::I32, 0u} &&
          fold_static(m_is_rt_compat, t_fnptr_arr) == ir::Fact{ir::FactKind::I32, 0u},
          "IsFullNameRoundtripCompatible fold mismatch");

    // SR/ResourceManager boundary remains untouched (zero 0x0600058a authorization)
    check(classify_service(table.scope(), {core_img_idx, 0x0600058au}) == Service::Managed,
          "SR/ResourceManager boundary unexpectedly relaxed");
}

void test_comparer_object_fallback(types::InstantiationTable& table,
                                   const FixtureImage& fx,
                                   Index core_img_idx,
                                   Index user_img_idx) {
    using ir::Fact;
    using ir::FactKind;
    const auto anchor = table.entry({user_img_idx, fx.m_anchor});
    const auto helpers = table.bind_type_in(
        table.module_type(core_img_idx),
        table.scope().find_type(core_img_idx, "System.Collections.Generic", "ComparerHelpers").token);
    const auto create_cmp = table.declared_method(helpers, 0x0600a2bcu);
    const auto create_eq = table.declared_method(helpers, 0x0600a2bdu);
    const auto rth = table.core_type("RuntimeTypeHandle");
    const auto create_inst = table.declared_method(rth, 0x06000712u);

    const auto t_obj = table.primitive(0x1c);
    const auto t_i32 = table.primitive(0x08);
    const auto t_str = table.primitive(0x0e);
    const auto t_exc = table.core_type("Exception");
    const auto t_global = table.bind_type_token(anchor, fx.td_global_top);
    const auto t_plain = table.bind_type_token(anchor, fx.td_plain);
    const auto t_plain_struct = table.bind_type_token(anchor, fx.td_plain_struct);
    const auto t_user_enum = table.bind_type_token(anchor, fx.td_user_enum);
    const auto t_type_code = table.bind_type_token(anchor, fx.tr_type_code);
    const auto t_nullable_i4 = table.bind_type_token(anchor, fx.ts_nullable_i4);
    const auto t_list_i4 = table.bind_type_token(anchor, fx.ts_list_i4);
    const auto t_span_i4 = table.bind_type_token(anchor, fx.ts_span_i4);
    const auto t_ro_span_char = table.bind_type_token(anchor, fx.ts_ro_span_char);
    const auto t_open_list = table.bind_type_token(anchor, fx.tr_list);
    const auto t_open_nullable = table.bind_type_token(anchor, fx.tr_nullable);
    const auto t_open_icomp = table.bind_type_token(anchor, fx.tr_icomparable);
    const auto t_open_ieq = table.bind_type_token(anchor, fx.tr_iequatable);
    const auto t_i4_arr = table.bind_type_token(anchor, fx.ts_i4_arr);
    const auto t_i4_ptr = table.bind_type_token(anchor, fx.ts_i4_ptr);
    const auto t_i4_byref = table.byref(t_i32);

    // Positive controls: Comparer<object>.Default & EqualityComparer<object>.Default
    // plus non-IComparable / non-IEquatable reference & value types fold to ObjectComparer<T> /
    // ObjectEqualityComparer<T>.
    for (const auto arg : {t_obj, t_exc, t_global, t_plain, t_plain_struct}) {
        const auto cmp = prove_factory(table, create_cmp, {Fact{FactKind::Type, arg}});
        check(cmp.caller == create_cmp && !cmp.reverse && !cmp.sort_helper &&
              cmp.targets.size() == 1 && cmp.targets[0].argument == arg,
              "CreateDefaultComparer fallback proof shape mismatch");
        const auto ctor = cmp.targets[0].constructor;
        check(ctor != 0 && !cmp.is_primary_constructor(table, ctor) &&
              cmp.is_fallback_constructor(table, ctor) &&
              table.method(ctor).definition == types::Definition{core_img_idx, 0x0600a310u} &&
              !cmp.site_matches_constructor(table, 0x3au, ctor) &&
              cmp.site_matches_constructor(table, 0xbau, ctor) &&
              cmp.fallback_site(0xbau) && !cmp.fallback_site(0x3au) && !cmp.fallback_site(0xd2u),
              "ObjectComparer<T> constructor / site classification mismatch");
        check(cmp.expected_prototype(table, 0xbau) == table.bind_type_token(create_cmp, 0x1b00089bu) &&
              cmp.expected_prototype(table, 0x3au) == cmp.prototype,
              "ObjectComparer<T> expected prototype mismatch");
        check(cmp.service(table, create_inst, ir::ManagedOp::Call, 0xbau) == Service::ActivateGeneric &&
              cmp.service(table, create_inst, ir::ManagedOp::Call, 0x3au) == Service::ActivateGeneric &&
              cmp.service(table, create_inst, ir::ManagedOp::Call, 0xd2u) == Service::Managed &&
              cmp.service(table, create_inst, ir::ManagedOp::CallVirt, 0xbau) == Service::Managed,
              "CreateDefaultComparer fallback service scoping mismatch");

        const auto eq = prove_factory(table, create_eq, {Fact{FactKind::Type, arg}});
        check(eq.caller == create_eq && eq.reverse && !eq.sort_helper &&
              eq.targets.size() == 1 && eq.targets[0].argument == arg,
              "CreateDefaultEqualityComparer fallback proof shape mismatch");
        const auto eq_ctor = eq.targets[0].constructor;
        check(eq_ctor != 0 && !eq.is_primary_constructor(table, eq_ctor) &&
              eq.is_fallback_constructor(table, eq_ctor) &&
              table.method(eq_ctor).definition == types::Definition{core_img_idx, 0x0600a2e1u} &&
              !eq.site_matches_constructor(table, 0x52u, eq_ctor) &&
              eq.site_matches_constructor(table, 0xd2u, eq_ctor) &&
              eq.fallback_site(0xd2u) && !eq.fallback_site(0x52u) && !eq.fallback_site(0xbau),
              "ObjectEqualityComparer<T> constructor / site classification mismatch");
        check(eq.expected_prototype(table, 0xd2u) == table.bind_type_token(create_eq, 0x1b00089du) &&
              eq.expected_prototype(table, 0x52u) == eq.prototype,
              "ObjectEqualityComparer<T> expected prototype mismatch");
        check(eq.service(table, create_inst, ir::ManagedOp::Call, 0xd2u) == Service::ActivateGeneric &&
              eq.service(table, create_inst, ir::ManagedOp::Call, 0x52u) == Service::ActivateGeneric &&
              eq.service(table, create_inst, ir::ManagedOp::Call, 0xbau) == Service::Managed &&
              eq.service(table, create_inst, ir::ManagedOp::CallVirt, 0xd2u) == Service::Managed,
              "CreateDefaultEqualityComparer fallback service scoping mismatch");
    }

    // Existing primary paths stay untouched
    {
        const auto cmp_int = prove_factory(table, create_cmp, {Fact{FactKind::Type, t_i32}});
        check(cmp_int.targets.size() == 1 &&
              cmp_int.is_primary_constructor(table, cmp_int.targets[0].constructor) &&
              !cmp_int.is_fallback_constructor(table, cmp_int.targets[0].constructor) &&
              cmp_int.site_matches_constructor(table, 0x3au, cmp_int.targets[0].constructor) &&
              !cmp_int.site_matches_constructor(table, 0xbau, cmp_int.targets[0].constructor),
              "GenericComparer<int> primary path regressed");

        const auto eq_int = prove_factory(table, create_eq, {Fact{FactKind::Type, t_i32}});
        check(eq_int.targets.size() == 1 &&
              eq_int.is_primary_constructor(table, eq_int.targets[0].constructor) &&
              !eq_int.is_fallback_constructor(table, eq_int.targets[0].constructor) &&
              eq_int.site_matches_constructor(table, 0x52u, eq_int.targets[0].constructor) &&
              !eq_int.site_matches_constructor(table, 0xd2u, eq_int.targets[0].constructor),
              "GenericEqualityComparer<int> primary path regressed");

        const auto eq_str = prove_factory(table, create_eq, {Fact{FactKind::Type, t_str}});
        check(eq_str.targets.empty() && eq_str.reverse, "StringEqualityComparer fast path regressed");
    }

    // Negative controls: Nullable<T>, generic types, enums, byref-likes, open defs,
    // arrays/pointers/byrefs, void/typedref, invalid fact shapes MUST reject.
    for (const auto bad : {t_nullable_i4, t_list_i4, t_user_enum, t_type_code,
                           t_span_i4, t_ro_span_char, t_open_list, t_open_nullable,
                           t_open_icomp, t_open_ieq, t_i4_arr, t_i4_ptr, t_i4_byref,
                           table.primitive(0x01), table.primitive(0x16)}) {
        rejects([&] { (void)prove_factory(table, create_cmp, {Fact{FactKind::Type, bad}}); },
                "bad arg accepted by CreateDefaultComparer");
        rejects([&] { (void)prove_factory(table, create_eq, {Fact{FactKind::Type, bad}}); },
                "bad arg accepted by CreateDefaultEqualityComparer");
    }
    rejects([&] { (void)prove_factory(table, create_cmp, {}); }, "empty facts accepted");
    rejects([&] { (void)prove_factory(table, create_eq, {Fact{FactKind::NonNull}}); },
            "NonNull fact accepted");
    rejects([&] { (void)prove_factory(table, create_cmp, {Fact{FactKind::Type, 0}}); },
            "zero TypeId fact accepted");
}

void test_tamper_controls(types::InstantiationTable& table,
                          const FixtureImage& fx,
                          Index core_img_idx,
                          Index user_img_idx) {
    const auto anchor = table.entry({user_img_idx, fx.m_anchor});
    const auto cache_id = bcl::CoreBootstrap::runtime_type_cache_identity(table);
    const auto rt_cache = cache_id.cache;
    const auto rth = table.core_type("RuntimeTypeHandle");
    (void)core_img_idx;
    const auto m_get_fn = table.declared_method(rt_cache, 0x06000906u);
    const auto m_get_ns = table.declared_method(rt_cache, 0x06000909u);
    const auto m_construct = table.declared_method(rth, 0x06000749u);
    const auto t_i4_arr = table.bind_type_token(anchor, fx.ts_i4_arr);
    const auto t_type = table.core_type("Type");
    const auto t_bool = table.primitive(0x02);
    const auto t_i32 = table.primitive(0x08);

    const auto find_method = [](prepare::CallPlan& plan, types::MethodId id) -> prepare::PlannedMethod& {
        for (auto& m : plan.methods) {
            if (m.id == id) return m;
        }
        throw std::runtime_error("planned method not found");
    };
    const auto find_site = [](ir::CheckedMethod& body, Index il,
                              std::optional<ir::ManagedOp> op = std::nullopt) -> Index {
        for (Index i = 0; i < static_cast<Index>(body.sites.size()); ++i) {
            if (body.sites[i].il_offset == il && (!op || body.sites[i].op == *op)) {
                return i;
            }
        }
        throw std::runtime_error("expected site not found");
    };
    const auto find_ins = [](ir::CheckedMethod& body, Index il) -> Index {
        for (Index i = 0; i < static_cast<Index>(body.instructions.size()); ++i) {
            if (body.instructions[i].il_offset == il) {
                return i;
            }
        }
        throw std::runtime_error("expected instruction not found");
    };

    const auto compile_check = [](const prepare::CallPlan& plan) {
        vm::StaticState statics;
        (void)runtime::compile_calls(plan, statics);
    };

    // 1. Clean end-to-end host-entry plans pulling GetNamespace (0x06000909),
    // GetFullName (0x06000906), and ConstructName (0x06000749) must pass
    // validate_type_consumers, valid_runtime_type_site on every service site,
    // and runtime::compile_calls.
    const auto ns_entry = table.entry({user_img_idx, fx.m_get_ns_entry});
    const auto fn_entry = table.entry({user_img_idx, fx.m_get_fn_entry});
    const auto clean_ns = prepare::plan_managed(table, ns_entry);
    const auto clean_fn = prepare::plan_managed(table, fn_entry);
    const auto& clean_cn = clean_fn;
    {
        auto p_ns = clean_ns;
        const auto& entry_ns = find_method(p_ns, m_get_ns);
        prepare::validate_type_consumers(p_ns, entry_ns);
        for (const auto& s : entry_ns.checked.sites) {
            if (s.binding.service) {
                check(prepare::valid_runtime_type_site(table, m_get_ns, s),
                      "clean GetNamespace service site rejected");
            }
        }
        compile_check(p_ns);

        auto p_fn = clean_fn;
        const auto& entry_fn = find_method(p_fn, m_get_fn);
        prepare::validate_type_consumers(p_fn, entry_fn);
        for (const auto& s : entry_fn.checked.sites) {
            if (s.binding.service) {
                check(prepare::valid_runtime_type_site(table, m_get_fn, s),
                      "clean GetFullName service site rejected");
            }
        }
        const auto& entry_cn = find_method(p_fn, m_construct);
        prepare::validate_type_consumers(p_fn, entry_cn);
        for (const auto& s : entry_cn.checked.sites) {
            if (s.binding.service) {
                check(prepare::valid_runtime_type_site(table, m_construct, s),
                      "clean ConstructName service site rejected");
            }
        }
        compile_check(p_fn);
    }

    // 2. Audit #871 Repro 1A: forging RuntimeTypeRootView (0x06000909 IL_000e)
    // result & binding.value to System.Int32[] must be rejected everywhere.
    {
        auto tampered = clean_ns;
        auto& entry = find_method(tampered, m_get_ns);
        auto& site = entry.checked.sites[find_site(entry.checked, 0x0eu, ir::ManagedOp::Call)];
        site.result = {ir::Kind::Ref, t_i4_arr};
        site.binding.value = {ir::Kind::Ref, t_i4_arr};
        check(!prepare::valid_runtime_type_site(table, m_get_ns, site),
              "1A: forged RuntimeTypeRootView result accepted by valid_runtime_type_site");
        rejects([&] { prepare::validate_type_consumers(tampered, entry); },
                "1A: forged RuntimeTypeRootView result accepted by validate_type_consumers");
        rejects([&] { compile_check(tampered); },
                "1A: forged RuntimeTypeRootView result accepted by compile_calls");
    }

    // 3. Audit #871 Repro 1B: rewriting non-service Address at 0x06000909 IL_004f
    // from local 3 (slot 4, String) to local 0 (slot 1, Type), and IL_0041 from
    // local 2 (slot 3, RuntimeType) to local 0 (slot 1, Type).
    {
        auto tampered = clean_ns;
        auto& entry = find_method(tampered, m_get_ns);
        const Index s_idx = find_site(entry.checked, 0x4fu, ir::ManagedOp::Address);
        const Index i_idx = find_ins(entry.checked, 0x4fu);
        check(entry.checked.sites[s_idx].source == 4u && entry.checked.instructions[i_idx].x == 4u,
              "unexpected IL_004f Address source slot");
        entry.checked.sites[s_idx].source = 1u;
        entry.checked.instructions[i_idx].x = 1u;
        rejects([&] { prepare::validate_type_consumers(tampered, entry); },
                "1B: tampered IL_004f Address slot accepted by validate_type_consumers");
        rejects([&] { compile_check(tampered); },
                "1B: tampered IL_004f Address slot accepted by compile_calls");
    }
    {
        auto tampered = clean_ns;
        auto& entry = find_method(tampered, m_get_ns);
        const Index s_idx = find_site(entry.checked, 0x41u, ir::ManagedOp::Address);
        const Index i_idx = find_ins(entry.checked, 0x41u);
        check(entry.checked.sites[s_idx].source == 3u && entry.checked.instructions[i_idx].x == 3u,
              "unexpected IL_0041 Address source slot");
        entry.checked.sites[s_idx].source = 1u;
        entry.checked.instructions[i_idx].x = 1u;
        rejects([&] { prepare::validate_type_consumers(tampered, entry); },
                "1B: tampered IL_0041 Address slot accepted by validate_type_consumers");
        rejects([&] { compile_check(tampered); },
                "1B: tampered IL_0041 Address slot accepted by compile_calls");
    }

    // 4. Audit #871 Repro 1C: duplicating RuntimeTypeNamespace (0x06000909 IL_0049)
    // must be rejected (no idempotent bitmask).
    {
        auto tampered = clean_ns;
        auto& entry = find_method(tampered, m_get_ns);
        const Index dup_idx = find_site(entry.checked, 0x49u, ir::ManagedOp::Call);
        entry.checked.sites.push_back(entry.checked.sites[dup_idx]);
        rejects([&] { prepare::validate_type_consumers(tampered, entry); },
                "1C: duplicate IL_0049 site accepted by validate_type_consumers");
        rejects([&] { compile_check(tampered); },
                "1C: duplicate IL_0049 site accepted by compile_calls");
    }

    // 5. Audit #871 Repro 4A: stripping slot 0 (this) from site.roots at
    // 0x06000906 IL_0010 (RuntimeTypeFullNameRoundtripCompatible).
    {
        auto tampered = clean_fn;
        auto& entry = find_method(tampered, m_get_fn);
        auto& site = entry.checked.sites[find_site(entry.checked, 0x10u, ir::ManagedOp::Call)];
        check(!site.roots.empty() && site.roots.front().slot == 0u,
              "expected slot 0 root at 0x06000906 IL_0010");
        site.roots.erase(site.roots.begin());
        check(!prepare::valid_runtime_type_site(table, m_get_fn, site),
              "4A: stripped slot 0 root accepted by valid_runtime_type_site");
        rejects([&] { prepare::validate_type_consumers(tampered, entry); },
                "4A: stripped slot 0 root accepted by validate_type_consumers");
        rejects([&] { compile_check(tampered); },
                "4A: stripped slot 0 root accepted by compile_calls");
    }

    // 6. Additional pinned-signature, root-set, slot, and non-service controls on
    // 0x06000906, 0x06000909, and 0x06000749.
    {
        // Forged parameter type on 0x06000909 IL_0049 (RuntimeTypeNamespace: i32 -> bool)
        auto tampered = clean_ns;
        auto& entry = find_method(tampered, m_get_ns);
        auto& site = entry.checked.sites[find_site(entry.checked, 0x49u, ir::ManagedOp::Call)];
        site.binding.parameters[1] = {ir::Kind::I32, t_bool};
        check(!prepare::valid_runtime_type_site(table, m_get_ns, site),
              "forged RuntimeTypeNamespace parameter type accepted by valid_runtime_type_site");
        rejects([&] { prepare::validate_type_consumers(tampered, entry); },
                "forged RuntimeTypeNamespace parameter type accepted by validate_type_consumers");
    }
    {
        // Forged parameter type on 0x06000909 IL_000e (RuntimeTypeRootView: Type -> int[])
        auto tampered = clean_ns;
        auto& entry = find_method(tampered, m_get_ns);
        auto& site = entry.checked.sites[find_site(entry.checked, 0x0eu, ir::ManagedOp::Call)];
        site.binding.parameters[0] = {ir::Kind::Ref, t_i4_arr};
        check(!prepare::valid_runtime_type_site(table, m_get_ns, site),
              "forged RuntimeTypeRootView parameter type accepted by valid_runtime_type_site");
    }
    {
        // Forged result type on 0x06000909 IL_0015 (IsFunctionPointer: bool -> int32)
        auto tampered = clean_ns;
        auto& entry = find_method(tampered, m_get_ns);
        auto& site = entry.checked.sites[find_site(entry.checked, 0x15u, ir::ManagedOp::Call)];
        site.result = {ir::Kind::I32, t_i32};
        site.binding.value = {ir::Kind::I32, t_i32};
        check(!prepare::valid_runtime_type_site(table, m_get_ns, site),
              "forged IsFunctionPointer result accepted by valid_runtime_type_site");
    }
    {
        // Stripped slot 0 root on 0x06000909 IL_0051 (RuntimeTypeNamespaceString)
        auto tampered = clean_ns;
        auto& entry = find_method(tampered, m_get_ns);
        auto& site = entry.checked.sites[find_site(entry.checked, 0x51u, ir::ManagedOp::Call)];
        site.roots.erase(site.roots.begin());
        check(!prepare::valid_runtime_type_site(table, m_get_ns, site),
              "stripped slot 0 root on IL_0051 accepted by valid_runtime_type_site");
        rejects([&] { prepare::validate_type_consumers(tampered, entry); },
                "stripped slot 0 root on IL_0051 accepted by validate_type_consumers");
    }
    {
        // Forged local slot root type in prefix at 0x06000909 IL_0051 (slot 1 Type -> int[])
        auto tampered = clean_ns;
        auto& entry = find_method(tampered, m_get_ns);
        auto& site = entry.checked.sites[find_site(entry.checked, 0x51u, ir::ManagedOp::Call)];
        site.roots[1].value = {ir::Kind::Ref, t_i4_arr};
        check(!prepare::valid_runtime_type_site(table, m_get_ns, site),
              "forged prefix root on IL_0051 accepted by valid_runtime_type_site");
    }
    {
        // Shifted slot (1 -> 2) on 0x06000906 IL_0010 even with matching root slot
        auto tampered = clean_fn;
        auto& entry = find_method(tampered, m_get_fn);
        auto& site = entry.checked.sites[find_site(entry.checked, 0x10u, ir::ManagedOp::Call)];
        site.source = 2u;
        site.destination = 2u;
        site.roots[1].slot = 2u;
        check(!prepare::valid_runtime_type_site(table, m_get_fn, site),
              "shifted slot on 0x06000906 IL_0010 accepted by valid_runtime_type_site");
        rejects([&] { prepare::validate_type_consumers(tampered, entry); },
                "shifted slot on 0x06000906 IL_0010 accepted by validate_type_consumers");
    }
    {
        // Forged non-service ConstI32 format flags (3 -> 1) at 0x06000906 IL_0020
        auto tampered = clean_fn;
        auto& entry = find_method(tampered, m_get_fn);
        const Index i_idx = find_ins(entry.checked, 0x20u);
        check(entry.checked.instructions[i_idx].op == ir::Op::ConstI32 &&
              entry.checked.instructions[i_idx].y == 3u,
              "unexpected ConstI32 at 0x06000906 IL_0020");
        entry.checked.instructions[i_idx].y = 1u;
        rejects([&] { prepare::validate_type_consumers(tampered, entry); },
                "tampered ConstI32 at 0x06000906 IL_0020 accepted by validate_type_consumers");
        rejects([&] { compile_check(tampered); },
                "tampered ConstI32 at 0x06000906 IL_0020 accepted by compile_calls");
    }
    {
        // Forged RuntimeTypeHandleChecked (0x06000749 IL_0003) root / offset tamper
        auto tampered = clean_cn;
        auto& entry = find_method(tampered, m_construct);
        auto& site = entry.checked.sites[find_site(entry.checked, 0x03u, ir::ManagedOp::Call)];
        site.roots.erase(site.roots.begin());
        check(!prepare::valid_runtime_type_site(table, m_construct, site),
              "stripped root on 0x06000749 IL_0003 accepted by valid_runtime_type_site");
        rejects([&] { prepare::validate_type_consumers(tampered, entry); },
                "stripped root on 0x06000749 IL_0003 accepted by validate_type_consumers");
        rejects([&] { compile_check(tampered); },
                "stripped root on 0x06000749 IL_0003 accepted by compile_calls");
    }
    (void)t_type;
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

        test_cache_identity_and_gc_caching(table, layouts, scope, core.image(), user);
        test_namespace_and_fullname(table, fx, 0u, 1u);
        test_matchers_and_folding(table, fx, 0u, 1u, core.image(), user);
        test_comparer_object_fallback(table, fx, 0u, 1u);
        test_tamper_controls(table, fx, 0u, 1u);

        std::puts("RuntimeType Namespace/FullName & ComparerHelpers Object fallback OK");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "unexpected failure %d %s token %08x offset %08x\n",
                     static_cast<int>(failure.code), failure.reason, failure.token, failure.file_offset);
    } catch (const std::exception& ex) {
        std::fprintf(stderr, "%s\n", ex.what());
    }
    return 1;
}
