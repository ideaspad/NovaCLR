#include "metadata/image.h"
#include "novaclr.h"
#include "vm/managed_calls.h"
#include "vm/typed/module_index.h"

#include <cstdint>
#include <cstdio>
#include <exception>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
namespace metadata = novaclr::metadata;
namespace typed = novaclr::vm::typed;
namespace vm = novaclr::vm;

void require(bool condition, const char* label) {
    if (!condition) throw std::runtime_error(label);
}

std::vector<std::uint8_t> read_bytes(const char* path) {
    std::ifstream file(path, std::ios::ate | std::ios::binary);
    const auto size = static_cast<std::streamoff>(file.tellg());
    require(size > 0 && size <= 64 * 1024 * 1024, "invalid image size");
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    file.seekg(0);
    require(static_cast<bool>(file.read(reinterpret_cast<char*>(bytes.data()), size)), "short read");
    return bytes;
}

metadata::Image load_image(const char* path) {
    const auto bytes = read_bytes(path);
    return metadata::parse_image(bytes.data(), bytes.size());
}

void check_c_abi(const char* app_path, const char* runtime_path,
                 const char* threading_path, const char* core_path) {
    const auto app_bytes = read_bytes(app_path);
    const auto rt_bytes = read_bytes(runtime_path);
    const auto thr_bytes = read_bytes(threading_path);
    const auto core_bytes = read_bytes(core_path);

    // 1. Partial framework (CoreLib without System.Threading) -> status=5, then recover in SAME context!
    {
        uint64_t ctx = 0, app = 0, core = 0, rt = 0, thr = 0, m = 0, sm = 0;
        require(novaclr_create(NOVACLR_ABI_V1, &ctx) == 0 && ctx, "create ctx1");
        require(novaclr_load(ctx, app_bytes.data(), static_cast<uint32_t>(app_bytes.size()), &app) == 0, "load app1");
        require(novaclr_load(ctx, core_bytes.data(), static_cast<uint32_t>(core_bytes.size()), &core) == 0, "load core1");
        require(novaclr_load(ctx, rt_bytes.data(), static_cast<uint32_t>(rt_bytes.size()), &rt) == 0, "load rt1");
        require(novaclr_resolve(ctx, app, "Entry", "IntAndUIntLocals", "i32(i32)", &m) == 0, "resolve1");
        const int32_t arg = 7;
        int32_t out = 0x12345678;
        require(novaclr_invoke_i32(ctx, m, &arg, 1, &out) == 5, "partial CoreLib-only must fail with status=5");
        require(out == 0x12345678, "sentinel preserved on refusal");

        // Recover in the SAME context by loading System.Threading.dll!
        require(novaclr_load(ctx, thr_bytes.data(), static_cast<uint32_t>(thr_bytes.size()), &thr) == 0, "load thr1");
        int32_t recovered = 0;
        require(novaclr_invoke_i32(ctx, m, &arg, 1, &recovered) == 0, "same-context recovery after loading System.Threading");

        // Batch invoke + cross-invocation isolation on StaticFieldTargets!
        require(novaclr_resolve(ctx, app, "Entry", "StaticFieldTargets", "i32(i32)", &sm) == 0, "resolve static");
        const int32_t xs[5] = {0, 1, -1, (std::numeric_limits<int32_t>::min)(), (std::numeric_limits<int32_t>::max)()};
        int32_t batch1[5] = {};
        int32_t batch2[5] = {};
        require(novaclr_invoke_i32_batch(ctx, sm, xs, 1, 5, batch1) == 0, "batch1");
        require(novaclr_invoke_i32_batch(ctx, sm, xs, 1, 5, batch2) == 0, "batch2");
        for (int i = 0; i < 5; ++i)
            require(batch1[i] == batch2[i], "cross-invocation static isolation mismatch");

        novaclr_destroy(ctx);
    }

    // 2. Partial framework (System.Threading without CoreLib) -> status=5, then recover!
    {
        uint64_t ctx = 0, app = 0, thr = 0, rt = 0, core = 0, m = 0;
        require(novaclr_create(NOVACLR_ABI_V1, &ctx) == 0 && ctx, "create ctx2");
        require(novaclr_load(ctx, app_bytes.data(), static_cast<uint32_t>(app_bytes.size()), &app) == 0, "load app2");
        require(novaclr_load(ctx, thr_bytes.data(), static_cast<uint32_t>(thr_bytes.size()), &thr) == 0, "load thr2");
        require(novaclr_load(ctx, rt_bytes.data(), static_cast<uint32_t>(rt_bytes.size()), &rt) == 0, "load rt2");
        require(novaclr_resolve(ctx, app, "Entry", "NullByRefExceptions", "i32(i32)", &m) == 0, "resolve2");
        const int32_t arg = 0;
        int32_t out = -12345;
        require(novaclr_invoke_i32(ctx, m, &arg, 1, &out) == 5, "partial Threading-only must fail with status=5");
        require(out == -12345, "sentinel preserved on threading-only refusal");

        require(novaclr_load(ctx, core_bytes.data(), static_cast<uint32_t>(core_bytes.size()), &core) == 0, "load core2");
        int32_t ok_out = 0;
        require(novaclr_invoke_i32(ctx, m, &arg, 1, &ok_out) == 0 && ok_out == 2047,
                "same-context recovery after loading CoreLib");
        novaclr_destroy(ctx);
    }

    // 3. Standalone bare-load (NO framework assemblies registered) -> succeeds cleanly!
    {
        uint64_t ctx = 0, app = 0, m = 0;
        require(novaclr_create(NOVACLR_ABI_V1, &ctx) == 0 && ctx, "create bare ctx");
        require(novaclr_load(ctx, app_bytes.data(), static_cast<uint32_t>(app_bytes.size()), &app) == 0, "load bare app");
        require(novaclr_resolve(ctx, app, "Entry", "GCRootAndWriteBarrier", "i32(i32)", &m) == 0, "resolve bare gc");
        const int32_t arg = 7;
        int32_t out = 0;
        require(novaclr_invoke_i32(ctx, m, &arg, 1, &out) == 0 && out == 3032, "bare GCRootAndWriteBarrier");
        novaclr_destroy(ctx);
    }
}

void check_typed_limits_and_verifier(const char* app_path, const char* runtime_path,
                                     const char* threading_path, const char* core_path) {
    const auto app = load_image(app_path);
    const auto runtime = load_image(runtime_path);
    const auto threading = load_image(threading_path);
    const auto core = load_image(core_path);
    const typed::Module app_mod(app);

    typed::ModuleIndex index;
    const auto compile = [&](const char* name) {
        const metadata::Method* m = nullptr;
        require(metadata::resolve_method(app, "Entry", name, "i32(i32)", m) == 0, name);
        return index.compile(app, *m, {&app, &runtime, &threading, &core});
    };

    const auto int_plan = compile("IntAndUIntLocals");
    const auto gen_plan = compile("GenericClassAndEnum");
    const auto null_plan = compile("NullByRefExceptions");
    const auto gc_plan = compile("GCRootAndWriteBarrier");

    // Budget & depth refusals (status=7) + recovery!
    typed::StaticState state;
    auto expect_limit = [&](const typed::Plan& plan, std::uint64_t budget, std::uint32_t depth, const char* label) {
        int32_t x = 7;
        try {
            (void)typed::execute(plan, &x, 1, budget, depth, &state);
        } catch (const novaclr::ir::Error& err) {
            require(err.status == 7, label);
            return;
        }
        throw std::runtime_error(label);
    };
    expect_limit(int_plan, 12, 64, "Interlocked budget exhaustion must fail with status=7");
    expect_limit(gen_plan, 100000, 2, "Interlocked depth exhaustion must fail with status=7");
    expect_limit(null_plan, 20, 64, "NullByRef ThrowHelper budget exhaustion must fail with status=7");
    // Recovery on same StaticState with normal budget & depth
    int32_t x = 7;
    (void)typed::execute(int_plan, &x, 1, 200000, 64, &state);
    require(typed::execute(gc_plan, &x, 1, 200000, 64, &state) == 3032, "GC plan recovery");
    require(typed::execute(null_plan, &x, 1, 200000, 64, &state) == 2040, "NullByRef plan recovery");

    // Verifier forgery refusals (status=3)! Verify every function in the forged plan.
    auto expect_verify_reject = [&](const typed::Plan& forged, const char* label) {
        try {
            for (const auto& kv : forged.methods) {
                typed::verify(app_mod, forged, kv.second);
            }
        } catch (const novaclr::ir::Error& err) {
            require(err.status == 3, label);
            return;
        }
        throw std::runtime_error(label);
    };

    // Forgery 1: Strip LinkedInterlocked binding by replacing dependencies with fresh empty-site registry
    // containing CoreLib + System.Threading (has_interlocked_platform() == true, interlocked() == nullptr).
    {
        auto forged = int_plan;
        forged.dependencies = std::make_shared<vm::ManagedCalls>(
            std::vector<const metadata::Image*>{&app, &runtime, &threading, &core});
        expect_verify_reject(forged, "forged unbound Interlocked plan must fail with status=3");
    }

    // Forgery 2: Corrupt Atomic call id (swap op/tag) while keeping original MemberRef token.
    {
        auto forged = int_plan;
        bool mutated = false;
        for (auto& kv : forged.calls) {
            if (kv.second.builtin == typed::Builtin::Atomic) {
                kv.second.id ^= 1u;
                mutated = true;
                break;
            }
        }
        require(mutated, "found atomic call to forge");
        expect_verify_reject(forged, "forged AtomicOp mismatch must fail with status=3");
    }

    // Forgery 3: Corrupt a 0xfc scoped atomic call's underlying MethodSpec token in SwapHelper<T>.
    {
        auto forged = gen_plan;
        bool mutated = false;
        for (auto& kv : forged.calls) {
            if (kv.second.builtin == typed::Builtin::Atomic && (kv.first >> 24) == 0xfc) {
                kv.second.method ^= 1u;
                mutated = true;
                break;
            }
        }
        require(mutated, "found 0xfc scoped atomic call to forge");
        expect_verify_reject(forged, "forged 0xfc scoped atomic MethodSpec must fail with status=3");
    }

    // Forgery 4: Strip LinkedInterlocked on generic plan with 0xfc scoped calls.
    {
        auto forged = gen_plan;
        forged.dependencies = std::make_shared<vm::ManagedCalls>(
            std::vector<const metadata::Image*>{&app, &runtime, &threading, &core});
        expect_verify_reject(forged, "forged unbound generic/scoped Interlocked plan must fail with status=3");
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 5, "usage: interlocked_context.exe <app.dll> <Runtime.dll> <Threading.dll> <CoreLib.dll>");
        check_c_abi(argv[1], argv[2], argv[3], argv[4]);
        check_typed_limits_and_verifier(argv[1], argv[2], argv[3], argv[4]);
        std::cout << "PASS Interlocked context recovery, batch isolation, budget/depth limits, GC roots, and 4 verifier refusals\n";
        return 0;
    } catch (const novaclr::ir::Error& err) {
        std::cerr << "FAIL ir::Error status=" << err.status << " reason=" << err.reason << "\n";
        return 1;
    } catch (const std::exception& ex) {
        std::cerr << "FAIL exception: " << ex.what() << "\n";
        return 1;
    }
}
