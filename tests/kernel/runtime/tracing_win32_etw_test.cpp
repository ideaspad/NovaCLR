#include <novaclr/api.h>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <evntprov.h>
#endif

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <stdexcept>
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
        std::fprintf(stderr, "tracing_win32_etw_test failure at line %d: %s\n", line, message);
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
// Minimal self-contained ECMA-335 PE32+ builder defining a real user
// EventSource subclass (`ProbeEventSource : System.Diagnostics.Tracing.EventSource`)
// and test driver methods bound against authenticated .NET 10.0.14 CoreLib.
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
    void op2(U8 p, U8 code) { b.push_back(p); b.push_back(code); }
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
        guids.resize(16, 0x33);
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
        pad4(strings);
        pad4(blobs);
        pad4(us);
        pad4(guids);

        const U32 text_rva = 0x2000u;
        const U32 text_raw = 0x200u;
        std::vector<U8> text;
        // Reserve 72 B for CLI header at text[0..72)
        text.resize(72, 0);

        // Emit method bodies
        std::vector<U32> method_rvas;
        method_rvas.reserve(methods.size());
        for (const auto& m : methods) {
            pad4(text);
            method_rvas.push_back(text_rva + static_cast<U32>(text.size()));
            if (m.local_sig == 0 && m.il.size() < 64 && m.max_stack <= 8) {
                text.push_back(static_cast<U8>((static_cast<U32>(m.il.size()) << 2) | 2u));
            } else {
                // Fat header (12 bytes): flags=0x3013 (Fat|InitLocals, size=3 dwords)
                put_u16(text, 0x3013u);
                put_u16(text, m.max_stack);
                put_u32(text, static_cast<U32>(m.il.size()));
                put_u32(text, m.local_sig);
            }
            text.insert(text.end(), m.il.begin(), m.il.end());
        }

        // Build #~ stream
        std::vector<U8> tilde;
        put_u32(tilde, 0);
        tilde.push_back(2); tilde.push_back(0); tilde.push_back(0); tilde.push_back(1);
        U64 valid = (1ull << 0) | (1ull << 1) | (1ull << 2) | (1ull << 6) | (1ull << 10) |
                    (1ull << 32) | (1ull << 35);
        if (!fields.empty()) valid |= (1ull << 4);
        if (!standalone_sigs.empty()) valid |= (1ull << 17);
        put_u64(tilde, valid);
        put_u64(tilde, 0);

        // Row counts in ascending table ID order
        put_u32(tilde, 1);  // Module (0)
        put_u32(tilde, static_cast<U32>(type_refs.size()));   // TypeRef (1)
        put_u32(tilde, static_cast<U32>(type_defs.size()));   // TypeDef (2)
        if (!fields.empty()) put_u32(tilde, static_cast<U32>(fields.size()));  // Field (4)
        put_u32(tilde, static_cast<U32>(methods.size()));     // MethodDef (6)
        put_u32(tilde, static_cast<U32>(member_refs.size())); // MemberRef (10)
        if (!standalone_sigs.empty()) put_u32(tilde, static_cast<U32>(standalone_sigs.size())); // StandAloneSig (17)
        put_u32(tilde, 1);  // Assembly (32)
        put_u32(tilde, 1);  // AssemblyRef (35)

        // Table 0: Module
        put_u16(tilde, 0);
        put_u16(tilde, add_str("TracingWin32EtwFixture.dll"));
        put_u16(tilde, 1); put_u16(tilde, 0); put_u16(tilde, 0);
        // Table 1: TypeRef
        for (const auto& r : type_refs) {
            put_u16(tilde, r.scope); put_u16(tilde, r.name); put_u16(tilde, r.ns);
        }
        // Table 2: TypeDef
        for (const auto& t : type_defs) {
            put_u32(tilde, t.flags); put_u16(tilde, t.name); put_u16(tilde, t.ns);
            put_u16(tilde, t.extends_tok); put_u16(tilde, t.field_list); put_u16(tilde, t.method_list);
        }
        // Table 4: Field
        for (const auto& f : fields) {
            put_u16(tilde, f.flags); put_u16(tilde, f.name); put_u16(tilde, f.sig);
        }
        // Table 6: MethodDef
        for (std::size_t i = 0; i < methods.size(); ++i) {
            put_u32(tilde, method_rvas[i]);
            put_u16(tilde, methods[i].impl);
            put_u16(tilde, methods[i].flags);
            put_u16(tilde, methods[i].name);
            put_u16(tilde, methods[i].sig);
            put_u16(tilde, 1);  // ParamList
        }
        // Table 10: MemberRef
        for (const auto& mr : member_refs) {
            put_u16(tilde, mr.parent); put_u16(tilde, mr.name); put_u16(tilde, mr.sig);
        }
        // Table 17: StandAloneSig
        for (const auto& s : standalone_sigs) {
            put_u16(tilde, s.sig);
        }
        // Table 32: Assembly
        put_u32(tilde, 0x8004u);
        put_u16(tilde, 1); put_u16(tilde, 0); put_u16(tilde, 0); put_u16(tilde, 0);
        put_u32(tilde, 0);
        put_u16(tilde, 0);
        put_u16(tilde, add_str("TracingWin32EtwFixture"));
        put_u16(tilde, 0);
        // Table 35: AssemblyRef (System.Private.CoreLib 10.0.0.0)
        const U16 core_pkt = add_blob({0x7cu, 0xecu, 0x85u, 0xd7u, 0xbeu, 0xa7u, 0x79u, 0x8eu});
        put_u16(tilde, 10); put_u16(tilde, 0); put_u16(tilde, 0); put_u16(tilde, 0);
        put_u32(tilde, 0);
        put_u16(tilde, core_pkt);
        put_u16(tilde, add_str("System.Private.CoreLib"));
        put_u16(tilde, 0);
        put_u16(tilde, 0);

        pad4(strings);
        pad4(blobs);
        pad4(tilde);

        // Assemble Metadata root
        std::vector<U8> meta;
        put_u32(meta, 0x424a5342u);  // BSJB
        put_u16(meta, 1); put_u16(meta, 1); put_u32(meta, 0);
        put_u32(meta, 12);
        const char ver[12] = "v4.0.30319\0";
        meta.insert(meta.end(), ver, ver + 12);
        put_u16(meta, 0);
        put_u16(meta, 5);  // 5 streams

        struct StreamInfo { const char* name; const std::vector<U8>* data; };
        const StreamInfo streams[5] = {
            {"#~", &tilde},
            {"#Strings", &strings},
            {"#US", &us},
            {"#GUID", &guids},
            {"#Blob", &blobs},
        };
        U32 header_end = static_cast<U32>(meta.size());
        for (const auto& s : streams) {
            U32 nlen = static_cast<U32>(std::strlen(s.name) + 1);
            nlen = (nlen + 3u) & ~3u;
            header_end += 8u + nlen;
        }
        U32 cur_off = header_end;
        for (const auto& s : streams) {
            put_u32(meta, cur_off);
            put_u32(meta, static_cast<U32>(s.data->size()));
            const std::size_t slen = std::strlen(s.name) + 1;
            meta.insert(meta.end(), s.name, s.name + slen);
            pad4(meta);
            cur_off += static_cast<U32>(s.data->size());
        }
        for (const auto& s : streams) {
            meta.insert(meta.end(), s.data->begin(), s.data->end());
        }

        pad4(text);
        const U32 meta_rva = text_rva + static_cast<U32>(text.size());
        const U32 meta_size = static_cast<U32>(meta.size());
        text.insert(text.end(), meta.begin(), meta.end());

        // Patch CLI header at text[0..72)
        auto patch_u32 = [&](std::size_t off, U32 val) {
            for (U32 i = 0; i < 4; ++i) text[off + i] = static_cast<U8>((val >> (8 * i)) & 0xffu);
        };
        auto patch_u16 = [&](std::size_t off, U16 val) {
            text[off] = static_cast<U8>(val & 0xffu);
            text[off + 1] = static_cast<U8>((val >> 8) & 0xffu);
        };
        patch_u32(0, 72);
        patch_u16(4, 2); patch_u16(6, 5);
        patch_u32(8, meta_rva); patch_u32(12, meta_size);
        patch_u32(16, 1);  // COMIMAGE_FLAGS_ILONLY

        const U32 text_vsize = static_cast<U32>(text.size());
        const U32 text_raw_size = (text_vsize + 0x1ffu) & ~0x1ffu;
        const U32 image_size = 0x2000u + ((text_vsize + 0xfffu) & ~0xfffu);

        // Emit minimal PE32+ image
        std::vector<U8> pe(text_raw + text_raw_size, 0);
        auto w16 = [&](std::size_t o, U16 v) { pe[o] = static_cast<U8>(v); pe[o + 1] = static_cast<U8>(v >> 8); };
        auto w32 = [&](std::size_t o, U32 v) { for (U32 i = 0; i < 4; ++i) pe[o + i] = static_cast<U8>(v >> (8 * i)); };
        auto w64 = [&](std::size_t o, U64 v) { for (U32 i = 0; i < 8; ++i) pe[o + i] = static_cast<U8>(v >> (8 * i)); };

        pe[0] = 'M'; pe[1] = 'Z';
        w32(0x3c, 0x80);
        pe[0x80] = 'P'; pe[0x81] = 'E';
        // COFF header at 0x84
        w16(0x84, 0x8664u);  // AMD64
        w16(0x86, 1);        // 1 section
        w16(0x94, 0xf0u);    // OptionalHeader size (PE32+)
        w16(0x96, 0x2022u);  // EXECUTABLE | LARGE_ADDRESS_AWARE | DLL
        // OptionalHeader PE32+ at 0x98
        w16(0x98, 0x020bu);
        w32(0x98 + 4, text_raw_size);
        w64(0x98 + 24, 0x180000000ull);
        w32(0x98 + 32, 0x1000u);  // SectionAlignment
        w32(0x98 + 36, 0x200u);   // FileAlignment
        w16(0x98 + 40, 6); w16(0x98 + 48, 6);
        w32(0x98 + 56, image_size);
        w32(0x98 + 60, text_raw);
        w16(0x98 + 68, 3);        // CUI
        w32(0x98 + 108, 16);      // NumberOfRvaAndSizes
        // DataDirectory[14] (CLR Runtime Header) at 0x98 + 112 + 14*8
        w32(0x98 + 112 + 14 * 8, text_rva);
        w32(0x98 + 112 + 14 * 8 + 4, 72);
        // Section header .text at 0x98 + 0xf0 = 0x188
        std::memcpy(pe.data() + 0x188, ".text", 5);
        w32(0x188 + 8, text_vsize);
        w32(0x188 + 12, text_rva);
        w32(0x188 + 16, text_raw_size);
        w32(0x188 + 20, text_raw);
        w32(0x188 + 36, 0x60000020u);

        std::memcpy(pe.data() + text_raw, text.data(), text.size());
        return pe;
    }
};

std::vector<U8> build_event_source_fixture() {
    SyntheticPe pe;
    const U32 tr_obj = pe.add_typeref("System", "Object");
    const U32 tr_gc = pe.add_typeref("System", "GC");
    const U32 tr_es = pe.add_typeref("System.Diagnostics.Tracing", "EventSource");
    const U32 tr_ex = pe.add_typeref("System", "Exception");
    const U32 tr_level = pe.add_typeref("System.Diagnostics.Tracing", "EventLevel");
    const U32 tr_kw = pe.add_typeref("System.Diagnostics.Tracing", "EventKeywords");

    auto encode_tdor = [](std::vector<U8>& sig, U8 elem, U32 tdor) {
        sig.push_back(elem);
        put_compressed(sig, tdor);
    };

    // MemberRefs on CoreLib
    const U32 mr_es_ctor_str = pe.add_memberref(tr_es, ".ctor", {0x20, 0x01, 0x01, 0x0e});
    const U32 mr_es_dispose = pe.add_memberref(tr_es, "Dispose", {0x20, 0x00, 0x01});
    const U32 mr_es_dispose_b = pe.add_memberref(tr_es, "Dispose", {0x20, 0x01, 0x01, 0x02});
    const U32 mr_es_is_en = pe.add_memberref(tr_es, "IsEnabled", {0x20, 0x00, 0x02});
    std::vector<U8> sig_is_en_lk = {0x20, 0x02, 0x02};
    encode_tdor(sig_is_en_lk, 0x11, tdor_typeref(tr_level));
    encode_tdor(sig_is_en_lk, 0x11, tdor_typeref(tr_kw));
    const U32 mr_es_is_en_lk = pe.add_memberref(tr_es, "IsEnabled", sig_is_en_lk);
    const U32 mr_es_write_i2 = pe.add_memberref(tr_es, "WriteEvent", {0x20, 0x03, 0x01, 0x08, 0x08, 0x08});
    const U32 mr_es_write_str = pe.add_memberref(tr_es, "WriteEvent", {0x20, 0x02, 0x01, 0x08, 0x0e});
    std::vector<U8> sig_get_cex = {0x20, 0x00};
    encode_tdor(sig_get_cex, 0x12, tdor_typeref(tr_ex));
    const U32 mr_es_get_cex = pe.add_memberref(tr_es, "get_ConstructionException", sig_get_cex);
    const U32 mr_gc_collect = pe.add_memberref(tr_gc, "Collect", {0x00, 0x00, 0x01});
    const U32 mr_gc_wait = pe.add_memberref(tr_gc, "WaitForPendingFinalizers", {0x00, 0x00, 0x01});

    // TypeDef #2: Test.ProbeEventSource : System.Diagnostics.Tracing.EventSource
    const U32 td_probe = pe.begin_type(0x00100001u, "Test", "ProbeEventSource", tdor_typeref(tr_es));
    const U32 f_disp_true = pe.add_field(0x0016u, "DisposeTrueCount", {0x06, 0x08});
    const U32 f_disp_false = pe.add_field(0x0016u, "DisposeFalseCount", {0x06, 0x08});
    std::vector<U8> f_active_sig = {0x06, 0x12};
    put_compressed(f_active_sig, ((td_probe & 0x00ffffffu) << 2) | 0u);
    const U32 f_active = pe.add_field(0x0016u, "Active", f_active_sig);

    // .ctor(string name) : base(name)
    Il il_ctor;
    il_ctor.ldarg0();
    il_ctor.ldarg1();
    il_ctor.call(mr_es_ctor_str);
    il_ctor.ret();
    const U32 m_probe_ctor = pe.add_method(0x1886u, ".ctor", {0x20, 0x01, 0x01, 0x0e}, il_ctor.b);

    // protected override void Dispose(bool disposing)
    Il il_disp;
    il_disp.ldarg1();
    const U32 br_false = il_disp.br_s(0x2cu);
    il_disp.ldsfld(f_disp_true); il_disp.i32(1); il_disp.add(); il_disp.stsfld(f_disp_true);
    const U32 br_call_base = il_disp.br_s(0x2bu);
    il_disp.patch_s(br_false);
    il_disp.ldsfld(f_disp_false); il_disp.i32(1); il_disp.add(); il_disp.stsfld(f_disp_false);
    il_disp.patch_s(br_call_base);
    il_disp.ldarg0();
    il_disp.ldarg1();
    il_disp.call(mr_es_dispose_b);
    il_disp.ret();
    pe.add_method(0x00c4u, "Dispose", {0x20, 0x01, 0x01, 0x02}, il_disp.b);

    // public void EmitPair(int id, int a, int b)
    Il il_emit_i;
    il_emit_i.ldarg0(); il_emit_i.ldarg1(); il_emit_i.ldarg2(); il_emit_i.ldarg3();
    il_emit_i.call(mr_es_write_i2);
    il_emit_i.ret();
    const U32 m_emit_pair = pe.add_method(0x0086u, "EmitPair", {0x20, 0x03, 0x01, 0x08, 0x08, 0x08}, il_emit_i.b);

    // public void EmitText(int id, string text)
    Il il_emit_s;
    il_emit_s.ldarg0(); il_emit_s.ldarg1(); il_emit_s.ldarg2();
    il_emit_s.call(mr_es_write_str);
    il_emit_s.ret();
    const U32 m_emit_text = pe.add_method(0x0086u, "EmitText", {0x20, 0x02, 0x01, 0x08, 0x0e}, il_emit_s.b);

    // TypeDef #3: Test.Driver : System.Object
    pe.begin_type(0x00100001u, "Test", "Driver", tdor_typeref(tr_obj));
    const U32 us_name = pe.add_us("NovaCLR.Test80.4.Etw");
    const U32 us_msg = pe.add_us("hello-win32-etw");
    const U32 us_fail = pe.add_us("NovaCLR.Test80.4.Fail");
    const U32 us_fin = pe.add_us("NovaCLR.Test80.4.Fin");

    std::vector<U8> loc_probe_sig = {0x07, 0x01, 0x12};
    put_compressed(loc_probe_sig, ((td_probe & 0x00ffffffu) << 2) | 0u);
    const U32 ls_probe = pe.add_local_sig(loc_probe_sig);

    // int32 CreateActive() -> creates Active = new ProbeEventSource("NovaCLR.Test80.4.Etw"),
    // returns bit0=(cex==null) | bit1=(IsEnabled())
    {
        Il il;
        il.ldstr(us_name);
        il.newobj(m_probe_ctor);
        il.stsfld(f_active);
        il.ldsfld(f_active);
        il.call(mr_es_get_cex);
        const U32 br_has_ex = il.br_s(0x2du);
        il.i32(1);
        const U32 br_ex_done = il.br_s(0x2bu);
        il.patch_s(br_has_ex);
        il.i32(0);
        il.patch_s(br_ex_done);
        il.ldsfld(f_active);
        il.call(mr_es_is_en);
        il.i32(2);
        il.mul();
        il.bit_or();
        il.ret();
        pe.add_method(0x0096u, "CreateActive", {0x00, 0x00, 0x08}, il.b);
    }

    // int32 EmitActive(int32 arg) -> returns bit0=IsEnabled() | bit1=IsEnabled(Info=4, All=0xff)
    {
        Il il;
        il.ldsfld(f_active);
        il.i32(1);
        il.ldarg0();
        il.ldarg0(); il.i32(35); il.add();
        il.call(m_emit_pair);
        il.ldsfld(f_active);
        il.i32(2);
        il.ldstr(us_msg);
        il.call(m_emit_text);
        il.ldsfld(f_active);
        il.call(mr_es_is_en);
        il.ldsfld(f_active);
        il.i32(4);      // EventLevel.Informational
        il.i64(0x1);    // EventKeywords
        il.call(mr_es_is_en_lk);
        il.i32(2);
        il.mul();
        il.bit_or();
        il.ret();
        pe.add_method(0x0096u, "EmitActive", {0x00, 0x01, 0x08, 0x08}, il.b);
    }

    // int32 DisposeActiveTwice() -> calls Dispose() twice, verifies post-dispose
    // IsEnabled()==false and post-dispose EmitPair ignored, clears Active, returns
    // DisposeTrueCount * 100 + DisposeFalseCount * 10 + (postIsEnabled ? 1 : 0).
    {
        Il il;
        il.ldsfld(f_active); il.callvirt(mr_es_dispose);
        il.ldsfld(f_active); il.callvirt(mr_es_dispose);
        il.ldsfld(f_active); il.i32(9); il.i32(11); il.i32(22); il.call(m_emit_pair);
        il.ldsfld(f_active); il.call(mr_es_is_en);
        il.ldnull(); il.stsfld(f_active);
        il.ldsfld(f_disp_true); il.i32(100); il.mul(); il.add();
        il.ldsfld(f_disp_false); il.i32(10); il.mul(); il.add();
        il.ret();
        pe.add_method(0x0096u, "DisposeActiveTwice", {0x00, 0x00, 0x08}, il.b);
    }

    // int32 CreateFailInit() -> returns 1 if ConstructionException != null && !IsEnabled()
    {
        Il il;
        il.ldstr(us_fail);
        il.newobj(m_probe_ctor);
        il.stloc(0);
        il.ldloc(0);
        il.call(mr_es_get_cex);
        const U32 br_null = il.br_s(0x2cu);
        il.ldloc(0);
        il.call(mr_es_is_en);
        const U32 br_enabled = il.br_s(0x2du);
        il.i32(1);
        il.ret();
        il.patch_s(br_null);
        il.patch_s(br_enabled);
        il.i32(0);
        il.ret();
        pe.add_method(0x0096u, "CreateFailInit", {0x00, 0x00, 0x08}, il.b, 8, ls_probe);
    }

    // int32 AllocateAndDropForFinalizer() -> allocates un-disposed ProbeEventSource
    // inside helper frame so caller can run GC.Collect + WaitForPendingFinalizers.
    {
        Il il;
        il.ldstr(us_fin);
        il.newobj(m_probe_ctor);
        il.pop();
        il.ret();
        const U32 m_alloc_drop = pe.add_method(0x0091u, "AllocDrop", {0x00, 0x00, 0x01}, il.b);

        Il il_run;
        il_run.call(m_alloc_drop);
        il_run.call(mr_gc_collect);
        il_run.call(mr_gc_wait);
        il_run.call(mr_gc_collect);
        il_run.call(mr_gc_wait);
        il_run.ldsfld(f_disp_true); il_run.i32(10); il_run.mul();
        il_run.ldsfld(f_disp_false); il_run.add();
        il_run.ret();
        pe.add_method(0x0096u, "RunFinalizerReclaim", {0x00, 0x00, 0x08}, il_run.b);
    }

    // int32 ReadDisposeCounts() -> DisposeTrueCount * 10 + DisposeFalseCount
    {
        Il il;
        il.ldsfld(f_disp_true); il.i32(10); il.mul();
        il.ldsfld(f_disp_false); il.add();
        il.ret();
        pe.add_method(0x0096u, "ReadDisposeCounts", {0x00, 0x00, 0x08}, il.b);
    }

    return pe.emit();
}

#if defined(_WIN32)

// ---------------------------------------------------------------------------
// Real Win32 ETW Host Provider Adapter (external consumer linking advapi32.lib)
// Implements NCR_TracingProvider with QuiescenceMode::EXTERNAL, real
// EventRegister / EventSetInformation / EventWriteTransfer / threadpool
// EventUnregister, WaitForThreadpoolWorkCallbacks before CloseThreadpoolWork,
// and NCR_TracingHostGate callback discipline (zero ExecutionGate touches!).
// ---------------------------------------------------------------------------
struct RecordedEvent {
    U32 event_id = 0;
    U32 level = 0;
    U64 keywords = 0;
    U32 arg_count = 0;
    U64 scalar_args[8]{};
    U8 arg_kinds[8]{};
    std::string payload;
};

struct Win32EtwHost;

struct EtwSlot {
    Win32EtwHost* host = nullptr;
    U64 handle_id = 0;
    U64 registration_id = 0;
    const NCR_TracingHostGate* gate = nullptr;
    REGHANDLE reg_handle = 0;
    PTP_WORK drain_work = nullptr;
    std::atomic<bool> revoking{false};
    std::atomic<bool> unregistered{false};
    std::atomic<ULONG> unregister_error{ERROR_SUCCESS};
};

struct Win32EtwHost {
    std::mutex mutex;
    std::condition_variable cv;
    std::unordered_map<U64, EtwSlot*> slots;
    U64 next_handle = 1;

    // Telemetry
    std::atomic<U32> register_calls{0};
    std::atomic<U32> metadata_calls{0};
    std::atomic<U32> revoke_calls{0};
    std::atomic<U32> release_calls{0};
    std::atomic<U32> write_calls{0};
    std::atomic<U32> last_release_reason{0xffffffffu};
    std::atomic<U64> last_registration_id{0};
    std::atomic<U64> last_native_handle{0};
    const NCR_TracingHostGate* last_gate = nullptr;
    std::vector<U8> last_guid;
    std::string last_name;
    std::vector<U8> last_metadata;
    std::vector<RecordedEvent> events;

    // Fault injection & deterministic barrier controls
    U32 fail_register_on_call = 0;
    U32 fail_metadata_on_call = 0;
    U32 release_outcome_override = NCR_TRACE_OUTCOME_COMPLETED;
    std::atomic<bool> hold_unregister_worker{false};
    std::atomic<bool> unregister_worker_entered{false};

    static void NTAPI etw_enable_callback(LPCGUID /*source_id*/, ULONG is_enabled, UCHAR level,
                                          ULONGLONG match_any, ULONGLONG match_all,
                                          PEVENT_FILTER_DESCRIPTOR /*filter*/, PVOID context) {
        auto* slot = static_cast<EtwSlot*>(context);
        if (!slot || !slot->gate || slot->revoking.load(std::memory_order_acquire)) {
            return;
        }
        U64 lease = 0;
        const NCR_Status entered = slot->gate->try_enter_callback(
            slot->gate->runtime_context, slot->registration_id, &lease);
        if (entered != NCR_OK) {
            return;
        }
        (void)slot->gate->update_enable_state(slot->gate->runtime_context, slot->registration_id,
                                              lease, is_enabled != 0 ? 1u : 0u, level,
                                              match_any, match_all);
        slot->gate->exit_callback(slot->gate->runtime_context, slot->registration_id, lease);
    }

    static void CALLBACK etw_unregister_worker(PTP_CALLBACK_INSTANCE instance, PVOID context,
                                               PTP_WORK /*work*/) {
        auto* slot = static_cast<EtwSlot*>(context);
        if (!slot) {
            return;
        }
        CallbackMayRunLong(instance);
        slot->host->unregister_worker_entered.store(true, std::memory_order_release);
        {
            std::unique_lock<std::mutex> lock(slot->host->mutex);
            slot->host->cv.notify_all();
            slot->host->cv.wait(lock, [&] {
                return !slot->host->hold_unregister_worker.load(std::memory_order_acquire);
            });
        }
        const ULONG err = EventUnregister(slot->reg_handle);
        slot->unregister_error.store(err, std::memory_order_release);
        // Strict #700 #1 UAF-free order: call confirm_quiescent FIRST while slot
        // and drain_work are guaranteed live, then publish unregistered = true LAST.
        (void)slot->gate->confirm_quiescent(slot->gate->runtime_context, slot->registration_id);
        slot->unregistered.store(true, std::memory_order_release);
    }

    static NCR_Status NCR_CALL on_register(void* user, U32 provider_kind, const U8* guid,
                                           const U8* name, U32 name_size,
                                           const NCR_TracingHostGate* gate,
                                           U64 registration_id, U64* native_handle) {
        auto* self = static_cast<Win32EtwHost*>(user);
        const U32 call_num = self->register_calls.fetch_add(1, std::memory_order_relaxed) + 1;
        if (provider_kind != NCR_TRACE_PROVIDER_ETW || !guid || !gate || !native_handle) {
            return NCR_BAD_ARGUMENT;
        }
        if (self->fail_register_on_call == call_num) {
            return NCR_INTERNAL_ERROR;
        }
        GUID win_guid{};
        std::memcpy(&win_guid, guid, 16);

        auto* slot = new EtwSlot();
        slot->host = self;
        slot->registration_id = registration_id;
        slot->gate = gate;
        slot->drain_work = CreateThreadpoolWork(&etw_unregister_worker, slot, nullptr);
        if (!slot->drain_work) {
            delete slot;
            return NCR_OUT_OF_MEMORY;
        }
        const ULONG rc = EventRegister(&win_guid, &etw_enable_callback, slot, &slot->reg_handle);
        if (rc != ERROR_SUCCESS) {
            CloseThreadpoolWork(slot->drain_work);
            delete slot;
            return NCR_INTERNAL_ERROR;
        }

        std::lock_guard<std::mutex> lock(self->mutex);
        const U64 hid = self->next_handle++;
        slot->handle_id = hid;
        self->slots.emplace(hid, slot);
        self->last_gate = gate;
        self->last_registration_id.store(registration_id, std::memory_order_release);
        self->last_native_handle.store(hid, std::memory_order_release);
        self->last_guid.assign(guid, guid + 16);
        self->last_name.assign(reinterpret_cast<const char*>(name), name_size);
        *native_handle = hid;
        return NCR_OK;
    }

    static NCR_Status NCR_CALL on_set_metadata(void* user, U64 native_handle, U32 info_class,
                                               const U8* data, U32 data_size) {
        auto* self = static_cast<Win32EtwHost*>(user);
        const U32 call_num = self->metadata_calls.fetch_add(1, std::memory_order_relaxed) + 1;
        EtwSlot* slot = nullptr;
        {
            std::lock_guard<std::mutex> lock(self->mutex);
            const auto it = self->slots.find(native_handle);
            if (it == self->slots.end()) return NCR_STALE_HANDLE;
            slot = it->second;
            self->last_metadata.assign(data, data + data_size);
        }
        if (self->fail_metadata_on_call == call_num) {
            return NCR_INTERNAL_ERROR;
        }
        const ULONG rc = EventSetInformation(slot->reg_handle,
                                             static_cast<EVENT_INFO_CLASS>(info_class),
                                             const_cast<U8*>(data), data_size);
        return rc == ERROR_SUCCESS ? NCR_OK : NCR_INTERNAL_ERROR;
    }

    static void NCR_CALL on_revoke(void* user, U64 native_handle, U32 release_reason) {
        auto* self = static_cast<Win32EtwHost*>(user);
        self->revoke_calls.fetch_add(1, std::memory_order_relaxed);
        self->last_release_reason.store(release_reason, std::memory_order_release);
        EtwSlot* slot = nullptr;
        {
            std::lock_guard<std::mutex> lock(self->mutex);
            const auto it = self->slots.find(native_handle);
            if (it == self->slots.end()) return;
            slot = it->second;
        }
        if (!slot->revoking.exchange(true, std::memory_order_acq_rel)) {
            SubmitThreadpoolWork(slot->drain_work);
        }
    }

    static NCR_Status NCR_CALL on_poll_quiescent(void* user, U64 native_handle, U32* quiescent) {
        auto* self = static_cast<Win32EtwHost*>(user);
        if (!quiescent) return NCR_BAD_ARGUMENT;
        EtwSlot* slot = nullptr;
        {
            std::lock_guard<std::mutex> lock(self->mutex);
            const auto it = self->slots.find(native_handle);
            if (it == self->slots.end()) return NCR_STALE_HANDLE;
            slot = it->second;
        }
        *quiescent = slot->unregistered.load(std::memory_order_acquire) ? 1u : 0u;
        return NCR_OK;
    }

    static NCR_Status NCR_CALL on_release(void* user, U64 native_handle, U32 release_reason,
                                          U32* outcome) {
        auto* self = static_cast<Win32EtwHost*>(user);
        if (!outcome) return NCR_BAD_ARGUMENT;
        self->release_calls.fetch_add(1, std::memory_order_relaxed);
        self->last_release_reason.store(release_reason, std::memory_order_release);
        EtwSlot* slot = nullptr;
        {
            std::lock_guard<std::mutex> lock(self->mutex);
            const auto it = self->slots.find(native_handle);
            if (it == self->slots.end()) return NCR_STALE_HANDLE;
            slot = it->second;
            self->slots.erase(it);
        }
        // Strict #700 #1 join BEFORE closing work handle and freeing slot.
        WaitForThreadpoolWorkCallbacks(slot->drain_work, FALSE);
        CloseThreadpoolWork(slot->drain_work);
        const ULONG unreg_rc = slot->unregister_error.load(std::memory_order_acquire);
        delete slot;
        if (self->release_outcome_override != NCR_TRACE_OUTCOME_COMPLETED) {
            *outcome = self->release_outcome_override;
            return NCR_OK;
        }
        *outcome = (unreg_rc == ERROR_SUCCESS) ? NCR_TRACE_OUTCOME_COMPLETED : NCR_TRACE_OUTCOME_UNKNOWN;
        return NCR_OK;
    }

    static NCR_Status NCR_CALL on_write(void* user, U64 native_handle, const NCR_TraceEvent* event,
                                        const U8* payload, U32 payload_size) {
        auto* self = static_cast<Win32EtwHost*>(user);
        if (!event) return NCR_BAD_ARGUMENT;
        EtwSlot* slot = nullptr;
        {
            std::lock_guard<std::mutex> lock(self->mutex);
            const auto it = self->slots.find(native_handle);
            if (it == self->slots.end()) return NCR_STALE_HANDLE;
            slot = it->second;
            RecordedEvent rec{};
            rec.event_id = event->event_id;
            rec.level = event->level;
            rec.keywords = event->keywords;
            rec.arg_count = event->arg_count;
            std::memcpy(rec.scalar_args, event->scalar_args, sizeof(rec.scalar_args));
            std::memcpy(rec.arg_kinds, event->arg_kinds, sizeof(rec.arg_kinds));
            if (payload && payload_size > 0) {
                rec.payload.assign(reinterpret_cast<const char*>(payload), payload_size);
            }
            self->events.push_back(std::move(rec));
        }
        self->write_calls.fetch_add(1, std::memory_order_relaxed);

        EVENT_DESCRIPTOR desc{};
        desc.Id = static_cast<USHORT>(event->event_id);
        desc.Level = static_cast<UCHAR>(event->level);
        desc.Keyword = event->keywords;
        EVENT_DATA_DESCRIPTOR data_desc[NCR_TRACE_EVENT_MAX_ARGS]{};
        U32 i32_buf[NCR_TRACE_EVENT_MAX_ARGS]{};
        U64 i64_buf[NCR_TRACE_EVENT_MAX_ARGS]{};
        ULONG desc_count = 0;
        for (U32 i = 0; i < event->arg_count && i < NCR_TRACE_EVENT_MAX_ARGS; ++i) {
            if (event->arg_kinds[i] == NCR_TRACE_ARG_I32) {
                i32_buf[i] = static_cast<U32>(event->scalar_args[i] & 0xffffffffu);
                EventDataDescCreate(&data_desc[desc_count++], &i32_buf[i], sizeof(U32));
            } else if (event->arg_kinds[i] == NCR_TRACE_ARG_I64) {
                i64_buf[i] = event->scalar_args[i];
                EventDataDescCreate(&data_desc[desc_count++], &i64_buf[i], sizeof(U64));
            } else if (event->arg_kinds[i] == NCR_TRACE_ARG_UTF8 && payload) {
                const U32 off = static_cast<U32>(event->scalar_args[i] >> 32);
                const U32 len = static_cast<U32>(event->scalar_args[i] & 0xffffffffu);
                if (off <= payload_size && len <= payload_size - off) {
                    EventDataDescCreate(&data_desc[desc_count++], payload + off, len);
                }
            }
        }
        const ULONG rc = EventWriteTransfer(slot->reg_handle, &desc, nullptr, nullptr,
                                            desc_count, desc_count ? data_desc : nullptr);
        return rc == ERROR_SUCCESS ? NCR_OK : NCR_INTERNAL_ERROR;
    }

    NCR_TracingProvider make_provider() {
        NCR_TracingProvider p{};
        p.version = NCR_TRACING_PROVIDER_VERSION;
        p.size = sizeof(NCR_TracingProvider);
        p.quiescence_mode = NCR_TRACE_QUIESCENCE_EXTERNAL;
        p.max_transfer_bytes = 4096;
        p.provider_mask = NCR_TRACE_PROVIDER_ETW;
        p.reserved = 0;
        p.user = this;
        p.register_source = &on_register;
        p.set_metadata = &on_set_metadata;
        p.revoke_source = &on_revoke;
        p.poll_quiescent = &on_poll_quiescent;
        p.release_source = &on_release;
        p.write_event = &on_write;
        return p;
    }
};

struct ProfiledContext {
    const NCR_ApiR9* api = nullptr;
    NCR_Handle ctx = 0;
    NCR_Handle fx = 0;
    NCR_Handle img = 0;

    const NCR_Api& r0() const { return api->base.base.base.base.base.base; }
    const NCR_ApiR1& r1() const { return api->base.base.base.base.base; }
    const NCR_ApiR3& r3() const { return api->base.base.base.base; }
    const NCR_ApiR7& r7() const { return api->base.base; }

    void open_and_seal(const NCR_ApiR9* r9, const std::vector<U8>& corelib,
                       const std::vector<U8>& fixture, Win32EtwHost& host) {
        api = r9;
        CHECK(r0().create(&ctx) == NCR_OK, "create context failed");
        CHECK(r3().load_framework(ctx, ncr_bytes(corelib), &fx) == NCR_OK,
              "load_framework CoreLib failed");
        CHECK(r1().load(ctx, ncr_bytes(fixture), &img) == NCR_OK,
              "load fixture failed");
        NCR_Profile prof{};
        prof.version = NCR_PROFILE_VERSION;
        prof.size = sizeof(NCR_Profile);
        prof.capabilities = NCR_CAP_RUNTIME_LIFETIME | NCR_CAP_PLATFORM_EVENT_TRACING;
        prof.max_resources = 32;
        const NCR_TracingProvider tp = host.make_provider();
        CHECK(api->seal_profile(ctx, &prof, &tp) == NCR_OK, "seal_profile C2 Win32 ETW failed");
    }

    NCR_Handle resolve_i32(std::string_view type_name, std::string_view method_name,
                           std::string_view sig) const {
        NCR_Handle h = 0;
        CHECK(r1().resolve(ctx, img, ncr_text(type_name),
                           ncr_text(method_name), ncr_text(sig), &h) == NCR_OK,
              "resolve failed");
        return h;
    }

    std::int32_t invoke(NCR_Handle m, const std::int32_t* args = nullptr, U32 count = 0) const {
        std::int32_t out = 0;
        const NCR_Status st = r1().invoke_i32(ctx, m, args, count, &out);
        if (st != NCR_OK) {
            U8 diag[512]{};
            U32 diag_len = 0;
            r0().diagnostic(diag, sizeof(diag), &diag_len);
            NCR_FailureInfo fi{};
            U32 fi_len = 0;
            r1().failure_info(NCR_FAILURE_VERSION, &fi, sizeof(fi), &fi_len);
            std::fprintf(stderr, "invoke_i32 error (method=%llu): st=%d stage=%u tok=0x%08x il=0x%x diag=%s\n",
                         static_cast<unsigned long long>(m),
                         static_cast<int>(st), fi.stage, fi.token, fi.il_offset,
                         reinterpret_cast<const char*>(diag));
        }
        CHECK(st == NCR_OK, "invoke_i32 failed");
        return out;
    }

    NCR_CloseReport drain_and_close(bool test_short_buffer = false) {
        CHECK(r7().request_close(ctx) == NCR_OK, "request_close failed");
        NCR_CloseReport report{};
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        bool tested_short = !test_short_buffer;
        while (std::chrono::steady_clock::now() < deadline) {
            NCR_AsyncProgress prog{};
            U32 needed = 0;
            if (!tested_short) {
                const NCR_Status st = r7().advance(ctx, &prog, nullptr, 0, &needed);
                if (st == NCR_BUFFER_TOO_SMALL) {
                    CHECK(needed == sizeof(NCR_CloseReport), "needed must equal sizeof(NCR_CloseReport)");
                    tested_short = true;
                    continue;
                }
                CHECK(st == NCR_OK && prog.event == NCR_EVENT_PENDING,
                      "expected PENDING or BUFFER_TOO_SMALL on short report");
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
                continue;
            }
            const NCR_Status st = r7().advance(ctx, &prog, &report, sizeof(report), &needed);
            CHECK(st == NCR_OK, "advance failed");
            if (prog.event == NCR_EVENT_CLOSED) {
                CHECK(needed == sizeof(NCR_CloseReport), "closed needed mismatch");
                CHECK(report.context == ctx, "report context mismatch");
                ctx = 0;
                return report;
            }
            CHECK(prog.event == NCR_EVENT_PENDING, "unexpected async event during tracing close");
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        CHECK(false, "timed out waiting for NCR_EVENT_CLOSED");
        return report;
    }
};

void run_scenario_normal_lifecycle(const NCR_ApiR9* api, const std::vector<U8>& corelib,
                                   const std::vector<U8>& fixture) {
    Win32EtwHost host;
    ProfiledContext pc;
    pc.open_and_seal(api, corelib, fixture, host);

    const NCR_Handle m_create = pc.resolve_i32("Test.Driver", "CreateActive", "i32()");
    const NCR_Handle m_emit = pc.resolve_i32("Test.Driver", "EmitActive", "i32(i32)");
    const NCR_Handle m_dispose = pc.resolve_i32("Test.Driver", "DisposeActiveTwice", "i32()");

    CHECK(pc.invoke(m_create) == 1, "expected ConstructionException==null and initial IsEnabled==false");
    CHECK(host.register_calls.load() == 1, "expected 1 real EventRegister call");
    CHECK(host.metadata_calls.load() == 1, "expected 1 real EventSetInformation call");
    CHECK(!host.last_metadata.empty(), "expected non-empty TraceLogging provider metadata");
    CHECK(host.last_name == "NovaCLR.Test80.4.Etw", "provider name mismatch");

    // Disabled write produces zero host calls
    const std::int32_t arg1 = 7;
    CHECK(pc.invoke(m_emit, &arg1, 1) == 0, "expected disabled state before callback enable");
    CHECK(host.write_calls.load() == 0, "disabled EventSource must not call write_event");

    // Foreign OS thread enters CallbackGuard and enables the source
    const NCR_TracingHostGate* gate = host.last_gate;
    const U64 reg_id = host.last_registration_id.load();
    CHECK(gate != nullptr && reg_id != 0, "missing host gate or reg_id");
    std::thread os_enable([&] {
        U64 lease = 0;
        CHECK(gate->try_enter_callback(gate->runtime_context, reg_id, &lease) == NCR_OK,
              "OS try_enter_callback failed");
        CHECK(lease != 0, "callback lease must be nonzero");
        CHECK(gate->update_enable_state(gate->runtime_context, reg_id, lease, 1u, 4u, 0xffull, 0ull) == NCR_OK,
              "OS update_enable_state failed");
        gate->exit_callback(gate->runtime_context, reg_id, lease);
    });
    os_enable.join();

    // Enabled write exercises real EventWriteTransfer for scalars + UTF-8 string
    const std::int32_t arg2 = 42;
    CHECK(pc.invoke(m_emit, &arg2, 1) == 3, "expected IsEnabled() and IsEnabled(Info, 1) both true");
    CHECK(host.write_calls.load() == 2, "expected 2 real EventWriteTransfer calls");
    CHECK(host.events.size() == 2, "expected 2 recorded events");
    CHECK(host.events[0].event_id == 1 && host.events[0].arg_count == 2 &&
          host.events[0].arg_kinds[0] == NCR_TRACE_ARG_I32 && host.events[0].scalar_args[0] == 42u &&
          host.events[0].arg_kinds[1] == NCR_TRACE_ARG_I32 && host.events[0].scalar_args[1] == 77u,
          "scalar event payload mismatch");
    CHECK(host.events[1].event_id == 2 && host.events[1].arg_count == 1 &&
          host.events[1].arg_kinds[0] == NCR_TRACE_ARG_UTF8 &&
          host.events[1].payload == "hello-win32-etw",
          "UTF-8 string event payload mismatch");

    // Explicit idempotent Dispose() twice + post-dispose writes ignored
    CHECK(pc.invoke(m_dispose) == 200, "expected Dispose(true) twice, Dispose(false) zero, post-IsEnabled false");
    CHECK(host.write_calls.load() == 2, "post-dispose WriteEvent must not emit");
    CHECK(host.revoke_calls.load() == 1, "expected exactly 1 revoke_source on Dispose()");

    // close() on profiled context must fail with NCR_WRONG_STATE
    CHECK(pc.r0().close(pc.ctx) == NCR_WRONG_STATE,
          "direct close() on profiled context must return NCR_WRONG_STATE");

    const NCR_CloseReport rep = pc.drain_and_close(/*test_short_buffer=*/true);
    CHECK(rep.status == NCR_OK, "expected clean NCR_OK close report");
    CHECK(host.release_calls.load() == 1, "expected exactly 1 release_source");
    CHECK(host.last_release_reason.load() == NCR_TRACE_RELEASE_EXPLICIT,
          "expected NCR_TRACE_RELEASE_EXPLICIT reason");
    CHECK(host.slots.empty(), "expected 0 leaked Win32 ETW slots");
}

void run_scenario_blocked_callback_drain(const NCR_ApiR9* api, const std::vector<U8>& corelib,
                                         const std::vector<U8>& fixture) {
    Win32EtwHost host;
    host.hold_unregister_worker.store(true, std::memory_order_release);
    ProfiledContext pc;
    pc.open_and_seal(api, corelib, fixture, host);

    const NCR_Handle m_create = pc.resolve_i32("Test.Driver", "CreateActive", "i32()");
    const NCR_Handle m_dispose = pc.resolve_i32("Test.Driver", "DisposeActiveTwice", "i32()");
    CHECK(pc.invoke(m_create) == 1, "CreateActive failed");

    const NCR_TracingHostGate* gate = host.last_gate;
    const U64 reg_id = host.last_registration_id.load();
    std::mutex cb_mu;
    std::condition_variable cb_cv;
    bool cb_entered = false;
    bool cb_release = false;

    std::thread parked_cb([&] {
        U64 lease = 0;
        CHECK(gate->try_enter_callback(gate->runtime_context, reg_id, &lease) == NCR_OK,
              "parked OS callback enter failed");
        CHECK(gate->update_enable_state(gate->runtime_context, reg_id, lease, 1u, 5u, 1ull, 0ull) == NCR_OK,
              "parked OS callback enable failed");
        // Reject wrong-lease update on same thread
        CHECK(gate->update_enable_state(gate->runtime_context, reg_id, lease + 999u, 0u, 0u, 0ull, 0ull) != NCR_OK,
              "bogus callback lease must be rejected");
        {
            std::unique_lock<std::mutex> lock(cb_mu);
            cb_entered = true;
            cb_cv.notify_all();
            cb_cv.wait(lock, [&] { return cb_release; });
        }
        gate->exit_callback(gate->runtime_context, reg_id, lease);
    });

    {
        std::unique_lock<std::mutex> lock(cb_mu);
        cb_cv.wait(lock, [&] { return cb_entered; });
    }

    // Owner calls Dispose() and request_close() while OS callback is parked:
    // MUST NOT deadlock ExecutionGate or call release_source!
    CHECK(pc.invoke(m_dispose) == 200, "Dispose() must not deadlock while OS callback is parked");
    CHECK(api->base.base.request_close(pc.ctx) == NCR_OK, "request_close failed");

    NCR_AsyncProgress prog{};
    NCR_CloseReport rep{};
    U32 needed = 0;
    CHECK(api->base.base.advance(pc.ctx, &prog, &rep, sizeof(rep), &needed) == NCR_OK, "advance failed");
    CHECK(prog.event == NCR_EVENT_PENDING && prog.producers >= 1u,
          "advance must stay PENDING with producers >= 1 while callback/unregister is active");
    CHECK(host.release_calls.load() == 0, "release_source MUST NOT run while callback is in flight");

    // Admission must already be sealed: second try_enter_callback rejected
    U64 second_lease = 777u;
    CHECK(gate->try_enter_callback(gate->runtime_context, reg_id, &second_lease) != NCR_OK,
          "post-revoke try_enter_callback must be rejected");
    CHECK(second_lease == 777u, "failed try_enter_callback must leave *callback_lease untouched");

    // Unblock OS callback AND unregister worker -> single deterministic release + CLOSED
    {
        std::lock_guard<std::mutex> lock(cb_mu);
        cb_release = true;
    }
    cb_cv.notify_all();
    parked_cb.join();

    {
        std::lock_guard<std::mutex> lock(host.mutex);
        host.hold_unregister_worker.store(false, std::memory_order_release);
    }
    host.cv.notify_all();

    const NCR_CloseReport final_rep = pc.drain_and_close();
    CHECK(final_rep.status == NCR_OK, "expected clean NCR_OK after blocked callback exited");
    CHECK(host.release_calls.load() == 1, "expected exactly 1 release_source after drain");
    CHECK(host.slots.empty(), "expected 0 leaked slots");
}

void run_scenario_early_init_rollback(const NCR_ApiR9* api, const std::vector<U8>& corelib,
                                      const std::vector<U8>& fixture) {
    // 3a: Pre-attach EventRegister failure -> 0 revoke, 0 release
    {
        Win32EtwHost host;
        host.fail_register_on_call = 1;
        ProfiledContext pc;
        pc.open_and_seal(api, corelib, fixture, host);
        const NCR_Handle m_fail = pc.resolve_i32("Test.Driver", "CreateFailInit", "i32()");
        CHECK(pc.invoke(m_fail) == 1, "expected ConstructionException != null on EventRegister failure");
        CHECK(host.register_calls.load() == 1, "expected 1 register attempt");
        CHECK(host.revoke_calls.load() == 0, "pre-attach failure must not call revoke_source");
        CHECK(host.release_calls.load() == 0, "pre-attach failure must not call release_source");
        const NCR_CloseReport rep = pc.drain_and_close();
        CHECK(rep.status == NCR_OK, "domain must remain healthy after pre-attach init failure");
    }
    // 3b: Post-attach set_metadata failure -> deterministic EarlyInitRollback
    {
        Win32EtwHost host;
        host.fail_metadata_on_call = 1;
        ProfiledContext pc;
        pc.open_and_seal(api, corelib, fixture, host);
        const NCR_Handle m_fail = pc.resolve_i32("Test.Driver", "CreateFailInit", "i32()");
        CHECK(pc.invoke(m_fail) == 1, "expected ConstructionException != null on set_metadata failure");
        CHECK(host.register_calls.load() == 1, "expected 1 register");
        CHECK(host.metadata_calls.load() == 1, "expected 1 metadata attempt");
        CHECK(host.revoke_calls.load() == 1, "post-attach failure must revoke attached handle");
        const NCR_CloseReport rep = pc.drain_and_close();
        CHECK(rep.status == NCR_OK, "clean close after EarlyInitRollback");
        CHECK(host.release_calls.load() == 1, "EarlyInitRollback must release attached handle exactly once");
        CHECK(host.last_release_reason.load() == NCR_TRACE_RELEASE_EARLY_INIT,
              "expected NCR_TRACE_RELEASE_EARLY_INIT reason");
        CHECK(host.slots.empty(), "expected 0 leaked Win32 ETW handles after EarlyInitRollback");
    }
}

void run_scenario_gc_finalization(const NCR_ApiR9* api, const std::vector<U8>& corelib,
                                  const std::vector<U8>& fixture) {
    Win32EtwHost host;
    ProfiledContext pc;
    pc.open_and_seal(api, corelib, fixture, host);
    const NCR_Handle m_fin = pc.resolve_i32("Test.Driver", "RunFinalizerReclaim", "i32()");
    const std::int32_t counts = pc.invoke(m_fin);
    // DisposeTrueCount == 0, DisposeFalseCount == 1 (authentic EventSource::Finalize!)
    CHECK(counts == 1, "expected Dispose(false)==1 and Dispose(true)==0 via GC finalization");
    CHECK(host.register_calls.load() == 1, "expected 1 registration");
    CHECK(host.revoke_calls.load() == 1, "EventProvider::Finalize must revoke native ETW handle");
    const NCR_CloseReport rep = pc.drain_and_close();
    CHECK(rep.status == NCR_OK, "clean close after finalizer reclaim");
    CHECK(host.release_calls.load() == 1, "expected single release_source");
    CHECK(host.last_release_reason.load() == NCR_TRACE_RELEASE_FINALIZED,
          "expected NCR_TRACE_RELEASE_FINALIZED reason");
}

void run_scenario_indeterminate_release(const NCR_ApiR9* api, const std::vector<U8>& corelib,
                                        const std::vector<U8>& fixture, U32 forced_outcome) {
    Win32EtwHost host;
    host.release_outcome_override = forced_outcome;
    ProfiledContext pc;
    pc.open_and_seal(api, corelib, fixture, host);
    const NCR_Handle m_create = pc.resolve_i32("Test.Driver", "CreateActive", "i32()");
    CHECK(pc.invoke(m_create) == 1, "CreateActive failed");

    // Close domain while active -> release_source returns UNKNOWN/FAILED once ->
    // MUST NOT loop PENDING forever and MUST surface NCR_CALLBACK_FAILED in NCR_CloseReport!
    const NCR_CloseReport rep = pc.drain_and_close(/*test_short_buffer=*/true);
    CHECK(rep.status == NCR_CALLBACK_FAILED, "expected NCR_CALLBACK_FAILED in NCR_CloseReport");
    CHECK(host.release_calls.load() == 1, "release_source MUST NOT be re-invoked on UNKNOWN/FAILED");
}

void run_scenario_active_domain_close_and_rebuild(const NCR_ApiR9* api, const std::vector<U8>& corelib,
                                                  const std::vector<U8>& fixture) {
    {
        Win32EtwHost host;
        ProfiledContext pc;
        pc.open_and_seal(api, corelib, fixture, host);
        const NCR_Handle m_create = pc.resolve_i32("Test.Driver", "CreateActive", "i32()");
        const NCR_Handle m_counts = pc.resolve_i32("Test.Driver", "ReadDisposeCounts", "i32()");
        CHECK(pc.invoke(m_create) == 1, "CreateActive failed");
        CHECK(pc.invoke(m_counts) == 0, "expected 0 dispose counts before close");

        // Close while EventSource is still statically rooted: 0 user finalizers run synchronously;
        // native Win32 ETW handle is revoked & released with DOMAIN_CLOSE!
        const NCR_CloseReport rep = pc.drain_and_close();
        CHECK(rep.status == NCR_OK, "expected clean NCR_OK domain close");
        CHECK(host.release_calls.load() == 1, "expected 1 native release on domain close");
        CHECK(host.last_release_reason.load() == NCR_TRACE_RELEASE_DOMAIN_CLOSE,
              "expected NCR_TRACE_RELEASE_DOMAIN_CLOSE");
        CHECK(host.slots.empty(), "0 leaked Win32 ETW slots");
    }
    // Same-process fresh domain rebuild
    run_scenario_normal_lifecycle(api, corelib, fixture);
}

#endif  // defined(_WIN32)

}  // namespace

int main(int argc, char** argv) {
#if !defined(_WIN32)
    (void)argc;
    (void)argv;
    std::printf("tracing_win32_etw_test: skipped on non-Win32 target\n");
    return 0;
#else
    CHECK(argc >= 2, "usage: tracing_win32_etw_test <framework_dir>");
    const std::filesystem::path corelib_path =
        std::filesystem::path(argv[1]) / "System.Private.CoreLib.dll";
    const auto corelib = read_file(corelib_path);
    const auto fixture = build_event_source_fixture();

    const NCR_Api* base = nullptr;
    CHECK(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR9), &base) == NCR_OK, "ncr_query R9 failed");
    const auto* api = reinterpret_cast<const NCR_ApiR9*>(base);

    run_scenario_normal_lifecycle(api, corelib, fixture);
    run_scenario_blocked_callback_drain(api, corelib, fixture);
    run_scenario_early_init_rollback(api, corelib, fixture);
    run_scenario_gc_finalization(api, corelib, fixture);
    run_scenario_indeterminate_release(api, corelib, fixture, NCR_TRACE_OUTCOME_UNKNOWN);
    run_scenario_indeterminate_release(api, corelib, fixture, NCR_TRACE_OUTCOME_FAILED);
    run_scenario_active_domain_close_and_rebuild(api, corelib, fixture);

    std::printf("tracing_win32_etw_test: ALL 7 REAL WIN32 ETW SCENARIOS PASSED\n");
    return 0;
#endif
}
