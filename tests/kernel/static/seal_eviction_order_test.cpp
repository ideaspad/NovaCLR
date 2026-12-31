#include <novaclr/api.h>

#include "aot/mixed_manifest.h"
#include "aot/static_package.h"
#include "interp/slot_code.h"
#include "metadata/cli_image.h"
#include "prepare/call_plan.h"
#include "runtime/catalog.h"
#include "types/binding.h"
#include "types/instantiation.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <vector>

namespace {

using namespace novaclr;
using U8 = std::uint8_t;
using U32 = std::uint32_t;
using U64 = std::uint64_t;
using I32 = std::int32_t;

void check(bool ok, const char* msg, int line) {
    if (!ok) {
        std::fprintf(stderr, "seal_eviction_order_test.cpp:%d: %s\n", line, msg);
        std::exit(1);
    }
}

#define CHECK(cond, msg) check((cond), (msg), __LINE__)

std::vector<U8> read_file(const char* path) {
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    const std::streamoff size = stream.tellg();
    CHECK(size > 0 && size <= UINT32_MAX, "invalid input DLL size");
    std::vector<U8> bytes(static_cast<std::size_t>(size));
    CHECK(static_cast<bool>(stream.seekg(0).read(reinterpret_cast<char*>(bytes.data()), size)),
          "input DLL read failed");
    return bytes;
}

NCR_Bytes cbytes(const char* s) {
    return {reinterpret_cast<const U8*>(s), static_cast<U32>(std::strlen(s))};
}

// Generic checked-IR executor for protocol-3 MixedEntry thunks (mirrors tools/aot/kernel/emit.cpp).
aot::Action execute_checked(const ir::CheckedMethod& method, U64* r, U32 count,
                            U32 resume, void* user, aot::Charge charge) noexcept {
    using aot::Stop;
    using ir::Op;
    constexpr aot::Action invalid{Stop::Invalid, 0, 0, 0, UINT32_MAX, UINT32_MAX};
    if (!charge || count != method.slot_count || (count && !r)) {
        return invalid;
    }
    const auto& code = method.instructions;
    if (resume >= code.size()) {
        return invalid;
    }
    auto u32 = [&](U32 idx) -> U32 { return static_cast<U32>(r[idx]); };
    for (U32 i = resume; i < code.size();) {
        const auto& ins = code[i];
        if (!charge(user, i, ins.il_offset)) {
            return {Stop::Budget, 0, 0, 0, i, ins.il_offset};
        }
        switch (ins.op) {
            case Op::Call: return {Stop::Call, ins.x, ins.y, ins.z, i, ins.il_offset};
            case Op::LoadStatic: return {Stop::LoadStatic, ins.x, ins.y, ins.z, i, ins.il_offset};
            case Op::StoreStatic: return {Stop::StoreStatic, ins.x, ins.y, ins.z, i, ins.il_offset};
            case Op::Ret: return {Stop::Ret, ins.x, ins.y, ins.z, i, ins.il_offset};
            case Op::RetVoid: return {Stop::RetVoid, ins.x, ins.y, ins.z, i, ins.il_offset};
            case Op::Managed: return {Stop::Managed, ins.x, ins.y, ins.z, i, ins.il_offset};
            case Op::Nop: ++i; break;
            case Op::ConstI32: r[ins.x] = ins.y; ++i; break;
            case Op::ConstI64: r[ins.x] = ins.y | (U64{ins.z} << 32); ++i; break;
            case Op::Move: r[ins.x] = u32(ins.y); ++i; break;
            case Op::Move64: r[ins.x] = r[ins.y]; ++i; break;
            case Op::Add: r[ins.x] = static_cast<U32>(u32(ins.y) + u32(ins.z)); ++i; break;
            case Op::Sub: r[ins.x] = static_cast<U32>(u32(ins.y) - u32(ins.z)); ++i; break;
            case Op::Mul: r[ins.x] = static_cast<U32>(u32(ins.y) * u32(ins.z)); ++i; break;
            case Op::And: r[ins.x] = u32(ins.y) & u32(ins.z); ++i; break;
            case Op::Or: r[ins.x] = u32(ins.y) | u32(ins.z); ++i; break;
            case Op::Xor: r[ins.x] = u32(ins.y) ^ u32(ins.z); ++i; break;
            case Op::Shl: r[ins.x] = static_cast<U32>(u32(ins.y) << (u32(ins.z) & 31u)); ++i; break;
            case Op::ShrUn: r[ins.x] = u32(ins.y) >> (u32(ins.z) & 31u); ++i; break;
            case Op::Shr: {
                const U32 a = u32(ins.y);
                const U32 mask = 0u - (a >> 31u);
                r[ins.x] = (((a ^ mask) >> (u32(ins.z) & 31u)) ^ mask);
                ++i;
                break;
            }
            case Op::Neg: r[ins.x] = static_cast<U32>(0u - u32(ins.y)); ++i; break;
            case Op::Not: r[ins.x] = static_cast<U32>(~u32(ins.y)); ++i; break;
            case Op::ConvI4: case Op::ConvU: r[ins.x] = u32(ins.y); ++i; break;
            case Op::ConvU1: r[ins.x] = u32(ins.y) & 0xffu; ++i; break;
            case Op::ConvU2: r[ins.x] = u32(ins.y) & 0xffffu; ++i; break;
            case Op::ConvI1: r[ins.x] = static_cast<U32>(((u32(ins.y) & 0xffu) ^ 0x80u) - 0x80u); ++i; break;
            case Op::ConvI2: r[ins.x] = static_cast<U32>(((u32(ins.y) & 0xffffu) ^ 0x8000u) - 0x8000u); ++i; break;
            case Op::Ceq: r[ins.x] = (r[ins.y] == r[ins.z]) ? 1u : 0u; ++i; break;
            case Op::Cgt: r[ins.x] = ((u32(ins.y) ^ 0x80000000u) > (u32(ins.z) ^ 0x80000000u)) ? 1u : 0u; ++i; break;
            case Op::CgtUn: r[ins.x] = (r[ins.y] > r[ins.z]) ? 1u : 0u; ++i; break;
            case Op::Clt: r[ins.x] = ((u32(ins.y) ^ 0x80000000u) < (u32(ins.z) ^ 0x80000000u)) ? 1u : 0u; ++i; break;
            case Op::CltUn: r[ins.x] = (r[ins.y] < r[ins.z]) ? 1u : 0u; ++i; break;
            case Op::Br: i = ins.z; break;
            case Op::Brtrue: i = (r[ins.x] != 0u) ? ins.z : i + 1; break;
            case Op::Brfalse: i = (r[ins.x] == 0u) ? ins.z : i + 1; break;
            case Op::Beq: i = (r[ins.x] == r[ins.y]) ? ins.z : i + 1; break;
            case Op::BneUn: i = (r[ins.x] != r[ins.y]) ? ins.z : i + 1; break;
            case Op::Bge: i = ((u32(ins.x) ^ 0x80000000u) >= (u32(ins.y) ^ 0x80000000u)) ? ins.z : i + 1; break;
            case Op::BgeUn: i = (r[ins.x] >= r[ins.y]) ? ins.z : i + 1; break;
            case Op::Bgt: i = ((u32(ins.x) ^ 0x80000000u) > (u32(ins.y) ^ 0x80000000u)) ? ins.z : i + 1; break;
            case Op::BgtUn: i = (r[ins.x] > r[ins.y]) ? ins.z : i + 1; break;
            case Op::Ble: i = ((u32(ins.x) ^ 0x80000000u) <= (u32(ins.y) ^ 0x80000000u)) ? ins.z : i + 1; break;
            case Op::BleUn: i = (r[ins.x] <= r[ins.y]) ? ins.z : i + 1; break;
            case Op::Blt: i = ((u32(ins.x) ^ 0x80000000u) < (u32(ins.y) ^ 0x80000000u)) ? ins.z : i + 1; break;
            case Op::BltUn: i = (r[ins.x] < r[ins.y]) ? ins.z : i + 1; break;
            default: return invalid;
        }
    }
    return invalid;
}

struct PackageProvider {
    static constexpr U32 package_id = 707u;

    std::vector<U8> cases_bytes;
    std::vector<U8> probe_bytes;
    ir::CheckedMethod root_body;
    std::vector<U32> proof_words;
    aot::StaticImage images[2]{};
    aot::StaticSymbol symbols[1]{};
    aot::StaticPackage package{};
    bool active = false;
    std::atomic<U64> compiled_entries{0};

    static aot::Action root_thunk(U64* slots, U32 count, U32 resume,
                                  void* user, aot::Charge charge) noexcept {
        auto& self = instance();
        if (resume == 0) {
            self.compiled_entries.fetch_add(1, std::memory_order_relaxed);
        }
        return execute_checked(self.root_body, slots, count, resume, user, charge);
    }

    static PackageProvider& instance() noexcept {
        static PackageProvider provider;
        return provider;
    }

    void prepare(const char* cases_path, const char* probe_path) {
        cases_bytes = read_file(cases_path);
        probe_bytes = read_file(probe_path);
        const metadata::CliImage cases_img({cases_bytes.data(), static_cast<U32>(cases_bytes.size())});
        const metadata::CliImage probe_img({probe_bytes.data(), static_cast<U32>(probe_bytes.size())});
        const types::BindingScope scope({&cases_img, &probe_img});
        types::InstantiationTable table(scope);
        const U32 token = cases_img.resolve_i32("Nova.Tests.KernelCases", "Statics", "i32(i32)");
        const U32 entry = table.entry({0, token});
        const auto plan = prepare::plan_calls(table, entry);
        const auto proof = aot::describe_mixed(plan, table);
        CHECK(proof.images.size() == 2, "expected 2 user images in static proof");

        bool found = false;
        for (const auto& row : plan.methods) {
            if (row.id == entry) {
                root_body = row.checked;
                found = true;
                break;
            }
        }
        CHECK(found, "missing Statics root body");

        proof_words = proof.words;
        images[0] = {cases_bytes.data(), static_cast<U32>(cases_bytes.size())};
        images[1] = {probe_bytes.data(), static_cast<U32>(probe_bytes.size())};
        symbols[0] = {entry, token, root_thunk};
        package = {
            package_id,
            aot::runtime_target(),
            3u,
            0u,
            token,
            aot::Selection::Root,
            images,
            2u,
            proof_words.data(),
            static_cast<U32>(proof_words.size()),
            symbols,
            1u
        };
        active = true;
    }
};

void check_seal_failure(const NCR_ApiR6& r6, NCR_Handle ctx, U32 id, NCR_Status expected) {
    const auto before = runtime::cache_state();
    CHECK(r6.seal_static(ctx, id) == expected, "unexpected seal_static status");
    NCR_FailureInfo info{};
    U32 needed = 0;
    CHECK(r6.base.base.failure_info(NCR_FAILURE_VERSION, &info, sizeof(info), &needed) == NCR_OK,
          "failure_info failed");
    CHECK(info.status == expected && info.stage == NCR_STAGE_SEAL &&
          info.steps == 0 && info.effects == 0,
          "seal_static failure was not zero-step/zero-effect at NCR_STAGE_SEAL");
    const auto after = runtime::cache_state();
    CHECK(after.entries == before.entries && after.retained_bytes == before.retained_bytes,
          "failed seal_static published a program");
}

}  // namespace

namespace novaclr::aot {
const StaticPackage* linked_package() noexcept {
    auto& provider = PackageProvider::instance();
    return provider.active ? &provider.package : nullptr;
}
}  // namespace novaclr::aot

int main(int argc, char** argv) {
    CHECK(argc == 3, "usage: seal_eviction_order_test KernelCases.dll Probe.dll");
    auto& provider = PackageProvider::instance();
    provider.prepare(argv[1], argv[2]);

    const NCR_Api* base = nullptr;
    CHECK(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR8), &base) == NCR_OK &&
          base && base->size >= sizeof(NCR_ApiR8),
          "R8 API negotiation failed");
    const auto& r8 = *reinterpret_cast<const NCR_ApiR8*>(base);
    const auto& r6 = r8.base.base;
    const auto& r1 = r6.base.base;
    const NCR_Bytes cases_view{provider.cases_bytes.data(), static_cast<U32>(provider.cases_bytes.size())};
    const NCR_Bytes probe_view{provider.probe_bytes.data(), static_cast<U32>(provider.probe_bytes.size())};

    // 1. TEST-072.1: Reversed image load order ([Probe, KernelCases] instead of [KernelCases, Probe])
    //    must fail at seal_static with NCR_BAD_IMAGE, steps=0, effects=0, 0 published entries.
    {
        NCR_Handle ctx = 0, img0 = 0, img1 = 0;
        CHECK(base->create(&ctx) == NCR_OK, "create reversed ctx");
        CHECK(r1.load(ctx, probe_view, &img0) == NCR_OK, "load Probe first");
        CHECK(r1.load(ctx, cases_view, &img1) == NCR_OK, "load KernelCases second");
        check_seal_failure(r6, ctx, PackageProvider::package_id, NCR_BAD_IMAGE);
        CHECK(base->close(ctx) == NCR_OK, "close reversed ctx");
    }

    // 2. TEST-072.1: Missing second image, wrong package id, tampered proof word, and tampered last symbol.
    {
        NCR_Handle ctx = 0, img0 = 0, img1 = 0;
        CHECK(base->create(&ctx) == NCR_OK, "create partial ctx");
        CHECK(r1.load(ctx, cases_view, &img0) == NCR_OK, "load KernelCases only");
        check_seal_failure(r6, ctx, PackageProvider::package_id, NCR_BAD_IMAGE);
        CHECK(r1.load(ctx, probe_view, &img1) == NCR_OK, "load Probe second");
        check_seal_failure(r6, ctx, PackageProvider::package_id + 1u, NCR_UNSUPPORTED);

        // Tamper proof word
        provider.proof_words.back() ^= 1u;
        check_seal_failure(r6, ctx, PackageProvider::package_id, NCR_BAD_IMAGE);
        provider.proof_words.back() ^= 1u;

        // Tamper last symbol token
        provider.symbols[0].token += 1u;
        check_seal_failure(r6, ctx, PackageProvider::package_id, NCR_RESOLUTION_FAILED);
        provider.symbols[0].token -= 1u;

        // 3. Valid order + seal_static succeeds and pins Statics.
        CHECK(r6.seal_static(ctx, PackageProvider::package_id) == NCR_OK, "valid seal_static failed");
        // Duplicate seal_static must fail cleanly.
        check_seal_failure(r6, ctx, PackageProvider::package_id, NCR_WRONG_STATE);

        const auto pinned = runtime::cache_state();
        CHECK(pinned.entries == 1 && pinned.retained_bytes > 0 && pinned.publications == 1,
              "seal_static did not account pinned static entry");

        // 4. TEST-075.5: resolve_values must be refused on a seal_static-pinned context.
        {
            NCR_Handle value_method = 0;
            CHECK(r8.resolve_values(ctx, img0, cbytes("Nova.Tests.KernelCases"),
                                    cbytes("Clamp"), cbytes("i32(i32)"), &value_method) == NCR_UNSUPPORTED &&
                  value_method == 0,
                  "resolve_values succeeded on seal_static context");
            NCR_FailureInfo info{};
            U32 needed = 0;
            CHECK(r1.failure_info(NCR_FAILURE_VERSION, &info, sizeof(info), &needed) == NCR_OK &&
                  info.status == NCR_UNSUPPORTED && info.steps == 0 && info.effects == 0,
                  "resolve_values refusal had side effects");
        }

        // 5. Execute pinned Statics + co-resident ordinary methods Clamp & Probe::Clamp.
        NCR_Handle m_statics = 0, m_clamp = 0, m_probe_clamp = 0;
        CHECK(r1.resolve(ctx, img0, cbytes("Nova.Tests.KernelCases"), cbytes("Statics"),
                         cbytes("i32(i32)"), &m_statics) == NCR_OK, "resolve Statics");
        CHECK(r1.resolve(ctx, img0, cbytes("Nova.Tests.KernelCases"), cbytes("Clamp"),
                         cbytes("i32(i32)"), &m_clamp) == NCR_OK, "resolve Clamp");
        CHECK(r1.resolve(ctx, img1, cbytes("Probe"), cbytes("Clamp"),
                         cbytes("i32(i32,i32)"), &m_probe_clamp) == NCR_OK, "resolve Probe::Clamp");

        auto call1 = [&](NCR_Handle m, I32 x, I32 expected) {
            I32 out = -999;
            CHECK(r1.invoke_i32(ctx, m, &x, 1, &out) == NCR_OK && out == expected,
                  "unexpected 1-arg invocation result");
        };
        auto call2 = [&](NCR_Handle m, I32 a, I32 b, I32 expected) {
            I32 args[2] = {a, b};
            I32 out = -999;
            CHECK(r1.invoke_i32(ctx, m, args, 2, &out) == NCR_OK && out == expected,
                  "unexpected 2-arg invocation result");
        };

        call1(m_statics, 0, 112);
        call1(m_statics, 0, 324);
        CHECK(provider.compiled_entries.load() == 2, "pinned Statics did not execute compiled thunk");
        call1(m_clamp, 17, 10);
        call2(m_probe_clamp, 17, 6, 6);

        const auto full = runtime::cache_state();
        CHECK(full.entries == 3 && full.publications == 3 && full.retained_bytes > pinned.retained_bytes,
              "expected 1 pinned + 2 ordinary cached entries before eviction");

        // 6. TEST-072.3: Evicting ordinary code must preserve BOTH static field values
        //    AND the pinned static program (entries==1, retained_bytes==pinned_bytes,
        //    subsequent Statics call continues from 536 -> 748 via compiled hit w/o re-prepare).
        runtime::evict_programs();
        const auto evicted = runtime::cache_state();
        CHECK(evicted.entries == 1 && evicted.retained_bytes == pinned.retained_bytes &&
              evicted.publications == full.publications && evicted.attempts == full.attempts,
              "evict_programs did not preserve pinned static entry or failed to evict ordinary code");

        call1(m_statics, 0, 536);
        call1(m_statics, 0, 748);
        CHECK(provider.compiled_entries.load() == 4, "post-eviction Statics did not stay compiled");
        const auto after_pinned_hits = runtime::cache_state();
        CHECK(after_pinned_hits.entries == 1 && after_pinned_hits.retained_bytes == pinned.retained_bytes &&
              after_pinned_hits.attempts == evicted.attempts &&
              after_pinned_hits.publications == evicted.publications &&
              after_pinned_hits.hits == evicted.hits + 2,
              "pinned Statics re-prepared instead of staying pinned across eviction");

        // Ordinary sibling methods were evicted and re-publish cleanly on reuse.
        call1(m_clamp, 4, 4);
        call2(m_probe_clamp, 17, 9, 9);
        const auto rebuilt = runtime::cache_state();
        CHECK(rebuilt.entries == 3 && rebuilt.publications == evicted.publications + 2 &&
              rebuilt.retained_bytes > pinned.retained_bytes,
              "ordinary methods did not re-publish after eviction");

        runtime::evict_programs();
        const auto evicted2 = runtime::cache_state();
        CHECK(evicted2.entries == 1 && evicted2.retained_bytes == pinned.retained_bytes,
              "second eviction did not return cleanly to pinned_bytes");

        CHECK(base->close(ctx) == NCR_OK, "close sealed ctx");
    }

    std::puts("R6 seal_static image-order rejection, resolve_values refusal, and pinned eviction (112/324/536/748) OK");
    return 0;
}
