/* Public C11 ABI same-context incremental recovery and stale-handle verification for PriorityQueue. */
#define _CRT_SECURE_NO_WARNINGS
#include <novaclr.h>
#include <stdint.h>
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

static uint64_t load_file(const char *path) {
    FILE *f = fopen(path, "rb");
    CHECK(f && fseek(f, 0, SEEK_END) == 0);
    long sz = ftell(f);
    CHECK(sz > 0 && sz <= 64 * 1024 * 1024 && fseek(f, 0, SEEK_SET) == 0);
    uint8_t *buf = (uint8_t *)malloc((size_t)sz);
    CHECK(buf && fread(buf, 1, (size_t)sz, f) == (size_t)sz);
    CHECK(fclose(f) == 0);
    uint64_t img = 0;
    CHECK(novaclr_load(g_ctx, buf, (uint32_t)sz, &img) == 0 && img != 0);
    free(buf);
    return img;
}

static uint64_t resolve_m(uint64_t img, const char *name) {
    uint64_t h = 0;
    CHECK(novaclr_resolve(g_ctx, img, "Entry", name, "i32(i32)", &h) == 0 && h != 0);
    return h;
}

static void check_method(uint64_t m, int expected_status, const int32_t expected[5]) {
    int32_t batch[7] = {0x13572468, 0, 0, 0, 0, 0, 0x24681357};
    memcpy(batch + 1, g_inputs, sizeof(g_inputs));
    CHECK(novaclr_invoke_i32_batch(g_ctx, m, batch + 1, 1, 5, batch + 1) == expected_status);
    CHECK(batch[0] == 0x13572468 && batch[6] == 0x24681357);
    for (int i = 0; i < 5; ++i) {
        CHECK(batch[i + 1] == (expected_status ? g_inputs[i] : expected[i]));
        int32_t out = INT32_MIN;
        CHECK(novaclr_invoke_i32(g_ctx, m, &g_inputs[i], 1, &out) == expected_status);
        CHECK(out == (expected_status ? INT32_MIN : expected[i]));
    }
}

static void parse_oracle(const char *path, int32_t expected[6][5]) {
    FILE *f = fopen(path, "r");
    CHECK(f != NULL);
    char line[512];
    int row = 0;
    while (row < 6 && fgets(line, sizeof(line), f)) {
        char *p = strchr(line, '\t');
        CHECK(p != NULL);
        p = strchr(p + 1, '\t');
        CHECK(p != NULL);
        for (int i = 0; i < 5; ++i) {
            char *end = NULL;
            long long v = strtoll(p + 1, &end, 10);
            CHECK(end != p + 1);
            expected[row][i] = (int32_t)v;
            p = end;
        }
        ++row;
    }
    CHECK(fclose(f) == 0 && row == 6);
}

int main(int argc, char **argv) {
    /* argv: app.dll oracle.tsv Runtime.dll CoreLib.dll Collections.dll TamperedCollections.dll */
    CHECK(argc == 7 && novaclr_abi_version() == NOVACLR_ABI_V1);
    const char *names[6] = {
        "IntIntHeapAndSizing",
        "LongDoubleAndReplace",
        "StringPayloadAndGc",
        "CustomComparersAndCallbacks",
        "ExceptionsAndEdgeCases",
        "Control"
    };
    int32_t expected[6][5];
    parse_oracle(argv[2], expected);

    /* Phase 1: Incremental loading & recovery on one context with unchanged handles (forward & reverse) */
    uint64_t stale_handle = 0;
    for (int rev = 0; rev < 2; ++rev) {
        CHECK(novaclr_create(NOVACLR_ABI_V1, &g_ctx) == 0 && g_ctx != 0);
        if (stale_handle) {
            int32_t out = 77;
            CHECK(novaclr_invoke_i32(g_ctx, stale_handle, g_inputs, 1, &out) == 2 && out == 77);
        }
        const uint64_t app = load_file(argv[1]);
        uint64_t mh[6];
        for (int i = 0; i < 6; ++i) mh[i] = resolve_m(app, names[i]);

        /* Stage 0: bare app => PQ status=5, Control status=0 */
        for (int i = 0; i < 5; ++i) check_method(mh[i], 5, expected[i]);
        check_method(mh[5], 0, expected[5]);

        /* Stage 1: load first framework image => PQ status=5, Control status=0 */
        (void)load_file(rev ? argv[5] : argv[3]);
        for (int i = 0; i < 5; ++i) check_method(mh[i], 5, expected[i]);
        check_method(mh[5], 0, expected[5]);

        /* Stage 2: load CoreLib => PQ status=5, Control status=0 */
        (void)load_file(argv[4]);
        for (int i = 0; i < 5; ++i) check_method(mh[i], 5, expected[i]);
        check_method(mh[5], 0, expected[5]);

        /* Stage 3: load third framework image => ALL 6 methods PASS with same handles! */
        (void)load_file(rev ? argv[3] : argv[5]);
        for (int i = 0; i < 6; ++i) {
            CHECK(resolve_m(app, names[i]) == mh[i]);
            check_method(mh[i], 0, expected[i]);
        }

        /* Stage 4: load duplicate Collections => PQ refused status=5, Control still PASSES! */
        (void)load_file(argv[5]);
        for (int i = 0; i < 5; ++i) check_method(mh[i], 5, expected[i]);
        check_method(mh[5], 0, expected[5]);

        stale_handle = mh[0];
        CHECK(novaclr_destroy(g_ctx) == 0);
        g_ctx = 0;
    }

    /* Phase 2: Fresh context with tampered Collections => status=3 on PQ, Control recovers cleanly */
    CHECK(novaclr_create(NOVACLR_ABI_V1, &g_ctx) == 0 && g_ctx != 0);
    const uint64_t app2 = load_file(argv[1]);
    (void)load_file(argv[3]);
    (void)load_file(argv[4]);
    (void)load_file(argv[6]);
    uint64_t mh2[6];
    for (int i = 0; i < 6; ++i) mh2[i] = resolve_m(app2, names[i]);
    for (int i = 0; i < 5; ++i) check_method(mh2[i], 3, expected[i]);
    check_method(mh2[5], 0, expected[5]);
    CHECK(novaclr_destroy(g_ctx) == 0);
    g_ctx = 0;

    printf("PASS priority_queue_recovery (2 orders x 5 stages + tampered phase + stale handle)\n");
    return 0;
}
