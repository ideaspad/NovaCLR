#include <novaclr/api.h>

#include "bcl/net10/lifetime_services.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "metadata/cli_image.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "runtime/cooperative_driver.h"
#include "types/assignability.h"
#include "types/layout_table.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <cstdio>
#include <cstdint>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace novaclr;
using namespace novaclr::bcl::net10;
using loader::FrameworkInput;
using loader::FrameworkRole;
using metadata::CliImage;
using prepare::LifetimePlanOptions;
using types::BindingScope;
using types::InstantiationTable;
using types::LayoutTable;
using U8 = std::uint8_t;
using U16 = std::uint16_t;
using U32 = std::uint32_t;
using U64 = std::uint64_t;

void check(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

template<class Action>
void reject_zero_steps(Error expected, Action&& action, const char* context) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == expected && failure.steps == 0) {
            return;
        }
        std::fprintf(stderr, "Unexpected failure in %s: code=%u steps=%llu reason=%s tok=0x%08x il=0x%08x\n",
                     context, static_cast<unsigned>(failure.code),
                     static_cast<unsigned long long>(failure.steps),
                     failure.reason, failure.token, failure.il_offset);
        throw;
    }
    throw std::runtime_error(std::string("Expected rejection did not occur: ") + context);
}

template<class Action>
void reject_code(Error expected, Action&& action, const char* context) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == expected) {
            return;
        }
        std::fprintf(stderr, "Unexpected error in %s: code=%u reason=%s tok=0x%08x il=0x%08x\n",
                     context, static_cast<unsigned>(failure.code),
                     failure.reason, failure.token, failure.il_offset);
        throw;
    }
    throw std::runtime_error(std::string("Expected failure did not occur: ") + context);
}

std::vector<U8> read_file(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    const auto size = input.tellg();
    check(size > 0 && size <= UINT32_MAX, "Invalid input file size");
    std::vector<U8> data(static_cast<std::size_t>(size));
    input.seekg(0);
    input.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(size));
    check(input.good(), "Incomplete file read");
    return data;
}

Bytes view(const std::vector<U8>& data) {
    return {data.data(), static_cast<U32>(data.size())};
}

NCR_Bytes ncr_text(std::string_view s) {
    return {reinterpret_cast<const U8*>(s.data()), static_cast<U32>(s.size())};
}

NCR_Bytes ncr_bytes(const std::vector<U8>& data) {
    return {data.data(), static_cast<U32>(data.size())};
}

// ---------------------------------------------------------------------------
// Minimal self-contained ECMA-335 PE32+ builder referencing authenticated
// .NET 10.0.14 System.Private.CoreLib so standalone CTest exercises real
// CoreLib WeakGCHandle<T>, GCHandle<T>, WeakReference, WeakReference<T>,
// DependentHandle, ConditionalWeakTable<TKey, TValue>, GC finalization,
// throwing constructors, and MemberwiseClone without requiring csc.dll.
// ---------------------------------------------------------------------------
void put_u16(std::vector<U8>& out, U16 v) {
    out.push_back(static_cast<U8>(v & 0xffu));
    out.push_back(static_cast<U8>((v >> 8) & 0xffu));
}

void put_u32(std::vector<U8>& out, U32 v) {
    for (U32 i = 0; i < 4; ++i) out.push_back(static_cast<U8>((v >> (8 * i)) & 0xffu));
}

void put_u64(std::vector<U8>& out, U64 v) {
    for (U32 i = 0; i < 8; ++i) out.push_back(static_cast<U8>((v >> (8 * i)) & 0xffu));
}

void put_compressed(std::vector<U8>& out, U32 v) {
    if (v < 0x80u) {
        out.push_back(static_cast<U8>(v));
    } else if (v < 0x4000u) {
        out.push_back(static_cast<U8>(0x80u | (v >> 8)));
        out.push_back(static_cast<U8>(v & 0xffu));
    } else {
        out.push_back(static_cast<U8>(0xc0u | (v >> 24)));
        out.push_back(static_cast<U8>((v >> 16) & 0xffu));
        out.push_back(static_cast<U8>((v >> 8) & 0xffu));
        out.push_back(static_cast<U8>(v & 0xffu));
    }
}

U32 tdor_typedef(U32 tok) { return ((tok & 0x00ffffffu) << 2) | 0u; }
U32 tdor_typeref(U32 tok) { return ((tok & 0x00ffffffu) << 2) | 1u; }
U16 mrp_typeref(U32 tok) { return static_cast<U16>(((tok & 0x00ffffffu) << 3) | 1u); }
U16 mrp_typespec(U32 tok) { return static_cast<U16>(((tok & 0x00ffffffu) << 3) | 4u); }

struct Il {
    std::vector<U8> b;
    void op(U8 code) { b.push_back(code); }
    void op2(U8 p, U8 code) { b.push_back(p); b.push_back(code); }
    void tok(U8 code, U32 token) { op(code); put_u32(b, token); }
    void u8(U8 code, U8 v) { op(code); b.push_back(v); }
    void i32(U32 v) {
        if (v <= 8u) {
            op(static_cast<U8>(0x16u + v));
        } else if (v == 0xffffffffu) {
            op(0x15u);
        } else if (static_cast<std::int32_t>(v) >= -128 && static_cast<std::int32_t>(v) <= 127) {
            op(0x1fu);
            b.push_back(static_cast<U8>(v));
        } else {
            op(0x20u);
            put_u32(b, v);
        }
    }
    U32 br_s(U8 code) {
        op(code);
        const auto pos = static_cast<U32>(b.size());
        b.push_back(0);
        return pos;
    }
    void patch_s(U32 pos) {
        const std::int32_t diff = static_cast<std::int32_t>(b.size()) - static_cast<std::int32_t>(pos + 1);
        check(diff >= -128 && diff <= 127, "short branch overflow");
        b[pos] = static_cast<U8>(static_cast<std::int8_t>(diff));
    }
    void br_back_s(U8 code, U32 target) {
        op(code);
        const std::int32_t diff = static_cast<std::int32_t>(target) - static_cast<std::int32_t>(b.size() + 1);
        check(diff >= -128 && diff <= 127, "short back-branch overflow");
        b.push_back(static_cast<U8>(static_cast<std::int8_t>(diff)));
    }
    U32 here() const { return static_cast<U32>(b.size()); }
    void ldarg0() { op(0x02); }
    void ldarg1() { op(0x03); }
    void ldarg2() { op(0x04); }
    void ldloc(U8 i) { if (i < 4) op(static_cast<U8>(0x06 + i)); else u8(0x11, i); }
    void stloc(U8 i) { if (i < 4) op(static_cast<U8>(0x0a + i)); else u8(0x13, i); }
    void ldloca(U8 i) { u8(0x12, i); }
    void ldnull() { op(0x14); }
    void dup() { op(0x25); }
    void pop() { op(0x26); }
    void ret() { op(0x2a); }
    void add() { op(0x58); }
    void mul() { op(0x5a); }
    void bit_or() { op(0x60); }
    void ceq() { op2(0xfe, 0x01); }
    void call(U32 t) { tok(0x28, t); }
    void callvirt(U32 t) { tok(0x6f, t); }
    void newobj(U32 t) { tok(0x73, t); }
    void castclass(U32 t) { tok(0x74, t); }
    void throw_op() { op(0x7a); }
    void ldfld(U32 t) { tok(0x7b, t); }
    void stfld(U32 t) { tok(0x7d, t); }
    void ldsfld(U32 t) { tok(0x7e, t); }
    void ldsflda(U32 t) { tok(0x7f, t); }
    void stsfld(U32 t) { tok(0x80, t); }
    void newarr(U32 t) { tok(0x8d, t); }
    void ldelem_ref() { op(0x9a); }
    void stelem_ref() { op(0xa2); }
};

struct EhClause {
    U32 flags = 0;
    U32 try_off = 0;
    U32 try_len = 0;
    U32 handler_off = 0;
    U32 handler_len = 0;
    U32 class_tok = 0;
};

struct SyntheticPe {
    std::vector<U8> strings{0};
    std::vector<U8> blobs{0};
    std::vector<U8> code;

    struct TypeRefRow { U16 scope, name, ns; };
    struct TypeDefRow { U32 flags; U16 name, ns, extends, fl, ml; };
    struct FieldRow { U16 flags, name, sig; };
    struct MethodRow { U32 rva; U16 impl, flags, name, sig, param; };
    struct MemberRefRow { U16 parent, name, sig; };
    struct StandAloneSigRow { U16 sig; };
    struct TypeSpecRow { U16 sig; };

    std::vector<TypeRefRow> type_refs;
    std::vector<TypeDefRow> type_defs;
    std::vector<FieldRow> fields;
    std::vector<MethodRow> methods;
    std::vector<MemberRefRow> member_refs;
    std::vector<StandAloneSigRow> stand_alone_sigs;
    std::vector<TypeSpecRow> type_specs;

    static constexpr U32 kTextRva = 0x2000u;
    static constexpr U32 kCodeBaseOff = 0x80u;

    U16 str(std::string_view s) {
        if (s.empty()) return 0;
        const auto pos = static_cast<U16>(strings.size());
        strings.insert(strings.end(), s.begin(), s.end());
        strings.push_back(0);
        return pos;
    }

    U16 blob(const std::vector<U8>& data) {
        const auto pos = static_cast<U16>(blobs.size());
        put_compressed(blobs, static_cast<U32>(data.size()));
        blobs.insert(blobs.end(), data.begin(), data.end());
        return pos;
    }

    U32 add_typeref(std::string_view ns, std::string_view name) {
        type_refs.push_back({6u, str(name), str(ns)});
        return 0x01000000u | static_cast<U32>(type_refs.size());
    }

    U32 add_typespec(const std::vector<U8>& sig) {
        type_specs.push_back({blob(sig)});
        return 0x1b000000u | static_cast<U32>(type_specs.size());
    }

    U32 add_memberref(U32 parent_tok, std::string_view name, const std::vector<U8>& sig) {
        const U16 coded = (parent_tok >> 24) == 0x1bu ? mrp_typespec(parent_tok) : mrp_typeref(parent_tok);
        member_refs.push_back({coded, str(name), blob(sig)});
        return 0x0a000000u | static_cast<U32>(member_refs.size());
    }

    U32 add_locals(const std::vector<U8>& sig) {
        stand_alone_sigs.push_back({blob(sig)});
        return 0x11000000u | static_cast<U32>(stand_alone_sigs.size());
    }

    U32 begin_type(U32 flags, std::string_view ns, std::string_view name, U16 extends_tdor) {
        type_defs.push_back({flags, str(name), str(ns), extends_tdor,
                             static_cast<U16>(fields.size() + 1),
                             static_cast<U16>(methods.size() + 1)});
        return 0x02000000u | static_cast<U32>(type_defs.size());
    }

    U32 add_field(U16 flags, std::string_view name, const std::vector<U8>& sig) {
        fields.push_back({flags, str(name), blob(sig)});
        return 0x04000000u | static_cast<U32>(fields.size());
    }

    U32 emit_body(const Il& il, U32 locals_tok = 0, U16 maxstack = 8, const std::vector<EhClause>& eh = {}) {
        while (code.size() % 4u != 0u) code.push_back(0);
        const U32 rva = kTextRva + kCodeBaseOff + static_cast<U32>(code.size());
        if (locals_tok == 0 && eh.empty() && il.b.size() < 64u && maxstack <= 8u) {
            code.push_back(static_cast<U8>((il.b.size() << 2) | 2u));
            code.insert(code.end(), il.b.begin(), il.b.end());
        } else {
            U16 flags = 0x3003u;
            if (locals_tok != 0) flags |= 0x0010u;
            if (!eh.empty()) flags |= 0x0008u;
            put_u16(code, flags);
            put_u16(code, maxstack);
            put_u32(code, static_cast<U32>(il.b.size()));
            put_u32(code, locals_tok);
            code.insert(code.end(), il.b.begin(), il.b.end());
            if (!eh.empty()) {
                while (code.size() % 4u != 0u) code.push_back(0);
                code.push_back(0x01u);
                code.push_back(static_cast<U8>(4u + 12u * eh.size()));
                code.push_back(0);
                code.push_back(0);
                for (const auto& c : eh) {
                    put_u16(code, static_cast<U16>(c.flags));
                    put_u16(code, static_cast<U16>(c.try_off));
                    code.push_back(static_cast<U8>(c.try_len));
                    put_u16(code, static_cast<U16>(c.handler_off));
                    code.push_back(static_cast<U8>(c.handler_len));
                    put_u32(code, c.class_tok);
                }
            }
        }
        return rva;
    }

    U32 add_method(U16 flags, std::string_view name, const std::vector<U8>& sig) {
        methods.push_back({0, 0, flags, str(name), blob(sig), 1});
        return 0x06000000u | static_cast<U32>(methods.size());
    }

    void set_body(U32 method_tok, const Il& il, U32 locals_tok = 0, U16 maxstack = 8,
                  const std::vector<EhClause>& eh = {}) {
        const U32 row = (method_tok & 0x00ffffffu) - 1u;
        methods[row].rva = emit_body(il, locals_tok, maxstack, eh);
    }

    std::vector<U8> finalize() {
        const U16 s_mod = str("SynthLifetime.dll");
        const U16 s_asm = str("SynthLifetime");
        const U16 s_core = str("System.Private.CoreLib");
        const U16 b_pkt = blob({0x7c, 0xec, 0x85, 0xd7, 0xbe, 0xa7, 0x79, 0x8e});

        std::vector<U8> md;
        auto patch32 = [&](U32 pos, U32 v) {
            for (U32 i = 0; i < 4; ++i) md[pos + i] = static_cast<U8>((v >> (8 * i)) & 0xffu);
        };
        auto align4 = [&] { while (md.size() % 4u != 0u) md.push_back(0); };

        md.resize(28, 0);
        patch32(0, 0x424a5342u);
        md[4] = 1;
        md[6] = 1;
        patch32(12, 8);
        md[16] = 'v';
        md[17] = '4';
        md[18] = '.';
        md[19] = '0';
        md[26] = 5;

        auto add_hdr = [&](const char* name) {
            const auto pos = static_cast<U32>(md.size());
            md.resize(pos + 8, 0);
            while (*name) md.push_back(static_cast<U8>(*name++));
            md.push_back(0);
            align4();
            return pos;
        };
        const U32 h_til = add_hdr("#~");
        const U32 h_str = add_hdr("#Strings");
        const U32 h_blb = add_hdr("#Blob");
        const U32 h_gid = add_hdr("#GUID");
        const U32 h_us = add_hdr("#US");
        auto close = [&](U32 hdr, U32 start) {
            align4();
            patch32(hdr, start);
            patch32(hdr + 4, static_cast<U32>(md.size()) - start);
        };

        const U32 til_start = static_cast<U32>(md.size());
        put_u32(md, 0);
        put_u32(md, 0x01000002u);
        constexpr U64 valid = (U64{1} << 0) | (U64{1} << 1) | (U64{1} << 2) |
                              (U64{1} << 4) | (U64{1} << 6) | (U64{1} << 10) |
                              (U64{1} << 17) | (U64{1} << 27) | (U64{1} << 32) | (U64{1} << 35);
        put_u64(md, valid);
        put_u64(md, 0);
        put_u32(md, 1);
        put_u32(md, static_cast<U32>(type_refs.size()));
        put_u32(md, static_cast<U32>(type_defs.size()));
        put_u32(md, static_cast<U32>(fields.size()));
        put_u32(md, static_cast<U32>(methods.size()));
        put_u32(md, static_cast<U32>(member_refs.size()));
        put_u32(md, static_cast<U32>(stand_alone_sigs.size()));
        put_u32(md, static_cast<U32>(type_specs.size()));
        put_u32(md, 1);
        put_u32(md, 1);

        put_u16(md, 0); put_u16(md, s_mod); put_u16(md, 1); put_u16(md, 0); put_u16(md, 0);
        for (const auto& r : type_refs) { put_u16(md, r.scope); put_u16(md, r.name); put_u16(md, r.ns); }
        for (const auto& t : type_defs) {
            put_u32(md, t.flags); put_u16(md, t.name); put_u16(md, t.ns);
            put_u16(md, t.extends); put_u16(md, t.fl); put_u16(md, t.ml);
        }
        for (const auto& f : fields) { put_u16(md, f.flags); put_u16(md, f.name); put_u16(md, f.sig); }
        for (const auto& m : methods) {
            put_u32(md, m.rva); put_u16(md, m.impl); put_u16(md, m.flags);
            put_u16(md, m.name); put_u16(md, m.sig); put_u16(md, m.param);
        }
        for (const auto& m : member_refs) { put_u16(md, m.parent); put_u16(md, m.name); put_u16(md, m.sig); }
        for (const auto& s : stand_alone_sigs) { put_u16(md, s.sig); }
        for (const auto& s : type_specs) { put_u16(md, s.sig); }
        put_u32(md, 0x8004u);
        put_u16(md, 1); put_u16(md, 0); put_u16(md, 0); put_u16(md, 0);
        put_u32(md, 0); put_u16(md, 0); put_u16(md, s_asm); put_u16(md, 0);
        put_u16(md, 10); put_u16(md, 0); put_u16(md, 0); put_u16(md, 0);
        put_u32(md, 0); put_u16(md, b_pkt); put_u16(md, s_core); put_u16(md, 0); put_u16(md, 0);
        close(h_til, til_start);

        const U32 str_start = static_cast<U32>(md.size());
        md.insert(md.end(), strings.begin(), strings.end());
        close(h_str, str_start);

        const U32 blb_start = static_cast<U32>(md.size());
        md.insert(md.end(), blobs.begin(), blobs.end());
        close(h_blb, blb_start);

        const U32 gid_start = static_cast<U32>(md.size());
        for (U32 i = 0; i < 16; ++i) md.push_back(static_cast<U8>(0x70u + i));
        close(h_gid, gid_start);

        const U32 us_start = static_cast<U32>(md.size());
        md.push_back(0);
        close(h_us, us_start);

        while (code.size() % 16u != 0u) code.push_back(0);
        const U32 md_off = kCodeBaseOff + static_cast<U32>(code.size());
        const U32 md_rva = kTextRva + md_off;
        const U32 text_vsize = md_off + static_cast<U32>(md.size());
        const U32 text_raw = (text_vsize + 0x1ffu) & ~0x1ffu;
        const U32 image_size = kTextRva + ((text_vsize + 0x1fffu) & ~0x1fffu);

        std::vector<U8> pe(0x200u + text_raw, 0);
        auto w = [&](U32 off, U32 val, U32 width = 4) {
            for (U32 i = 0; i < width; ++i) pe[off + i] = static_cast<U8>((val >> (8 * i)) & 0xffu);
        };
        w(0, 0x5a4du, 2);
        w(60, 0x80u, 4);
        w(0x80, 0x00004550u, 4);
        w(0x84, 0x014cu, 2);
        w(0x86, 1u, 2);
        w(0x94, 0xe0u, 2);
        w(0x96, 0x2022u, 2);
        w(0x98, 0x010bu, 2);
        w(0x9a, 0x30u, 1);
        w(0x9c, text_raw, 4);
        w(0xac, kTextRva, 4);
        w(0xb4, 0x10000000u, 4);
        w(0xb8, 0x2000u, 4);
        w(0xbc, 0x0200u, 4);
        w(0xc0, 4u, 2);
        w(0xc8, 4u, 2);
        w(0xd0, image_size, 4);
        w(0xd4, 0x200u, 4);
        w(0xdc, 3u, 2);
        w(0xde, 0x8540u, 2);
        w(0xe0, 0x100000u, 4);
        w(0xe4, 0x1000u, 4);
        w(0xe8, 0x100000u, 4);
        w(0xec, 0x1000u, 4);
        w(0xf4, 16u, 4);
        w(0x168, kTextRva, 4);
        w(0x16c, 0x48u, 4);
        std::memcpy(pe.data() + 0x178, ".text\0\0\0", 8);
        w(0x180, text_vsize, 4);
        w(0x184, kTextRva, 4);
        w(0x188, text_raw, 4);
        w(0x18c, 0x200u, 4);
        w(0x19c, 0x60000020u, 4);
        w(0x200, 0x48u, 4);
        w(0x204, 2u, 2);
        w(0x206, 5u, 2);
        w(0x208, md_rva, 4);
        w(0x20c, static_cast<U32>(md.size()), 4);
        w(0x210, 1u, 4);
        std::memcpy(pe.data() + 0x200u + kCodeBaseOff, code.data(), code.size());
        std::memcpy(pe.data() + 0x200u + md_off, md.data(), md.size());
        return pe;
    }
};

std::vector<U8> sig_class(U32 tdor) {
    std::vector<U8> s{0x12u};
    put_compressed(s, tdor);
    return s;
}

std::vector<U8> sig_val(U32 tdor) {
    std::vector<U8> s{0x11u};
    put_compressed(s, tdor);
    return s;
}

std::vector<U8> sig_gen(U8 kind, U32 open_tdor, const std::vector<std::vector<U8>>& args) {
    std::vector<U8> s{0x15u, kind};
    put_compressed(s, open_tdor);
    put_compressed(s, static_cast<U32>(args.size()));
    for (const auto& a : args) s.insert(s.end(), a.begin(), a.end());
    return s;
}

std::vector<U8> sig_field(const std::vector<U8>& type) {
    std::vector<U8> s{0x06u};
    s.insert(s.end(), type.begin(), type.end());
    return s;
}

std::vector<U8> sig_method(bool instance, const std::vector<U8>& ret,
                           const std::vector<std::vector<U8>>& params) {
    std::vector<U8> s{static_cast<U8>(instance ? 0x20u : 0x00u)};
    put_compressed(s, static_cast<U32>(params.size()));
    s.insert(s.end(), ret.begin(), ret.end());
    for (const auto& p : params) s.insert(s.end(), p.begin(), p.end());
    return s;
}

std::vector<U8> sig_locals(const std::vector<std::vector<U8>>& locals) {
    std::vector<U8> s{0x07u};
    put_compressed(s, static_cast<U32>(locals.size()));
    for (const auto& l : locals) s.insert(s.end(), l.begin(), l.end());
    return s;
}

std::vector<U8> build_synthetic_lifetime_pe() {
    SyntheticPe pe;

    const U32 tr_obj = pe.add_typeref("System", "Object");
    const U32 tr_exc = pe.add_typeref("System", "Exception");
    const U32 tr_gc = pe.add_typeref("System", "GC");
    const U32 tr_wr = pe.add_typeref("System", "WeakReference");
    const U32 tr_wrg = pe.add_typeref("System", "WeakReference`1");
    const U32 tr_dh = pe.add_typeref("System.Runtime", "DependentHandle");
    const U32 tr_wgh = pe.add_typeref("System.Runtime.InteropServices", "WeakGCHandle`1");
    const U32 tr_gch1 = pe.add_typeref("System.Runtime.InteropServices", "GCHandle`1");
    const U32 tr_gch = pe.add_typeref("System.Runtime.InteropServices", "GCHandle");
    const U32 tr_gcht = pe.add_typeref("System.Runtime.InteropServices", "GCHandleType");
    const U32 tr_cwt = pe.add_typeref("System.Runtime.CompilerServices", "ConditionalWeakTable`2");
    const U32 tr_vt2 = pe.add_typeref("System", "ValueTuple`2");

    const std::vector<U8> t_void{0x01};
    const std::vector<U8> t_bool{0x02};
    const std::vector<U8> t_i32{0x08};
    const std::vector<U8> t_nint{0x18};
    const std::vector<U8> t_obj{0x1c};
    const std::vector<U8> t_var0{0x13, 0x00};
    const std::vector<U8> t_var1{0x13, 0x01};
    const std::vector<U8> t_byref_var0{0x10, 0x13, 0x00};
    const std::vector<U8> t_byref_var1{0x10, 0x13, 0x01};
    const auto t_wr = sig_class(tdor_typeref(tr_wr));
    const auto t_dh = sig_val(tdor_typeref(tr_dh));
    const auto t_gch = sig_val(tdor_typeref(tr_gch));
    const auto t_gcht = sig_val(tdor_typeref(tr_gcht));
    const auto t_vt2_oo = sig_gen(0x11, tdor_typeref(tr_vt2), {t_obj, t_obj});

    constexpr U32 kPubSealed = 0x00100101u;
    constexpr U32 kPubStatic = 0x00100181u;
    constexpr U16 kFPub = 0x0006u;
    constexpr U16 kFStatic = 0x0016u;
    constexpr U16 kMCtor = 0x1886u;
    constexpr U16 kMFin = 0x00c4u;
    constexpr U16 kMInst = 0x0086u;
    constexpr U16 kMStatic = 0x0096u;
    const U16 ext_obj = static_cast<U16>(tdor_typeref(tr_obj));

    pe.begin_type(0, "", "<Module>", 0);

    const U32 td_key = pe.begin_type(kPubSealed, "Nova.SynthLifetime", "KeyNode", ext_obj);
    const U32 f_key_id = pe.add_field(kFPub, "Id", sig_field(t_i32));
    const U32 m_key_ctor = pe.add_method(kMCtor, ".ctor", sig_method(true, t_void, {t_i32}));

    const U32 td_val = pe.begin_type(kPubSealed, "Nova.SynthLifetime", "ValNode", ext_obj);
    const U32 f_val_tag = pe.add_field(kFPub, "Tag", sig_field(t_i32));
    const U32 f_val_back = pe.add_field(kFPub, "Back", sig_field(t_obj));
    const U32 m_val_ctor = pe.add_method(kMCtor, ".ctor", sig_method(true, t_void, {t_i32, t_obj}));

    const auto t_key = sig_class(tdor_typedef(td_key));
    const auto t_val = sig_class(tdor_typedef(td_val));

    const U32 td_res = pe.begin_type(kPubSealed, "Nova.SynthLifetime", "ResNode", ext_obj);
    const auto t_res = sig_class(tdor_typedef(td_res));
    const U32 f_res_cnt = pe.add_field(kFStatic, "FinCount", sig_field(t_i32));
    const U32 f_res_saved = pe.add_field(kFStatic, "Saved", sig_field(t_res));
    const U32 f_res_id = pe.add_field(kFPub, "Id", sig_field(t_i32));
    const U32 m_res_ctor = pe.add_method(kMCtor, ".ctor", sig_method(true, t_void, {t_i32}));
    const U32 m_res_fin = pe.add_method(kMFin, "Finalize", sig_method(true, t_void, {}));

    pe.begin_type(kPubSealed, "Nova.SynthLifetime", "ThrowNode", ext_obj);
    const U32 f_throw_cnt = pe.add_field(kFStatic, "FinCount", sig_field(t_i32));
    const U32 f_throw_tag_obs = pe.add_field(kFStatic, "SeenTag", sig_field(t_i32));
    const U32 f_throw_tag = pe.add_field(kFPub, "Tag", sig_field(t_i32));
    const U32 m_throw_ctor = pe.add_method(kMCtor, ".ctor", sig_method(true, t_void, {t_i32}));
    const U32 m_throw_fin = pe.add_method(kMFin, "Finalize", sig_method(true, t_void, {}));

    const U32 td_clone = pe.begin_type(kPubSealed, "Nova.SynthLifetime", "CloneNode", ext_obj);
    const auto t_clone = sig_class(tdor_typedef(td_clone));
    const U32 f_clone_orig = pe.add_field(kFStatic, "OrigCount", sig_field(t_i32));
    const U32 f_clone_copy = pe.add_field(kFStatic, "CloneCount", sig_field(t_i32));
    const U32 f_clone_role = pe.add_field(kFPub, "Role", sig_field(t_i32));
    const U32 m_clone_ctor = pe.add_method(kMCtor, ".ctor", sig_method(true, t_void, {t_i32}));
    const U32 m_clone_dup = pe.add_method(kMInst, "Duplicate", sig_method(true, t_clone, {t_i32}));
    const U32 m_clone_fin = pe.add_method(kMFin, "Finalize", sig_method(true, t_void, {}));

    const U32 td_count = pe.begin_type(kPubSealed, "Nova.SynthLifetime", "CountNode", ext_obj);
    const auto t_count = sig_class(tdor_typedef(td_count));
    const U32 f_count_calls = pe.add_field(kFStatic, "Calls", sig_field(t_i32));
    const U32 m_count_ctor = pe.add_method(kMCtor, ".ctor", sig_method(true, t_void, {}));
    const U32 m_count_fin = pe.add_method(kMFin, "Finalize", sig_method(true, t_void, {}));

    const auto t_wgh_res = sig_gen(0x11, tdor_typeref(tr_wgh), {t_res});
    const auto t_wgh_key = sig_gen(0x11, tdor_typeref(tr_wgh), {t_key});
    const auto t_wgh_val = sig_gen(0x11, tdor_typeref(tr_wgh), {t_val});
    const auto t_gch_key = sig_gen(0x11, tdor_typeref(tr_gch1), {t_key});
    const auto t_wrg_res = sig_gen(0x12, tdor_typeref(tr_wrg), {t_res});
    const auto t_cwt_kv = sig_gen(0x12, tdor_typeref(tr_cwt), {t_key, t_val});
    std::vector<U8> t_key_arr{0x1d};
    t_key_arr.insert(t_key_arr.end(), t_key.begin(), t_key.end());

    const U32 ts_wgh_res = pe.add_typespec(t_wgh_res);
    const U32 ts_wgh_key = pe.add_typespec(t_wgh_key);
    const U32 ts_wgh_val = pe.add_typespec(t_wgh_val);
    const U32 ts_gch_key = pe.add_typespec(t_gch_key);
    const U32 ts_wrg_res = pe.add_typespec(t_wrg_res);
    const U32 ts_cwt_kv = pe.add_typespec(t_cwt_kv);
    const U32 ts_vt2_oo = pe.add_typespec(t_vt2_oo);

    pe.begin_type(kPubStatic, "Nova.SynthLifetime", "Cases", ext_obj);
    const U32 f_wgh_s = pe.add_field(kFStatic, "s_wghS", sig_field(t_wgh_res));
    const U32 f_wgh_l = pe.add_field(kFStatic, "s_wghL", sig_field(t_wgh_res));
    const U32 f_gch = pe.add_field(kFStatic, "s_gch", sig_field(t_gch_key));
    const U32 f_obs_k = pe.add_field(kFStatic, "s_obsK", sig_field(t_wgh_key));
    const U32 f_obs_v = pe.add_field(kFStatic, "s_obsV", sig_field(t_wgh_val));
    const U32 f_wr_s = pe.add_field(kFStatic, "s_wrS", sig_field(t_wr));
    const U32 f_wr_l = pe.add_field(kFStatic, "s_wrL", sig_field(t_wr));
    const U32 f_wrg_s = pe.add_field(kFStatic, "s_wrgS", sig_field(t_wrg_res));
    const U32 f_wrg_l = pe.add_field(kFStatic, "s_wrgL", sig_field(t_wrg_res));
    const U32 f_dh_ab = pe.add_field(kFStatic, "s_dhAB", sig_field(t_dh));
    const U32 f_dh_bc = pe.add_field(kFStatic, "s_dhBC", sig_field(t_dh));
    const U32 f_root = pe.add_field(kFStatic, "s_root", sig_field(t_key));
    const U32 f_cwt = pe.add_field(kFStatic, "s_cwt", sig_field(t_cwt_kv));
    const U32 f_live_keys = pe.add_field(kFStatic, "s_liveKeys", sig_field(t_key_arr));

    const auto sig_v_v = sig_method(false, t_void, {});
    const auto sig_v_i = sig_method(false, t_void, {t_i32});
    const auto sig_i_v = sig_method(false, t_i32, {});
    const auto sig_i_i = sig_method(false, t_i32, {t_i32});

    const U32 m_full_collect = pe.add_method(kMStatic, "FullCollect", sig_v_v);
    const U32 m_make_wgh = pe.add_method(kMStatic, "MakeWgh", sig_v_i);
    const U32 m_check_wgh_p1 = pe.add_method(kMStatic, "CheckWghP1", sig_i_i);
    const U32 m_check_wgh_p2 = pe.add_method(kMStatic, "CheckWghP2", sig_i_v);
    const U32 m_make_strong = pe.add_method(kMStatic, "MakeStrong", sig_v_i);
    const U32 m_swap_strong = pe.add_method(kMStatic, "SwapStrong", sig_v_i);
    const U32 m_obs_k_alive = pe.add_method(kMStatic, "ObsKAlive", sig_i_v);
    const U32 m_obs_v_alive = pe.add_method(kMStatic, "ObsVAlive", sig_i_v);
    const U32 m_try_throw = pe.add_method(kMStatic, "TryThrowCtor", sig_i_i);
    const U32 m_make_sup_clone = pe.add_method(kMStatic, "MakeSuppressedClone", sig_v_v);
    const U32 m_make_rereg_clone = pe.add_method(kMStatic, "MakeReregClone", sig_v_v);
    const U32 m_make_wr = pe.add_method(kMStatic, "MakeWr", sig_v_i);
    const U32 m_check_wr_p1 = pe.add_method(kMStatic, "CheckWrP1", sig_i_v);
    const U32 m_check_wr_p2 = pe.add_method(kMStatic, "CheckWrP2", sig_i_v);
    const U32 m_make_wrg = pe.add_method(kMStatic, "MakeWrg", sig_v_i);
    const U32 m_check_wrg_p1 = pe.add_method(kMStatic, "CheckWrgP1", sig_i_i);
    const U32 m_check_wrg_p2 = pe.add_method(kMStatic, "CheckWrgP2", sig_i_v);
    const U32 m_make_dep = pe.add_method(kMStatic, "MakeDepChain", sig_v_i);
    const U32 m_check_dep_alive = pe.add_method(kMStatic, "CheckDepAlive", sig_i_i);
    const U32 m_check_dep_dead = pe.add_method(kMStatic, "CheckDepDead", sig_i_v);
    const U32 m_add_cwt_cycle = pe.add_method(kMStatic, "AddCwtCycle", sig_i_i);
    const U32 m_add_cwt_dead = pe.add_method(kMStatic, "AddCwtDead", sig_v_i);
    const U32 m_add_cwt_live = pe.add_method(kMStatic, "AddCwtLive", sig_v_i);
    const U32 m_count_cwt_live = pe.add_method(kMStatic, "CountCwtLive", sig_i_i);
    const U32 m_spawn_count = pe.add_method(kMStatic, "SpawnCountMode", sig_v_i);

    const U32 m_ordinary = pe.add_method(kMStatic, "OrdinaryControl", sig_i_i);
    const U32 m_wgh_test = pe.add_method(kMStatic, "WeakGCHandleShortAndLong", sig_i_i);
    const U32 m_strong_test = pe.add_method(kMStatic, "StrongGCHandleLifecycle", sig_i_i);
    const U32 m_throw_clone = pe.add_method(kMStatic, "ThrowCtorAndClone", sig_i_i);
    const U32 m_gc_direct = pe.add_method(kMStatic, "SuppressReRegisterWaitDirect", sig_i_i);
    const U32 m_wr_test = pe.add_method(kMStatic, "WeakReferenceShortAndLong", sig_i_i);
    const U32 m_wrg_test = pe.add_method(kMStatic, "WeakReferenceGenericShortAndLong", sig_i_i);
    const U32 m_dep_test = pe.add_method(kMStatic, "DependentHandleCycle", sig_i_i);
    const U32 m_cwt_test = pe.add_method(kMStatic, "CwtBasicCycleAndResize", sig_i_i);
    const U32 m_pinned_test = pe.add_method(kMStatic, "PinnedGCHandleDenied", sig_i_i);
    const U32 m_confuse_test = pe.add_method(kMStatic, "WeakHandleTypeConfusionDenied", sig_i_i);

    const U32 mr_obj_ctor = pe.add_memberref(tr_obj, ".ctor", sig_method(true, t_void, {}));
    const U32 mr_obj_fin = pe.add_memberref(tr_obj, "Finalize", sig_method(true, t_void, {}));
    const U32 mr_obj_clone = pe.add_memberref(tr_obj, "MemberwiseClone", sig_method(true, t_obj, {}));
    const U32 mr_exc_ctor = pe.add_memberref(tr_exc, ".ctor", sig_method(true, t_void, {}));
    const U32 mr_gc_collect = pe.add_memberref(tr_gc, "Collect", sig_method(false, t_void, {}));
    const U32 mr_gc_wait = pe.add_memberref(tr_gc, "WaitForPendingFinalizers", sig_method(false, t_void, {}));
    const U32 mr_gc_sup = pe.add_memberref(tr_gc, "SuppressFinalize", sig_method(false, t_void, {t_obj}));
    const U32 mr_gc_rereg = pe.add_memberref(tr_gc, "ReRegisterForFinalize", sig_method(false, t_void, {t_obj}));

    const auto sig_wgh_ctor = sig_method(true, t_void, {t_var0, t_bool});
    const auto sig_wgh_tryget = sig_method(true, t_bool, {t_byref_var0});
    const auto sig_wgh_isalloc = sig_method(true, t_bool, {});
    const auto sig_wgh_dispose = sig_method(true, t_void, {});
    const auto t_wgh_open = sig_gen(0x11, tdor_typeref(tr_wgh), {t_var0});
    const U32 mr_wgh_res_ctor = pe.add_memberref(ts_wgh_res, ".ctor", sig_wgh_ctor);
    const U32 mr_wgh_res_tryget = pe.add_memberref(ts_wgh_res, "TryGetTarget", sig_wgh_tryget);
    const U32 mr_wgh_res_isalloc = pe.add_memberref(ts_wgh_res, "get_IsAllocated", sig_wgh_isalloc);
    const U32 mr_wgh_res_dispose = pe.add_memberref(ts_wgh_res, "Dispose", sig_wgh_dispose);
    const U32 mr_wgh_key_ctor = pe.add_memberref(ts_wgh_key, ".ctor", sig_wgh_ctor);
    const U32 mr_wgh_key_tryget = pe.add_memberref(ts_wgh_key, "TryGetTarget", sig_wgh_tryget);
    const U32 mr_wgh_key_dispose = pe.add_memberref(ts_wgh_key, "Dispose", sig_wgh_dispose);
    const U32 mr_wgh_key_tointptr = pe.add_memberref(ts_wgh_key, "ToIntPtr",
        sig_method(false, t_nint, {t_wgh_open}));
    const U32 mr_wgh_val_ctor = pe.add_memberref(ts_wgh_val, ".ctor", sig_wgh_ctor);
    const U32 mr_wgh_val_tryget = pe.add_memberref(ts_wgh_val, "TryGetTarget", sig_wgh_tryget);
    const U32 mr_wgh_val_dispose = pe.add_memberref(ts_wgh_val, "Dispose", sig_wgh_dispose);
    const U32 mr_wgh_val_fromintptr = pe.add_memberref(ts_wgh_val, "FromIntPtr",
        sig_method(false, t_wgh_open, {t_nint}));

    const U32 mr_gch_key_ctor = pe.add_memberref(ts_gch_key, ".ctor", sig_method(true, t_void, {t_var0}));
    const U32 mr_gch_key_get = pe.add_memberref(ts_gch_key, "get_Target", sig_method(true, t_var0, {}));
    const U32 mr_gch_key_set = pe.add_memberref(ts_gch_key, "set_Target", sig_method(true, t_void, {t_var0}));
    const U32 mr_gch_key_isalloc = pe.add_memberref(ts_gch_key, "get_IsAllocated", sig_method(true, t_bool, {}));
    const U32 mr_gch_key_dispose = pe.add_memberref(ts_gch_key, "Dispose", sig_method(true, t_void, {}));

    const U32 mr_gch_alloc = pe.add_memberref(tr_gch, "Alloc", sig_method(false, t_gch, {t_obj, t_gcht}));
    const U32 mr_gch_free = pe.add_memberref(tr_gch, "Free", sig_method(true, t_void, {}));

    const U32 mr_wr_ctor = pe.add_memberref(tr_wr, ".ctor", sig_method(true, t_void, {t_obj, t_bool}));
    const U32 mr_wr_track = pe.add_memberref(tr_wr, "get_TrackResurrection", sig_method(true, t_bool, {}));
    const U32 mr_wr_alive = pe.add_memberref(tr_wr, "get_IsAlive", sig_method(true, t_bool, {}));
    const U32 mr_wr_get = pe.add_memberref(tr_wr, "get_Target", sig_method(true, t_obj, {}));

    const U32 mr_wrg_ctor = pe.add_memberref(ts_wrg_res, ".ctor", sig_method(true, t_void, {t_var0, t_bool}));
    const U32 mr_wrg_tryget = pe.add_memberref(ts_wrg_res, "TryGetTarget", sig_method(true, t_bool, {t_byref_var0}));

    const U32 mr_dh_ctor = pe.add_memberref(tr_dh, ".ctor", sig_method(true, t_void, {t_obj, t_obj}));
    const U32 mr_dh_get_both = pe.add_memberref(tr_dh, "get_TargetAndDependent", sig_method(true, t_vt2_oo, {}));
    const U32 mr_dh_dispose = pe.add_memberref(tr_dh, "Dispose", sig_method(true, t_void, {}));
    const U32 mr_vt2_item1 = pe.add_memberref(ts_vt2_oo, "Item1", sig_field(t_var0));
    const U32 mr_vt2_item2 = pe.add_memberref(ts_vt2_oo, "Item2", sig_field(t_var1));

    const U32 mr_cwt_ctor = pe.add_memberref(ts_cwt_kv, ".ctor", sig_method(true, t_void, {}));
    const U32 mr_cwt_add = pe.add_memberref(ts_cwt_kv, "Add", sig_method(true, t_void, {t_var0, t_var1}));
    const U32 mr_cwt_tryget = pe.add_memberref(ts_cwt_kv, "TryGetValue",
        sig_method(true, t_bool, {t_var0, t_byref_var1}));
    const U32 mr_cwt_remove = pe.add_memberref(ts_cwt_kv, "Remove", sig_method(true, t_bool, {t_var0}));

    const U32 loc_res = pe.add_locals(sig_locals({t_res}));
    const U32 loc_res_i32 = pe.add_locals(sig_locals({t_res, t_i32}));
    const U32 loc_key = pe.add_locals(sig_locals({t_key}));
    const U32 loc_val = pe.add_locals(sig_locals({t_val}));
    const U32 loc_key_val_val = pe.add_locals(sig_locals({t_key, t_val, t_val}));
    const U32 loc_key_val_i32 = pe.add_locals(sig_locals({t_key, t_val, t_i32}));
    const U32 loc_val_i32_i32 = pe.add_locals(sig_locals({t_val, t_i32, t_i32}));
    const U32 loc_clone = pe.add_locals(sig_locals({t_clone}));
    const U32 loc_count = pe.add_locals(sig_locals({t_count}));
    const U32 loc_i32_2 = pe.add_locals(sig_locals({t_i32, t_i32}));
    const U32 loc_i32_3 = pe.add_locals(sig_locals({t_i32, t_i32, t_i32}));
    const U32 loc_key_i32_3 = pe.add_locals(sig_locals({t_key, t_i32, t_i32, t_i32}));
    const U32 loc_vt2_2 = pe.add_locals(sig_locals({t_vt2_oo, t_vt2_oo}));
    const U32 loc_gch = pe.add_locals(sig_locals({t_gch}));
    const U32 loc_confuse = pe.add_locals(sig_locals({t_key, t_wgh_key, t_wgh_val, t_val, t_i32}));

    { Il il; il.ldarg0(); il.call(mr_obj_ctor); il.ldarg0(); il.ldarg1(); il.stfld(f_key_id); il.ret();
      pe.set_body(m_key_ctor, il); }
    { Il il; il.ldarg0(); il.call(mr_obj_ctor);
      il.ldarg0(); il.ldarg1(); il.stfld(f_val_tag);
      il.ldarg0(); il.ldarg2(); il.stfld(f_val_back); il.ret();
      pe.set_body(m_val_ctor, il); }
    { Il il; il.ldarg0(); il.call(mr_obj_ctor); il.ldarg0(); il.ldarg1(); il.stfld(f_res_id); il.ret();
      pe.set_body(m_res_ctor, il); }
    { Il il;
      il.ldsfld(f_res_cnt); il.i32(1); il.add(); il.dup(); il.stsfld(f_res_cnt);
      il.i32(1); const auto b = il.br_s(0x33);
      il.ldarg0(); il.stsfld(f_res_saved);
      il.patch_s(b);
      il.ldarg0(); il.call(mr_obj_fin); il.ret();
      pe.set_body(m_res_fin, il); }
    { Il il; il.ldarg0(); il.call(mr_obj_ctor);
      il.ldarg0(); il.ldarg1(); il.stfld(f_throw_tag);
      il.newobj(mr_exc_ctor); il.throw_op();
      pe.set_body(m_throw_ctor, il); }
    { Il il; il.ldarg0(); il.ldfld(f_throw_tag); il.stsfld(f_throw_tag_obs);
      il.ldsfld(f_throw_cnt); il.i32(1); il.add(); il.stsfld(f_throw_cnt);
      il.ldarg0(); il.call(mr_obj_fin); il.ret();
      pe.set_body(m_throw_fin, il); }
    { Il il; il.ldarg0(); il.call(mr_obj_ctor); il.ldarg0(); il.ldarg1(); il.stfld(f_clone_role); il.ret();
      pe.set_body(m_clone_ctor, il); }
    { Il il; il.ldarg0(); il.call(mr_obj_clone); il.castclass(td_clone);
      il.dup(); il.ldarg1(); il.stfld(f_clone_role); il.ret();
      pe.set_body(m_clone_dup, il); }
    { Il il;
      il.ldarg0(); il.ldfld(f_clone_role); il.i32(1); const auto b_else = il.br_s(0x33);
      il.ldsfld(f_clone_orig); il.i32(1); il.add(); il.stsfld(f_clone_orig);
      const auto b_end = il.br_s(0x2b);
      il.patch_s(b_else);
      il.ldsfld(f_clone_copy); il.i32(1); il.add(); il.stsfld(f_clone_copy);
      il.patch_s(b_end);
      il.ldarg0(); il.call(mr_obj_fin); il.ret();
      pe.set_body(m_clone_fin, il); }
    { Il il; il.ldarg0(); il.call(mr_obj_ctor); il.ret();
      pe.set_body(m_count_ctor, il); }
    { Il il; il.ldsfld(f_count_calls); il.i32(1); il.add(); il.stsfld(f_count_calls);
      il.ldarg0(); il.call(mr_obj_fin); il.ret();
      pe.set_body(m_count_fin, il); }
    { Il il;
      il.newobj(m_count_ctor); il.stloc(0);
      il.ldloc(0); il.call(mr_gc_rereg);
      il.ldloc(0); il.call(mr_gc_rereg);
      il.ldarg0(); il.i32(1); const auto b1 = il.br_s(0x32);
      il.ldloc(0); il.call(mr_gc_sup);
      il.patch_s(b1);
      il.ldarg0(); il.i32(2); const auto b2 = il.br_s(0x32);
      il.ldloc(0); il.call(mr_gc_sup);
      il.patch_s(b2);
      il.ret();
      pe.set_body(m_spawn_count, il, loc_count); }

    { Il il; il.call(mr_gc_collect); il.call(mr_gc_wait); il.ret();
      pe.set_body(m_full_collect, il); }
    { Il il;
      il.ldarg0(); il.newobj(m_res_ctor); il.stloc(0);
      il.ldloc(0); il.i32(0); il.newobj(mr_wgh_res_ctor); il.stsfld(f_wgh_s);
      il.ldloc(0); il.i32(1); il.newobj(mr_wgh_res_ctor); il.stsfld(f_wgh_l);
      il.ret();
      pe.set_body(m_make_wgh, il, loc_res); }
    { Il il;
      il.i32(0); il.stloc(1);
      il.ldsflda(f_wgh_s); il.ldloca(0); il.call(mr_wgh_res_tryget);
      const auto b1 = il.br_s(0x2c);
      il.ldloc(1); il.i32(1); il.bit_or(); il.stloc(1);
      il.patch_s(b1);
      il.ldsflda(f_wgh_l); il.ldloca(0); il.call(mr_wgh_res_tryget);
      const auto b2 = il.br_s(0x2c);
      il.ldloc(1); il.i32(2); il.bit_or(); il.stloc(1);
      il.ldloc(0); il.ldsfld(f_res_saved); const auto b3 = il.br_s(0x33);
      il.ldloc(0); il.ldfld(f_res_id); il.ldarg0(); const auto b4 = il.br_s(0x33);
      il.ldloc(1); il.i32(4); il.bit_or(); il.stloc(1);
      il.patch_s(b2); il.patch_s(b3); il.patch_s(b4);
      il.ldloc(1); il.ret();
      pe.set_body(m_check_wgh_p1, il, loc_res_i32); }
    { Il il;
      il.i32(0); il.stloc(1);
      il.ldsflda(f_wgh_s); il.ldloca(0); il.call(mr_wgh_res_tryget);
      const auto b1 = il.br_s(0x2c);
      il.ldloc(1); il.i32(1); il.bit_or(); il.stloc(1);
      il.patch_s(b1);
      il.ldsflda(f_wgh_l); il.ldloca(0); il.call(mr_wgh_res_tryget);
      const auto b2 = il.br_s(0x2c);
      il.ldloc(1); il.i32(2); il.bit_or(); il.stloc(1);
      il.patch_s(b2);
      il.ldloc(1); il.ret();
      pe.set_body(m_check_wgh_p2, il, loc_res_i32); }
    { Il il;
      il.ldarg0(); il.newobj(m_key_ctor); il.stloc(0);
      il.ldloc(0); il.newobj(mr_gch_key_ctor); il.stsfld(f_gch);
      il.ldloc(0); il.i32(0); il.newobj(mr_wgh_key_ctor); il.stsfld(f_obs_k);
      il.ret();
      pe.set_body(m_make_strong, il, loc_key); }
    { Il il;
      il.ldsflda(f_gch); il.ldarg0(); il.newobj(m_key_ctor); il.call(mr_gch_key_set); il.ret();
      pe.set_body(m_swap_strong, il); }
    { Il il; il.ldsflda(f_obs_k); il.ldloca(0); il.call(mr_wgh_key_tryget); il.ret();
      pe.set_body(m_obs_k_alive, il, loc_key); }
    { Il il; il.ldsflda(f_obs_v); il.ldloca(0); il.call(mr_wgh_val_tryget); il.ret();
      pe.set_body(m_obs_v_alive, il, loc_val); }
    { Il il;
      const U32 try_start = il.here();
      il.ldarg0(); il.newobj(m_throw_ctor); il.pop();
      il.i32(0); il.stloc(0);
      const auto lv1 = il.br_s(0xde);
      const U32 h_start = il.here();
      il.pop();
      il.i32(1); il.stloc(0);
      const auto lv2 = il.br_s(0xde);
      const U32 h_end = il.here();
      il.patch_s(lv1); il.patch_s(lv2);
      il.ldloc(0); il.ret();
      pe.set_body(m_try_throw, il, loc_i32_2, 8,
                  {{0u, try_start, h_start - try_start, h_start, h_end - h_start, tr_exc}}); }
    { Il il;
      il.i32(1); il.newobj(m_clone_ctor); il.stloc(0);
      il.ldloc(0); il.call(mr_gc_sup);
      il.ldloc(0); il.i32(2); il.call(m_clone_dup); il.pop(); il.ret();
      pe.set_body(m_make_sup_clone, il, loc_clone); }
    { Il il;
      il.i32(1); il.newobj(m_clone_ctor); il.stloc(0);
      il.ldloc(0); il.call(mr_gc_rereg);
      il.ldloc(0); il.i32(2); il.call(m_clone_dup); il.pop(); il.ret();
      pe.set_body(m_make_rereg_clone, il, loc_clone); }
    { Il il;
      il.ldarg0(); il.newobj(m_res_ctor); il.stloc(0);
      il.ldloc(0); il.i32(0); il.newobj(mr_wr_ctor); il.stsfld(f_wr_s);
      il.ldloc(0); il.i32(1); il.newobj(mr_wr_ctor); il.stsfld(f_wr_l);
      il.ret();
      pe.set_body(m_make_wr, il, loc_res); }
    { Il il;
      il.i32(0); il.stloc(0);
      il.ldsfld(f_wr_s); il.callvirt(mr_wr_track); const auto b0a = il.br_s(0x2d);
      il.ldsfld(f_wr_l); il.callvirt(mr_wr_track); const auto b0b = il.br_s(0x2c);
      il.ldloc(0); il.i32(1); il.bit_or(); il.stloc(0);
      il.patch_s(b0a); il.patch_s(b0b);
      il.ldsfld(f_wr_s); il.callvirt(mr_wr_alive); const auto b1a = il.br_s(0x2d);
      il.ldsfld(f_wr_s); il.callvirt(mr_wr_get); const auto b1b = il.br_s(0x2d);
      il.ldloc(0); il.i32(2); il.bit_or(); il.stloc(0);
      il.patch_s(b1a); il.patch_s(b1b);
      il.ldsfld(f_wr_l); il.callvirt(mr_wr_alive); const auto b2a = il.br_s(0x2c);
      il.ldsfld(f_wr_l); il.callvirt(mr_wr_get); il.ldsfld(f_res_saved); const auto b2b = il.br_s(0x33);
      il.ldloc(0); il.i32(4); il.bit_or(); il.stloc(0);
      il.patch_s(b2a); il.patch_s(b2b);
      il.ldloc(0); il.ret();
      pe.set_body(m_check_wr_p1, il, loc_i32_2); }
    { Il il;
      il.ldsfld(f_wr_l); il.callvirt(mr_wr_alive); const auto b1 = il.br_s(0x2d);
      il.ldsfld(f_wr_l); il.callvirt(mr_wr_get); const auto b2 = il.br_s(0x2d);
      il.i32(1); il.ret();
      il.patch_s(b1); il.patch_s(b2);
      il.i32(0); il.ret();
      pe.set_body(m_check_wr_p2, il); }
    { Il il;
      il.ldarg0(); il.newobj(m_res_ctor); il.stloc(0);
      il.ldloc(0); il.i32(0); il.newobj(mr_wrg_ctor); il.stsfld(f_wrg_s);
      il.ldloc(0); il.i32(1); il.newobj(mr_wrg_ctor); il.stsfld(f_wrg_l);
      il.ret();
      pe.set_body(m_make_wrg, il, loc_res); }
    { Il il;
      il.i32(0); il.stloc(1);
      il.ldsfld(f_wrg_s); il.ldloca(0); il.call(mr_wrg_tryget); const auto b1 = il.br_s(0x2d);
      il.ldloc(1); il.i32(1); il.bit_or(); il.stloc(1);
      il.patch_s(b1);
      il.ldsfld(f_wrg_l); il.ldloca(0); il.call(mr_wrg_tryget); const auto b2 = il.br_s(0x2c);
      il.ldloc(0); il.ldsfld(f_res_saved); const auto b3 = il.br_s(0x33);
      il.ldloc(0); il.ldfld(f_res_id); il.ldarg0(); const auto b4 = il.br_s(0x33);
      il.ldloc(1); il.i32(2); il.bit_or(); il.stloc(1);
      il.patch_s(b2); il.patch_s(b3); il.patch_s(b4);
      il.ldloc(1); il.ret();
      pe.set_body(m_check_wrg_p1, il, loc_res_i32); }
    { Il il;
      il.ldsfld(f_wrg_l); il.ldloca(0); il.call(mr_wrg_tryget);
      il.i32(0); il.ceq(); il.ret();
      pe.set_body(m_check_wrg_p2, il, loc_res); }
    { Il il;
      il.ldarg0(); il.newobj(m_key_ctor); il.stloc(0);
      il.ldarg0(); il.i32(1); il.add(); il.ldnull(); il.newobj(m_val_ctor); il.stloc(1);
      il.ldarg0(); il.i32(2); il.add(); il.ldloc(0); il.newobj(m_val_ctor); il.stloc(2);
      il.ldloc(1); il.ldloc(2); il.newobj(mr_dh_ctor); il.stsfld(f_dh_bc);
      il.ldloc(0); il.ldloc(1); il.newobj(mr_dh_ctor); il.stsfld(f_dh_ab);
      il.ldloc(0); il.stsfld(f_root);
      il.ret();
      pe.set_body(m_make_dep, il, loc_key_val_val); }
    { Il il;
      il.ldsflda(f_dh_ab); il.call(mr_dh_get_both); il.stloc(0);
      il.ldsflda(f_dh_bc); il.call(mr_dh_get_both); il.stloc(1);
      il.ldloca(0); il.ldfld(mr_vt2_item1); il.ldsfld(f_root); const auto b1 = il.br_s(0x33);
      il.ldloca(0); il.ldfld(mr_vt2_item2); il.ldloca(1); il.ldfld(mr_vt2_item1); const auto b2 = il.br_s(0x33);
      il.ldloca(0); il.ldfld(mr_vt2_item2); il.castclass(td_val); il.ldfld(f_val_tag);
      il.ldarg0(); il.i32(1); il.add(); const auto b3 = il.br_s(0x33);
      il.ldloca(1); il.ldfld(mr_vt2_item2); il.castclass(td_val); il.ldfld(f_val_tag);
      il.ldarg0(); il.i32(2); il.add(); const auto b4 = il.br_s(0x33);
      il.ldloca(1); il.ldfld(mr_vt2_item2); il.castclass(td_val); il.ldfld(f_val_back);
      il.ldsfld(f_root); const auto b5 = il.br_s(0x33);
      il.i32(1); il.ret();
      il.patch_s(b1); il.patch_s(b2); il.patch_s(b3); il.patch_s(b4); il.patch_s(b5);
      il.i32(0); il.ret();
      pe.set_body(m_check_dep_alive, il, loc_vt2_2); }
    { Il il;
      il.ldsflda(f_dh_ab); il.call(mr_dh_get_both); il.stloc(0);
      il.ldsflda(f_dh_bc); il.call(mr_dh_get_both); il.stloc(1);
      il.ldloca(0); il.ldfld(mr_vt2_item1); const auto b1 = il.br_s(0x2d);
      il.ldloca(0); il.ldfld(mr_vt2_item2); const auto b2 = il.br_s(0x2d);
      il.ldloca(1); il.ldfld(mr_vt2_item1); const auto b3 = il.br_s(0x2d);
      il.ldloca(1); il.ldfld(mr_vt2_item2); const auto b4 = il.br_s(0x2d);
      il.i32(1); il.ret();
      il.patch_s(b1); il.patch_s(b2); il.patch_s(b3); il.patch_s(b4);
      il.i32(0); il.ret();
      pe.set_body(m_check_dep_dead, il, loc_vt2_2); }
    { Il il;
      il.ldarg0(); il.newobj(m_key_ctor); il.stloc(0);
      il.ldarg0(); il.i32(10); il.add(); il.ldloc(0); il.newobj(m_val_ctor); il.stloc(1);
      il.ldsfld(f_cwt); il.ldloc(0); il.ldloc(1); il.call(mr_cwt_add);
      il.ldloc(0); il.i32(0); il.newobj(mr_wgh_key_ctor); il.stsfld(f_obs_k);
      il.ldloc(1); il.i32(0); il.newobj(mr_wgh_val_ctor); il.stsfld(f_obs_v);
      il.ldsfld(f_cwt); il.ldloc(0); il.ldloca(2); il.call(mr_cwt_tryget);
      const auto b1 = il.br_s(0x2c);
      il.ldloc(2); il.ldloc(1); il.ceq(); il.ret();
      il.patch_s(b1);
      il.i32(0); il.ret();
      pe.set_body(m_add_cwt_cycle, il, loc_key_val_val); }
    { Il il;
      il.i32(0); il.stloc(2);
      const auto b_cond = il.br_s(0x2b);
      const U32 loop = il.here();
      il.ldarg0(); il.ldloc(2); il.add(); il.newobj(m_key_ctor); il.stloc(0);
      il.ldarg0(); il.i32(100); il.add(); il.ldloc(2); il.add(); il.ldloc(0); il.newobj(m_val_ctor); il.stloc(1);
      il.ldsfld(f_cwt); il.ldloc(0); il.ldloc(1); il.call(mr_cwt_add);
      il.ldloc(2); il.i32(1); il.add(); il.stloc(2);
      il.patch_s(b_cond);
      il.ldloc(2); il.i32(6); il.br_back_s(0x32, loop);
      il.ret();
      pe.set_body(m_add_cwt_dead, il, loc_key_val_i32); }
    { Il il;
      il.i32(10); il.newarr(td_key); il.stsfld(f_live_keys);
      il.i32(0); il.stloc(2);
      const auto b_cond = il.br_s(0x2b);
      const U32 loop = il.here();
      il.ldarg0(); il.i32(10); il.add(); il.ldloc(2); il.add(); il.newobj(m_key_ctor); il.stloc(0);
      il.ldarg0(); il.i32(500); il.add(); il.ldloc(2); il.add(); il.ldloc(0); il.newobj(m_val_ctor); il.stloc(1);
      il.ldsfld(f_live_keys); il.ldloc(2); il.ldloc(0); il.stelem_ref();
      il.ldsfld(f_cwt); il.ldloc(0); il.ldloc(1); il.call(mr_cwt_add);
      il.ldloc(2); il.i32(1); il.add(); il.stloc(2);
      il.patch_s(b_cond);
      il.ldloc(2); il.i32(10); il.br_back_s(0x32, loop);
      il.ret();
      pe.set_body(m_add_cwt_live, il, loc_key_val_i32); }
    { Il il;
      il.i32(0); il.stloc(1);
      il.i32(0); il.stloc(2);
      const auto b_cond = il.br_s(0x2b);
      const U32 loop = il.here();
      il.ldsfld(f_cwt); il.ldsfld(f_live_keys); il.ldloc(2); il.ldelem_ref();
      il.ldloca(0); il.call(mr_cwt_tryget); const auto b1 = il.br_s(0x2c);
      il.ldloc(0); il.ldfld(f_val_tag); il.ldarg0(); il.i32(500); il.add(); il.ldloc(2); il.add();
      const auto b2 = il.br_s(0x33);
      il.ldloc(0); il.ldfld(f_val_back); il.ldsfld(f_live_keys); il.ldloc(2); il.ldelem_ref();
      const auto b3 = il.br_s(0x33);
      il.ldloc(1); il.i32(1); il.add(); il.stloc(1);
      il.patch_s(b1); il.patch_s(b2); il.patch_s(b3);
      il.ldloc(2); il.i32(1); il.add(); il.stloc(2);
      il.patch_s(b_cond);
      il.ldloc(2); il.i32(10); il.br_back_s(0x32, loop);
      il.ldloc(1); il.ret();
      pe.set_body(m_count_cwt_live, il, loc_val_i32_i32); }

    { Il il; il.ldarg0(); il.i32(7); il.add(); il.ret();
      pe.set_body(m_ordinary, il); }
    { Il il;
      il.i32(0); il.stsfld(f_res_cnt);
      il.ldnull(); il.stsfld(f_res_saved);
      il.ldarg0(); il.call(m_make_wgh);
      il.call(m_full_collect);
      il.ldarg0(); il.call(m_check_wgh_p1); il.stloc(0);
      il.ldsfld(f_res_cnt); il.stloc(1);
      il.ldnull(); il.stsfld(f_res_saved);
      il.call(m_full_collect);
      il.call(m_check_wgh_p2); il.stloc(2);
      il.ldsflda(f_wgh_s); il.call(mr_wgh_res_dispose);
      il.ldsflda(f_wgh_l); il.call(mr_wgh_res_dispose);
      il.ldloc(1); il.i32(1000); il.mul();
      il.ldloc(0); il.i32(100); il.mul(); il.add();
      il.ldloc(2); il.i32(10); il.mul(); il.add();
      il.ldsflda(f_wgh_s); il.call(mr_wgh_res_isalloc);
      il.ldsflda(f_wgh_l); il.call(mr_wgh_res_isalloc);
      il.bit_or(); il.i32(0); il.ceq(); il.add();
      il.ret();
      pe.set_body(m_wgh_test, il, loc_i32_3); }
    { Il il;
      il.i32(0); il.stloc(0);
      il.ldarg0(); il.call(m_make_strong);
      il.call(mr_gc_collect);
      il.ldsflda(f_gch); il.call(mr_gch_key_isalloc); const auto b0a = il.br_s(0x2c);
      il.ldsflda(f_gch); il.call(mr_gch_key_get); il.ldfld(f_key_id); il.ldarg0(); const auto b0b = il.br_s(0x33);
      il.call(m_obs_k_alive); const auto b0c = il.br_s(0x2c);
      il.ldloc(0); il.i32(1); il.bit_or(); il.stloc(0);
      il.patch_s(b0a); il.patch_s(b0b); il.patch_s(b0c);
      il.ldarg0(); il.i32(5); il.add(); il.call(m_swap_strong);
      il.call(mr_gc_collect);
      il.call(m_obs_k_alive); const auto b1 = il.br_s(0x2d);
      il.ldloc(0); il.i32(2); il.bit_or(); il.stloc(0);
      il.patch_s(b1);
      il.ldsflda(f_gch); il.call(mr_gch_key_get); il.ldfld(f_key_id);
      il.ldarg0(); il.i32(5); il.add(); const auto b2 = il.br_s(0x33);
      il.ldloc(0); il.i32(4); il.bit_or(); il.stloc(0);
      il.patch_s(b2);
      il.ldsflda(f_gch); il.call(mr_gch_key_dispose);
      il.ldsflda(f_obs_k); il.call(mr_wgh_key_dispose);
      il.ldsflda(f_gch); il.call(mr_gch_key_isalloc); const auto b3 = il.br_s(0x2d);
      il.ldloc(0); il.i32(8); il.bit_or(); il.stloc(0);
      il.patch_s(b3);
      il.ldloc(0); il.ret();
      pe.set_body(m_strong_test, il, loc_i32_2); }
    { Il il;
      il.i32(0); il.stloc(0);
      il.i32(0); il.stsfld(f_throw_cnt);
      il.i32(0); il.stsfld(f_throw_tag_obs);
      il.ldarg0(); il.call(m_try_throw); il.stloc(1);
      il.call(m_full_collect);
      il.ldloc(1); const auto b0a = il.br_s(0x2c);
      il.ldsfld(f_throw_cnt); il.i32(1); const auto b0b = il.br_s(0x33);
      il.ldsfld(f_throw_tag_obs); il.ldarg0(); const auto b0c = il.br_s(0x33);
      il.ldloc(0); il.i32(1); il.bit_or(); il.stloc(0);
      il.patch_s(b0a); il.patch_s(b0b); il.patch_s(b0c);
      il.i32(0); il.stsfld(f_clone_orig);
      il.i32(0); il.stsfld(f_clone_copy);
      il.call(m_make_sup_clone);
      il.call(m_full_collect);
      il.ldsfld(f_clone_orig); const auto b1a = il.br_s(0x2d);
      il.ldsfld(f_clone_copy); il.i32(1); const auto b1b = il.br_s(0x33);
      il.ldloc(0); il.i32(2); il.bit_or(); il.stloc(0);
      il.patch_s(b1a); il.patch_s(b1b);
      il.i32(0); il.stsfld(f_clone_orig);
      il.i32(0); il.stsfld(f_clone_copy);
      il.call(m_make_rereg_clone);
      il.call(m_full_collect);
      il.ldsfld(f_clone_orig); il.i32(2); const auto b2a = il.br_s(0x33);
      il.ldsfld(f_clone_copy); il.i32(1); const auto b2b = il.br_s(0x33);
      il.ldloc(0); il.i32(4); il.bit_or(); il.stloc(0);
      il.patch_s(b2a); il.patch_s(b2b);
      il.ldloc(0); il.ret();
      pe.set_body(m_throw_clone, il, loc_i32_2); }
    { Il il;
      il.ldarg0(); il.newobj(m_key_ctor); il.stloc(0);
      il.ldloc(0); il.call(mr_gc_sup);
      il.ldloc(0); il.call(mr_gc_rereg);
      il.i32(0); il.stsfld(f_count_calls);
      il.i32(0); il.call(m_spawn_count);
      il.call(m_full_collect);
      il.ldsfld(f_count_calls); il.stloc(1);
      il.i32(0); il.stsfld(f_count_calls);
      il.i32(1); il.call(m_spawn_count);
      il.call(m_full_collect);
      il.ldsfld(f_count_calls); il.stloc(2);
      il.i32(0); il.stsfld(f_count_calls);
      il.i32(2); il.call(m_spawn_count);
      il.call(m_full_collect);
      il.ldsfld(f_count_calls); il.stloc(3);
      il.ldloc(1); il.i32(100); il.mul();
      il.ldloc(2); il.i32(10); il.mul(); il.add();
      il.ldloc(3); il.add(); il.ret();
      pe.set_body(m_gc_direct, il, loc_key_i32_3); }
    { Il il;
      il.i32(0); il.stsfld(f_res_cnt);
      il.ldnull(); il.stsfld(f_res_saved);
      il.ldarg0(); il.call(m_make_wr);
      il.call(m_full_collect);
      il.call(m_check_wr_p1); il.stloc(0);
      il.ldsfld(f_res_cnt); il.stloc(1);
      il.ldnull(); il.stsfld(f_res_saved);
      il.call(m_full_collect);
      il.call(m_check_wr_p2); il.stloc(2);
      il.ldnull(); il.stsfld(f_wr_s);
      il.ldnull(); il.stsfld(f_wr_l);
      il.call(m_full_collect);
      il.ldloc(1); il.i32(100); il.mul();
      il.ldloc(0); il.i32(10); il.mul(); il.add();
      il.ldloc(2); il.add(); il.ret();
      pe.set_body(m_wr_test, il, loc_i32_3); }
    { Il il;
      il.i32(0); il.stsfld(f_res_cnt);
      il.ldnull(); il.stsfld(f_res_saved);
      il.ldarg0(); il.call(m_make_wrg);
      il.call(m_full_collect);
      il.ldarg0(); il.call(m_check_wrg_p1); il.stloc(0);
      il.ldsfld(f_res_cnt); il.stloc(1);
      il.ldnull(); il.stsfld(f_res_saved);
      il.call(m_full_collect);
      il.call(m_check_wrg_p2); il.stloc(2);
      il.ldnull(); il.stsfld(f_wrg_s);
      il.ldnull(); il.stsfld(f_wrg_l);
      il.call(m_full_collect);
      il.ldloc(1); il.i32(100); il.mul();
      il.ldloc(0); il.i32(10); il.mul(); il.add();
      il.ldloc(2); il.add(); il.ret();
      pe.set_body(m_wrg_test, il, loc_i32_3); }
    { Il il;
      il.ldarg0(); il.call(m_make_dep);
      il.call(mr_gc_collect);
      il.ldarg0(); il.call(m_check_dep_alive); il.stloc(0);
      il.ldnull(); il.stsfld(f_root);
      il.call(mr_gc_collect);
      il.call(m_check_dep_dead); il.stloc(1);
      il.ldsflda(f_dh_ab); il.call(mr_dh_dispose);
      il.ldsflda(f_dh_bc); il.call(mr_dh_dispose);
      il.ldloc(0); il.i32(10); il.mul(); il.ldloc(1); il.add(); il.ret();
      pe.set_body(m_dep_test, il, loc_i32_2); }
    { Il il;
      il.newobj(mr_cwt_ctor); il.stsfld(f_cwt);
      il.ldarg0(); il.newobj(m_key_ctor); il.stloc(0);
      il.ldarg0(); il.i32(1); il.add(); il.ldnull(); il.newobj(m_val_ctor); il.stloc(1);
      il.ldsfld(f_cwt); il.ldloc(0); il.ldloc(1); il.call(mr_cwt_add);
      il.i32(0); il.stloc(2);
      il.ldsfld(f_cwt); il.ldloc(0); il.ldloca(1); il.call(mr_cwt_tryget); const auto bb1 = il.br_s(0x2c);
      il.ldloc(1); il.ldfld(f_val_tag); il.ldarg0(); il.i32(1); il.add(); const auto bb2 = il.br_s(0x33);
      il.ldsfld(f_cwt); il.ldloc(0); il.call(mr_cwt_remove); const auto bb3 = il.br_s(0x2c);
      il.ldsfld(f_cwt); il.ldloc(0); il.ldloca(1); il.call(mr_cwt_tryget); const auto bb4 = il.br_s(0x2d);
      il.ldloc(2); il.i32(1000); il.add(); il.stloc(2);
      il.patch_s(bb1); il.patch_s(bb2); il.patch_s(bb3); il.patch_s(bb4);
      il.ldnull(); il.stloc(0);
      il.ldnull(); il.stloc(1);
      il.ldarg0(); il.i32(100); il.add(); il.call(m_add_cwt_cycle); const auto bc1 = il.br_s(0x2c);
      il.call(mr_gc_collect);
      il.call(m_obs_k_alive); const auto bc2 = il.br_s(0x2d);
      il.call(m_obs_v_alive); const auto bc3 = il.br_s(0x2d);
      il.ldloc(2); il.i32(100); il.add(); il.stloc(2);
      il.patch_s(bc1); il.patch_s(bc2); il.patch_s(bc3);
      il.ldsflda(f_obs_k); il.call(mr_wgh_key_dispose);
      il.ldsflda(f_obs_v); il.call(mr_wgh_val_dispose);
      il.ldarg0(); il.i32(2000); il.add(); il.call(m_add_cwt_dead);
      il.call(mr_gc_collect);
      il.ldarg0(); il.call(m_add_cwt_live);
      il.call(m_full_collect);
      il.call(m_full_collect);
      il.call(m_full_collect);
      il.ldloc(2); il.ldarg0(); il.call(m_count_cwt_live); il.add(); il.stloc(2);
      il.ldnull(); il.stsfld(f_cwt);
      il.ldnull(); il.stsfld(f_live_keys);
      il.call(m_full_collect);
      il.call(m_full_collect);
      il.call(m_full_collect);
      il.ldloc(2); il.ret();
      pe.set_body(m_cwt_test, il, loc_key_val_i32); }
    { Il il;
      il.ldarg0(); il.newobj(m_key_ctor); il.i32(3);
      il.call(mr_gch_alloc); il.stloc(0);
      il.ldloca(0); il.call(mr_gch_free);
      il.ldarg0(); il.ret();
      pe.set_body(m_pinned_test, il, loc_gch); }
    { Il il;
      il.ldarg0(); il.newobj(m_key_ctor); il.stloc(0);
      il.ldloc(0); il.i32(0); il.newobj(mr_wgh_key_ctor); il.stloc(1);
      il.ldloc(1); il.call(mr_wgh_key_tointptr); il.call(mr_wgh_val_fromintptr); il.stloc(2);
      il.ldloca(2); il.ldloca(3); il.call(mr_wgh_val_tryget); il.pop();
      il.ldloc(3); il.ldfld(f_val_tag); il.stloc(4);
      il.ldloca(1); il.call(mr_wgh_key_dispose);
      il.ldloc(4); il.ret();
      pe.set_body(m_confuse_test, il, loc_confuse); }

    return pe.finalize();
}

// ---------------------------------------------------------------------------
// Generic finalizer registration + opt-in lifetime runner (zero hardcoded
// type or method names; works identically on synthetic PE and Roslyn C# 14).
// ---------------------------------------------------------------------------
void register_plan_finalizers(InstantiationTable& table, vm::ManagedHeap& heap,
                              vm::StaticState& statics, const prepare::CallPlan& root_plan,
                              runtime::FinalizerExecutor& executor,
                              LifetimePlanOptions options) {
    const auto& scope = table.scope();
    std::set<types::TypeId> seen_types;
    std::deque<types::TypeId> queue;
    auto collect_types = [&](const prepare::CallPlan& plan) {
        for (const auto& m : plan.methods) {
            for (const auto& site : m.checked.sites) {
                if (site.op == ir::ManagedOp::NewObject && site.result.kind == ir::Kind::Ref &&
                    site.result.type != 0 && seen_types.insert(site.result.type).second) {
                    queue.push_back(site.result.type);
                }
            }
        }
    };
    collect_types(root_plan);

    while (!queue.empty()) {
        const auto tid = queue.front();
        queue.pop_front();
        const auto& info = table.type(tid);
        if (info.element != 0 || info.open_definition || !info.definition.token ||
            table.is_value_type(tid)) {
            continue;
        }
        const auto flags = scope.image(info.definition.image).tables().column(
            info.definition.token, 0);
        if ((flags & 0x000000a0u) != 0) {
            continue; // Interface or Abstract
        }
        if (!types::has_finalizer_override(table, tid)) {
            continue;
        }
        if (executor.approved_finalizer(tid) != 0) {
            continue;
        }
        const bool is_fw = scope.is_framework(info.definition.image);
        if (is_fw && classify_lifetime_boundary(scope, info.definition) != LifetimeBoundary::RuntimeLifetime) {
            continue;
        }
        const auto fin_id = heap.finalizer_method(tid, is_fw);
        check(fin_id != 0, "Expected closed finalizer override");
        const auto fin_plan = prepare::plan_managed_lifetime(
            table, fin_id, {}, {}, {}, options);
        check(fin_plan.lifetime_enabled, "Finalizer plan missing lifetime_enabled");
        collect_types(fin_plan);
        auto fin_prog = runtime::compile_finalizer(fin_plan, statics);
        executor.register_finalizer(tid, std::move(fin_prog));
    }
}

struct RunResult {
    std::int32_t value = 0;
    runtime::CallStatus status{};
    runtime::FinalizerReport report{};
    U32 remaining_handles = 0;
    U32 remaining_objects = 0;
};

RunResult run_lifetime_case(const BindingScope& scope, std::string_view type_name,
                            std::string_view method_name, std::int32_t argument,
                            LifetimePlanOptions options, bool stress_gc,
                            bool drain_after = true) {
    InstantiationTable table(scope);
    LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    vm::StaticState statics;
    runtime::ManagedServices services{table, layouts, heap, stress_gc, nullptr};

    const auto token = scope.image(0).resolve_i32(type_name, method_name, "i32(i32)");
    const auto entry = table.entry({0, token});
    const auto plan = prepare::plan_managed_lifetime(table, entry, {}, {}, {}, options);
    check(plan.lifetime_enabled, "plan_managed_lifetime must set lifetime_enabled");
    check(plan.resource_key_experiment == options.resource_key_experiment,
          "resource_key_experiment flag mismatch");
    check(plan.com_absent_experiment == options.com_absent_experiment,
          "com_absent_experiment flag mismatch");

    // Ordinary compile_calls MUST refuse every lifetime plan.
    reject_zero_steps(Error::Unsupported, [&] {
        vm::StaticState isolated;
        (void)runtime::compile_calls(plan, isolated);
    }, "compile_calls on lifetime plan");

    const auto program = runtime::compile_lifetime(plan, statics);
    check(program.needs_finalizers(), "compile_lifetime must require finalizers");

    // Invoking without FinalizerExecutor attached MUST fail closed with 0 steps.
    reject_zero_steps(Error::WrongState, [&] {
        interp::Execution no_exec{200000};
        (void)runtime::invoke_calls(program, statics, &argument, 1, no_exec, {}, nullptr, &services);
    }, "invoke_calls with null finalizers");

    runtime::FinalizerLimits flimits{};
    flimits.max_tickets_per_wait = 256;
    flimits.max_worker_steps = 4000000;
    runtime::FinalizerExecutor executor(services, statics, flimits);
    services.finalizers = &executor;
    register_plan_finalizers(table, heap, statics, plan, executor, options);

    interp::Execution exec{8000000};
    RunResult out{};
    out.value = runtime::invoke_calls(program, statics, &argument, 1, exec, {}, &out.status, &services);

    if (drain_after) {
        for (int round = 0; round < 3; ++round) {
            (void)executor.collect_idle();
            (void)executor.wait_idle(2000000);
        }
    }
    out.remaining_handles = heap.lifetime_handle_count();
    out.remaining_objects = heap.heap().live_objects();
    check(heap.heap().pending_finalizers() == 0,
          "Leaked pending finalizer after final drain");
    check(!executor.fault().has_value(), "Unexpected finalizer executor fault");
    executor.close();
    out.report = executor.report();
    check(out.report.closed && out.report.joined && !out.report.fault.has_value(),
          "FinalizerExecutor did not close cleanly");
    if (drain_after) {
        check(out.report.canceled_queued == 0 && out.report.canceled_registered == 0,
              "Leaked registered or queued finalizable objects after final drain");
    }
    return out;
}

void verify_descriptors_never_default_authorized() {
    for (U32 raw = 0; raw <= static_cast<U32>(LifetimeService::ExperimentComRefusal); ++raw) {
        const auto svc = static_cast<LifetimeService>(raw);
        const auto& desc = describe_lifetime_service(svc);
        check(!desc.default_authorized, "ADR-0032 violation: default_authorized must be false");
        const bool is_exp = svc == LifetimeService::ExperimentResourceKeysTrue ||
                            svc == LifetimeService::ExperimentComInfoAbsent ||
                            svc == LifetimeService::ExperimentComRefusal;
        check(desc.experiment_only == is_exp, "Unexpected experiment_only flag");
    }
}

void verify_default_and_public_abi_refusals(
    const std::vector<U8>& fixture_pe,
    const std::vector<U8>& core_bytes,
    const std::vector<U8>& runtime_bytes,
    const std::vector<U8>& collections_bytes,
    const BindingScope& scope,
    std::string_view type_name,
    const std::vector<const char*>& forbidden_methods) {
    // 1. Default plan_managed and plan_host MUST refuse every lifetime entrypoint at 0 steps.
    {
        InstantiationTable table(scope);
        for (const char* name : forbidden_methods) {
            const auto tok = scope.image(0).resolve_i32(type_name, name, "i32(i32)");
            const auto entry = table.entry({0, tok});
            reject_zero_steps(Error::Unsupported, [&] {
                (void)prepare::plan_managed(table, entry);
            }, name);
            reject_zero_steps(Error::Unsupported, [&] {
                (void)prepare::plan_host(table, entry, {});
            }, name);
        }
    }

    // 2. Public C ABI ncr_query (NCR_ApiR8) MUST execute OrdinaryControl cleanly and
    //    reject every lifetime entrypoint with NCR_UNSUPPORTED, 0 steps, 0 effects,
    //    leaving sentinel untouched and context healthy!
    const NCR_Api* base = nullptr;
    check(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR8), &base) == NCR_OK && base != nullptr,
          "ncr_query R8 failed");
    const auto* api8 = reinterpret_cast<const NCR_ApiR8*>(base);
    const auto& api3 = api8->base.base.base;
    const auto& api1 = api3.base;

    NCR_Handle ctx = 0;
    check(api1.base.create(&ctx) == NCR_OK && ctx != 0, "ncr create failed");

    NCR_Handle h_core = 0, h_rt = 0, h_col = 0, h_user = 0;
    check(api3.load_framework(ctx, ncr_bytes(core_bytes), &h_core) == NCR_OK && h_core != 0,
          "load_framework CoreLib failed");
    check(api3.load_framework(ctx, ncr_bytes(runtime_bytes), &h_rt) == NCR_OK && h_rt != 0,
          "load_framework System.Runtime failed");
    check(api3.load_framework(ctx, ncr_bytes(collections_bytes), &h_col) == NCR_OK && h_col != 0,
          "load_framework System.Collections failed");
    check(api1.load(ctx, ncr_bytes(fixture_pe), &h_user) == NCR_OK && h_user != 0,
          "load fixture PE failed");
    check(api1.seal(ctx) == NCR_OK, "seal failed");

    NCR_Handle m_ord = 0;
    check(api1.resolve(ctx, h_user, ncr_text(type_name), ncr_text("OrdinaryControl"),
                       ncr_text("i32(i32)"), &m_ord) == NCR_OK && m_ord != 0,
          "resolve OrdinaryControl failed");
    std::int32_t arg = 35;
    std::int32_t out = 0;
    check(api1.invoke_i32(ctx, m_ord, &arg, 1, &out) == NCR_OK && out == 42,
          "OrdinaryControl(35) != 42 on public ABI");

    constexpr std::int32_t sentinel = 0x13572468;
    for (const char* name : forbidden_methods) {
        NCR_Handle m_bad = 0;
        check(api1.resolve(ctx, h_user, ncr_text(type_name), ncr_text(name),
                           ncr_text("i32(i32)"), &m_bad) == NCR_OK && m_bad != 0,
              "resolve forbidden method failed");
        std::int32_t result = sentinel;
        std::int32_t input = 7;
        const auto status = api1.invoke_i32(ctx, m_bad, &input, 1, &result);
        check(status == NCR_UNSUPPORTED, "Public ABI did not reject lifetime method with NCR_UNSUPPORTED");
        check(result == sentinel, "Rejected public ABI invocation mutated result");

        NCR_FailureInfo info{};
        U32 needed = 0;
        check(api1.failure_info(NCR_FAILURE_VERSION, &info, sizeof(info), &needed) == NCR_OK,
              "failure_info read failed");
        check(info.status == NCR_UNSUPPORTED && info.stage == NCR_STAGE_PREPARE &&
              info.steps == 0 && info.effects == 0 &&
              info.health == NCR_HEALTH_HEALTHY && info.disposition == NCR_DISPOSITION_CONTINUE,
              "Public ABI failure_info violated zero-effect healthy contract");
    }

    // Context must remain healthy after all refused lifetime requests.
    arg = 100;
    out = 0;
    check(api1.invoke_i32(ctx, m_ord, &arg, 1, &out) == NCR_OK && out == 107,
          "OrdinaryControl(100) != 107 after refusals");
    check(api1.base.close(ctx) == NCR_OK, "ncr close failed");
}

void verify_optin_boundary_refusals(
    const BindingScope& scope,
    std::string_view type_name,
    const char* pinned_method,
    const std::vector<const char*>& wr_methods,
    const std::vector<const char*>& dep_cwt_methods) {
    InstantiationTable table(scope);
    const auto expect_reject = [&](const char* name, LifetimePlanOptions opts, const char* label) {
        const auto tok = scope.image(0).resolve_i32(type_name, name, "i32(i32)");
        const auto entry = table.entry({0, tok});
        reject_zero_steps(Error::Unsupported, [&] {
            (void)prepare::plan_managed_lifetime(table, entry, {}, {}, {}, opts);
        }, label);
    };

    // Pinned GCHandle MUST stay refused even with every opt-in experiment flag on.
    expect_reject(pinned_method, LifetimePlanOptions{false, false}, "pinned plain");
    expect_reject(pinned_method, LifetimePlanOptions{true, true}, "pinned experiments");

    // WeakReference & WeakReference<T> MUST stay refused unless BOTH com_absent & resource_key are on
    // (plain refuses ComInteropRequired; resource_key-only still refuses ComInteropRequired!).
    for (const char* name : wr_methods) {
        expect_reject(name, LifetimePlanOptions{false, false}, "WR plain");
        expect_reject(name, LifetimePlanOptions{true, false}, "WR without com_absent");
    }

    // DependentHandle & ConditionalWeakTable MUST stay refused unless resource_key_experiment is on
    // (plain and com_absent-only still honestly refuse 0x060039e8 PlatformEventTracing!).
    for (const char* name : dep_cwt_methods) {
        expect_reject(name, LifetimePlanOptions{false, false}, "Dep/CWT plain");
        expect_reject(name, LifetimePlanOptions{false, true}, "Dep/CWT without resource_key");
    }
}

void verify_type_confusion_rejected(const BindingScope& scope, std::string_view type_name,
                                    const char* method_name) {
    InstantiationTable table(scope);
    LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    vm::StaticState statics;
    runtime::ManagedServices services{table, layouts, heap, false, nullptr};
    runtime::FinalizerExecutor executor(services, statics);
    services.finalizers = &executor;

    const auto tok = scope.image(0).resolve_i32(type_name, method_name, "i32(i32)");
    const auto entry = table.entry({0, tok});
    const auto plan = prepare::plan_managed_lifetime(table, entry, {}, {}, {}, LifetimePlanOptions{false, false});
    const auto prog = runtime::compile_lifetime(plan, statics);
    register_plan_finalizers(table, heap, statics, plan, executor, LifetimePlanOptions{false, false});

    std::int32_t arg = 55;
    interp::Execution exec{500000};
    reject_code(Error::ManagedException, [&] {
        (void)runtime::invoke_calls(prog, statics, &arg, 1, exec, {}, nullptr, &services);
    }, method_name);
    executor.close();
}

void run_synthetic_suite(const std::vector<U8>& core_bytes,
                         const std::vector<U8>& runtime_bytes,
                         const std::vector<U8>& collections_bytes,
                         const FrameworkInput& core,
                         const FrameworkInput& runtime_in,
                         const FrameworkInput& collections) {
    const auto synth_pe = build_synthetic_lifetime_pe();
    const CliImage synth_img(view(synth_pe));
    const BindingScope scope({&synth_img, &core.image(), &runtime_in.image(), &collections.image()},
                             {&core, &runtime_in, &collections});
    constexpr std::string_view kType = "Nova.SynthLifetime.Cases";

    const std::vector<const char*> all_lifetime_methods = {
        "WeakGCHandleShortAndLong",
        "StrongGCHandleLifecycle",
        "ThrowCtorAndClone",
        "SuppressReRegisterWaitDirect",
        "WeakReferenceShortAndLong",
        "WeakReferenceGenericShortAndLong",
        "DependentHandleCycle",
        "CwtBasicCycleAndResize",
        "PinnedGCHandleDenied",
        "WeakHandleTypeConfusionDenied",
    };

    verify_default_and_public_abi_refusals(
        synth_pe, core_bytes, runtime_bytes, collections_bytes, scope, kType, all_lifetime_methods);
    verify_optin_boundary_refusals(
        scope, kType, "PinnedGCHandleDenied",
        {"WeakReferenceShortAndLong", "WeakReferenceGenericShortAndLong"},
        {"DependentHandleCycle", "CwtBasicCycleAndResize"});

    for (bool stress : {false, true}) {
        const auto mode_label = stress ? "stress" : "normal";
        const auto run_check = [&](const char* name, std::int32_t arg, std::int32_t expected,
                                   LifetimePlanOptions opts, U64 min_renewals = 0,
                                   bool require_zero_objects = false) {
            const auto res = run_lifetime_case(scope, kType, name, arg, opts, stress, true);
            if (res.value != expected) {
                std::fprintf(stderr, "Synth %s (%s): actual=%d expected=%d\n",
                             name, mode_label, res.value, expected);
                check(false, "Synthetic lifetime case mismatch");
            }
            check(res.remaining_handles == 0, "Leaked lifetime handle after final drain");
            if (require_zero_objects) {
                check(res.remaining_objects == 0, "Leaked managed heap object after final drain");
            }
            if (min_renewals > 0) {
                check(res.report.renewals >= min_renewals,
                      "Expected 2-stage Container::Finalize ReRegisterForFinalize");
            }
        };

        // Zero-experiment opt-in lifetime cases
        run_check("WeakGCHandleShortAndLong", 42, 1601, {false, false});
        run_check("StrongGCHandleLifecycle", 19, 15, {false, false});
        run_check("ThrowCtorAndClone", 77, 7, {false, false});
        run_check("SuppressReRegisterWaitDirect", 13, 322, {false, false});

        // Separate DESIGN-035 §6.3 experiment: resource_key_experiment ONLY (no COM flag!)
        run_check("DependentHandleCycle", 50, 11, {true, false});
        run_check("CwtBasicCycleAndResize", 7, 1110, {true, false}, /*min_renewals=*/2);

        // Separate DESIGN-035 §6.3 experiment: resource_key + com_absent
        run_check("WeakReferenceShortAndLong", 42, 171, {true, true}, 0, /*require_zero_objects=*/true);
        run_check("WeakReferenceGenericShortAndLong", 42, 131, {true, true}, 0, /*require_zero_objects=*/true);
    }

    verify_type_confusion_rejected(scope, kType, "WeakHandleTypeConfusionDenied");
    std::puts("Synthetic standalone CWT/WR/DH/GCHandle/GC lifetime suite OK (normal + stress GC)");
}

void run_roslyn_suite(const std::filesystem::path& fixture_path,
                      const std::vector<U8>& core_bytes,
                      const std::vector<U8>& runtime_bytes,
                      const std::vector<U8>& collections_bytes,
                      const FrameworkInput& core,
                      const FrameworkInput& runtime_in,
                      const FrameworkInput& collections) {
    const auto fixture_pe = read_file(fixture_path);
    const CliImage fixture_img(view(fixture_pe));
    const BindingScope scope({&fixture_img, &core.image(), &runtime_in.image(), &collections.image()},
                             {&core, &runtime_in, &collections});
    constexpr std::string_view kType = "Nova.LifetimeTests.CwtLifetimeCases";

    const std::vector<const char*> all_lifetime_methods = {
        "WeakGCHandleShortAndLong",
        "StrongGCHandleLifecycle",
        "ThrowingCtorAndClone",
        "SuppressReRegisterWaitDirect",
        "WeakReferenceShortAndLong",
        "WeakReferenceGenericShortAndLong",
        "DependentHandleOperations",
        "ConditionalWeakTableBasicAndCycle",
        "ConditionalWeakTableResizeAndFinalize",
        "PinnedGCHandleDenied",
        "WeakHandleTypeConfusionDenied",
        "StrongHandleTypeConfusionDenied",
    };

    verify_default_and_public_abi_refusals(
        fixture_pe, core_bytes, runtime_bytes, collections_bytes, scope, kType, all_lifetime_methods);
    verify_optin_boundary_refusals(
        scope, kType, "PinnedGCHandleDenied",
        {"WeakReferenceShortAndLong", "WeakReferenceGenericShortAndLong"},
        {"DependentHandleOperations", "ConditionalWeakTableBasicAndCycle",
         "ConditionalWeakTableResizeAndFinalize"});

    for (bool stress : {false, true}) {
        const auto mode_label = stress ? "stress" : "normal";
        const auto run_check = [&](const char* name, std::int32_t arg, std::int32_t expected,
                                   LifetimePlanOptions opts, bool require_zero_handles,
                                   bool require_renewal = false) {
            const auto res = run_lifetime_case(scope, kType, name, arg, opts, stress, true);
            if (res.value != expected) {
                std::fprintf(stderr, "Roslyn %s (%s): actual=%d expected=%d\n",
                             name, mode_label, res.value, expected);
                check(false, "Roslyn C# 14 lifetime case mismatch");
            }
            if (require_zero_handles) {
                check(res.remaining_handles == 0, "Leaked lifetime handle in Roslyn case");
            }
            if (require_renewal) {
                check(res.report.renewals > 0, "Expected 2-stage Container::Finalize renewal");
            }
        };

        // Zero-experiment opt-in lifetime cases (exact .NET 10.0.14 oracle parity)
        run_check("WeakGCHandleShortAndLong", 42, 100601, {false, false}, true);
        run_check("StrongGCHandleLifecycle", 19, 63, {false, false}, true);
        run_check("ThrowingCtorAndClone", 77, 7, {false, false}, true);
        run_check("SuppressReRegisterWaitDirect", 13, 322, {false, false}, true);

        // Experiment: resource_key_experiment ONLY (DependentHandle + ConditionalWeakTable)
        run_check("DependentHandleOperations", 50, 1163, {true, false}, true);
        run_check("ConditionalWeakTableBasicAndCycle", 7, 2047, {true, false}, true);
        run_check("ConditionalWeakTableResizeAndFinalize", 3, 11200, {true, false}, true, true);

        // Experiment: resource_key + com_absent (WeakReference + WeakReference<T> + B7)
        run_check("WeakReferenceShortAndLong", 42, 1711, {true, true}, true);
        run_check("WeakReferenceGenericShortAndLong", 42, 1311, {true, true}, true);
    }

    verify_type_confusion_rejected(scope, kType, "WeakHandleTypeConfusionDenied");
    verify_type_confusion_rejected(scope, kType, "StrongHandleTypeConfusionDenied");
    std::puts("Roslyn C# 14 CwtLifetimeCases.dll differential suite OK (normal + stress GC)");
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 2 || argc == 3,
              "Usage: kernel_cwt_lifetime <framework_dir> [CwtLifetimeCases.dll]");
        const std::filesystem::path fx(argv[1]);
        const auto core_bytes = read_file(fx / "System.Private.CoreLib.dll");
        const auto runtime_bytes = read_file(fx / "System.Runtime.dll");
        const auto collections_bytes = read_file(fx / "System.Collections.dll");

        const FrameworkInput core(view(core_bytes), "win-x64", FrameworkRole::CoreLib);
        const FrameworkInput runtime_in(view(runtime_bytes), "win-x64", FrameworkRole::Runtime);
        const FrameworkInput collections(view(collections_bytes), "win-x64", FrameworkRole::Collections);

        verify_descriptors_never_default_authorized();
        run_synthetic_suite(core_bytes, runtime_bytes, collections_bytes, core, runtime_in, collections);

        if (argc == 3) {
            run_roslyn_suite(argv[2], core_bytes, runtime_bytes, collections_bytes, core, runtime_in, collections);
        }

        std::puts("TASK-080 CWT/WR/DH/GCHandle/GC lifetime + ADR-0032 refusal verification OK");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "Failure: %s (code=%u tok=0x%08x il=0x%08x steps=%llu)\n",
                     failure.reason, static_cast<unsigned>(failure.code),
                     failure.token, failure.il_offset,
                     static_cast<unsigned long long>(failure.steps));
    } catch (const std::exception& e) {
        std::fprintf(stderr, "Error: %s\n", e.what());
    }
    return 1;
}
