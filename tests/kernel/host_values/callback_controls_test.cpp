#include <novaclr/api.h>

#include "loader/framework_input.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <vector>

namespace {

using namespace novaclr;
using U8 = std::uint8_t;
using U16 = std::uint16_t;
using U32 = std::uint32_t;
using U64 = std::uint64_t;
using I32 = std::int32_t;

void check(bool ok, const char* msg, int line) {
    if (!ok) {
        std::fprintf(stderr, "callback_controls_test.cpp:%d: %s\n", line, msg);
        std::exit(1);
    }
}

#define CHECK(cond, msg) check((cond), (msg), __LINE__)

std::vector<U8> read_file(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    const std::streamoff size = stream.tellg();
    CHECK(size > 0 && size <= 64 * 1024 * 1024, "invalid framework file size");
    std::vector<U8> data(static_cast<std::size_t>(size));
    CHECK(static_cast<bool>(stream.seekg(0).read(reinterpret_cast<char*>(data.data()), size)),
          "framework read failed");
    return data;
}

Bytes view(const std::vector<U8>& data) {
    return {data.data(), static_cast<U32>(data.size())};
}

template<std::size_t N>
NCR_Bytes ctext(const char (&lit)[N]) {
    return {reinterpret_cast<const U8*>(lit), static_cast<U32>(N - 1)};
}

// Build valid ECMA-335 PE32/CLI user assemblies exercising all NCR_Callback
// negative controls required by TEST-075:
//   - Primary.dll:
//       0x06000001 Map(i32)->i32         [NCR_HOST, invoke_i32, Cdecl|NoMangle] (valid)
//       0x06000002 MapTwin(i32)->i32     [NCR_HOST, invoke_i32, Cdecl|NoMangle] (same class!)
//       0x06000003 WrongArity(i32,i32)   [NCR_HOST, invoke_i32, Cdecl|NoMangle]
//       0x06000004 WrongTypes(i64)->i64  [NCR_HOST, invoke_i32, Cdecl|NoMangle]
//       0x06000005 WrongEntry(i32)->i32  [NCR_HOST, invoke_other, Cdecl|NoMangle]
//       0x06000006 WrongConv(i32)->i32   [NCR_HOST, invoke_i32, StdCall|NoMangle (0x301)]
//       0x06000007 WrongExact(i32)->i32  [NCR_HOST, invoke_i32, Cdecl only (0x200)]
//       0x06000008 WrongMod(i32)->i32    [NCR_OTHER, invoke_i32, Cdecl|NoMangle]
//       0x06000009..0x06000011 wrappers calling each import + Plain(i32)->i32
//   - Secondary.dll (distinct assembly & GUID):
//       0x06000001 Map(i32)->i32         [NCR_HOST, invoke_i32, Cdecl|NoMangle]
//       (identical MethodDef token 0x06000001 in a different loaded image!)
std::vector<U8> build_callback_assembly(const loader::FrameworkInput& runtime_fx, bool primary) {
    std::vector<U8> strings(1, 0);
    auto add_str = [&](const char* s) -> U16 {
        const auto off = static_cast<U16>(strings.size());
        while (*s) strings.push_back(static_cast<U8>(*s++));
        strings.push_back(0);
        return off;
    };
    std::vector<U8> blobs(1, 0);
    auto add_blob = [&](const std::vector<U8>& data) -> U16 {
        const auto off = static_cast<U16>(blobs.size());
        CHECK(data.size() < 128, "blob too large");
        blobs.push_back(static_cast<U8>(data.size()));
        blobs.insert(blobs.end(), data.begin(), data.end());
        return off;
    };

    const auto& rt_tables = runtime_fx.image().tables();
    const U16 rt_maj = static_cast<U16>(rt_tables.column(0x20000001u, 1));
    const U16 rt_min = static_cast<U16>(rt_tables.column(0x20000001u, 2));
    const U16 rt_bld = static_cast<U16>(rt_tables.column(0x20000001u, 3));
    const U16 rt_rev = static_cast<U16>(rt_tables.column(0x20000001u, 4));
    const auto rt_tok = runtime_fx.token();
    const U16 rt_pkt = add_blob({rt_tok.begin(), rt_tok.end()});

    const U16 sig_i32_1 = add_blob({0x00, 0x01, 0x08, 0x08});       // static i32(i32)
    const U16 sig_i32_2 = add_blob({0x00, 0x02, 0x08, 0x08, 0x08}); // static i32(i32, i32)
    const U16 sig_i64_1 = add_blob({0x00, 0x01, 0x0a, 0x0a});       // static i64(i64)

    const U16 s_mod = add_str(primary ? "CallbackPrimary.dll" : "CallbackSecondary.dll");
    const U16 s_asm = add_str(primary ? "CallbackPrimary" : "CallbackSecondary");
    const U16 s_rt = add_str("System.Runtime");
    const U16 s_sys = add_str("System");
    const U16 s_obj = add_str("Object");
    const U16 s_module = add_str("<Module>");
    const U16 s_ns = add_str("Independent");
    const U16 s_cls = add_str("Callbacks");
    const U16 s_host = add_str("NCR_HOST");
    const U16 s_other = add_str("NCR_OTHER");
    const U16 s_entry_ok = add_str("invoke_i32");
    const U16 s_entry_bad = add_str("invoke_other");

    struct MethodRow { U32 rva; U16 impl; U16 flags; U16 name; U16 sig; };
    struct ImplMapRow { U16 flags; U16 forwarded; U16 import_name; U16 scope; };
    struct Body { U32 rva; std::vector<U8> il; };

    std::vector<MethodRow> methods;
    std::vector<ImplMapRow> implmaps;
    std::vector<Body> bodies;
    U32 next_rva = 0x2080u;

    auto add_pinvoke = [&](const char* name, U16 sig, U16 map_flags, U16 import_name, U16 mod_rid) {
        const auto rid = static_cast<U16>(methods.size() + 1);
        methods.push_back({0u, 0x0080u, 0x2096u, add_str(name), sig});
        implmaps.push_back({map_flags, static_cast<U16>((rid << 1) | 1u), import_name, mod_rid});
    };
    auto add_managed = [&](const char* name, U16 sig, std::vector<U8> il) {
        const U32 rva = next_rva;
        next_rva += 0x20u;
        methods.push_back({rva, 0u, 0x0096u, add_str(name), sig});
        bodies.push_back({rva, std::move(il)});
    };

    // MethodDef 1 (0x06000001) in BOTH Primary and Secondary: Map(i32)->i32.
    add_pinvoke("Map", sig_i32_1, 0x0201u, s_entry_ok, 1u);

    if (primary) {
        add_pinvoke("MapTwin",    sig_i32_1, 0x0201u, s_entry_ok,  1u); // 0x06000002
        add_pinvoke("WrongArity", sig_i32_2, 0x0201u, s_entry_ok,  1u); // 0x06000003
        add_pinvoke("WrongTypes", sig_i64_1, 0x0201u, s_entry_ok,  1u); // 0x06000004
        add_pinvoke("WrongEntry", sig_i32_1, 0x0201u, s_entry_bad, 1u); // 0x06000005
        add_pinvoke("WrongConv",  sig_i32_1, 0x0301u, s_entry_ok,  1u); // 0x06000006
        add_pinvoke("WrongExact", sig_i32_1, 0x0200u, s_entry_ok,  1u); // 0x06000007
        add_pinvoke("WrongMod",   sig_i32_1, 0x0201u, s_entry_ok,  2u); // 0x06000008

        add_managed("Apply", sig_i32_1, {
            0x02, 0x28, 0x01, 0x00, 0x00, 0x06, 0x1d, 0x58, 0x2a
        });
        add_managed("ApplyTwin", sig_i32_1, {
            0x02, 0x28, 0x02, 0x00, 0x00, 0x06, 0x1d, 0x58, 0x2a
        });
        add_managed("CallWrongArity", sig_i32_1, {
            0x02, 0x02, 0x28, 0x03, 0x00, 0x00, 0x06, 0x2a
        });
        add_managed("CallWrongTypes", sig_i32_1, {
            0x02, 0x6a, 0x28, 0x04, 0x00, 0x00, 0x06, 0x69, 0x2a
        });
        add_managed("CallWrongEntry", sig_i32_1, {
            0x02, 0x28, 0x05, 0x00, 0x00, 0x06, 0x2a
        });
        add_managed("CallWrongConv", sig_i32_1, {
            0x02, 0x28, 0x06, 0x00, 0x00, 0x06, 0x2a
        });
        add_managed("CallWrongExact", sig_i32_1, {
            0x02, 0x28, 0x07, 0x00, 0x00, 0x06, 0x2a
        });
        add_managed("CallWrongMod", sig_i32_1, {
            0x02, 0x28, 0x08, 0x00, 0x00, 0x06, 0x2a
        });
        add_managed("Plain", sig_i32_1, {
            0x02, 0x17, 0x58, 0x2a
        });
    } else {
        add_managed("ApplyOther", sig_i32_1, {
            0x02, 0x28, 0x01, 0x00, 0x00, 0x06, 0x1d, 0x58, 0x2a
        });
    }

    std::vector<U8> md;
    auto put = [&](U32 pos, U32 val, U32 width = 4) {
        for (U32 i = 0; i < width; ++i) md[pos + i] = static_cast<U8>(val >> (8 * i));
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
    auto align4 = [&] { while (md.size() % 4) md.push_back(0); };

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
                               (U64{1} << 6) | (U64{1} << 26) | (U64{1} << 28) |
                               (U64{1} << 32) | (U64{1} << 35);
    app64(valid_mask);
    app64(0);
    // Module(1), TypeRef(1), TypeDef(2), MethodDef(N), ModuleRef(2), ImplMap(K), Assembly(1), AssemblyRef(1)
    app(1);
    app(1);
    app(2);
    app(static_cast<U32>(methods.size()));
    app(2);
    app(static_cast<U32>(implmaps.size()));
    app(1);
    app(1);

    // Module
    app(0, 2); app(s_mod, 2); app(1, 2); app(0, 2); app(0, 2);
    // TypeRef 1: System.Object in AssemblyRef 1 -> ResolutionScope = (1 << 2) | 2 = 6
    app(6, 2); app(s_obj, 2); app(s_sys, 2);
    // TypeDef 1: <Module>; TypeDef 2: Independent.Callbacks
    app(0, 4); app(s_module, 2); app(0, 2); app(0, 2); app(1, 2); app(1, 2);
    app(0x00100101u, 4); app(s_cls, 2); app(s_ns, 2); app(5, 2); app(1, 2); app(1, 2);
    // MethodDef
    for (const auto& m : methods) {
        app(m.rva, 4); app(m.impl, 2); app(m.flags, 2); app(m.name, 2); app(m.sig, 2); app(1, 2);
    }
    // ModuleRef 1: NCR_HOST, ModuleRef 2: NCR_OTHER
    app(s_host, 2);
    app(s_other, 2);
    // ImplMap
    for (const auto& row : implmaps) {
        app(row.flags, 2); app(row.forwarded, 2); app(row.import_name, 2); app(row.scope, 2);
    }
    // Assembly
    app(0x8004u, 4); app(1, 2); app(0, 2); app(0, 2); app(0, 2);
    app(0, 4); app(0, 2); app(s_asm, 2); app(0, 2);
    // AssemblyRef (System.Runtime)
    app(rt_maj, 2); app(rt_min, 2); app(rt_bld, 2); app(rt_rev, 2);
    app(0, 4); app(rt_pkt, 2); app(s_rt, 2); app(0, 2); app(0, 2);
    close_stream(h_til, til_start);

    const U32 str_start = static_cast<U32>(md.size());
    md.insert(md.end(), strings.begin(), strings.end());
    close_stream(h_str, str_start);

    const U32 blb_start = static_cast<U32>(md.size());
    md.insert(md.end(), blobs.begin(), blobs.end());
    close_stream(h_blb, blb_start);

    const U32 guid_start = static_cast<U32>(md.size());
    const U8 seed = primary ? 0x41u : 0x71u;
    for (U32 i = 0; i < 16; ++i) md.push_back(static_cast<U8>(seed + i));
    close_stream(h_gds, guid_start);

    const U32 us_start = static_cast<U32>(md.size());
    md.push_back(0);
    close_stream(h_us, us_start);

    CHECK(next_rva <= 0x2400u && md.size() <= 0x1a00u, "callback assembly layout overflow");
    std::vector<U8> pe(0x2200, 0);
    auto w = [&](U32 off, U32 val, U32 width = 4) {
        for (U32 i = 0; i < width; ++i) pe[off + i] = static_cast<U8>(val >> (8 * i));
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
    w(cli + 8, 0x2400u, 4);
    w(cli + 12, static_cast<U32>(md.size()), 4);
    w(cli + 16, 1, 4);

    for (const auto& body : bodies) {
        CHECK(body.il.size() < 64, "tiny body overflow");
        const U32 off = 0x200u + (body.rva - 0x2000u);
        pe[off] = static_cast<U8>((body.il.size() << 2) | 2u);
        std::memcpy(pe.data() + off + 1, body.il.data(), body.il.size());
    }
    std::memcpy(pe.data() + 0x600, md.data(), md.size());
    return pe;
}

NCR_Status NCR_CALL test_callback(void* user, I32 input, I32* output) {
    auto* calls = static_cast<U32*>(user);
    ++(*calls);
    *output = input * 2;
    return NCR_OK;
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 2, "usage: callback_controls_test <framework-dir>");
    const std::filesystem::path fx(argv[1]);
    const auto core_bytes = read_file(fx / "System.Private.CoreLib.dll");
    const auto rt_bytes = read_file(fx / "System.Runtime.dll");
    const loader::FrameworkInput rt_fx(view(rt_bytes), "win-x64", loader::FrameworkRole::Runtime);

    const auto primary_pe = build_callback_assembly(rt_fx, true);
    const auto secondary_pe = build_callback_assembly(rt_fx, false);

    const NCR_Api* base = nullptr;
    CHECK(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR8), &base) == NCR_OK &&
          base && base->size >= sizeof(NCR_ApiR8),
          "R8 API negotiation failed");
    const auto& r8 = *reinterpret_cast<const NCR_ApiR8*>(base);
    const auto& r3 = r8.base.base.base;
    const auto& r1 = r3.base;

    // 1. TEST-075.5: resolve_values on a scalar-only (no framework) sealed context must refuse.
    {
        NCR_Handle ctx = 0, img = 0, method = 0;
        CHECK(base->create(&ctx) == NCR_OK, "create scalar ctx");
        CHECK(r1.load(ctx, {primary_pe.data(), static_cast<U32>(primary_pe.size())}, &img) == NCR_OK,
              "load primary without framework");
        CHECK(r1.seal(ctx) == NCR_OK, "seal scalar ctx");
        CHECK(r8.resolve_values(ctx, img, ctext("Independent.Callbacks"), ctext("Plain"),
                                ctext("i32(i32)"), &method) == NCR_UNSUPPORTED && method == 0,
              "resolve_values succeeded without framework");
        NCR_FailureInfo info{};
        U32 needed = 0;
        CHECK(r1.failure_info(NCR_FAILURE_VERSION, &info, sizeof(info), &needed) == NCR_OK &&
              info.status == NCR_UNSUPPORTED && info.steps == 0 && info.effects == 0,
              "no-framework resolve_values had side effects");
        CHECK(base->close(ctx) == NCR_OK, "close scalar ctx");
    }

    // 2. Managed R8 context with BOTH Primary.dll and Secondary.dll loaded.
    NCR_Handle ctx = 0, primary_img = 0, secondary_img = 0, core_img = 0, rt_img = 0;
    CHECK(base->create(&ctx) == NCR_OK, "create R8 ctx");
    CHECK(r1.load(ctx, {primary_pe.data(), static_cast<U32>(primary_pe.size())}, &primary_img) == NCR_OK,
          "load Primary");
    CHECK(r1.load(ctx, {secondary_pe.data(), static_cast<U32>(secondary_pe.size())}, &secondary_img) == NCR_OK,
          "load Secondary");
    CHECK(r3.load_framework(ctx, {core_bytes.data(), static_cast<U32>(core_bytes.size())}, &core_img) == NCR_OK,
          "load CoreLib");
    CHECK(r3.load_framework(ctx, {rt_bytes.data(), static_cast<U32>(rt_bytes.size())}, &rt_img) == NCR_OK,
          "load System.Runtime");
    CHECK(r1.seal(ctx) == NCR_OK, "seal R8 ctx");

    auto resolve = [&](NCR_Handle img, const char* name) {
        NCR_Handle m = 0;
        const NCR_Bytes n{reinterpret_cast<const U8*>(name), static_cast<U32>(std::strlen(name))};
        CHECK(r8.resolve_values(ctx, img, ctext("Independent.Callbacks"), n, ctext("i32(i32)"), &m) == NCR_OK && m,
              "resolve_values failed");
        return m;
    };

    U32 calls = 0;
    auto expect_ok = [&](NCR_Handle m, NCR_Handle grant_img, U32 grant_tok, I32 input, I32 expected) {
        calls = 0;
        const NCR_Value arg{NCR_VALUE_I32, 0u, static_cast<U64>(static_cast<U32>(input))};
        const NCR_Callback grant{grant_img, grant_tok, 0u, test_callback, &calls};
        NCR_Value out{99u, 1u, 1u};
        NCR_Handle err = 88u;
        CHECK(r8.invoke_values(ctx, m, &arg, 1, &grant, &out, &err) == NCR_OK,
              "expected authorized callback success");
        CHECK(calls == 1 && out.kind == NCR_VALUE_I32 && out.reserved == 0u &&
              static_cast<I32>(out.bits) == expected && err == 88u,
              "authorized callback result mismatch");
    };

    auto expect_rejected = [&](NCR_Handle m, const NCR_Callback* grant, const char* label) {
        calls = 0;
        const NCR_Value arg{NCR_VALUE_I32, 0u, 11u};
        NCR_Value out{77u, 0u, 77u};
        NCR_Handle err = 88u;
        const auto st = r8.invoke_values(ctx, m, &arg, 1, grant, &out, &err);
        if (st != NCR_UNSUPPORTED) {
            std::fprintf(stderr, "Case %s returned status %d (expected NCR_UNSUPPORTED)\n", label, st);
            std::exit(1);
        }
        CHECK(calls == 0 && out.kind == 77u && out.bits == 77u && err == 88u,
              "rejected callback entered host or modified output sentinels");
        NCR_FailureInfo info{};
        U32 needed = 0;
        CHECK(r1.failure_info(NCR_FAILURE_VERSION, &info, sizeof(info), &needed) == NCR_OK &&
              info.status == NCR_UNSUPPORTED && info.steps == 0 && info.effects == 0,
              "rejected callback was not zero-step/zero-effect");
    };

    const NCR_Handle m_apply = resolve(primary_img, "Apply");
    const NCR_Handle m_apply_twin = resolve(primary_img, "ApplyTwin");
    const NCR_Handle m_apply_other = resolve(secondary_img, "ApplyOther");

    // Positive controls on both Primary and Secondary with exact matching image+token grants.
    expect_ok(m_apply, primary_img, 0x06000001u, 11, 29);
    expect_ok(m_apply_twin, primary_img, 0x06000002u, 11, 29);
    expect_ok(m_apply_other, secondary_img, 0x06000001u, 11, 29);

    // Negative Control A: Same MethodDef token (0x06000001) in a DIFFERENT loaded image.
    const NCR_Callback wrong_image_same_token{secondary_img, 0x06000001u, 0u, test_callback, &calls};
    expect_rejected(m_apply, &wrong_image_same_token, "same-token-different-image-primary");
    const NCR_Callback wrong_image_same_token_rev{primary_img, 0x06000001u, 0u, test_callback, &calls};
    expect_rejected(m_apply_other, &wrong_image_same_token_rev, "same-token-different-image-secondary");

    // Negative Control B: Same-class sibling NCR_HOST import (Map granted while calling MapTwin, and vice versa).
    const NCR_Callback grant_map{primary_img, 0x06000001u, 0u, test_callback, &calls};
    const NCR_Callback grant_twin{primary_img, 0x06000002u, 0u, test_callback, &calls};
    expect_rejected(m_apply_twin, &grant_map, "same-class-sibling-map-for-twin");
    expect_rejected(m_apply, &grant_twin, "same-class-sibling-twin-for-map");

    // Negative Control C: Revoked (NULL) grant on valid import.
    expect_rejected(m_apply, nullptr, "null-grant");

    // Negative Control D: All wrong-signature / wrong-EntryPoint / wrong-CallingConvention /
    // missing-ExactSpelling / wrong-module imports rejected even with exact matching image+token grant!
    struct BadCase {
        const char* wrapper;
        U32 import_token;
    };
    const BadCase bad_cases[] = {
        {"CallWrongArity", 0x06000003u},
        {"CallWrongTypes", 0x06000004u},
        {"CallWrongEntry", 0x06000005u},
        {"CallWrongConv",  0x06000006u},
        {"CallWrongExact", 0x06000007u},
        {"CallWrongMod",   0x06000008u},
    };
    for (const auto& item : bad_cases) {
        const NCR_Handle m = resolve(primary_img, item.wrapper);
        const NCR_Callback self_grant{primary_img, item.import_token, 0u, test_callback, &calls};
        expect_rejected(m, &self_grant, item.wrapper);
    }

    // Context remains healthy after all prepare-time rejections.
    expect_ok(m_apply, primary_img, 0x06000001u, 15, 37);
    CHECK(base->close(ctx) == NCR_OK, "close R8 ctx");
    std::puts("R8 callback controls OK: same-token-diff-image, same-class sibling, 5 bad signatures, wrong module, no-fx resolve_values");
    return 0;
}
