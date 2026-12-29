/* Same-context refusal and recovery check for linked CoreLib wide Encoding IL. */
#define _CRT_SECURE_NO_WARNINGS
#include <novaclr.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t g_ctx = 0;
static const int32_t g_inputs[5] = {0, 1, -1, INT32_MIN, INT32_MAX};

static void fail(int line, const char *expr) {
    char diag[1024] = {0};
    uint32_t len = 0;
    (void)novaclr_diagnostic(diag, sizeof(diag), &len);
    fprintf(stderr, "FAIL line=%d expr=%s diag=%s\n", line, expr, diag);
    exit(1);
}
#define CHECK(e) do { if (!(e)) fail(__LINE__, #e); } while (0)

static int32_t parse_i32(const char *s) {
    char *end = NULL;
    errno = 0;
    long v = strtol(s, &end, 10);
    CHECK(errno == 0 && end != s && *end == 0 && v >= INT32_MIN && v <= INT32_MAX);
    return (int32_t)v;
}

static uint64_t load_file(const char *path) {
    FILE *f = fopen(path, "rb");
    CHECK(f && fseek(f, 0, SEEK_END) == 0);
    long sz = ftell(f);
    CHECK(sz > 0 && sz <= 64 * 1024 * 1024 && fseek(f, 0, SEEK_SET) == 0);
    uint8_t *buf = (uint8_t *)malloc((size_t)sz);
    CHECK(buf && fread(buf, 1, (size_t)sz, f) == (size_t)sz);
    CHECK(fclose(f) == 0);
    uint64_t img = 0;
    CHECK(novaclr_load(g_ctx, buf, (uint32_t)sz, &img) == 0 && img);
    free(buf);
    return img;
}

static uint64_t resolve_m(uint64_t img, const char *name) {
    uint64_t m = 0;
    CHECK(novaclr_resolve(g_ctx, img, "Entry", name, "i32(i32)", &m) == 0 && m);
    return m;
}

static void expect_fail(uint64_t m, int32_t expected_status) {
    int32_t batch[7] = {0x13572468, 11, 22, 33, 44, 55, 0x24681357};
    CHECK(novaclr_invoke_i32_batch(g_ctx, m, g_inputs, 1, 5, batch + 1) == expected_status);
    CHECK(batch[0] == 0x13572468 && batch[6] == 0x24681357);
    for (int i = 0; i < 5; ++i) CHECK(batch[i + 1] == (i + 1) * 11);
    for (int i = 0; i < 5; ++i) {
        int32_t sentinel = INT32_MIN;
        CHECK(novaclr_invoke_i32(g_ctx, m, &g_inputs[i], 1, &sentinel) == expected_status);
        CHECK(sentinel == INT32_MIN);
    }
}

static void expect_pass(uint64_t m, const int32_t expected[5]) {
    int32_t batch[7] = {0x13572468, 0, 0, 0, 0, 0, 0x24681357};
    CHECK(novaclr_invoke_i32_batch(g_ctx, m, g_inputs, 1, 5, batch + 1) == 0);
    CHECK(batch[0] == 0x13572468 && batch[6] == 0x24681357);
    for (int i = 0; i < 5; ++i) {
        CHECK(batch[i + 1] == expected[i]);
        int32_t out = INT32_MIN;
        CHECK(novaclr_invoke_i32(g_ctx, m, &g_inputs[i], 1, &out) == 0);
        CHECK(out == expected[i]);
    }
}

/* argv: caller.dll runtime.dll corelib.dll bad_caller.dll method v0 v1 v2 v3 v4 */
int main(int argc, char **argv) {
    CHECK(argc == 11 && novaclr_abi_version() == NOVACLR_ABI_V1);
    int32_t expected[5];
    for (int i = 0; i < 5; ++i) expected[i] = parse_i32(argv[6 + i]);

    CHECK(novaclr_create(NOVACLR_ABI_V1, &g_ctx) == 0 && g_ctx);
    uint64_t app = load_file(argv[1]);
    uint64_t m = resolve_m(app, argv[5]);
    (void)load_file(argv[2]);
    expect_fail(m, 5);
    (void)load_file(argv[3]);
    CHECK(resolve_m(app, argv[5]) == m);
    expect_pass(m, expected);
    (void)load_file(argv[3]);
    expect_fail(m, 5);
    CHECK(novaclr_destroy(g_ctx) == 0);
    g_ctx = 0;

    CHECK(novaclr_create(NOVACLR_ABI_V1, &g_ctx) == 0 && g_ctx);
    (void)load_file(argv[2]);
    (void)load_file(argv[3]);
    uint64_t bad = load_file(argv[4]);
    uint64_t bad_m = resolve_m(bad, argv[5]);
    expect_fail(bad_m, 5);
    uint64_t good = load_file(argv[1]);
    uint64_t good_m = resolve_m(good, argv[5]);
    expect_pass(good_m, expected);
    CHECK(novaclr_destroy(g_ctx) == 0);
    g_ctx = 0;

    printf("PASS same_context_recovery=2\n");
    return 0;
}
