#define _CRT_SECURE_NO_WARNINGS
#include <novaclr.h>

#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void die(int line, const char *expr) {
    char text[1024] = {0};
    uint32_t len = 0;
    (void)novaclr_diagnostic(text, sizeof(text), &len);
    fprintf(stderr, "FAIL line=%d expr=%s diag=%s\n", line, expr, text);
    exit(1);
}
#define CHECK(e) do { if (!(e)) die(__LINE__, #e); } while (0)

static uint64_t load_file(uint64_t ctx, const char *path) {
    FILE *f = fopen(path, "rb");
    CHECK(f && fseek(f, 0, SEEK_END) == 0);
    long sz = ftell(f);
    CHECK(sz > 0 && sz <= 64 * 1024 * 1024 && fseek(f, 0, SEEK_SET) == 0);
    uint8_t *buf = (uint8_t *)malloc((size_t)sz);
    CHECK(buf && fread(buf, 1, (size_t)sz, f) == (size_t)sz);
    CHECK(fclose(f) == 0);
    uint64_t img = 0;
    CHECK(novaclr_load(ctx, buf, (uint32_t)sz, &img) == 0 && img != 0);
    free(buf);
    return img;
}

static uint64_t resolve_m(uint64_t ctx, uint64_t img, const char *name) {
    uint64_t m = 0;
    CHECK(novaclr_resolve(ctx, img, "DateOnlyFormat", name, "i32(i32)", &m) == 0 && m != 0);
    return m;
}

static void check_invoke(uint64_t ctx, uint64_t method, int32_t arg, int want_status, int32_t want_val) {
    const int32_t sentinel = 0x55AA1234;
    int32_t out = sentinel;
    int st = novaclr_invoke_i32(ctx, method, &arg, 1, &out);
    CHECK(st == want_status);
    if (want_status == 0) CHECK(out == want_val);
    else CHECK(out == sentinel);

    int32_t batch[3] = {0x13572468, arg, 0x24681357};
    int bst = novaclr_invoke_i32_batch(ctx, method, batch + 1, 1, 1, batch + 1);
    CHECK(bst == want_status);
    CHECK(batch[0] == 0x13572468 && batch[2] == 0x24681357);
    if (want_status == 0) CHECK(batch[1] == want_val);
    else CHECK(batch[1] == arg);
}

int main(int argc, char **argv) {
    CHECK(argc == 11 && novaclr_abi_version() == NOVACLR_ABI_V1);
    const char *caller_path = argv[1];
    const char *rt_path = argv[2];
    const char *core_path = argv[3];
    const char *tampered_path = argv[4];
    int32_t exp_std = (int32_t)strtol(argv[5], NULL, 10);
    int32_t exp_tryc = (int32_t)strtol(argv[6], NULL, 10);
    int32_t exp_tryu = (int32_t)strtol(argv[7], NULL, 10);
    int32_t exp_prov = (int32_t)strtol(argv[8], NULL, 10);
    int32_t exp_inv = (int32_t)strtol(argv[9], NULL, 10);
    int32_t exp_stack = (int32_t)strtol(argv[10], NULL, 10);

    /* Phase 1: Single context with caller + System.Runtime only -> refuse status=5 (missing CoreLib),
     * then load CoreLib into SAME context -> all 6 methods recover using SAME method handles! */
    uint64_t ctx1 = 0;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &ctx1) == 0 && ctx1 != 0);
    uint64_t app1 = load_file(ctx1, caller_path);
    uint64_t m_std = resolve_m(ctx1, app1, "StandardStrings");
    uint64_t m_tryc = resolve_m(ctx1, app1, "TryFormatChars");
    uint64_t m_tryu = resolve_m(ctx1, app1, "TryFormatUtf8");
    uint64_t m_prov = resolve_m(ctx1, app1, "CustomProviders");
    uint64_t m_inv = resolve_m(ctx1, app1, "InvalidToString");
    uint64_t m_stack = resolve_m(ctx1, app1, "StackAndGc");

    (void)load_file(ctx1, rt_path);
    check_invoke(ctx1, m_std, 0, 5, 0);
    check_invoke(ctx1, m_tryc, 0, 5, 0);
    check_invoke(ctx1, m_tryu, 0, 5, 0);
    check_invoke(ctx1, m_prov, 0, 5, 0);
    check_invoke(ctx1, m_inv, 0, 5, 0);
    check_invoke(ctx1, m_stack, 0, 5, 0);

    /* Same context recovery after adding CoreLib: handles stay identical! */
    (void)load_file(ctx1, core_path);
    CHECK(resolve_m(ctx1, app1, "StandardStrings") == m_std);
    check_invoke(ctx1, m_std, 0, 0, exp_std);
    check_invoke(ctx1, m_tryc, 0, 0, exp_tryc);
    check_invoke(ctx1, m_tryu, 0, 0, exp_tryu);
    check_invoke(ctx1, m_prov, 0, 0, exp_prov);
    check_invoke(ctx1, m_inv, 0, 0, exp_inv);
    check_invoke(ctx1, m_stack, 0, 0, exp_stack);

    /* Loading duplicate CoreLib into same context must refuse status=5 (ambiguous identity). */
    (void)load_file(ctx1, core_path);
    check_invoke(ctx1, m_std, 0, 5, 0);

    CHECK(novaclr_destroy(ctx1) == 0);

    /* Phase 2: Reverse order (CoreLib first -> refuse missing System.Runtime, then load System.Runtime -> recover!),
     * plus stale handle refusal (status=2) from destroyed ctx1. */
    uint64_t ctx2 = 0;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &ctx2) == 0 && ctx2 != 0);
    check_invoke(ctx2, m_std, 0, 2, 0); /* stale handle from ctx1 */
    uint64_t app2 = load_file(ctx2, caller_path);
    uint64_t m2_std = resolve_m(ctx2, app2, "StandardStrings");
    uint64_t m2_stack = resolve_m(ctx2, app2, "StackAndGc");
    (void)load_file(ctx2, core_path);
    check_invoke(ctx2, m2_std, 0, 5, 0);
    check_invoke(ctx2, m2_stack, 0, 5, 0);
    (void)load_file(ctx2, rt_path);
    check_invoke(ctx2, m2_std, 0, 0, exp_std);
    check_invoke(ctx2, m2_stack, 0, 0, exp_stack);
    CHECK(novaclr_destroy(ctx2) == 0);

    /* Phase 3: Tampered CoreLib refused status=5; fresh context with valid deps recovers cleanly. */
    uint64_t ctx3 = 0;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &ctx3) == 0 && ctx3 != 0);
    uint64_t app3 = load_file(ctx3, caller_path);
    uint64_t m3_std = resolve_m(ctx3, app3, "StandardStrings");
    uint64_t m3_stack = resolve_m(ctx3, app3, "StackAndGc");
    (void)load_file(ctx3, rt_path);
    (void)load_file(ctx3, tampered_path);
    check_invoke(ctx3, m3_std, 0, 5, 0);
    check_invoke(ctx3, m3_stack, 0, 5, 0);
    CHECK(novaclr_destroy(ctx3) == 0);

    uint64_t ctx4 = 0;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &ctx4) == 0 && ctx4 != 0);
    uint64_t app4 = load_file(ctx4, caller_path);
    (void)load_file(ctx4, rt_path);
    (void)load_file(ctx4, core_path);
    check_invoke(ctx4, resolve_m(ctx4, app4, "StandardStrings"), 0, 0, exp_std);
    check_invoke(ctx4, resolve_m(ctx4, app4, "StackAndGc"), 0, 0, exp_stack);
    CHECK(novaclr_destroy(ctx4) == 0);

    printf("PASS date_format_recovery contexts=4 refusals=24 recoveries=20 stale=2\n");
    return 0;
}
