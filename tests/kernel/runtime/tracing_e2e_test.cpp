#include <novaclr/api.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <vector>

namespace {

using U8 = std::uint8_t;
using U16 = std::uint16_t;
using U32 = std::uint32_t;
using U64 = std::uint64_t;

void check_impl(bool condition, const char* message, int line) {
    if (!condition) {
        std::fprintf(stderr, "tracing_e2e_test failure at line %d: %s\n", line, message);
        std::exit(1);
    }
}

#define CHECK(cond, msg) check_impl((cond), (msg), __LINE__)

std::vector<U8> read_file(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    const auto size = input.tellg();
    CHECK(size > 0 && size <= UINT32_MAX, "invalid input file size");
    std::vector<U8> data(static_cast<std::size_t>(size));
    input.seekg(0);
    input.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(size));
    CHECK(input.good(), "failed to read file");
    return data;
}

NCR_Bytes ncr_text(std::string_view s) {
    return {reinterpret_cast<const U8*>(s.data()), static_cast<U32>(s.size())};
}

NCR_Bytes ncr_bytes(const std::vector<U8>& v) {
    return {v.data(), static_cast<U32>(v.size())};
}

// ---------------------------------------------------------------------------
// Minimal self-contained ECMA-335 PE32+ fixture defining a real user
// EventSource subclass with i32, i64, string, oversized-string, Dispose,
// Finalize, and ConstructionException probes bound to .NET 10.0.14 CoreLib.
// ---------------------------------------------------------------------------
void put_u16(std::vector<U8>& out, U16 v) {
    out.push_back(static_cast<U8>(v & 0xffu));
    out.push_back(static_cast<U8>((v >> 8) & 0xffu));
}

void put_u32(std::vector<U8>& out, U32 v) {
    for (U32 i = 0; i < 4; ++i) {
        out.push_back(static_cast<U8>((v >> (8 * i)) & 0xffu));
    }
}

void put_u64(std::vector<U8>& out, U64 v) {
    for (U32 i = 0; i < 8; ++i) {
        out.push_back(static_cast<U8>((v >> (8 * i)) & 0xffu));
    }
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

U32 tdor_typeref(U32 tok) { return ((tok & 0x00ffffffu) << 2) | 1u; }
U16 mrp_typeref(U32 tok) { return static_cast<U16>(((tok & 0x00ffffffu) << 3) | 1u); }

struct Il {
    std::vector<U8> b;
    void op(U8 code) { b.push_back(code); }
    void tok(U8 code, U32 token) { op(code); put_u32(b, token); }
    void i32(std::int32_t v) {
        if (v >= 0 && v <= 8) {
            op(static_cast<U8>(0x16u + static_cast<U32>(v)));
        } else if (v == -1) {
            op(0x15u);
        } else if (v >= -128 && v <= 127) {
            op(0x1fu);
            b.push_back(static_cast<U8>(static_cast<std::int8_t>(v)));
        } else {
            op(0x20u);
            put_u32(b, static_cast<U32>(v));
        }
    }
    void i64(std::int64_t v) {
        op(0x21u);
        put_u64(b, static_cast<U64>(v));
    }
    U32 br_s(U8 code) {
        op(code);
        const auto pos = static_cast<U32>(b.size());
        b.push_back(0);
        return pos;
    }
    void patch_s(U32 pos) {
        const auto diff = static_cast<std::int32_t>(b.size()) - static_cast<std::int32_t>(pos + 1);
        CHECK(diff >= -128 && diff <= 127, "short branch overflow");
        b[pos] = static_cast<U8>(static_cast<std::int8_t>(diff));
    }
    void ldarg0() { op(0x02); }
    void ldarg1() { op(0x03); }
    void ldarg2() { op(0x04); }
    void ldarg3() { op(0x05); }
    void ldloc(U8 i) { if (i < 4) op(static_cast<U8>(0x06 + i)); else { op(0x11); b.push_back(i); } }
    void stloc(U8 i) { if (i < 4) op(static_cast<U8>(0x0a + i)); else { op(0x13); b.push_back(i); } }
    void ldnull() { op(0x14); }
    void pop() { op(0x26); }
    void ret() { op(0x2a); }
    void add() { op(0x58); }
    void mul() { op(0x5a); }
    void bit_or() { op(0x60); }
    void call(U32 t) { tok(0x28, t); }
    void callvirt(U32 t) { tok(0x6f, t); }
    void newobj(U32 t) { tok(0x73, t); }
    void ldstr(U32 t) { tok(0x72, t); }
    void ldsfld(U32 t) { tok(0x7e, t); }
    void stsfld(U32 t) { tok(0x80, t); }
};

struct SyntheticPe {
    std::vector<U8> strings{0};
    std::vector<U8> blobs{0};
    std::vector<U8> us{0};
    std::vector<U8> guids;

    struct TypeRefRow { U16 scope; U16 name; U16 ns; };
    struct TypeDefRow { U32 flags; U16 name; U16 ns; U16 extends_tok; U16 field_list; U16 method_list; };
    struct FieldRow { U16 flags; U16 name; U16 sig; };
    struct MethodRow { U16 impl; U16 flags; U16 name; U16 sig; std::vector<U8> il; U16 max_stack; U32 local_sig; };
    struct MemberRefRow { U16 parent; U16 name; U16 sig; };
    struct StandAloneSigRow { U16 sig; };

    std::vector<TypeRefRow> type_refs;
    std::vector<TypeDefRow> type_defs;
    std::vector<FieldRow> fields;
    std::vector<MethodRow> methods;
    std::vector<MemberRefRow> member_refs;
    std::vector<StandAloneSigRow> standalone_sigs;

    SyntheticPe() {
        guids.resize(16, 0x44);
        type_defs.push_back({0x00000000u, add_str("<Module>"), add_str(""), 0, 1, 1});
    }

    U16 add_str(std::string_view s) {
        const auto off = static_cast<U16>(strings.size());
        strings.insert(strings.end(), s.begin(), s.end());
        strings.push_back(0);
        return off;
    }

    U16 add_blob(const std::vector<U8>& data) {
        const auto off = static_cast<U16>(blobs.size());
        put_compressed(blobs, static_cast<U32>(data.size()));
        blobs.insert(blobs.end(), data.begin(), data.end());
        return off;
    }

    U32 add_us(std::string_view ascii) {
        const auto off = static_cast<U32>(us.size());
        const U32 byte_len = static_cast<U32>(ascii.size() * 2 + 1);
        put_compressed(us, byte_len);
        U8 flag = 0;
        for (char c : ascii) {
            const auto u = static_cast<U8>(c);
            if ((u >= 1 && u <= 8) || (u >= 14 && u <= 31) || u == 39 || u == 45 || u >= 127) {
                flag = 1;
            }
            us.push_back(u);
            us.push_back(0);
        }
        us.push_back(flag);
        return 0x70000000u | off;
    }

    U32 add_typeref(std::string_view ns, std::string_view name) {
        // ResolutionScope = AssemblyRef #1 -> coded index (1 << 2) | 2 = 6
        type_refs.push_back({6, add_str(name), add_str(ns)});
        return 0x01000000u | static_cast<U32>(type_refs.size());
    }

    U32 add_memberref(U32 typeref_tok, std::string_view name, const std::vector<U8>& sig) {
        member_refs.push_back({mrp_typeref(typeref_tok), add_str(name), add_blob(sig)});
        return 0x0a000000u | static_cast<U32>(member_refs.size());
    }

    U32 add_local_sig(const std::vector<U8>& sig) {
        standalone_sigs.push_back({add_blob(sig)});
        return 0x11000000u | static_cast<U32>(standalone_sigs.size());
    }

    U32 begin_type(U32 flags, std::string_view ns, std::string_view name, U32 extends_coded) {
        type_defs.push_back({
            flags, add_str(name), add_str(ns), static_cast<U16>(extends_coded),
            static_cast<U16>(fields.size() + 1), static_cast<U16>(methods.size() + 1)
        });
        return 0x02000000u | static_cast<U32>(type_defs.size());
    }

    U32 add_field(U16 flags, std::string_view name, const std::vector<U8>& sig) {
        fields.push_back({flags, add_str(name), add_blob(sig)});
        return 0x04000000u | static_cast<U32>(fields.size());
    }

    U32 add_method(U16 flags, std::string_view name, const std::vector<U8>& sig,
                   const std::vector<U8>& il, U16 max_stack = 8, U32 local_sig = 0) {
        methods.push_back({0, flags, add_str(name), add_blob(sig), il, max_stack, local_sig});
        return 0x06000000u | static_cast<U32>(methods.size());
    }

    std::vector<U8> emit() {
        auto pad4 = [](std::vector<U8>& v) {
            while (v.size() % 4 != 0) v.push_back(0);
        };
        pad4(strings); pad4(blobs); pad4(us); pad4(guids);

        const U32 text_rva = 0x2000u;
        const U32 text_raw = 0x200u;
        std::vector<U8> text(72, 0);

        std::vector<U32> method_rvas;
        method_rvas.reserve(methods.size());
        for (const auto& m : methods) {
            pad4(text);
            method_rvas.push_back(text_rva + static_cast<U32>(text.size()));
            if (m.local_sig == 0 && m.il.size() < 64 && m.max_stack <= 8) {
                text.push_back(static_cast<U8>((static_cast<U32>(m.il.size()) << 2) | 2u));
            } else {
                put_u16(text, 0x3013u);
                put_u16(text, m.max_stack);
                put_u32(text, static_cast<U32>(m.il.size()));
                put_u32(text, m.local_sig);
            }
            text.insert(text.end(), m.il.begin(), m.il.end());
        }

        std::vector<U8> tilde;
        put_u32(tilde, 0);
        tilde.push_back(2); tilde.push_back(0); tilde.push_back(0); tilde.push_back(1);
        U64 valid = (1ull << 0) | (1ull << 1) | (1ull << 2) | (1ull << 6) | (1ull << 10) |
                    (1ull << 32) | (1ull << 35);
        if (!fields.empty()) valid |= (1ull << 4);
        if (!standalone_sigs.empty()) valid |= (1ull << 17);
        put_u64(tilde, valid);
        put_u64(tilde, 0);

        put_u32(tilde, 1);
        put_u32(tilde, static_cast<U32>(type_refs.size()));
        put_u32(tilde, static_cast<U32>(type_defs.size()));
        if (!fields.empty()) put_u32(tilde, static_cast<U32>(fields.size()));
        put_u32(tilde, static_cast<U32>(methods.size()));
        put_u32(tilde, static_cast<U32>(member_refs.size()));
        if (!standalone_sigs.empty()) put_u32(tilde, static_cast<U32>(standalone_sigs.size()));
        put_u32(tilde, 1);
        put_u32(tilde, 1);

        put_u16(tilde, 0);
        put_u16(tilde, add_str("TracingE2eFixture.dll"));
        put_u16(tilde, 1); put_u16(tilde, 0); put_u16(tilde, 0);
        for (const auto& r : type_refs) { put_u16(tilde, r.scope); put_u16(tilde, r.name); put_u16(tilde, r.ns); }
        for (const auto& t : type_defs) {
            put_u32(tilde, t.flags); put_u16(tilde, t.name); put_u16(tilde, t.ns);
            put_u16(tilde, t.extends_tok); put_u16(tilde, t.field_list); put_u16(tilde, t.method_list);
        }
        for (const auto& f : fields) { put_u16(tilde, f.flags); put_u16(tilde, f.name); put_u16(tilde, f.sig); }
        for (std::size_t i = 0; i < methods.size(); ++i) {
            put_u32(tilde, method_rvas[i]); put_u16(tilde, methods[i].impl);
            put_u16(tilde, methods[i].flags); put_u16(tilde, methods[i].name);
            put_u16(tilde, methods[i].sig); put_u16(tilde, 1);
        }
        for (const auto& mr : member_refs) { put_u16(tilde, mr.parent); put_u16(tilde, mr.name); put_u16(tilde, mr.sig); }
        for (const auto& s : standalone_sigs) { put_u16(tilde, s.sig); }
        put_u32(tilde, 0x8004u); put_u16(tilde, 1); put_u16(tilde, 0); put_u16(tilde, 0); put_u16(tilde, 0);
        put_u32(tilde, 0); put_u16(tilde, 0); put_u16(tilde, add_str("TracingE2eFixture")); put_u16(tilde, 0);
        const U16 core_pkt = add_blob({0x7cu, 0xecu, 0x85u, 0xd7u, 0xbeu, 0xa7u, 0x79u, 0x8eu});
        put_u16(tilde, 10); put_u16(tilde, 0); put_u16(tilde, 0); put_u16(tilde, 0);
        put_u32(tilde, 0); put_u16(tilde, core_pkt); put_u16(tilde, add_str("System.Private.CoreLib")); put_u16(tilde, 0); put_u16(tilde, 0);
        pad4(strings); pad4(blobs); pad4(tilde);

        std::vector<U8> meta;
        put_u32(meta, 0x424a5342u);
        put_u16(meta, 1); put_u16(meta, 1); put_u32(meta, 0);
        put_u32(meta, 12);
        const char ver[12] = "v4.0.30319\0";
        meta.insert(meta.end(), ver, ver + 12);
        put_u16(meta, 0); put_u16(meta, 5);
        struct StreamInfo { const char* name; const std::vector<U8>* data; };
        const StreamInfo streams[5] = {{"#~", &tilde}, {"#Strings", &strings}, {"#US", &us}, {"#GUID", &guids}, {"#Blob", &blobs}};
        U32 header_end = static_cast<U32>(meta.size());
        for (const auto& s : streams) {
            U32 nlen = (static_cast<U32>(std::strlen(s.name) + 1) + 3u) & ~3u;
            header_end += 8u + nlen;
        }
        U32 cur_off = header_end;
        for (const auto& s : streams) {
            put_u32(meta, cur_off); put_u32(meta, static_cast<U32>(s.data->size()));
            meta.insert(meta.end(), s.name, s.name + std::strlen(s.name) + 1);
            pad4(meta);
            cur_off += static_cast<U32>(s.data->size());
        }
        for (const auto& s : streams) meta.insert(meta.end(), s.data->begin(), s.data->end());

        pad4(text);
        const U32 meta_rva = text_rva + static_cast<U32>(text.size());
        const U32 meta_size = static_cast<U32>(meta.size());
        text.insert(text.end(), meta.begin(), meta.end());

        auto patch_u32 = [&](std::size_t off, U32 val) { for (U32 i = 0; i < 4; ++i) text[off + i] = static_cast<U8>(val >> (8 * i)); };
        auto patch_u16 = [&](std::size_t off, U16 val) { text[off] = static_cast<U8>(val); text[off + 1] = static_cast<U8>(val >> 8); };
        patch_u32(0, 72); patch_u16(4, 2); patch_u16(6, 5);
        patch_u32(8, meta_rva); patch_u32(12, meta_size); patch_u32(16, 1);

        const U32 text_vsize = static_cast<U32>(text.size());
        const U32 text_raw_size = (text_vsize + 0x1ffu) & ~0x1ffu;
        const U32 image_size = 0x2000u + ((text_vsize + 0xfffu) & ~0xfffu);

        std::vector<U8> pe(text_raw + text_raw_size, 0);
        auto w16 = [&](std::size_t o, U16 v) { pe[o] = static_cast<U8>(v); pe[o + 1] = static_cast<U8>(v >> 8); };
        auto w32 = [&](std::size_t o, U32 v) { for (U32 i = 0; i < 4; ++i) pe[o + i] = static_cast<U8>(v >> (8 * i)); };
        auto w64 = [&](std::size_t o, U64 v) { for (U32 i = 0; i < 8; ++i) pe[o + i] = static_cast<U8>(v >> (8 * i)); };
        pe[0] = 'M'; pe[1] = 'Z'; w32(0x3c, 0x80); pe[0x80] = 'P'; pe[0x81] = 'E';
        w16(0x84, 0x8664u); w16(0x86, 1); w16(0x94, 0xf0u); w16(0x96, 0x2022u);
        w16(0x98, 0x020bu); w32(0x98 + 4, text_raw_size); w64(0x98 + 24, 0x180000000ull);
        w32(0x98 + 32, 0x1000u); w32(0x98 + 36, 0x200u);
        w16(0x98 + 40, 6); w16(0x98 + 48, 6); w32(0x98 + 56, image_size); w32(0x98 + 60, text_raw);
        w16(0x98 + 68, 3); w32(0x98 + 108, 16);
        w32(0x98 + 112 + 14 * 8, text_rva); w32(0x98 + 112 + 14 * 8 + 4, 72);
        std::memcpy(pe.data() + 0x188, ".text", 5);
        w32(0x188 + 8, text_vsize); w32(0x188 + 12, text_rva);
        w32(0x188 + 16, text_raw_size); w32(0x188 + 20, text_raw); w32(0x188 + 36, 0x60000020u);
        std::memcpy(pe.data() + text_raw, text.data(), text.size());
        return pe;
    }
};

std::vector<U8> build_e2e_fixture() {
    SyntheticPe pe;
    const U32 tr_obj = pe.add_typeref("System", "Object");
    const U32 tr_es = pe.add_typeref("System.Diagnostics.Tracing", "EventSource");
    const U32 tr_ex = pe.add_typeref("System", "Exception");

    auto encode_tdor = [](std::vector<U8>& sig, U8 elem, U32 tdor) {
        sig.push_back(elem);
        put_compressed(sig, tdor);
    };

    const U32 mr_es_ctor_str = pe.add_memberref(tr_es, ".ctor", {0x20, 0x01, 0x01, 0x0e});
    const U32 mr_es_dispose = pe.add_memberref(tr_es, "Dispose", {0x20, 0x00, 0x01});
    const U32 mr_es_is_en = pe.add_memberref(tr_es, "IsEnabled", {0x20, 0x00, 0x02});
    const U32 mr_es_write_i32 = pe.add_memberref(tr_es, "WriteEvent", {0x20, 0x02, 0x01, 0x08, 0x08});
    const U32 mr_es_write_i64 = pe.add_memberref(tr_es, "WriteEvent", {0x20, 0x02, 0x01, 0x08, 0x0a});
    const U32 mr_es_write_str = pe.add_memberref(tr_es, "WriteEvent", {0x20, 0x02, 0x01, 0x08, 0x0e});
    std::vector<U8> sig_get_cex = {0x20, 0x00};
    encode_tdor(sig_get_cex, 0x12, tdor_typeref(tr_ex));
    const U32 mr_es_get_cex = pe.add_memberref(tr_es, "get_ConstructionException", sig_get_cex);

    // TypeDef #2: Test.DualSource : EventSource
    const U32 td_src = pe.begin_type(0x00100001u, "Test", "DualSource", tdor_typeref(tr_es));
    std::vector<U8> f_src_sig = {0x06, 0x12};
    put_compressed(f_src_sig, ((td_src & 0x00ffffffu) << 2) | 0u);
    const U32 f_active = pe.add_field(0x0016u, "Active", f_src_sig);

    Il il_ctor;
    il_ctor.ldarg0(); il_ctor.ldarg1(); il_ctor.call(mr_es_ctor_str); il_ctor.ret();
    const U32 m_ctor = pe.add_method(0x1886u, ".ctor", {0x20, 0x01, 0x01, 0x0e}, il_ctor.b);

    Il il_i32;
    il_i32.ldarg0(); il_i32.ldarg1(); il_i32.ldarg2(); il_i32.call(mr_es_write_i32); il_i32.ret();
    const U32 m_emit_i32 = pe.add_method(0x0086u, "EmitI32", {0x20, 0x02, 0x01, 0x08, 0x08}, il_i32.b);

    Il il_i64;
    il_i64.ldarg0(); il_i64.ldarg1(); il_i64.ldarg2(); il_i64.call(mr_es_write_i64); il_i64.ret();
    const U32 m_emit_i64 = pe.add_method(0x0086u, "EmitI64", {0x20, 0x02, 0x01, 0x08, 0x0a}, il_i64.b);

    Il il_str;
    il_str.ldarg0(); il_str.ldarg1(); il_str.ldarg2(); il_str.call(mr_es_write_str); il_str.ret();
    const U32 m_emit_str = pe.add_method(0x0086u, "EmitStr", {0x20, 0x02, 0x01, 0x08, 0x0e}, il_str.b);

    // TypeDef #3: Test.Runner : System.Object
    pe.begin_type(0x00100001u, "Test", "Runner", tdor_typeref(tr_obj));
    const U32 us_arraypool_name = pe.add_us("System.Buffers.ArrayPoolEventSource");
    const U32 us_small = pe.add_us("ok-utf8");
    const std::string big(200, 'Z');
    const U32 us_oversized = pe.add_us(big);

    std::vector<U8> loc_src_sig = {0x07, 0x01, 0x12};
    put_compressed(loc_src_sig, ((td_src & 0x00ffffffu) << 2) | 0u);
    const U32 ls_src = pe.add_local_sig(loc_src_sig);

    // Create(): returns 1 if ConstructionException == null, else 0
    {
        Il il;
        il.ldstr(us_arraypool_name);
        il.newobj(m_ctor);
        il.stsfld(f_active);
        il.ldsfld(f_active);
        il.call(mr_es_get_cex);
        const U32 br_ex = il.br_s(0x2du);
        il.i32(1);
        il.ret();
        il.patch_s(br_ex);
        il.i32(0);
        il.ret();
        pe.add_method(0x0096u, "Create", {0x00, 0x00, 0x08}, il.b);
    }

    // EmitAll(int32 val): emits i32, i64, small UTF-8; returns IsEnabled()
    {
        Il il;
        il.ldsfld(f_active); il.i32(10); il.ldarg0(); il.call(m_emit_i32);
        il.ldsfld(f_active); il.i32(11); il.i64(0x1122334455667788ll); il.call(m_emit_i64);
        il.ldsfld(f_active); il.i32(12); il.ldstr(us_small); il.call(m_emit_str);
        il.ldsfld(f_active); il.call(mr_es_is_en);
        il.ret();
        pe.add_method(0x0096u, "EmitAll", {0x00, 0x01, 0x08, 0x08}, il.b);
    }

    // EmitOversized(): emits 200-byte string (triggers NCR_LIMIT_EXCEEDED when max_transfer_bytes < 200)
    {
        Il il;
        il.ldsfld(f_active); il.i32(13); il.ldstr(us_oversized); il.call(m_emit_str);
        il.i32(1);
        il.ret();
        pe.add_method(0x0096u, "EmitOversized", {0x00, 0x00, 0x08}, il.b);
    }

    // DisposeTwice(): disposes twice, returns IsEnabled() ? 1 : 0
    {
        Il il;
        il.ldsfld(f_active); il.callvirt(mr_es_dispose);
        il.ldsfld(f_active); il.callvirt(mr_es_dispose);
        il.ldsfld(f_active); il.call(mr_es_is_en);
        il.ldnull(); il.stsfld(f_active);
        il.ret();
        pe.add_method(0x0096u, "DisposeTwice", {0x00, 0x00, 0x08}, il.b);
    }

    // CreateExpectCex(): returns 1 if ConstructionException != null
    {
        Il il;
        il.ldstr(us_arraypool_name);
        il.newobj(m_ctor);
        il.stloc(0);
        il.ldloc(0);
        il.call(mr_es_get_cex);
        const U32 br_null = il.br_s(0x2cu);
        il.i32(1);
        il.ret();
        il.patch_s(br_null);
        il.i32(0);
        il.ret();
        pe.add_method(0x0096u, "CreateExpectCex", {0x00, 0x00, 0x08}, il.b, 8, ls_src);
    }

    return pe.emit();
}

// ---------------------------------------------------------------------------
// Deterministic Controlled Tracing Provider (LOCAL or EXTERNAL, ETW / Dual)
// ---------------------------------------------------------------------------
struct CapturedEvent {
    U64 native_handle = 0;
    U32 event_id = 0;
    U32 arg_count = 0;
    U64 scalar_args[8]{};
    U8 arg_kinds[8]{};
    std::string payload;
};

struct ControlledHost {
    struct Entry {
        U32 kind = 0;
        U64 reg_id = 0;
        bool revoked = false;
        bool quiescent = false;
        bool released = false;
        U32 release_reason = 0xffffffffu;
        std::vector<U8> guid;
        std::string name;
        std::vector<U8> metadata;
    };

    std::mutex mu;
    std::unordered_map<U64, Entry> entries;
    U64 next_handle = 100;
    const NCR_TracingHostGate* gate = nullptr;
    std::vector<U64> registered_handles;
    std::vector<CapturedEvent> events;

    U32 register_calls = 0;
    U32 metadata_calls = 0;
    U32 revoke_calls = 0;
    U32 poll_calls = 0;
    U32 release_calls = 0;

    // Knobs
    U32 quiescence_mode = NCR_TRACE_QUIESCENCE_LOCAL;
    U32 provider_mask = NCR_TRACE_PROVIDER_ETW | NCR_TRACE_PROVIDER_EVENTPIPE;
    U32 max_transfer_bytes = 4096;
    U32 fail_kind = 0;
    bool return_zero_handle_ok = false;
    bool auto_quiescent_on_revoke = true;
    U32 poll_fail_count = 0;
    U32 forced_release_outcome = NCR_TRACE_OUTCOME_COMPLETED;

    static NCR_Status NCR_CALL on_register(void* user, U32 kind, const U8* guid,
                                           const U8* name, U32 name_size,
                                           const NCR_TracingHostGate* gate,
                                           U64 reg_id, U64* out_handle) {
        auto* h = static_cast<ControlledHost*>(user);
        std::lock_guard<std::mutex> lock(h->mu);
        ++h->register_calls;
        h->gate = gate;
        if (h->return_zero_handle_ok) {
            *out_handle = 0;
            return NCR_OK;
        }
        if (h->fail_kind != 0 && kind == h->fail_kind) {
            return NCR_INTERNAL_ERROR;
        }
        const U64 hid = h->next_handle++;
        Entry e{};
        e.kind = kind;
        e.reg_id = reg_id;
        if (guid) e.guid.assign(guid, guid + 16);
        if (name && name_size) e.name.assign(reinterpret_cast<const char*>(name), name_size);
        h->entries.emplace(hid, std::move(e));
        h->registered_handles.push_back(hid);
        *out_handle = hid;
        return NCR_OK;
    }

    static NCR_Status NCR_CALL on_set_metadata(void* user, U64 hid, U32 info_class,
                                               const U8* data, U32 data_size) {
        auto* h = static_cast<ControlledHost*>(user);
        std::lock_guard<std::mutex> lock(h->mu);
        ++h->metadata_calls;
        CHECK(info_class == NCR_TRACE_INFO_SET_TRAITS, "expected SetTraits info_class");
        auto it = h->entries.find(hid);
        if (it == h->entries.end()) return NCR_STALE_HANDLE;
        if (data && data_size) it->second.metadata.assign(data, data + data_size);
        return NCR_OK;
    }

    static void NCR_CALL on_revoke(void* user, U64 hid, U32 reason) {
        auto* h = static_cast<ControlledHost*>(user);
        std::lock_guard<std::mutex> lock(h->mu);
        ++h->revoke_calls;
        auto it = h->entries.find(hid);
        if (it != h->entries.end()) {
            it->second.revoked = true;
            it->second.release_reason = reason;
            if (h->auto_quiescent_on_revoke) {
                it->second.quiescent = true;
            }
        }
    }

    static NCR_Status NCR_CALL on_poll(void* user, U64 hid, U32* quiescent) {
        auto* h = static_cast<ControlledHost*>(user);
        std::lock_guard<std::mutex> lock(h->mu);
        ++h->poll_calls;
        if (h->poll_fail_count > 0) {
            --h->poll_fail_count;
            *quiescent = 1u;  // MUST be ignored when status != NCR_OK!
            return NCR_INTERNAL_ERROR;
        }
        auto it = h->entries.find(hid);
        if (it == h->entries.end()) return NCR_STALE_HANDLE;
        *quiescent = it->second.quiescent ? 1u : 0u;
        return NCR_OK;
    }

    static NCR_Status NCR_CALL on_release(void* user, U64 hid, U32 reason, U32* outcome) {
        auto* h = static_cast<ControlledHost*>(user);
        std::lock_guard<std::mutex> lock(h->mu);
        ++h->release_calls;
        auto it = h->entries.find(hid);
        if (it != h->entries.end()) {
            CHECK(!it->second.released, "DOUBLE RELEASE DETECTED!");
            it->second.released = true;
            it->second.release_reason = reason;
        }
        *outcome = h->forced_release_outcome;
        return NCR_OK;
    }

    static NCR_Status NCR_CALL on_write(void* user, U64 hid, const NCR_TraceEvent* evt,
                                        const U8* payload, U32 payload_size) {
        auto* h = static_cast<ControlledHost*>(user);
        std::lock_guard<std::mutex> lock(h->mu);
        CHECK(evt != nullptr && evt->reserved == 0, "invalid NCR_TraceEvent");
        for (U32 i = evt->arg_count; i < NCR_TRACE_EVENT_MAX_ARGS; ++i) {
            CHECK(evt->arg_kinds[i] == NCR_TRACE_ARG_NONE && evt->scalar_args[i] == 0,
                  "unused NCR_TraceEvent slots must be zeroed");
        }
        CapturedEvent cap{};
        cap.native_handle = hid;
        cap.event_id = evt->event_id;
        cap.arg_count = evt->arg_count;
        std::memcpy(cap.scalar_args, evt->scalar_args, sizeof(cap.scalar_args));
        std::memcpy(cap.arg_kinds, evt->arg_kinds, sizeof(cap.arg_kinds));
        if (payload && payload_size) {
            cap.payload.assign(reinterpret_cast<const char*>(payload), payload_size);
        }
        h->events.push_back(std::move(cap));
        return NCR_OK;
    }

    NCR_TracingProvider provider() {
        NCR_TracingProvider p{};
        p.version = NCR_TRACING_PROVIDER_VERSION;
        p.size = sizeof(NCR_TracingProvider);
        p.quiescence_mode = quiescence_mode;
        p.max_transfer_bytes = max_transfer_bytes;
        p.provider_mask = provider_mask;
        p.reserved = 0;
        p.user = this;
        p.register_source = &on_register;
        p.set_metadata = &on_set_metadata;
        p.revoke_source = &on_revoke;
        p.poll_quiescent = (quiescence_mode == NCR_TRACE_QUIESCENCE_EXTERNAL) ? &on_poll : nullptr;
        p.release_source = &on_release;
        p.write_event = &on_write;
        return p;
    }
};

struct TestCtx {
    const NCR_ApiR9* api = nullptr;
    NCR_Handle ctx = 0;
    NCR_Handle fx = 0;
    NCR_Handle img = 0;

    const NCR_Api& r0() const { return api->base.base.base.base.base.base; }
    const NCR_ApiR1& r1() const { return api->base.base.base.base.base; }
    const NCR_ApiR3& r3() const { return api->base.base.base.base; }
    const NCR_ApiR7& r7() const { return api->base.base; }

    void open(const NCR_ApiR9* r9, const std::vector<U8>& corelib, const std::vector<U8>& fixture) {
        api = r9;
        CHECK(r0().create(&ctx) == NCR_OK, "create failed");
        CHECK(r3().load_framework(ctx, ncr_bytes(corelib), &fx) == NCR_OK, "load_framework failed");
        CHECK(r1().load(ctx, ncr_bytes(fixture), &img) == NCR_OK, "load fixture failed");
    }

    void seal_c2(ControlledHost& host, U32 max_resources = 16) {
        NCR_Profile prof{};
        prof.version = NCR_PROFILE_VERSION;
        prof.size = sizeof(NCR_Profile);
        prof.capabilities = NCR_CAP_RUNTIME_LIFETIME | NCR_CAP_PLATFORM_EVENT_TRACING;
        prof.max_resources = max_resources;
        const NCR_TracingProvider tp = host.provider();
        CHECK(api->seal_profile(ctx, &prof, &tp) == NCR_OK, "seal_profile C2 failed");
    }

    NCR_Handle resolve_i32(std::string_view m, std::string_view sig) const {
        NCR_Handle h = 0;
        CHECK(r1().resolve(ctx, img, ncr_text("Test.Runner"), ncr_text(m), ncr_text(sig), &h) == NCR_OK,
              "resolve failed");
        return h;
    }

    NCR_CloseReport close_profiled() {
        CHECK(r7().request_close(ctx) == NCR_OK, "request_close failed");
        NCR_CloseReport rep{};
        for (int iter = 0; iter < 200; ++iter) {
            NCR_AsyncProgress prog{};
            U32 needed = 0;
            CHECK(r7().advance(ctx, &prog, &rep, sizeof(rep), &needed) == NCR_OK, "advance failed");
            if (prog.event == NCR_EVENT_CLOSED) {
                ctx = 0;
                return rep;
            }
            CHECK(prog.event == NCR_EVENT_PENDING, "expected PENDING");
        }
        CHECK(false, "close_profiled did not reach CLOSED");
        return rep;
    }
};

void test_dual_provider_and_gate_controls(const NCR_ApiR9* api, const std::vector<U8>& corelib,
                                          const std::vector<U8>& fixture) {
    ControlledHost host;
    host.quiescence_mode = NCR_TRACE_QUIESCENCE_LOCAL;
    host.provider_mask = NCR_TRACE_PROVIDER_ETW | NCR_TRACE_PROVIDER_EVENTPIPE;

    TestCtx tc;
    tc.open(api, corelib, fixture);
    tc.seal_c2(host);

    const NCR_Handle m_create = tc.resolve_i32("Create", "i32()");
    const NCR_Handle m_emit = tc.resolve_i32("EmitAll", "i32(i32)");
    const NCR_Handle m_dispose = tc.resolve_i32("DisposeTwice", "i32()");

    std::int32_t out = 0;
    const NCR_Status st_create = tc.r1().invoke_i32(tc.ctx, m_create, nullptr, 0, &out);
    if (st_create != NCR_OK || out != 1) {
        U8 diag[512]{};
        U32 diag_len = 0;
        tc.r0().diagnostic(diag, sizeof(diag), &diag_len);
        NCR_FailureInfo fi{};
        U32 fi_len = 0;
        tc.r1().failure_info(NCR_FAILURE_VERSION, &fi, sizeof(fi), &fi_len);
        std::fprintf(stderr, "dual-provider Create: st=%d out=%d stage=%u tok=0x%08x il=0x%x diag=%s\n",
                     static_cast<int>(st_create), out, fi.stage, fi.token, fi.il_offset,
                     reinterpret_cast<const char*>(diag));
    }
    CHECK(st_create == NCR_OK && out == 1, "dual-provider Create failed");
    CHECK(host.register_calls == 2, "expected ETW + EventPipe registrations");
    CHECK(host.metadata_calls == 1, "expected 1 SetInformation on ETW");

    // Verify exact RFC-4122 v5 GUID for "System.Buffers.ArrayPoolEventSource":
    // 0866b2b8-5cef-5db9-2612-0c0ffd814a44
    const U8 expected_guid[16] = {
        0xb8, 0xb2, 0x66, 0x08, 0xef, 0x5c, 0xb9, 0x5d,
        0x26, 0x12, 0x0c, 0x0f, 0xfd, 0x81, 0x4a, 0x44
    };
    const U64 h_etw = host.registered_handles[0];
    const U64 h_ep = host.registered_handles[1];
    CHECK(host.entries[h_etw].kind == NCR_TRACE_PROVIDER_ETW &&
          host.entries[h_ep].kind == NCR_TRACE_PROVIDER_EVENTPIPE,
          "provider kinds mismatch");
    CHECK(host.entries[h_etw].guid.size() == 16 &&
          std::memcmp(host.entries[h_etw].guid.data(), expected_guid, 16) == 0,
          "RFC-4122 v5 GUID for ArrayPoolEventSource mismatch");
    // Verify bit-exact 38-byte TraceLogging ProviderMetadata matching CoreLib I_00245B68:
    // [uint16 LE = 38] "System.Buffers.ArrayPoolEventSource\0"
    const std::string expected_meta_name = "System.Buffers.ArrayPoolEventSource";
    const auto& meta = host.entries[h_etw].metadata;
    CHECK(meta.size() == 38u && meta[0] == 0x26u && meta[1] == 0x00u &&
          meta[37] == 0x00u &&
          std::memcmp(meta.data() + 2, expected_meta_name.data(), expected_meta_name.size()) == 0,
          "ProviderMetadata bytes mismatch CoreLib I_00245B68");

    // Exhaustive NCR_TracingHostGate negative & positive controls
    const NCR_TracingHostGate* gate = host.gate;
    const U64 reg_etw = host.entries[h_etw].reg_id;
    const U64 reg_ep = host.entries[h_ep].reg_id;
    CHECK(gate->try_enter_callback(gate->runtime_context, reg_etw, nullptr) == NCR_BAD_ARGUMENT,
          "NULL callback_lease must return NCR_BAD_ARGUMENT");
    U64 bad_lease = 999u;
    CHECK(gate->try_enter_callback(gate->runtime_context, 0xdeadbeefull, &bad_lease) == NCR_STALE_HANDLE &&
          bad_lease == 999u, "unknown reg_id must return NCR_STALE_HANDLE without mutating lease");
    CHECK(gate->confirm_quiescent(gate->runtime_context, reg_etw) == NCR_WRONG_STATE,
          "confirm_quiescent before revoke must return NCR_WRONG_STATE");
    CHECK(gate->update_enable_state(gate->runtime_context, reg_etw, 0, 1, 4, 1, 0) == NCR_WRONG_STATE,
          "lease=0 outside register_source must return NCR_WRONG_STATE");

    // Enable both ETW and EventPipe + verify recursive callback & arg checks
    U64 lease = 0;
    CHECK(gate->try_enter_callback(gate->runtime_context, reg_etw, &lease) == NCR_OK && lease != 0,
          "try_enter_callback ETW failed");
    U64 rec_lease = 123u;
    CHECK(gate->try_enter_callback(gate->runtime_context, reg_etw, &rec_lease) == NCR_WRONG_STATE &&
          rec_lease == 123u, "same-thread recursive try_enter_callback must return NCR_WRONG_STATE");
    CHECK(gate->update_enable_state(gate->runtime_context, reg_etw, lease, 2, 4, 1, 0) == NCR_BAD_ARGUMENT,
          "enabled > 1 must return NCR_BAD_ARGUMENT");
    CHECK(gate->update_enable_state(gate->runtime_context, reg_etw, lease, 1, 256, 1, 0) == NCR_BAD_ARGUMENT,
          "level > 255 must return NCR_BAD_ARGUMENT");
    // Cross-thread lease misuse rejected
    std::thread wrong_thread([&] {
        CHECK(gate->update_enable_state(gate->runtime_context, reg_etw, lease, 1, 4, 1, 0) == NCR_WRONG_STATE,
              "cross-thread callback_lease must be rejected");
        gate->exit_callback(gate->runtime_context, reg_etw, lease);  // must be safe no-op
    });
    wrong_thread.join();
    CHECK(gate->update_enable_state(gate->runtime_context, reg_etw, lease, 1, 4, 0xff, 0) == NCR_OK,
          "valid update_enable_state ETW failed");
    gate->exit_callback(gate->runtime_context, reg_etw, lease);

    U64 lease_ep = 0;
    CHECK(gate->try_enter_callback(gate->runtime_context, reg_ep, &lease_ep) == NCR_OK,
          "try_enter_callback EventPipe failed");
    CHECK(gate->update_enable_state(gate->runtime_context, reg_ep, lease_ep, 1, 4, 0xff, 0) == NCR_OK,
          "valid update_enable_state EventPipe failed");
    gate->exit_callback(gate->runtime_context, reg_ep, lease_ep);

    // Emit i32, i64, UTF-8 on BOTH providers (6 total writes)
    const std::int32_t arg = 1234;
    const NCR_Status st_emit = tc.r1().invoke_i32(tc.ctx, m_emit, &arg, 1, &out);
    if (st_emit != NCR_OK || out != 1) {
        U8 diag[512]{};
        U32 diag_len = 0;
        tc.r0().diagnostic(diag, sizeof(diag), &diag_len);
        NCR_FailureInfo fi{};
        U32 fi_len = 0;
        tc.r1().failure_info(NCR_FAILURE_VERSION, &fi, sizeof(fi), &fi_len);
        std::fprintf(stderr, "EmitAll: st=%d out=%d stage=%u tok=0x%08x il=0x%x diag=%s\n",
                     static_cast<int>(st_emit), out, fi.stage, fi.token, fi.il_offset,
                     reinterpret_cast<const char*>(diag));
    }
    CHECK(st_emit == NCR_OK && out == 1, "EmitAll failed");
    CHECK(host.events.size() == 6, "expected 3 events x 2 providers = 6 writes");
    CHECK(host.events[0].event_id == 10 && host.events[0].arg_kinds[0] == NCR_TRACE_ARG_I32 &&
          host.events[0].scalar_args[0] == 1234u, "i32 event mismatch");
    CHECK(host.events[2].event_id == 11 && host.events[2].arg_kinds[0] == NCR_TRACE_ARG_I64 &&
          host.events[2].scalar_args[0] == 0x1122334455667788ull, "i64 event mismatch");
    CHECK(host.events[4].event_id == 12 && host.events[4].arg_kinds[0] == NCR_TRACE_ARG_UTF8 &&
          host.events[4].scalar_args[0] == 7u && host.events[4].payload == "ok-utf8",
          "UTF-8 event mismatch");

    // Idempotent Dispose() releases BOTH providers cleanly
    const NCR_Status st_disp = tc.r1().invoke_i32(tc.ctx, m_dispose, nullptr, 0, &out);
    if (st_disp != NCR_OK || out != 0) {
        U8 diag[512]{};
        U32 diag_len = 0;
        tc.r0().diagnostic(diag, sizeof(diag), &diag_len);
        NCR_FailureInfo fi{};
        U32 fi_len = 0;
        tc.r1().failure_info(NCR_FAILURE_VERSION, &fi, sizeof(fi), &fi_len);
        std::fprintf(stderr, "DisposeTwice: st=%d out=%d stage=%u tok=0x%08x il=0x%x diag=%s\n",
                     static_cast<int>(st_disp), out, fi.stage, fi.token, fi.il_offset,
                     reinterpret_cast<const char*>(diag));
    }
    CHECK(st_disp == NCR_OK && out == 0, "DisposeTwice failed");
    CHECK(host.revoke_calls == 2 && host.release_calls == 2,
          "expected 2 revokes and 2 deterministic releases on LOCAL Dispose()");
    CHECK(gate->confirm_quiescent(gate->runtime_context, reg_etw) == NCR_STALE_HANDLE,
          "retired reg_id must return NCR_STALE_HANDLE");

    const NCR_CloseReport rep = tc.close_profiled();
    CHECK(rep.status == NCR_OK, "expected clean close");
}

void test_dual_partial_init_rollback_and_cap(const NCR_ApiR9* api, const std::vector<U8>& corelib,
                                             const std::vector<U8>& fixture) {
    // Part A: ETW succeeds, EventPipe fails -> ETW rolls back with EARLY_INIT!
    {
        ControlledHost host;
        host.quiescence_mode = NCR_TRACE_QUIESCENCE_LOCAL;
        host.provider_mask = NCR_TRACE_PROVIDER_ETW | NCR_TRACE_PROVIDER_EVENTPIPE;
        host.fail_kind = NCR_TRACE_PROVIDER_EVENTPIPE;

        TestCtx tc;
        tc.open(api, corelib, fixture);
        tc.seal_c2(host, 8);
        const NCR_Handle m = tc.resolve_i32("CreateExpectCex", "i32()");
        std::int32_t out = 0;
        CHECK(tc.r1().invoke_i32(tc.ctx, m, nullptr, 0, &out) == NCR_OK && out == 1,
              "expected ConstructionException != null when EventPipe fails");
        CHECK(host.register_calls == 2 && host.revoke_calls == 1 && host.release_calls == 1,
              "ETW must deterministically roll back when EventPipe fails");
        CHECK(host.entries[host.registered_handles[0]].release_reason == NCR_TRACE_RELEASE_EARLY_INIT,
              "expected EARLY_INIT rollback reason");
        CHECK(tc.close_profiled().status == NCR_OK, "expected clean close");
    }

    // Part B: max_resources = 1 with dual provider_mask = 3u -> EventPipe hits cap -> ETW rolls back!
    {
        ControlledHost host;
        host.quiescence_mode = NCR_TRACE_QUIESCENCE_LOCAL;
        host.provider_mask = NCR_TRACE_PROVIDER_ETW | NCR_TRACE_PROVIDER_EVENTPIPE;

        TestCtx tc;
        tc.open(api, corelib, fixture);
        tc.seal_c2(host, /*max_resources=*/1);
        const NCR_Handle m = tc.resolve_i32("CreateExpectCex", "i32()");
        std::int32_t out = 0;
        CHECK(tc.r1().invoke_i32(tc.ctx, m, nullptr, 0, &out) == NCR_OK && out == 1,
              "expected ConstructionException != null on max_resources exhaustion");
        CHECK(host.register_calls == 1 && host.revoke_calls == 1 && host.release_calls == 1,
              "ETW must roll back when EventPipe reservation exceeds max_resources");
        CHECK(host.entries[host.registered_handles[0]].release_reason == NCR_TRACE_RELEASE_EARLY_INIT,
              "expected EARLY_INIT reason on cap rollback");
        CHECK(tc.close_profiled().status == NCR_OK, "expected clean close");
    }
}

void test_zero_handle_violation_and_poll_error(const NCR_ApiR9* api, const std::vector<U8>& corelib,
                                               const std::vector<U8>& fixture) {
    // Part A: register_source returns NCR_OK with *native_handle == 0 -> NCR_CALLBACK_FAILED, 0 revoke/release
    {
        ControlledHost host;
        host.quiescence_mode = NCR_TRACE_QUIESCENCE_LOCAL;
        host.provider_mask = NCR_TRACE_PROVIDER_ETW;
        host.return_zero_handle_ok = true;

        TestCtx tc;
        tc.open(api, corelib, fixture);
        tc.seal_c2(host);
        const NCR_Handle m = tc.resolve_i32("Create", "i32()");
        std::int32_t out = 0;
        CHECK(tc.r1().invoke_i32(tc.ctx, m, nullptr, 0, &out) == NCR_CALLBACK_FAILED,
              "NCR_OK with zero native_handle must fail with NCR_CALLBACK_FAILED");
        CHECK(host.revoke_calls == 0 && host.release_calls == 0,
              "zero-handle contract violation must NOT call revoke_source or release_source");
        CHECK(tc.close_profiled().status == NCR_CALLBACK_FAILED,
              "expected NCR_CALLBACK_FAILED in NCR_CloseReport");
    }

    // Part B: poll_quiescent returns error -> latches NCR_CALLBACK_FAILED & NEVER calls release_source
    // while un-quiesced; once host later confirms quiescent=1, releases once & delivers faulted CloseReport!
    {
        ControlledHost host;
        host.quiescence_mode = NCR_TRACE_QUIESCENCE_EXTERNAL;
        host.provider_mask = NCR_TRACE_PROVIDER_ETW;
        host.auto_quiescent_on_revoke = false;
        host.poll_fail_count = 2;

        TestCtx tc;
        tc.open(api, corelib, fixture);
        tc.seal_c2(host);
        const NCR_Handle m = tc.resolve_i32("Create", "i32()");
        std::int32_t out = 0;
        CHECK(tc.r1().invoke_i32(tc.ctx, m, nullptr, 0, &out) == NCR_OK && out == 1, "Create failed");
        CHECK(tc.r7().request_close(tc.ctx) == NCR_OK, "request_close failed");

        // First 2 advances hit poll_quiescent errors: MUST NOT call release_source!
        for (int i = 0; i < 2; ++i) {
            NCR_AsyncProgress prog{};
            NCR_CloseReport rep{};
            U32 needed = 0;
            CHECK(tc.r7().advance(tc.ctx, &prog, &rep, sizeof(rep), &needed) == NCR_OK, "advance failed");
            CHECK(prog.event == NCR_EVENT_PENDING && host.release_calls == 0,
                  "poll_quiescent failure must keep resource un-released and PENDING");
        }
        // Now confirm quiescence via host gate (idempotent check too!) -> single release + faulted CLOSED!
        const U64 reg_id = host.entries[host.registered_handles[0]].reg_id;
        CHECK(host.gate->confirm_quiescent(host.gate->runtime_context, reg_id) == NCR_OK,
              "confirm_quiescent after revoke must succeed");
        CHECK(host.gate->confirm_quiescent(host.gate->runtime_context, reg_id) == NCR_OK,
              "second confirm_quiescent must be idempotent NCR_OK");

        const NCR_CloseReport rep = tc.close_profiled();
        CHECK(rep.status == NCR_CALLBACK_FAILED,
              "earlier poll_quiescent failure must be preserved in NCR_CloseReport");
        CHECK(host.release_calls == 1, "expected exactly 1 release after quiescence confirmed");
    }
}

void test_negative_controls_and_transfer_limit(const NCR_ApiR9* api, const std::vector<U8>& corelib,
                                               const std::vector<U8>& fixture) {
    // 1. Default ordinary seal refuses EventSource at 0 steps, 0 effects
    {
        TestCtx tc;
        tc.open(api, corelib, fixture);
        CHECK(tc.r1().seal(tc.ctx) == NCR_OK, "ordinary seal failed");
        const NCR_Handle m = tc.resolve_i32("Create", "i32()");
        std::int32_t out = 0;
        CHECK(tc.r1().invoke_i32(tc.ctx, m, nullptr, 0, &out) == NCR_UNSUPPORTED,
              "ordinary seal must refuse EventSource");
        NCR_FailureInfo fi{};
        U32 needed = 0;
        CHECK(tc.r1().failure_info(NCR_FAILURE_VERSION, &fi, sizeof(fi), &needed) == NCR_OK,
              "failure_info failed");
        CHECK(fi.steps == 0 && fi.effects == 0 && fi.health == NCR_HEALTH_HEALTHY,
              "default refusal must have 0 steps, 0 effects, HEALTHY");
        CHECK(tc.r0().close(tc.ctx) == NCR_OK, "close ordinary context failed");
    }

    // 2. Phase C1 seal_profile(RUNTIME_LIFETIME only, tracing=NULL) refuses EventSource at 0 steps
    {
        TestCtx tc;
        tc.open(api, corelib, fixture);
        NCR_Profile prof{};
        prof.version = NCR_PROFILE_VERSION;
        prof.size = sizeof(NCR_Profile);
        prof.capabilities = NCR_CAP_RUNTIME_LIFETIME;
        CHECK(api->seal_profile(tc.ctx, &prof, nullptr) == NCR_OK, "Phase C1 seal_profile failed");
        const NCR_Handle m = tc.resolve_i32("Create", "i32()");
        std::int32_t out = 0;
        CHECK(tc.r1().invoke_i32(tc.ctx, m, nullptr, 0, &out) == NCR_UNSUPPORTED,
              "Phase C1 without PLATFORM_EVENT_TRACING must refuse EventSource");
        NCR_FailureInfo fi{};
        U32 needed = 0;
        CHECK(tc.r1().failure_info(NCR_FAILURE_VERSION, &fi, sizeof(fi), &needed) == NCR_OK,
              "failure_info failed");
        CHECK(fi.steps == 0 && fi.effects == 0 && fi.health == NCR_HEALTH_HEALTHY,
              "Phase C1 refusal must have 0 steps, 0 effects, HEALTHY");
        CHECK(tc.close_profiled().status == NCR_OK, "clean Phase C1 close");
    }

    // 3. Oversized WriteEvent string (> max_transfer_bytes) fails closed with NCR_LIMIT_EXCEEDED
    {
        ControlledHost host;
        host.quiescence_mode = NCR_TRACE_QUIESCENCE_LOCAL;
        host.provider_mask = NCR_TRACE_PROVIDER_ETW;
        host.max_transfer_bytes = 64;

        TestCtx tc;
        tc.open(api, corelib, fixture);
        tc.seal_c2(host);
        const NCR_Handle m_create = tc.resolve_i32("Create", "i32()");
        const NCR_Handle m_over = tc.resolve_i32("EmitOversized", "i32()");
        std::int32_t out = 0;
        CHECK(tc.r1().invoke_i32(tc.ctx, m_create, nullptr, 0, &out) == NCR_OK && out == 1,
              "Create failed");
        const U64 reg_id = host.entries[host.registered_handles[0]].reg_id;
        U64 lease = 0;
        CHECK(host.gate->try_enter_callback(host.gate->runtime_context, reg_id, &lease) == NCR_OK,
              "enter failed");
        CHECK(host.gate->update_enable_state(host.gate->runtime_context, reg_id, lease, 1, 4, 1, 0) == NCR_OK,
              "enable failed");
        host.gate->exit_callback(host.gate->runtime_context, reg_id, lease);

        CHECK(tc.r1().invoke_i32(tc.ctx, m_over, nullptr, 0, &out) == NCR_LIMIT_EXCEEDED,
              "oversized WriteEvent string must fail closed with NCR_LIMIT_EXCEEDED");
        CHECK(host.events.empty(), "oversized write must not call host write_event");
        (void)tc.close_profiled();
    }
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc >= 2, "usage: tracing_e2e_test <framework_dir>");
    const std::filesystem::path corelib_path =
        std::filesystem::path(argv[1]) / "System.Private.CoreLib.dll";
    const auto corelib = read_file(corelib_path);
    const auto fixture = build_e2e_fixture();

    const NCR_Api* base = nullptr;
    CHECK(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR9), &base) == NCR_OK, "ncr_query R9 failed");
    const auto* api = reinterpret_cast<const NCR_ApiR9*>(base);

    test_dual_provider_and_gate_controls(api, corelib, fixture);
    test_dual_partial_init_rollback_and_cap(api, corelib, fixture);
    test_zero_handle_violation_and_poll_error(api, corelib, fixture);
    test_negative_controls_and_transfer_limit(api, corelib, fixture);

    std::printf("tracing_e2e_test: ALL CONTROLLED PROVIDER, DUAL ROLLBACK, GATE & NEGATIVE TESTS PASSED\n");
    return 0;
}
