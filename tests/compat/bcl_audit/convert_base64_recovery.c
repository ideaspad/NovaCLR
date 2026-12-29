#ifdef _MSC_VER
#define _CRT_SECURE_NO_WARNINGS
#endif
#include "novaclr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void die(const char *msg, int32_t code) {
    fprintf(stderr, "FAIL: %s (code=%" PRId32 ")\n", msg, code);
    uint32_t sz = 0;
    if (novaclr_diagnostic(NULL, 0, &sz) == 0 && sz > 1) {
        char *buf = malloc(sz);
        if (buf && novaclr_diagnostic(buf, sz, &sz) == 0) fprintf(stderr, "  diag: %s\n", buf);
        free(buf);
    }
    exit(1);
}

static uint64_t load_file(uint64_t ctx, const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) die(path, -1);
    if (fseek(f, 0, SEEK_END) != 0) die("fseek", -1);
    long len = ftell(f);
    if (len <= 0 || fseek(f, 0, SEEK_SET) != 0) die("ftell", -1);
    uint8_t *buf = malloc((size_t)len);
    if (!buf || fread(buf, 1, (size_t)len, f) != (size_t)len) die("fread", -1);
    fclose(f);
    uint64_t asm_h = UINT64_MAX;
    int32_t st = novaclr_load(ctx, buf, (uint32_t)len, &asm_h);
    free(buf);
    if (st != 0 || !asm_h || asm_h == UINT64_MAX) die("novaclr_load", st);
    return asm_h;
}

static uint64_t resolve_m(uint64_t ctx, uint64_t asm_h, const char *name) {
    uint64_t m = UINT64_MAX;
    int32_t st = novaclr_resolve(ctx, asm_h, "Entry", name, "i32(i32)", &m);
    if (st != 0 || !m || m == UINT64_MAX) die(name, st);
    return m;
}

static void check_diag_contains(const char *needle) {
    uint32_t sz = 0;
    if (novaclr_diagnostic(NULL, 0, &sz) != 0 || sz < 2) die("missing diagnostic", -1);
    char *buf = malloc(sz);
    if (!buf || novaclr_diagnostic(buf, sz, &sz) != 0 || !strstr(buf, needle)) {
        fprintf(stderr, "diag mismatch: expected '%s', got '%s'\n", needle, buf ? buf : "(null)");
        free(buf);
        exit(1);
    }
    free(buf);
}

int main(int argc, char **argv) {
    if (argc != 5) {
        fprintf(stderr, "usage: convert_base64_recovery.exe ConvertBase64.dll System.Runtime.dll System.Private.CoreLib.dll oracle.tsv\n");
        return 2;
    }
    if (novaclr_abi_version() != NOVACLR_ABI_V1) die("abi version", -1);

    const char *names[6] = {
        "EncodeStrings", "DecodeStringsAndArrays", "FormatErrors",
        "NullAndOptionErrors", "RangeErrors", "StackSpans"
    };
    int32_t expected[6][5];
    int found[6] = {0};
    FILE *of = fopen(argv[4], "r");
    if (!of) die("open oracle", -1);
    char line[512];
    while (fgets(line, sizeof(line), of)) {
        char t[64], m[64];
        int32_t v[5];
        if (sscanf(line, "%63[^\t]\t%63[^\t]\t%" SCNd32 "\t%" SCNd32 "\t%" SCNd32 "\t%" SCNd32 "\t%" SCNd32,
                   t, m, &v[0], &v[1], &v[2], &v[3], &v[4]) == 7) {
            for (int k = 0; k < 6; ++k) {
                if (strcmp(m, names[k]) == 0) {
                    memcpy(expected[k], v, sizeof(v));
                    found[k] = 1;
                }
            }
        }
    }
    fclose(of);
    for (int k = 0; k < 6; ++k) if (!found[k]) die("missing oracle row", k);

    const int32_t inputs[5] = {0, 1, -1, INT32_MIN, INT32_MAX};

    /* Phase 1: Single context missing CoreLib -> status=5 refusal across 6 methods x 5 inputs */
    uint64_t ctx = 0;
    int32_t st = novaclr_create(NOVACLR_ABI_V1, &ctx);
    if (st != 0 || !ctx) die("novaclr_create", st);
    uint64_t app = load_file(ctx, argv[1]);
    (void)load_file(ctx, argv[2]); /* System.Runtime.dll only */

    uint64_t handles[6];
    for (int k = 0; k < 6; ++k) handles[k] = resolve_m(ctx, app, names[k]);

    unsigned refused = 0;
    for (int k = 0; k < 6; ++k) {
        for (int i = 0; i < 5; ++i) {
            int32_t out = 0x12345678;
            st = novaclr_invoke_i32(ctx, handles[k], &inputs[i], 1, &out);
            if (st != 5 || out != 0x12345678) die("expected status=5 missing CoreLib", st);
            check_diag_contains("assembly: missing identity");
            ++refused;
        }
    }

    /* Phase 2: Load CoreLib onto SAME context -> SAME method handles recover (30 calls) */
    (void)load_file(ctx, argv[3]);
    unsigned recovered = 0;
    for (int k = 0; k < 6; ++k) {
        if (resolve_m(ctx, app, names[k]) != handles[k]) die("handle identity drifted", k);
        for (int i = 0; i < 5; ++i) {
            int32_t out = 0x12345678;
            st = novaclr_invoke_i32(ctx, handles[k], &inputs[i], 1, &out);
            if (st != 0 || out != expected[k][i]) {
                fprintf(stderr, "recovered mismatch %s[%d]: st=%d got=%d want=%d\n",
                        names[k], i, st, out, expected[k][i]);
                die("recovered call failed", st);
            }
            ++recovered;
        }
    }

    /* Phase 3: Destroy context -> fresh context rejects stale handles with status=2 */
    if (novaclr_destroy(ctx) != 0) die("novaclr_destroy", -1);
    uint64_t ctx2 = 0;
    if (novaclr_create(NOVACLR_ABI_V1, &ctx2) != 0 || !ctx2) die("novaclr_create 2", -1);
    unsigned stale = 0;
    for (int k = 0; k < 6; ++k) {
        int32_t out = 0x24681357;
        st = novaclr_invoke_i32(ctx2, handles[k], &inputs[0], 1, &out);
        if (st != 2 || out != 0x24681357) die("expected status=2 stale handle", st);
        ++stale;
    }
    uint64_t app2 = load_file(ctx2, argv[1]);
    (void)load_file(ctx2, argv[3]);
    (void)load_file(ctx2, argv[2]);
    uint64_t h2 = resolve_m(ctx2, app2, "EncodeStrings");
    int32_t out2 = 0;
    st = novaclr_invoke_i32(ctx2, h2, &inputs[4], 1, &out2);
    if (st != 0 || out2 != expected[0][4]) die("fresh context encode failed", st);
    if (novaclr_destroy(ctx2) != 0) die("novaclr_destroy 2", -1);

    printf("C_ABI_RECOVERY PASS: refused=%u recovered=%u stale=%u fresh=1\n", refused, recovered, stale);
    return 0;
}
