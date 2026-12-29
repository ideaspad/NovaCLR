/* Same-context and same-handle refusal + recovery test for C# 14 (TASK-050).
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
    if (st != want_status || out != sentinel || !strstr(diag, want_substr)) {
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

/* Args:
 *  1: valid Cs14Cases.dll
 *  2: System.Private.CoreLib.dll
 *  3: System.Runtime.dll
 *  4: bad_receiver.dll (mutated FieldGenericClassInt -> wrong closed receiver, status=3)
 *  5: bad_private.dll  (mutated GenericFieldBox<T>.set_Item -> private, status=5)
 *  6: bad_ro_write.dll (mutated SpreadStringArray -> readonly ref write, status=3)
 *  7..11:  expected[5] for SpreadBoolArray
 *  12..16: expected[5] for SpreadStringArray
 *  17..21: expected[5] for FieldGenericClassInt
 *  22..26: expected[5] for ExtGenericSpreadPrimitives
 *  27..31: expected[5] for ExtGenericSpreadReferences
 */
int main(int argc, char **argv) {
    if (argc != 32 || novaclr_abi_version() != NOVACLR_ABI_V1) {
        die("usage: cs14_recovery <valid> <corelib> <runtime> <bad_recv> <bad_priv> <bad_ro> <25 ints>");
    }
    const int32_t inputs[5] = {0, 1, -1, INT32_MIN, INT32_MAX};
    int32_t exp_bool[5], exp_str[5], exp_gen[5], exp_prim[5], exp_ref[5];
    for (int i = 0; i < 5; ++i) {
        exp_bool[i] = parse_i32(argv[7 + i]);
        exp_str[i]  = parse_i32(argv[12 + i]);
        exp_gen[i]  = parse_i32(argv[17 + i]);
        exp_prim[i] = parse_i32(argv[22 + i]);
        exp_ref[i]  = parse_i32(argv[27 + i]);
    }

    uint64_t ctx = 0;
    if (novaclr_create(NOVACLR_ABI_V1, &ctx) != 0 || ctx == 0) die("novaclr_create failed");

    uint64_t valid_asm = load_pe(ctx, argv[1]);
    uint64_t m_bool = resolve_i32(ctx, valid_asm, "Cs14Cases", "SpreadBoolArray");
    uint64_t m_str  = resolve_i32(ctx, valid_asm, "Cs14Cases", "SpreadStringArray");
    uint64_t m_gen  = resolve_i32(ctx, valid_asm, "Cs14Cases", "FieldGenericClassInt");
    uint64_t m_prim = resolve_i32(ctx, valid_asm, "Cs14Cases", "ExtGenericSpreadPrimitives");
    uint64_t m_ref  = resolve_i32(ctx, valid_asm, "Cs14Cases", "ExtGenericSpreadReferences");

    /* Stage 1: Before CoreLib is loaded, bool[] spread (Array.Empty<bool>) refuses cleanly while standalone C# 14 passes. */
    expect_refuse(ctx, m_bool, "bool_without_corelib", 5, "unsupported MethodSpec substitution", inputs);
    expect_ok(ctx, m_str, "standalone_string_spread", inputs, exp_str);
    expect_ok(ctx, m_gen, "standalone_generic_field", inputs, exp_gen);
    expect_ok(ctx, m_ref, "standalone_generic_ref_ext", inputs, exp_ref);

    /* Stage 2: Load CoreLib + System.Runtime into the SAME context; SAME handle m_bool recovers! */
    (void)load_pe(ctx, argv[2]);
    (void)load_pe(ctx, argv[3]);
    expect_ok(ctx, m_bool, "recovered_bool_spread", inputs, exp_bool);
    expect_ok(ctx, m_prim, "recovered_generic_prim_ext", inputs, exp_prim);

    /* Stage 3: Load 3 mutated refusal images into the SAME context; each must fail cleanly. */
    uint64_t bad_recv_asm = load_pe(ctx, argv[4]);
    uint64_t m_bad_recv = resolve_i32(ctx, bad_recv_asm, "Cs14Cases", "FieldGenericClassInt");
    expect_refuse(ctx, m_bad_recv, "wrong_closed_receiver", 3, "operand type mismatch", inputs);

    uint64_t bad_priv_asm = load_pe(ctx, argv[5]);
    uint64_t m_bad_priv = resolve_i32(ctx, bad_priv_asm, "Cs14Cases", "FieldGenericClassInt");
    expect_refuse(ctx, m_bad_priv, "private_closed_method", 5, "requires an accessible closed instance method", inputs);

    uint64_t bad_ro_asm = load_pe(ctx, argv[6]);
    uint64_t m_bad_ro = resolve_i32(ctx, bad_ro_asm, "Cs14Cases", "SpreadStringArray");
    expect_refuse(ctx, m_bad_ro, "readonly_span_write", 3, "operand type mismatch", inputs);

    /* Stage 4: Re-invoke ALL 5 valid handles on the SAME context after all refusals -> all succeed! */
    expect_ok(ctx, m_bool, "post_refusal_bool_spread", inputs, exp_bool);
    expect_ok(ctx, m_str,  "post_refusal_string_spread", inputs, exp_str);
    expect_ok(ctx, m_gen,  "post_refusal_generic_field", inputs, exp_gen);
    expect_ok(ctx, m_prim, "post_refusal_generic_prim_ext", inputs, exp_prim);
    expect_ok(ctx, m_ref,  "post_refusal_generic_ref_ext", inputs, exp_ref);

    if (novaclr_destroy(ctx) != 0) die("novaclr_destroy failed");

    /* Stage 5: Stale handle check on a fresh context. */
    uint64_t ctx2 = 0;
    if (novaclr_create(NOVACLR_ABI_V1, &ctx2) != 0 || ctx2 == 0) die("novaclr_create 2 failed");
    int32_t stale_out = 0x13572468;
    int32_t stale_st = novaclr_invoke_i32(ctx2, m_bool, &inputs[0], 1, &stale_out);
    if (stale_st != 2 || stale_out != 0x13572468) {
        fprintf(stderr, "FAIL stale handle: status=%d out=0x%08x\n", stale_st, (unsigned)stale_out);
        exit(1);
    }
    if (novaclr_destroy(ctx2) != 0) die("novaclr_destroy 2 failed");

    printf("PASS cs14_recovery refusals=4 recoveries=10 stale=1\n");
    return 0;
}
