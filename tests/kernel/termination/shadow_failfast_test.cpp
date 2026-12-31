#include <novaclr/api.h>

#include "bcl/net10/service_catalog.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <array>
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

constexpr I32 sentinel = 0x51525354;

void require(bool ok, const char* message) {
    if (!ok) {
        throw std::runtime_error(message);
    }
}

std::vector<U8> read_file(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const std::streamoff size = file.tellg();
    require(size > 0 && size <= UINT32_MAX, "Invalid framework file size");
    std::vector<U8> data(static_cast<std::size_t>(size));
    file.seekg(0);
    require(file.read(reinterpret_cast<char*>(data.data()), size).good(), "Framework read failed");
    return data;
}

Bytes view(const std::vector<U8>& data) {
    return {data.data(), static_cast<U32>(data.size())};
}

// Build a valid ECMA-335 PE32/CLI user assembly declaring:
//   - user `System.Environment` with `public static int ShadowCalls` and
//     `public static void FailFast(string message)` (ordinary managed IL),
//   - `Nova.Tests.ShadowTermination`:
//       - `RunShadow(int x)`: x == 0 -> 17; else calls user
//         `System.Environment::FailFast(null)` and returns ShadowCalls * 100 + x.
//       - `RunReal(int x)`: x == 0 -> 29; else calls CoreLib
//         `[System.Runtime]System.Environment::FailFast(string)` and returns 99.
struct ShadowAssembly {
    std::vector<U8> pe;
    U32 user_failfast = 0;
    U32 run_shadow = 0;
    U32 run_real = 0;

    explicit ShadowAssembly(const loader::FrameworkInput& runtime_fx) {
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
            require(data.size() < 128, "Blob too large");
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

        const U16 sig_failfast = add_blob({0x00, 0x01, 0x01, 0x0e}); // static void(string)
        const U16 sig_i32_i32 = add_blob({0x00, 0x01, 0x08, 0x08});  // static int32(int32)
        const U16 sig_f_i32 = add_blob({0x06, 0x08});                // int32 field

        const U16 s_mod = add_str("ShadowTermination.dll");
        const U16 s_asm = add_str("ShadowTermination");
        const U16 s_rt = add_str("System.Runtime");
        const U16 s_sys = add_str("System");
        const U16 s_obj = add_str("Object");
        const U16 s_env = add_str("Environment");
        const U16 s_ff = add_str("FailFast");
        const U16 s_cnt = add_str("ShadowCalls");
        const U16 s_ns = add_str("Nova.Tests");
        const U16 s_cls = add_str("ShadowTermination");
        const U16 s_run_shadow = add_str("RunShadow");
        const U16 s_run_real = add_str("RunReal");
        const U16 s_module_type = add_str("<Module>");

        // Place three tiny method bodies in .text at RVAs 0x2080, 0x20a0, 0x20e0.
        constexpr U32 rva_user_ff = 0x2080u;
        constexpr U32 rva_run_shadow = 0x20a0u;
        constexpr U32 rva_run_real = 0x20e0u;

        // 1. User System.Environment::FailFast(string): ++ShadowCalls; ret;
        const std::vector<U8> il_user_ff = {
            0x7e, 0x01, 0x00, 0x00, 0x04, // ldsfld 0x04000001
            0x17,                         // ldc.i4.1
            0x58,                         // add
            0x80, 0x01, 0x00, 0x00, 0x04, // stsfld 0x04000001
            0x2a                          // ret
        };
        // 2. RunShadow(int x): if (x == 0) return 17; FailFast(null); return ShadowCalls * 100 + x;
        const std::vector<U8> il_run_shadow = {
            0x02,                         // ldarg.0
            0x2d, 0x03,                   // brtrue.s +3 -> 6
            0x1f, 0x11,                   // ldc.i4.s 17
            0x2a,                         // ret
            0x14,                         // ldnull
            0x28, 0x01, 0x00, 0x00, 0x06, // call 0x06000001 (user Environment::FailFast)
            0x7e, 0x01, 0x00, 0x00, 0x04, // ldsfld 0x04000001
            0x1f, 0x64,                   // ldc.i4.s 100
            0x5a,                         // mul
            0x02,                         // ldarg.0
            0x58,                         // add
            0x2a                          // ret
        };
        // 3. RunReal(int x): if (x == 0) return 29; [System.Runtime]Environment.FailFast(null); return 99;
        const std::vector<U8> il_run_real = {
            0x02,                         // ldarg.0
            0x2d, 0x03,                   // brtrue.s +3 -> 6
            0x1f, 0x1d,                   // ldc.i4.s 29
            0x2a,                         // ret
            0x14,                         // ldnull
            0x28, 0x01, 0x00, 0x00, 0x0a, // call 0x0a000001 (CoreLib Environment::FailFast)
            0x1f, 0x63,                   // ldc.i4.s 99
            0x2a                          // ret
        };

        user_failfast = 0x06000001u;
        run_shadow = 0x06000002u;
        run_real = 0x06000003u;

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
        put(0, 0x424a5342u); // BSJB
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
                                   (U64{1} << 32) | (U64{1} << 35);
        app64(valid_mask);
        app64(0);
        // Row counts: Module(1), TypeRef(2), TypeDef(3), Field(1), MethodDef(3),
        // MemberRef(1), Assembly(1), AssemblyRef(1)
        app(1); app(2); app(3); app(1); app(3); app(1); app(1); app(1);

        // Module
        app(0, 2); app(s_mod, 2); app(1, 2); app(0, 2); app(0, 2);
        // TypeRef: AssemblyRef 1 -> ResolutionScope = (1 << 2) | 2 = 6
        app(6, 2); app(s_obj, 2); app(s_sys, 2); // 1: System.Object
        app(6, 2); app(s_env, 2); app(s_sys, 2); // 2: System.Environment
        // TypeDef
        constexpr U32 pub_sealed_bfi = 0x00100101u;
        constexpr U16 obj_extends = 5; // TypeRef 1 -> (1 << 2) | 1
        app(0, 4); app(s_module_type, 2); app(0, 2); app(0, 2); app(1, 2); app(1, 2);
        app(pub_sealed_bfi, 4); app(s_env, 2); app(s_sys, 2); app(obj_extends, 2); app(1, 2); app(1, 2);
        app(pub_sealed_bfi, 4); app(s_cls, 2); app(s_ns, 2); app(obj_extends, 2); app(2, 2); app(2, 2);
        // Field 1: ShadowCalls
        app(0x0016u, 2); app(s_cnt, 2); app(sig_f_i32, 2);
        // MethodDef 1..3
        app(rva_user_ff, 4);    app(0, 2); app(0x0096u, 2); app(s_ff, 2);         app(sig_failfast, 2); app(1, 2);
        app(rva_run_shadow, 4); app(0, 2); app(0x0096u, 2); app(s_run_shadow, 2); app(sig_i32_i32, 2);  app(1, 2);
        app(rva_run_real, 4);   app(0, 2); app(0x0096u, 2); app(s_run_real, 2);   app(sig_i32_i32, 2);  app(1, 2);
        // MemberRef 1: TypeRef 2 (System.Environment)::FailFast(string) -> parent = (2 << 3) | 1 = 17
        app(17, 2); app(s_ff, 2); app(sig_failfast, 2);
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
        for (U32 i = 0; i < 16; ++i) md.push_back(static_cast<U8>(0x31 + i));
        close_stream(h_gds, guid_start);

        const U32 us_start = static_cast<U32>(md.size());
        md.push_back(0);
        close_stream(h_us, us_start);

        require(md.size() <= 0x1c00, "Metadata exceeds section");
        pe.assign(0x2200, 0);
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
        w(cli + 8, 0x2200u, 4);
        w(cli + 12, static_cast<U32>(md.size()), 4);
        w(cli + 16, 1, 4);

        auto write_tiny = [&](U32 rva, const std::vector<U8>& il) {
            require(il.size() < 64, "Tiny IL too large");
            const U32 off = 0x200u + (rva - 0x2000u);
            pe[off] = static_cast<U8>((il.size() << 2) | 2u);
            std::memcpy(pe.data() + off + 1, il.data(), il.size());
        };
        write_tiny(rva_user_ff, il_user_ff);
        write_tiny(rva_run_shadow, il_run_shadow);
        write_tiny(rva_run_real, il_run_real);
        std::memcpy(pe.data() + 0x400, md.data(), md.size());
    }

    Bytes bytes() const { return {pe.data(), static_cast<U32>(pe.size())}; }
};

struct Trace {
    std::array<U32, 256> methods{};
    std::size_t count = 0;

    static void record(void* user, U32 method, U32 pc, U32) noexcept {
        auto& self = *static_cast<Trace*>(user);
        if (!pc && self.count < self.methods.size()) {
            self.methods[self.count++] = method;
        }
    }
};

template<std::size_t N>
NCR_Bytes ctext(const char (&lit)[N]) {
    return {reinterpret_cast<const U8*>(lit), static_cast<U32>(N - 1)};
}

void verify_driver(const types::BindingScope& scope, const ShadowAssembly& fixture) {
    // 1. User same-name System.Environment::FailFast must classify as ordinary Managed IL.
    require(bcl::net10::classify_service(scope, {0, fixture.user_failfast}) ==
            bcl::net10::Service::Managed,
            "Same-name user System.Environment.FailFast was misclassified as a CoreLib service");
    require(bcl::net10::classify_service_at(scope, {0, fixture.run_shadow}, {0, fixture.user_failfast}) ==
            bcl::net10::Service::Managed,
            "Same-name user FailFast call site was not classified as Managed");

    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    vm::StaticState statics;
    runtime::ManagedServices services{table, layouts, heap, true};

    const auto shadow_id = table.entry({0, fixture.run_shadow});
    const auto shadow_plan = prepare::plan_managed(table, shadow_id);
    for (const auto& method : shadow_plan.methods) {
        for (const auto& site : method.checked.sites) {
            require(site.binding.service != static_cast<U32>(bcl::net10::Service::RefuseFailFast),
                    "User shadow FailFast plan unexpectedly bound RefuseFailFast");
        }
    }
    const auto shadow_prog = runtime::compile_calls(shadow_plan, statics);

    auto call_shadow = [&](I32 arg, Trace& trace, runtime::CallStatus& status) {
        trace.count = 0;
        interp::Execution exec{100000};
        exec.user = &trace;
        exec.method_trace = Trace::record;
        return runtime::invoke_calls(shadow_prog, statics, &arg, 1, exec, {}, &status, &services);
    };

    Trace trace{};
    runtime::CallStatus status{};
    require(call_shadow(0, trace, status) == 17 && !status.fail_fast && !status.faulted &&
            !status.wrote_statics && trace.count == 1,
            "Normal branch before shadow FailFast failed or touched statics");

    require(call_shadow(5, trace, status) == 105 && !status.fail_fast && !status.faulted &&
            status.wrote_statics && trace.count == 2,
            "Same-name user System.Environment.FailFast did not execute normally");
    const auto& called = shadow_prog.method(trace.methods[1]);
    require(called.image == 0 && called.token == fixture.user_failfast,
            "Trace did not record ordinary user System.Environment.FailFast entry");

    require(call_shadow(6, trace, status) == 206 && !status.fail_fast && !status.faulted,
            "Repeated user shadow FailFast call lost static state");

    // 2. Real CoreLib Environment.FailFast control on the same assembly.
    const auto real_id = table.entry({0, fixture.run_real});
    const auto real_prog = runtime::compile_calls(prepare::plan_managed(table, real_id), statics);
    interp::Execution ok_exec{100000};
    runtime::CallStatus ok_status{};
    I32 zero = 0;
    require(runtime::invoke_calls(real_prog, statics, &zero, 1, ok_exec, {}, &ok_status, &services) == 29 &&
            !ok_status.fail_fast && !ok_status.faulted,
            "Real FailFast untaken normal branch failed");

    interp::Execution fail_exec{100000};
    runtime::CallStatus fail_status{};
    I32 trigger = 1;
    bool refused = false;
    try {
        (void)runtime::invoke_calls(real_prog, statics, &trigger, 1, fail_exec, {}, &fail_status, &services);
    } catch (const Failure& failure) {
        refused = true;
        require(failure.code == Error::Unsupported && failure.image_index == 1 &&
                failure.steps > 0 && fail_status.fail_fast && fail_status.faulted &&
                !fail_status.handlers && !fail_status.cleanups && !fail_status.filters,
                "Real CoreLib FailFast did not report terminal fault with zero unwind");
    }
    require(refused, "Real CoreLib FailFast unexpectedly returned");
}

void verify_host(const types::BindingScope& scope) {
    const NCR_Api* base = nullptr;
    require(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR3), &base) == NCR_OK &&
            base && base->size >= sizeof(NCR_ApiR3),
            "Failed to negotiate R3 API");
    const auto& r3 = *reinterpret_cast<const NCR_ApiR3*>(base);
    const auto& api = r3.base;

    NCR_Handle ctx = 0;
    require(base->create(&ctx) == NCR_OK && ctx, "create failed");
    NCR_Handle images[3]{};
    for (U32 i = 0; i < 3; ++i) {
        const auto file = scope.image(i).file();
        const auto loader = i == 0 ? api.load : r3.load_framework;
        require(loader(ctx, {file.data, file.size}, &images[i]) == NCR_OK && images[i], "load failed");
    }
    require(api.seal(ctx) == NCR_OK, "seal failed");

    NCR_Handle m_shadow = 0, m_real = 0;
    require(api.resolve(ctx, images[0], ctext("Nova.Tests.ShadowTermination"),
                        ctext("RunShadow"), ctext("i32(i32)"), &m_shadow) == NCR_OK,
            "resolve RunShadow failed");
    require(api.resolve(ctx, images[0], ctext("Nova.Tests.ShadowTermination"),
                        ctext("RunReal"), ctext("i32(i32)"), &m_real) == NCR_OK,
            "resolve RunReal failed");

    I32 arg = 0, res = sentinel;
    require(api.invoke_i32(ctx, m_shadow, &arg, 1, &res) == NCR_OK && res == 17,
            "C ABI RunShadow(0) mismatch");
    arg = 5;
    res = sentinel;
    require(api.invoke_i32(ctx, m_shadow, &arg, 1, &res) == NCR_OK && res == 105,
            "C ABI RunShadow(5) mismatch");
    arg = 6;
    res = sentinel;
    require(api.invoke_i32(ctx, m_shadow, &arg, 1, &res) == NCR_OK && res == 206,
            "C ABI RunShadow(6) mismatch");

    // Context remains healthy; check normal branch of RunReal before triggering real FailFast.
    arg = 0;
    res = sentinel;
    require(api.invoke_i32(ctx, m_real, &arg, 1, &res) == NCR_OK && res == 29,
            "C ABI RunReal(0) mismatch");

    arg = 1;
    res = sentinel;
    require(api.invoke_i32(ctx, m_real, &arg, 1, &res) == NCR_UNSUPPORTED && res == sentinel,
            "C ABI RunReal(1) did not reject with preserved sentinel");
    NCR_FailureInfo info{};
    U32 needed = 0;
    require(api.failure_info(NCR_FAILURE_VERSION, &info, sizeof(info), &needed) == NCR_OK &&
            needed == sizeof(info) && info.context == ctx &&
            info.status == NCR_UNSUPPORTED && info.stage == NCR_STAGE_EXECUTE &&
            info.health == NCR_HEALTH_FAULTED && info.disposition == NCR_DISPOSITION_CLOSE_ONLY &&
            info.image == images[1] && info.method == m_real && info.steps > 0 &&
            info.effects == NCR_EFFECT_ENTERED,
            "C ABI terminal failure_info mismatch");

    // Faulted context must reject even the known-good shadow entry, then close and recreate cleanly.
    arg = 0;
    res = sentinel;
    require(api.invoke_i32(ctx, m_shadow, &arg, 1, &res) == NCR_WRONG_STATE && res == sentinel,
            "Faulted context admitted RunShadow");
    require(base->close(ctx) == NCR_OK, "close faulted context failed");
    NCR_Handle fresh = 0;
    require(base->create(&fresh) == NCR_OK && fresh && fresh != ctx && base->close(fresh) == NCR_OK,
            "Host failed to recover after terminal fault");
}

}  // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 2, "Expected framework directory");
        const std::filesystem::path fx(argv[1]);
        const loader::FrameworkInput core(view(read_file(fx / "System.Private.CoreLib.dll")),
                                          "win-x64", loader::FrameworkRole::CoreLib);
        const loader::FrameworkInput rt(view(read_file(fx / "System.Runtime.dll")),
                                        "win-x64", loader::FrameworkRole::Runtime);
        const ShadowAssembly fixture(rt);
        const metadata::CliImage user(fixture.bytes());
        const types::BindingScope scope({&user, &core.image(), &rt.image()}, {&core, &rt});
        verify_driver(scope, fixture);
        verify_host(scope);
        std::puts("Shadow FailFast OK: user System.Environment.FailFast runs as Managed IL, CoreLib FailFast terminates");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "Failure code=%d image=%u token=%08X IL=%u steps=%llu: %s\n",
                     static_cast<int>(failure.code), failure.image_index, failure.token,
                     failure.il_offset, static_cast<unsigned long long>(failure.steps),
                     failure.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
