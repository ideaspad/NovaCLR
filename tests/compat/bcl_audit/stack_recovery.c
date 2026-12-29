/* Same-handle context lifecycle & recovery verification for Stack<T> using public C ABI only. */
#define _CRT_SECURE_NO_WARNINGS
#include <novaclr.h>

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void fail(int line, const char *expr) {
    char diag[1024] = {0};
    uint32_t needed = 0;
    (void)novaclr_diagnostic(diag, (uint32_t)sizeof(diag), &needed);
    fprintf(stderr, "CHECK failed at line %d: %s (diag=%s)\n", line, expr, diag);
    exit(1);
}

#define CHECK(cond) do { if (!(cond)) fail(__LINE__, #cond); } while (0)

static uint8_t *read_all(const char *path, uint32_t *out_size) {
    FILE *f = fopen(path, "rb");
    CHECK(f != NULL);
    CHECK(fseek(f, 0, SEEK_END) == 0);
    long len = ftell(f);
    CHECK(len > 0 && len <= 64 * 1024 * 1024);
    CHECK(fseek(f, 0, SEEK_SET) == 0);
    uint8_t *buf = (uint8_t *)malloc((size_t)len);
    CHECK(buf != NULL);
    CHECK(fread(buf, 1, (size_t)len, f) == (size_t)len);
    CHECK(fclose(f) == 0);
    *out_size = (uint32_t)len;
    return buf;
}

static uint64_t load_image(uint64_t ctx, const char *path) {
    uint32_t sz = 0;
    uint8_t *bytes = read_all(path, &sz);
    uint64_t id = 0;
    int32_t rc = novaclr_load(ctx, bytes, sz, &id);
    free(bytes);
    CHECK(rc == 0 && id != 0);
    return id;
}

static int32_t parse_i32(const char *s) {
    char *end = NULL;
    errno = 0;
    long v = strtol(s, &end, 10);
    CHECK(errno == 0 && end != s && *end == 0 && v >= INT32_MIN && v <= INT32_MAX);
    return (int32_t)v;
}

static const int32_t INPUTS[5] = {0, 1, -1, INT32_MIN, INT32_MAX};

static void assert_refused(uint64_t ctx, uint64_t method) {
    int32_t out = 0x1234567;
    int32_t rc = novaclr_invoke_i32(ctx, method, INPUTS, 1, &out);
    CHECK(rc != 0 && out == 0x1234567);
    int32_t outs[5] = {7, 7, 7, 7, 7};
    rc = novaclr_invoke_i32_batch(ctx, method, INPUTS, 1, 5, outs);
    CHECK(rc != 0 && outs[0] == 7);
}

static void assert_matches(uint64_t ctx, uint64_t method, const int32_t expected[5]) {
    for (int i = 0; i < 5; ++i) {
        int32_t out = 0;
        int32_t rc = novaclr_invoke_i32(ctx, method, &INPUTS[i], 1, &out);
        if (rc != 0 || out != expected[i]) {
            fprintf(stderr, "single mismatch idx=%d rc=%d got=%d exp=%d\n", i, rc, out, expected[i]);
            exit(1);
        }
    }
    int32_t outs[5] = {0};
    int32_t rc = novaclr_invoke_i32_batch(ctx, method, INPUTS, 1, 5, outs);
    CHECK(rc == 0);
    for (int i = 0; i < 5; ++i) {
        if (outs[i] != expected[i]) {
            fprintf(stderr, "batch mismatch idx=%d got=%d exp=%d\n", i, outs[i], expected[i]);
            exit(1);
        }
    }
}

/* Usage: stack_recovery <caller.dll> <Runtime.dll> <Collections.dll> <CoreLib.dll>
 *        <entry_name> <exp0> <exp1> <exp2> <exp3> <exp4> <mode>
 * mode: "typed" (refused at 0, 1, 2 deps; passes at 3; refused on duplicate)
 *       "int_no_fallback" (loads Runtime+Collections -> refused without CoreLib; passes after CoreLib) */
int main(int argc, char **argv) {
    CHECK(argc == 12 && novaclr_abi_version() == NOVACLR_ABI_V1);
    const char *caller = argv[1];
    const char *rt = argv[2];
    const char *col = argv[3];
    const char *core = argv[4];
    const char *entry = argv[5];
    int32_t expected[5];
    for (int i = 0; i < 5; ++i) expected[i] = parse_i32(argv[6 + i]);
    const char *mode = argv[11];

    uint64_t stale_method = 0;
    if (strcmp(mode, "typed") == 0) {
        const char *orders[2][3] = {
            {rt, core, col},
            {core, col, rt}
        };
        for (int pass = 0; pass < 2; ++pass) {
            uint64_t ctx = 0;
            CHECK(novaclr_create(NOVACLR_ABI_V1, &ctx) == 0 && ctx != 0);
            uint64_t img = load_image(ctx, caller);
            uint64_t m = 0;
            CHECK(novaclr_resolve(ctx, img, "Entry", entry, "i32(i32)", &m) == 0 && m != 0);
            if (stale_method) {
                int32_t s = 99;
                CHECK(novaclr_invoke_i32(ctx, stale_method, INPUTS, 1, &s) == 2 && s == 99);
            }
            /* Stage 0: bare -> refused */
            assert_refused(ctx, m);
            /* Stage 1: 1 dep -> refused */
            (void)load_image(ctx, orders[pass][0]);
            assert_refused(ctx, m);
            /* Stage 2: 2 deps -> refused */
            (void)load_image(ctx, orders[pass][1]);
            assert_refused(ctx, m);
            /* Stage 3: all 3 deps on SAME handle -> PASS */
            uint64_t third = load_image(ctx, orders[pass][2]);
            CHECK(third != 0);
            uint64_t m2 = 0;
            CHECK(novaclr_resolve(ctx, img, "Entry", entry, "i32(i32)", &m2) == 0 && m2 == m);
            assert_matches(ctx, m, expected);
            /* Stage 4: duplicate dep on SAME handle -> refused */
            uint64_t dup = load_image(ctx, orders[pass][2]);
            CHECK(dup != third);
            assert_refused(ctx, m);

            stale_method = m;
            CHECK(novaclr_destroy(ctx) == 0);
        }
        printf("PASS stack_recovery mode=typed entry=%s passes=2\n", entry);
    } else if (strcmp(mode, "int_no_fallback") == 0) {
        uint64_t ctx = 0;
        CHECK(novaclr_create(NOVACLR_ABI_V1, &ctx) == 0 && ctx != 0);
        uint64_t img = load_image(ctx, caller);
        uint64_t m = 0;
        CHECK(novaclr_resolve(ctx, img, "Entry", entry, "i32(i32)", &m) == 0 && m != 0);
        /* Register Runtime + Collections (CoreLib missing) -> MUST refuse, never fallback to native! */
        (void)load_image(ctx, rt);
        (void)load_image(ctx, col);
        assert_refused(ctx, m);
        /* Register CoreLib on SAME handle -> recovers and passes! */
        (void)load_image(ctx, core);
        assert_matches(ctx, m, expected);
        CHECK(novaclr_destroy(ctx) == 0);
        printf("PASS stack_recovery mode=int_no_fallback entry=%s\n", entry);
    } else {
        CHECK(0);
    }
    return 0;
}
