/* Pure-C11 Wasm32 Release benchmark driver for tests/kernel/cost/matrix.py.
 * Compiles strictly against <novaclr/api.h>. Supports both interpreter (seal)
 * and static AOT (-DNCR_BENCH_STATIC + -DPACKAGE_ID=<id>, seal_static). */
#include <novaclr/api.h>

#include <stdint.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) return __LINE__; } while (0)

static const NCR_Api *g_base;
static const NCR_ApiR1 *g_r1;
#ifdef NCR_BENCH_STATIC
static const NCR_ApiR6 *g_r6;
#endif
static NCR_Handle g_ctx;
static NCR_Handle g_image;
static NCR_Handle g_method;
static int64_t g_last_sum;

static NCR_Bytes text(const char *s) {
    NCR_Bytes b = {(const uint8_t *)s, (uint32_t)strlen(s)};
    return b;
}

static __attribute__((noinline)) int32_t native_clamp(int32_t x, int32_t top) {
    return x < 0 ? 0 : (x > top ? top : x);
}

int32_t bench_init(const uint8_t *pe_bytes, uint32_t pe_len, int32_t cell_kind) {
    /* cell_kind: 1 = Probe::Clamp i32(i32,i32), 2 = KernelCases::Statics i32(i32) */
    CHECK(pe_bytes != NULL && pe_len > 0);
#ifdef NCR_BENCH_STATIC
    CHECK(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR6), &g_base) == NCR_OK && g_base != NULL);
    CHECK(g_base->size >= sizeof(NCR_ApiR6));
    g_r6 = (const NCR_ApiR6 *)g_base;
    g_r1 = &g_r6->base.base;
#else
    CHECK(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR1), &g_base) == NCR_OK && g_base != NULL);
    CHECK(g_base->size >= sizeof(NCR_ApiR1));
    g_r1 = (const NCR_ApiR1 *)g_base;
#endif
    CHECK(g_base->create(&g_ctx) == NCR_OK && g_ctx != 0);
    const NCR_Bytes view = {pe_bytes, pe_len};
    CHECK(g_r1->load(g_ctx, view, &g_image) == NCR_OK && g_image != 0);
#ifdef NCR_BENCH_STATIC
    CHECK(g_r6->seal_static(g_ctx, PACKAGE_ID) == NCR_OK);
#else
    CHECK(g_r1->seal(g_ctx) == NCR_OK);
#endif
    if (cell_kind == 1) {
        CHECK(g_r1->resolve(g_ctx, g_image, text("Probe"), text("Clamp"),
                            text("i32(i32,i32)"), &g_method) == NCR_OK && g_method != 0);
    } else if (cell_kind == 2) {
        CHECK(g_r1->resolve(g_ctx, g_image, text("Nova.Tests.KernelCases"), text("Statics"),
                            text("i32(i32)"), &g_method) == NCR_OK && g_method != 0);
    } else {
        return __LINE__;
    }
    return 0;
}

int32_t bench_clamp_batch(int32_t mode, uint32_t count) {
    /* mode: 0 = empty, 1 = native_wasm, 2 = runtime (interp or static AOT) */
    static const int32_t inputs[8] = {INT32_MIN, -1, 0, 1, 4, 10, 11, INT32_MAX};
    static const int32_t expected[8] = {0, 0, 0, 1, 4, 10, 10, 10};
    int64_t sum = 0;
    for (uint32_t i = 0; i < count; ++i) {
        int32_t args[2] = {inputs[i & 7u], 10};
        int32_t out = 0;
        if (mode == 2) {
            CHECK(g_r1->invoke_i32(g_ctx, g_method, args, 2, &out) == NCR_OK);
            CHECK(out == expected[i & 7u]);
        } else if (mode == 1) {
            out = native_clamp(args[0], args[1]);
            CHECK(out == expected[i & 7u]);
        } else {
            out = args[0];
            CHECK(out == inputs[i & 7u]);
        }
        sum += out;
    }
    g_last_sum = sum;
    return 0;
}

int32_t bench_statics_batch(uint32_t count, uint32_t start_index) {
    int64_t sum = 0;
    int32_t arg = 0;
    for (uint32_t i = 0; i < count; ++i) {
        int32_t out = 0;
        CHECK(g_r1->invoke_i32(g_ctx, g_method, &arg, 1, &out) == NCR_OK);
        const int32_t want = (int32_t)(212u * (start_index + i) + 112u);
        CHECK(out == want);
        sum += out;
    }
    g_last_sum = sum;
    return 0;
}

int32_t bench_startup_once(const uint8_t *pe_bytes, uint32_t pe_len, int32_t single) {
    const NCR_Api *base = NULL;
    CHECK(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR1), &base) == NCR_OK && base != NULL);
    const NCR_ApiR1 *r1 = (const NCR_ApiR1 *)base;
    NCR_Handle ctx = 0, img = 0, method = 0;
    CHECK(base->create(&ctx) == NCR_OK && ctx != 0);
    const NCR_Bytes view = {pe_bytes, pe_len};
    CHECK(r1->load(ctx, view, &img) == NCR_OK && img != 0);
    CHECK(r1->seal(ctx) == NCR_OK);
    CHECK(r1->resolve(ctx, img, text(single ? "Nova.Tests.KernelCases" : "Probe"), text("Clamp"),
                      text(single ? "i32(i32)" : "i32(i32,i32)"), &method) == NCR_OK && method != 0);
    int32_t args[2] = {4, 10};
    int32_t r_first = 0, r_second = 0;
    CHECK(r1->invoke_i32(ctx, method, args, single ? 1u : 2u, &r_first) == NCR_OK && r_first == 4);
    args[0] = 11;
    CHECK(r1->invoke_i32(ctx, method, args, single ? 1u : 2u, &r_second) == NCR_OK && r_second == 10);
    CHECK(base->close(ctx) == NCR_OK);
    return 0;
}

uint32_t bench_last_sum_lo(void) { return (uint32_t)((uint64_t)g_last_sum & 0xffffffffu); }
uint32_t bench_last_sum_hi(void) { return (uint32_t)(((uint64_t)g_last_sum >> 32) & 0xffffffffu); }

int32_t bench_close(void) {
    CHECK(g_base != NULL && g_ctx != 0);
    CHECK(g_base->close(g_ctx) == NCR_OK);
    g_ctx = 0;
    return 0;
}
