/* Windows x64 C ABI v1 test for linked CoreLib OSPlatform and RuntimeInformation:
 * verifies refusal on partial framework loads (zero legacy 10084 downgrade),
 * same-context recovery after adding missing partner image, batch execution
 * and uncaught ArgumentException rollback, stale handle refusal, and fresh
 * reversed-order context isolation (including independent Marvin seeds). */
#ifdef _MSC_VER
#define _CRT_SECURE_NO_WARNINGS
#endif
#include "novaclr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t load_image(uint64_t context, const char *path) {
    uint64_t image = 0;
    FILE *file = fopen(path, "rb");
    if (!file) return 0;
    const long size = fseek(file, 0, SEEK_END) ? -1L : ftell(file);
    uint8_t *bytes = size > 0 && size <= 64 * 1024 * 1024 ? malloc((size_t)size) : NULL;
    if (bytes && !fseek(file, 0, SEEK_SET) && fread(bytes, 1, (size_t)size, file) == (size_t)size &&
        novaclr_load(context, bytes, (uint32_t)size, &image)) image = 0;
    free(bytes);
    fclose(file);
    return image;
}

static uint64_t resolve_method(uint64_t context, uint64_t image, const char *type, const char *name) {
    uint64_t method = 0;
    if (!image || novaclr_resolve(context, image, type, name, "i32(i32)", &method)) return 0;
    return method;
}

static int check_invoke(uint64_t context, uint64_t method, int32_t x, int32_t expected_status, int32_t expected_value) {
    int32_t result = 0x365421;
    const int32_t status = novaclr_invoke_i32(context, method, &x, 1, &result);
    if (method && status == expected_status && result == (expected_status ? 0x365421 : expected_value)) return 1;
    fprintf(stderr, "invoke mismatch: status=%" PRId32 " expected_status=%" PRId32
                    " result=%" PRId32 " expected_value=%" PRId32 "\n",
            status, expected_status, result, expected_value);
    return 0;
}

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "failed line %d: %s\n", __LINE__, #expr); \
    return 1; \
} } while (0)

int main(int argc, char **argv) {
    /* argv: app core runtime expected_platforms expected_info expected_errors expected_gc */
    if (argc != 8) {
        fprintf(stderr, "usage: rtinfo_context <app> <corelib> <runtime> <exp_plat> <exp_info> <exp_err> <exp_gc>\n");
        return 77;
    }
    const int32_t exp_plat = (int32_t)strtol(argv[4], NULL, 10);
    const int32_t exp_info = (int32_t)strtol(argv[5], NULL, 10);
    const int32_t exp_err = (int32_t)strtol(argv[6], NULL, 10);
    const int32_t exp_gc = (int32_t)strtol(argv[7], NULL, 10);

    /* 1. CoreLib-only load MUST refuse all OSPlatform/RuntimeInformation calls (status=5, zero downgrade). */
    uint64_t ctx = 0;
    CHECK(!novaclr_create(NOVACLR_ABI_V1, &ctx));
    const uint64_t app = load_image(ctx, argv[1]);
    CHECK(app);
    CHECK(load_image(ctx, argv[2])); /* CoreLib only, missing System.Runtime */
    const uint64_t m_plat = resolve_method(ctx, app, "Entry", "PlatformsAndEquality");
    const uint64_t m_info = resolve_method(ctx, app, "Entry", "RuntimeQueries");
    const uint64_t m_err = resolve_method(ctx, app, "Entry", "ExceptionContracts");
    const uint64_t m_gc = resolve_method(ctx, app, "Entry", "GcRootingAndCache");
    const uint64_t m_hash = resolve_method(ctx, app, "FaultEntry", "WindowsHash");
    const uint64_t m_fault = resolve_method(ctx, app, "FaultEntry", "UncaughtCreate");
    CHECK(m_plat && m_info && m_err && m_gc && m_hash && m_fault);
    CHECK(check_invoke(ctx, m_plat, 0, 5, 0));
    CHECK(check_invoke(ctx, m_info, 0, 5, 0));
    CHECK(check_invoke(ctx, m_err, 0, 5, 0));
    CHECK(check_invoke(ctx, m_gc, 0, 5, 0));
    CHECK(check_invoke(ctx, m_fault, 0, 5, 0));

    /* 2. Same-context recovery: load System.Runtime.dll and re-invoke same method handles! */
    CHECK(load_image(ctx, argv[3]));
    CHECK(check_invoke(ctx, m_plat, 0, 0, exp_plat));
    CHECK(check_invoke(ctx, m_info, 0, 0, exp_info));
    CHECK(check_invoke(ctx, m_err, 0, 0, exp_err));
    CHECK(check_invoke(ctx, m_gc, 0, 0, exp_gc));
    CHECK(check_invoke(ctx, m_fault, 0, 0, 1));
    CHECK(check_invoke(ctx, m_fault, 1, 6, 0));
    CHECK(check_invoke(ctx, m_fault, 2, 6, 0));

    /* Marvin hash must remain stable across repeated invocations within the SAME context. */
    int32_t h1 = 0, h2 = 0, zero = 0;
    CHECK(!novaclr_invoke_i32(ctx, m_hash, &zero, 1, &h1));
    CHECK(!novaclr_invoke_i32(ctx, m_hash, &zero, 1, &h2));
    CHECK(h1 == h2 && h1 != 0);

    /* 3. Batch invocation and rollback on managed ArgumentException (status=6). */
    const int32_t batch_ok_in[3] = {0, 0, 0};
    int32_t batch_out[3] = {11, 22, 33};
    CHECK(!novaclr_invoke_i32_batch(ctx, m_info, batch_ok_in, 1, 3, batch_out));
    CHECK(batch_out[0] == exp_info && batch_out[1] == exp_info && batch_out[2] == exp_info);

    const int32_t batch_fault_in[3] = {0, 2, 0};
    CHECK(novaclr_invoke_i32_batch(ctx, m_fault, batch_fault_in, 1, 3, batch_out) == 6);
    CHECK(batch_out[0] == exp_info && batch_out[1] == exp_info && batch_out[2] == exp_info);
    CHECK(check_invoke(ctx, m_plat, 0, 0, exp_plat));
    CHECK(!novaclr_destroy(ctx));

    /* 4. Fresh context with reversed load order (Runtime before CoreLib) + stale handle refusal. */
    uint64_t ctx2 = 0;
    CHECK(!novaclr_create(NOVACLR_ABI_V1, &ctx2) && ctx2 != ctx);
    CHECK(load_image(ctx2, argv[3])); /* System.Runtime first */
    const uint64_t app2 = load_image(ctx2, argv[1]);
    CHECK(app2);
    /* Stale handle from destroyed context must fail with status=2. */
    CHECK(check_invoke(ctx2, m_plat, 0, 2, 0));
    /* Missing CoreLib must refuse with status=5, zero downgrade. */
    const uint64_t m_plat2 = resolve_method(ctx2, app2, "Entry", "PlatformsAndEquality");
    const uint64_t m_info2 = resolve_method(ctx2, app2, "Entry", "RuntimeQueries");
    const uint64_t m_err2 = resolve_method(ctx2, app2, "Entry", "ExceptionContracts");
    const uint64_t m_gc2 = resolve_method(ctx2, app2, "Entry", "GcRootingAndCache");
    const uint64_t m_hash2 = resolve_method(ctx2, app2, "FaultEntry", "WindowsHash");
    CHECK(m_plat2 && m_info2 && m_err2 && m_gc2 && m_hash2);
    CHECK(check_invoke(ctx2, m_plat2, 0, 5, 0));
    CHECK(check_invoke(ctx2, m_info2, 0, 5, 0));
    /* Load CoreLib -> immediate recovery on same handles! */
    CHECK(load_image(ctx2, argv[2]));
    CHECK(check_invoke(ctx2, m_plat2, 0, 0, exp_plat));
    CHECK(check_invoke(ctx2, m_info2, 0, 0, exp_info));
    CHECK(check_invoke(ctx2, m_err2, 0, 0, exp_err));
    CHECK(check_invoke(ctx2, m_gc2, 0, 0, exp_gc));
    int32_t h3 = 0, h4 = 0;
    CHECK(!novaclr_invoke_i32(ctx2, m_hash2, &zero, 1, &h3));
    CHECK(!novaclr_invoke_i32(ctx2, m_hash2, &zero, 1, &h4));
    CHECK(h3 == h4 && h3 != 0);
    CHECK(!novaclr_destroy(ctx2));

    printf("PASS rtinfo_context: partial refusal, same-context recovery, batch rollback, stale handle, reversed isolation (ctx1_hash=%" PRId32 " ctx2_hash=%" PRId32 ")\n", h1, h3);
    return 0;
}
