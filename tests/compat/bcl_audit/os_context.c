/* Windows x64 C ABI v1 test for System.OperatingSystem linked CoreLib IL:
 * verifies refusal on partial framework loads (zero native downgrade),
 * same-context recovery after adding System.Runtime.dll, batch execution,
 * uncaught ArgumentNullException rollback, stale handle refusal, and fresh
 * reversed-order context isolation. */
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
    /* argv: app core runtime expected_guards expected_match expected_null expected_gc */
    if (argc != 8) {
        fprintf(stderr, "usage: os_context <app> <corelib> <runtime> <exp_guards> <exp_match> <exp_null> <exp_gc>\n");
        return 77;
    }
    const int32_t exp_guards = (int32_t)strtol(argv[4], NULL, 10);
    const int32_t exp_match = (int32_t)strtol(argv[5], NULL, 10);
    const int32_t exp_null = (int32_t)strtol(argv[6], NULL, 10);
    const int32_t exp_gc = (int32_t)strtol(argv[7], NULL, 10);

    /* 1. CoreLib-only load MUST refuse all OperatingSystem predicates (status=5, zero downgrade). */
    uint64_t ctx = 0;
    CHECK(!novaclr_create(NOVACLR_ABI_V1, &ctx));
    const uint64_t app = load_image(ctx, argv[1]);
    CHECK(app);
    CHECK(load_image(ctx, argv[2])); /* CoreLib only, missing System.Runtime */
    const uint64_t guards = resolve_method(ctx, app, "Entry", "Guards");
    const uint64_t match = resolve_method(ctx, app, "Entry", "PlatformMatch");
    const uint64_t pnull = resolve_method(ctx, app, "Entry", "PlatformNull");
    const uint64_t pgc = resolve_method(ctx, app, "Entry", "RepeatedAndGc");
    const uint64_t fault = resolve_method(ctx, app, "FaultEntry", "UncaughtNull");
    CHECK(guards && match && pnull && pgc && fault);
    CHECK(check_invoke(ctx, guards, 0, 5, 0));
    CHECK(check_invoke(ctx, match, 0, 5, 0));
    CHECK(check_invoke(ctx, pnull, 0, 5, 0));
    CHECK(check_invoke(ctx, pgc, 0, 5, 0));
    CHECK(check_invoke(ctx, fault, 0, 5, 0));

    /* 2. Same-context recovery: load System.Runtime.dll and re-invoke same method handles! */
    CHECK(load_image(ctx, argv[3]));
    CHECK(check_invoke(ctx, guards, 0, 0, exp_guards));
    CHECK(check_invoke(ctx, match, 0, 0, exp_match));
    CHECK(check_invoke(ctx, pnull, 0, 0, exp_null));
    CHECK(check_invoke(ctx, pgc, 0, 0, exp_gc));
    CHECK(check_invoke(ctx, fault, 0, 0, 1));
    CHECK(check_invoke(ctx, fault, 1, 6, 0));

    /* 3. Batch invocation and rollback on managed ArgumentNullException (status=6). */
    const int32_t batch_ok_in[3] = {0, 0, 0};
    int32_t batch_out[3] = {11, 22, 33};
    CHECK(!novaclr_invoke_i32_batch(ctx, match, batch_ok_in, 1, 3, batch_out));
    CHECK(batch_out[0] == exp_match && batch_out[1] == exp_match && batch_out[2] == exp_match);

    const int32_t batch_fault_in[3] = {0, 1, 0};
    CHECK(novaclr_invoke_i32_batch(ctx, fault, batch_fault_in, 1, 3, batch_out) == 6);
    /* Sentinel results must remain untouched after rollback. */
    CHECK(batch_out[0] == exp_match && batch_out[1] == exp_match && batch_out[2] == exp_match);
    /* Context remains healthy after exception rollback. */
    CHECK(check_invoke(ctx, guards, 0, 0, exp_guards));
    CHECK(!novaclr_destroy(ctx));

    /* 4. Fresh context with reversed load order (Runtime before CoreLib) + stale handle refusal. */
    uint64_t ctx2 = 0;
    CHECK(!novaclr_create(NOVACLR_ABI_V1, &ctx2) && ctx2 != ctx);
    CHECK(load_image(ctx2, argv[3])); /* System.Runtime first */
    const uint64_t app2 = load_image(ctx2, argv[1]);
    CHECK(app2);
    /* Stale handle from destroyed context must fail with status=2. */
    CHECK(check_invoke(ctx2, guards, 0, 2, 0));
    /* Missing CoreLib must refuse with status=5, zero downgrade. */
    const uint64_t guards2 = resolve_method(ctx2, app2, "Entry", "Guards");
    const uint64_t match2 = resolve_method(ctx2, app2, "Entry", "PlatformMatch");
    const uint64_t pnull2 = resolve_method(ctx2, app2, "Entry", "PlatformNull");
    CHECK(guards2 && match2 && pnull2);
    CHECK(check_invoke(ctx2, guards2, 0, 5, 0));
    CHECK(check_invoke(ctx2, match2, 0, 5, 0));
    /* Load CoreLib -> immediate recovery on same handles! */
    CHECK(load_image(ctx2, argv[2]));
    CHECK(check_invoke(ctx2, guards2, 0, 0, exp_guards));
    CHECK(check_invoke(ctx2, match2, 0, 0, exp_match));
    CHECK(check_invoke(ctx2, pnull2, 0, 0, exp_null));
    CHECK(!novaclr_destroy(ctx2));

    puts("PASS os_context: partial refusal, same-context recovery, batch rollback, stale handle, reversed isolation");
    return 0;
}
