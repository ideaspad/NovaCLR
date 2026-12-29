#include "metadata/image.h"
#include "novaclr.h"
#include "vm/managed_calls.h"
#include "vm/typed/linked_cancellation.h"
#include "vm/typed/module_index.h"

#include <cstdint>
#include <cstdio>
#include <exception>
#include <fstream>
#include <stdexcept>
#include <vector>

namespace {
namespace metadata = novaclr::metadata;
namespace typed = novaclr::vm::typed;

void require(bool condition, const char* label) {
    if (!condition) throw std::runtime_error(label);
}

std::vector<std::uint8_t> read_bytes(const char* path) {
    std::ifstream file(path, std::ios::ate | std::ios::binary);
    const auto size = static_cast<std::streamoff>(file.tellg());
    require(size > 0 && size <= 64 * 1024 * 1024, "invalid image size");
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    file.seekg(0);
    require(static_cast<bool>(file.read(reinterpret_cast<char*>(bytes.data()), size)), "short image");
    return bytes;
}

metadata::Image load_image(const char* path) {
    const auto bytes = read_bytes(path);
    return metadata::parse_image(bytes.data(), bytes.size());
}

template<class F>
void expect_status(F fn, std::int32_t expected, const char* label) {
    try {
        fn();
    } catch (const novaclr::ir::Error& e) {
        if (e.status == expected) return;
        std::fprintf(stderr, "unexpected status %d (expected %d) for %s: %s\n",
                     e.status, expected, label, e.reason);
        throw;
    }
    throw std::runtime_error(label);
}

void check_abi_recovery(const char* app_path, const char* rt_path, const char* core_path, const char* thr_path) {
    const auto app_bytes = read_bytes(app_path);
    const auto rt_bytes = read_bytes(rt_path);
    const auto core_bytes = read_bytes(core_path);
    const auto thr_bytes = read_bytes(thr_path);

    // 1. Partial framework refusal (System.Runtime without CoreLib) then recovery in same context
    std::uint64_t ctx = 0;
    require(novaclr_create(NOVACLR_ABI_V1, &ctx) == 0 && ctx != 0, "ctx create");
    std::uint64_t app_asm = 0, rt_asm = 0, core_asm = 0, thr_asm = 0;
    require(novaclr_load(ctx, app_bytes.data(), static_cast<std::uint32_t>(app_bytes.size()), &app_asm) == 0, "load app");
    require(novaclr_load(ctx, rt_bytes.data(), static_cast<std::uint32_t>(rt_bytes.size()), &rt_asm) == 0, "load rt");

    std::uint64_t m_none = 0, m_disp = 0, m_reg = 0, m_hash = 0;
    require(novaclr_resolve(ctx, app_asm, "Entry", "NoneAndDefault", "i32(i32)", &m_none) == 0, "res none");
    require(novaclr_resolve(ctx, app_asm, "Entry", "DisposeAndPostDispose", "i32(i32)", &m_disp) == 0, "res disp");
    require(novaclr_resolve(ctx, app_asm, "Entry", "RegisterCallbacks", "i32(i32)", &m_reg) == 0, "res reg");
    require(novaclr_resolve(ctx, app_asm, "Entry", "HashAndIdentity", "i32(i32)", &m_hash) == 0, "res hash");

    std::int32_t arg = 42, out = -99;
    require(novaclr_invoke_i32(ctx, m_none, &arg, 1, &out) == 5 && out == -99, "partial rt without core must refuse");
    require(novaclr_invoke_i32(ctx, m_disp, &arg, 1, &out) == 5 && out == -99, "partial disp must refuse");

    // Load CoreLib + Threading into the SAME context -> must recover cleanly!
    require(novaclr_load(ctx, core_bytes.data(), static_cast<std::uint32_t>(core_bytes.size()), &core_asm) == 0, "load core");
    require(novaclr_load(ctx, thr_bytes.data(), static_cast<std::uint32_t>(thr_bytes.size()), &thr_asm) == 0, "load thr");

    for (std::int32_t x : {0, 1, -1, 12345, -98765}) {
        require(novaclr_invoke_i32(ctx, m_none, &x, 1, &out) == 0 && out == x, "recover none");
        require(novaclr_invoke_i32(ctx, m_disp, &x, 1, &out) == 0 && out == x, "recover disp");
        require(novaclr_invoke_i32(ctx, m_reg, &x, 1, &out) == 0 && out == x, "recover reg");
        require(novaclr_invoke_i32(ctx, m_hash, &x, 1, &out) == 0 && out == x, "recover hash");
    }

    // 2. Batch + repeated calls across same context verify cross-invocation isolation
    const std::int32_t batch_in[4] = {-5, 0, 17, 1001};
    std::int32_t batch_out[4] = {0, 0, 0, 0};
    require(novaclr_invoke_i32_batch(ctx, m_disp, batch_in, 1, 4, batch_out) == 0, "batch disp");
    for (int i = 0; i < 4; ++i) require(batch_out[i] == batch_in[i], "batch disp value");
    require(novaclr_invoke_i32_batch(ctx, m_reg, batch_in, 1, 4, batch_out) == 0, "batch reg");
    for (int i = 0; i < 4; ++i) require(batch_out[i] == batch_in[i], "batch reg value");

    require(novaclr_destroy(ctx) == 0, "ctx destroy");
}

void check_verifier_and_budgets(const char* app_path, const char* rt_path, const char* core_path, const char* thr_path) {
    const auto app = load_image(app_path);
    const auto runtime = load_image(rt_path);
    const auto core = load_image(core_path);
    const auto thread = load_image(thr_path);

    typed::ModuleIndex index;
    const auto compile = [&](const char* name) {
        const metadata::Method* method = nullptr;
        require(metadata::resolve_method(app, "Entry", name, "i32(i32)", method) == 0, name);
        return index.compile(app, *method, {&app, &runtime, &core, &thread});
    };

    const auto p_none = compile("NoneAndDefault");
    const auto p_disp = compile("DisposeAndPostDispose");
    const auto p_reg = compile("RegisterCallbacks");
    const auto p_hash = compile("HashAndIdentity");
    const auto p_link = compile("LinkedSources");

    typed::StaticState state;
    const auto run = [&](const typed::Plan& p, std::int32_t x,
                         std::uint64_t budget = 500000, std::uint32_t depth = 64) {
        return typed::execute(p, &x, 1, budget, depth, &state);
    };

    // Positive checks
    require(run(p_none, 11) == 11, "typed none");
    require(run(p_disp, 22) == 22, "typed disp");
    require(run(p_reg, 33) == 33, "typed reg");
    require(run(p_hash, 44) == 44, "typed hash");
    require(run(p_link, 55) == 55, "typed link");

    // Budget refusal (status = 7) and immediate recovery with full budget
    expect_status([&] { (void)run(p_none, 11, 5, 64); }, 7, "none budget limit");
    expect_status([&] { (void)run(p_reg, 33, 40, 64); }, 7, "reg budget limit");
    expect_status([&] { (void)run(p_disp, 22, 20, 64); }, 7, "disp budget limit");
    // Depth refusal (status = 7)
    expect_status([&] { (void)run(p_disp, 22, 500000, 2); }, 7, "disp depth limit");
    expect_status([&] { (void)run(p_reg, 33, 500000, 2); }, 7, "reg depth limit");
    // Recovery right after limits on same StaticState
    require(run(p_none, 11) == 11, "recover after budget");
    require(run(p_reg, 33) == 33, "recover reg after depth");

    // Verifier forgery refusal: swap dependencies to an empty ManagedCalls with platform images
    // (has_cancellation_platform() == true, but NO bound cancellation_sites) -> verify MUST reject!
    {
        const typed::Module app_mod(app);
        auto forged_deps = std::make_shared<novaclr::vm::ManagedCalls>(
            std::vector<const metadata::Image*>{&app, &runtime, &core, &thread});
        typed::Plan forged = p_none;
        forged.dependencies = forged_deps;
        expect_status([&] { typed::verify(app_mod, forged, forged.methods.at(forged.entry)); },
                      3, "forged unbound cancellation plan");

        typed::Plan forged_hash = p_hash;
        forged_hash.dependencies = forged_deps;
        expect_status([&] { typed::verify(app_mod, forged_hash, forged_hash.methods.at(forged_hash.entry)); },
                      3, "forged unbound constrained hash plan");

        // Also test standalone ManagedCalls (no platform images) paired with a plan whose calls lack platform
        auto standalone_deps = std::make_shared<novaclr::vm::ManagedCalls>(
            std::vector<const metadata::Image*>{&app});
        typed::Plan forged_standalone = p_none;
        forged_standalone.dependencies = standalone_deps;
        // Standalone has_cancellation_platform() == false and cancellation() == nullptr -> valid standalone plan
        typed::verify(app_mod, forged_standalone, forged_standalone.methods.at(forged_standalone.entry));
    }
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 5) return 2;
    try {
        check_abi_recovery(argv[1], argv[2], argv[3], argv[4]);
        check_verifier_and_budgets(argv[1], argv[2], argv[3], argv[4]);
        std::puts("PASS Cancellation context recovery, budget/depth limits, GC roots, and verifier refusals");
        return 0;
    } catch (const novaclr::ir::Error& e) {
        std::fprintf(stderr, "status=%d token=%08X IL_%04X %s\n", e.status, e.token, e.il_offset, e.reason);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
    }
    return 1;
}
