/* Pure-C11 Wasm32 clean-SDK consumer for tests/kernel/release/release_sdk.py --wasm32.
 * Includes ONLY the installed <novaclr/api.h> with zero private headers. */
#include <novaclr/api.h>

#include <stddef.h>
#include <stdint.h>
#include <string.h>

_Static_assert(NCR_API_MAJOR == 1, "major version");
_Static_assert(sizeof(void *) == 4, "wasm32 pointer width");
_Static_assert(sizeof(NCR_Api) == 20, "R0 wasm32 size");
_Static_assert(sizeof(NCR_ApiR1) == 40, "R1 wasm32 size");
_Static_assert(sizeof(NCR_ApiR3) == 44, "R3 wasm32 size");
_Static_assert(sizeof(NCR_ApiR6) == 48, "R6 wasm32 size");
_Static_assert(sizeof(NCR_ApiR7) == 64, "R7 wasm32 size");
_Static_assert(sizeof(NCR_ApiR8) == 76, "R8 wasm32 size");
_Static_assert(sizeof(NCR_ApiR9) == 80, "R9 wasm32 size");
_Static_assert(sizeof(NCR_Profile) == 32, "NCR_Profile wasm32 size");
_Static_assert(sizeof(NCR_TraceEvent) == 96, "NCR_TraceEvent wasm32 size");
_Static_assert(sizeof(NCR_TracingHostGate) == 28, "NCR_TracingHostGate wasm32 size");
_Static_assert(sizeof(NCR_TracingProvider) == 52, "NCR_TracingProvider wasm32 size");

#define CHECK(expr) do { if (!(expr)) return __LINE__; } while (0)

static NCR_Bytes text(const char *s) {
    NCR_Bytes b = {(const uint8_t *)s, (uint32_t)strlen(s)};
    return b;
}

int32_t verify_wasm_sdk(const uint8_t *cases_pe, uint32_t cases_len) {
    CHECK(cases_pe != NULL && cases_len > 0);

    /* 1. Table prefix negotiation R0..R9 and strict oversize refusal. */
    const NCR_Api sentinel = {0, 0, NULL, NULL, NULL};
    const NCR_Api *base = &sentinel;
    CHECK(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR9), &base) == NCR_OK && base != NULL);
    CHECK(base->major == NCR_API_MAJOR && base->size == sizeof(NCR_ApiR9));
    const NCR_Api *extra = &sentinel;
    CHECK(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR9) + 1, &extra) == NCR_VERSION_MISMATCH);
    CHECK(extra == &sentinel);

    const uint32_t prefixes[] = {sizeof(NCR_Api), sizeof(NCR_ApiR1), sizeof(NCR_ApiR3),
                                 sizeof(NCR_ApiR6), sizeof(NCR_ApiR7), sizeof(NCR_ApiR8)};
    for (size_t i = 0; i < sizeof(prefixes) / sizeof(prefixes[0]); ++i) {
        const NCR_Api *old = NULL;
        CHECK(ncr_query(NCR_API_MAJOR, prefixes[i], &old) == NCR_OK && old == base);
    }

    const NCR_ApiR9 *r9 = (const NCR_ApiR9 *)base;
    const NCR_ApiR7 *r7 = &r9->base.base;
    const NCR_ApiR1 *r1 = &r7->base.base.base;

    /* 2. R7 timers and R9 seal_profile must return NCR_UNSUPPORTED on Wasm32,
     *    leaving the catalog open so ordinary seal + scalar execution succeed. */
    NCR_Handle ctx = 0;
    CHECK(base->create(&ctx) == NCR_OK && ctx != 0);
    NCR_Handle img = 0;
    const NCR_Bytes view = {cases_pe, cases_len};
    CHECK(r1->load(ctx, view, &img) == NCR_OK && img != 0);

    NCR_Profile profile = {NCR_PROFILE_VERSION, sizeof(NCR_Profile),
                           NCR_CAP_RUNTIME_LIFETIME, 64, 1000000, 0, 0};
    CHECK(r9->seal_profile(ctx, &profile, NULL) == NCR_UNSUPPORTED);
    NCR_FailureInfo info;
    uint32_t needed = 0;
    CHECK(r1->failure_info(NCR_FAILURE_VERSION, &info, sizeof(info), &needed) == NCR_OK);
    CHECK(needed == sizeof(info) && info.status == NCR_UNSUPPORTED && info.stage == NCR_STAGE_SEAL);
    CHECK(info.steps == 0 && info.effects == 0 && info.health == NCR_HEALTH_HEALTHY);

    /* Ordinary seal succeeds on the exact same open context after R9 refusal. */
    CHECK(r1->seal(ctx) == NCR_OK);

    NCR_Handle clamp = 0;
    CHECK(r1->resolve(ctx, img, text("Nova.Tests.KernelCases"), text("Clamp"),
                      text("i32(i32)"), &clamp) == NCR_OK && clamp != 0);
    const int32_t in_vals[3] = {-1, 4, 11};
    const int32_t want_vals[3] = {0, 4, 10};
    for (int i = 0; i < 3; ++i) {
        int32_t arg = in_vals[i];
        int32_t res = -999;
        CHECK(r1->invoke_i32(ctx, clamp, &arg, 1, &res) == NCR_OK && res == want_vals[i]);
    }

    NCR_Handle statics = 0;
    CHECK(r1->resolve(ctx, img, text("Nova.Tests.KernelCases"), text("Statics"),
                      text("i32(i32)"), &statics) == NCR_OK && statics != 0);
    int32_t zero = 0, s1 = 0, s2 = 0;
    CHECK(r1->invoke_i32(ctx, statics, &zero, 1, &s1) == NCR_OK && s1 == 112);
    CHECK(r1->invoke_i32(ctx, statics, &zero, 1, &s2) == NCR_OK && s2 == 324);

    /* R7 timer operations remain honestly NCR_UNSUPPORTED on Wasm32. */
    NCR_Handle timer = 0;
    CHECK(r7->start_timer(ctx, clamp, 0, 10, &timer) == NCR_UNSUPPORTED);
    CHECK(r7->cancel_timer(ctx, 1) == NCR_UNSUPPORTED);
    CHECK(r7->request_close(ctx) == NCR_UNSUPPORTED);
    NCR_AsyncProgress prog;
    NCR_CloseReport rep;
    CHECK(r7->advance(ctx, &prog, &rep, sizeof(rep), &needed) == NCR_UNSUPPORTED);

    CHECK(base->close(ctx) == NCR_OK);
    CHECK(base->close(ctx) == NCR_STALE_HANDLE);
    return 0;
}
