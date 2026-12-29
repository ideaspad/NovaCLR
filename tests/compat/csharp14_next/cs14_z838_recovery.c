/* Reuses C# 14 expanded probe helpers. Same-context and same-handle refusal + recovery test for C# 14 (TASK-050).
 * Uses ONLY the public 8-entry C ABI v1 (docs/contracts/novaclr.h). */
#include "novaclr.h"

#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void die(const char *msg) {
    fprintf(stderr, "FAIL: %s\n", msg);
    exit(1);
}

static uint8_t *read_file(const char *path, uint32_t *out_size) {
    FILE *f = fopen(path, "rb");
    if (!f) die("cannot open input file");
    if (fseek(f, 0, SEEK_END) != 0) die("fseek end failed");
    long sz = ftell(f);
    if (sz <= 0 || sz > 64 * 1024 * 1024) die("invalid file size");
    if (fseek(f, 0, SEEK_SET) != 0) die("fseek set failed");
    uint8_t *buf = (uint8_t *)malloc((size_t)sz);
    if (!buf) die("out of memory");
    if (fread(buf, 1, (size_t)sz, f) != (size_t)sz) die("fread failed");
    fclose(f);
    *out_size = (uint32_t)sz;
    return buf;
}

static uint64_t load_pe(uint64_t ctx, const char *path) {
    uint32_t size = 0;
    uint8_t *bytes = read_file(path, &size);
    uint64_t handle = 0;
    int32_t st = novaclr_load(ctx, bytes, size, &handle);
    free(bytes);
    if (st != 0 || handle == 0) {
        char diag[512] = {0};
        uint32_t needed = 0;
        novaclr_diagnostic(diag, sizeof(diag), &needed);
        fprintf(stderr, "load failed for %s: status=%d diag=%s\n", path, st, diag);
        exit(1);
    }
    return handle;
}

static uint64_t resolve_i32(uint64_t ctx, uint64_t asm_handle, const char *type, const char *name) {
    uint64_t m = 0;
    int32_t st = novaclr_resolve(ctx, asm_handle, type, name, "i32(i32)", &m);
    if (st != 0 || m == 0) {
        char diag[512] = {0};
        uint32_t needed = 0;
        novaclr_diagnostic(diag, sizeof(diag), &needed);
        fprintf(stderr, "resolve failed for %s::%s: status=%d diag=%s\n", type, name, st, diag);
        exit(1);
    }
    return m;
}

static int32_t parse_i32(const char *s) {
    char *end = NULL;
    errno = 0;
    long v = strtol(s, &end, 10);
    if (errno != 0 || end == s || *end != '\0' || v < INT32_MIN || v > INT32_MAX) {
        die("bad integer argument");
    }
    return (int32_t)v;
}

static void expect_ok(uint64_t ctx, uint64_t method, const char *label, const int32_t *inputs,
                      const int32_t *expected) {
    int32_t batch_out[5] = {0x5a5a5a5a, 0x5a5a5a5a, 0x5a5a5a5a, 0x5a5a5a5a, 0x5a5a5a5a};
    for (int i = 0; i < 5; ++i) {
        int32_t out = 0x5a5a5a5a;
        int32_t st = novaclr_invoke_i32(ctx, method, &inputs[i], 1, &out);
        if (st != 0 || out != expected[i]) {
            char diag[512] = {0};
            uint32_t needed = 0;
            novaclr_diagnostic(diag, sizeof(diag), &needed);
            fprintf(stderr, "FAIL %s[%d]: status=%d got=%d expected=%d diag=%s\n",
                    label, i, st, out, expected[i], diag);
            exit(1);
        }
    }
    int32_t bst = novaclr_invoke_i32_batch(ctx, method, inputs, 1, 5, batch_out);
    if (bst != 0) {
        char diag[512] = {0};
        uint32_t needed = 0;
        novaclr_diagnostic(diag, sizeof(diag), &needed);
        fprintf(stderr, "FAIL batch %s: status=%d diag=%s\n", label, bst, diag);
        exit(1);
    }
    for (int i = 0; i < 5; ++i) {
        if (batch_out[i] != expected[i]) {
            fprintf(stderr, "FAIL batch %s[%d]: got=%d expected=%d\n", label, i, batch_out[i], expected[i]);
            exit(1);
        }
    }
}

static void expect_refuse(uint64_t ctx, uint64_t method, const char *label, int32_t want_status,
                          const char *want_substr, const int32_t *inputs) {
    const int32_t sentinel = 0x5a5a5a5a;
    int32_t out = sentinel;
    int32_t st = novaclr_invoke_i32(ctx, method, &inputs[0], 1, &out);
    char diag[512] = {0};
    uint32_t needed = 0;
    novaclr_diagnostic(diag, sizeof(diag), &needed);
    if (st != want_status || out != sentinel || !diag[0] || !strstr(diag, want_substr)) {
        fprintf(stderr, "FAIL refuse %s: status=%d (want %d) out=0x%08x (sentinel=0x%08x) diag=%s (want '%s')\n",
                label, st, want_status, (unsigned)out, (unsigned)sentinel, diag, want_substr);
        exit(1);
    }
    int32_t batch_out[5] = {sentinel, sentinel, sentinel, sentinel, sentinel};
    int32_t bst = novaclr_invoke_i32_batch(ctx, method, inputs, 1, 5, batch_out);
    if (bst != want_status) {
        fprintf(stderr, "FAIL batch refuse %s: status=%d (want %d)\n", label, bst, want_status);
        exit(1);
    }
    for (int i = 0; i < 5; ++i) {
        if (batch_out[i] != sentinel) {
            fprintf(stderr, "FAIL batch refuse %s: sentinel overwritten at %d\n", label, i);
            exit(1);
        }
    }
    printf("REFUSE_OK %s status=%d diag=%s\n", label, st, diag);
}


static uint64_t start(void) {
    uint64_t ctx = 0, duplicate = UINT64_MAX;
    if (novaclr_create(NOVACLR_ABI_V1, &ctx) || !ctx) die("context creation failed");
    if (novaclr_create(NOVACLR_ABI_V1, &duplicate) != 8 || duplicate != UINT64_MAX)
        die("expected exclusive context");
    return ctx;
}

static uint64_t setup(uint64_t ctx, char **argv) {
    load_pe(ctx, argv[1]);
    load_pe(ctx, argv[2]);
    return resolve_i32(ctx, load_pe(ctx, argv[3]), argv[4], argv[5]);
}

int main(int argc, char **argv) {
    if (argc < 18 || (argc - 11) % 7 != 0 || novaclr_abi_version() != NOVACLR_ABI_V1)
        die("usage: recovery core runtime matrix type method exp[5] (name status dll type method core runtime)+");
    const int32_t inputs[5] = {0, 1, -1, INT32_MIN, INT32_MAX};
    int32_t expected[5];
    for (int i = 0; i < 5; ++i) expected[i] = parse_i32(argv[i + 6]);
    uint64_t ctx = start();
    uint64_t method = setup(ctx, argv);
    expect_ok(ctx, method, "initial", inputs, expected);
    for (int i = 11; i < argc; i += 7) {
        const int isolated = strcmp(argv[i + 5], "-") != 0;
        if (isolated) {
            if (novaclr_destroy(ctx)) die("cannot close previous context");
            ctx = start();
            for (int k = 0; k < 2; ++k) {
                const char *path = argv[i + 5 + k];
                if (strcmp(path, "none")) load_pe(ctx, strcmp(path, "default") ? path : argv[k + 1]);
            }
        }
        const uint64_t bad = resolve_i32(ctx, load_pe(ctx, argv[i + 2]), argv[i + 3], argv[i + 4]);
        expect_refuse(ctx, bad, argv[i], parse_i32(argv[i + 1]), "", inputs);
        if (isolated) {
            if (novaclr_destroy(ctx)) die("cannot close isolated context");
            ctx = start();
            method = setup(ctx, argv);
        }
        expect_ok(ctx, method, argv[i], inputs, expected);
    }
    if (novaclr_destroy(ctx)) die("context close failed");
    ctx = start();
    int32_t out = 123;
    if (novaclr_invoke_i32(ctx, method, inputs, 1, &out) != 2 || out != 123)
        die("stale method handle not rejected");
    expect_ok(ctx, setup(ctx, argv), "fresh context", inputs, expected);
    if (novaclr_destroy(ctx)) die("final context close failed");
    puts("PASS C# 14 refusal recovery and stale handle");
    return 0;
}
