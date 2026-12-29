/* Same-context refusal and recovery harness for LinkedStringOps (Split, Join, Concat).
 * Exercises the exact public C ABI (novaclr/abi.h) across:
 *   stage 0: bare-load (no framework images) -> standalone success on Split/Join/Concat
 *   stage 1: half-loaded ([System.Runtime] or [CoreLib] only) -> fail-closed status 5
 *   stage 2: full framework ([System.Runtime, CoreLib] or reverse) -> same handle recovers
 *   stage 3: duplicate image -> fail-closed status 5
 * Plus stale handle rejection (status 2) across context destruction.
 */
#define _CRT_SECURE_NO_WARNINGS
#include "novaclr.h"

#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #cond); \
        return 1; \
    } \
} while (0)

static int load_file(uint64_t ctx, const char *path, uint64_t *out_img) {
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return -1; }
    long sz = ftell(f);
    if (sz <= 0 || fseek(f, 0, SEEK_SET) != 0) { fclose(f); return -1; }
    uint8_t *buf = (uint8_t *)malloc((size_t)sz);
    if (!buf) { fclose(f); return -1; }
    size_t got = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    if (got != (size_t)sz) { free(buf); return -1; }
    int32_t st = novaclr_load(ctx, buf, (uint32_t)sz, out_img);
    free(buf);
    return (int)st;
}

static int32_t parse_i32(const char *s) {
    char *end = NULL;
    errno = 0;
    long v = strtol(s, &end, 10);
    if (errno != 0 || end == s || *end != '\0' || v < INT32_MIN || v > INT32_MAX) {
        fprintf(stderr, "bad int: %s\n", s);
        exit(2);
    }
    return (int32_t)v;
}

int main(int argc, char **argv) {
    /* argv: caller.dll facade.dll core.dll tampered_core.dll
     *       split_expected join_expected concat_expected split_ex_expected join_ex_expected
     */
    CHECK(argc == 10 && novaclr_abi_version() == NOVACLR_ABI_V1);
    const char *caller_path = argv[1];
    const char *facade_path = argv[2];
    const char *core_path = argv[3];
    const char *tampered_path = argv[4];
    const int32_t exp_split = parse_i32(argv[5]);
    const int32_t exp_join = parse_i32(argv[6]);
    const int32_t exp_concat = parse_i32(argv[7]);
    const int32_t exp_split_ex = parse_i32(argv[8]);
    const int32_t exp_join_ex = parse_i32(argv[9]);

    uint64_t stale_handle = 0;
    int32_t arg0 = 0;
    uint32_t accepted = 0, rejected = 0;

    for (int reverse = 0; reverse < 2; ++reverse) {
        uint64_t ctx = 0, caller_img = 0;
        CHECK(novaclr_create(NOVACLR_ABI_V1, &ctx) == 0 && ctx);
        CHECK(load_file(ctx, caller_path, &caller_img) == 0 && caller_img);

        uint64_t m_split = 0, m_join = 0, m_concat = 0, m_split_ex = 0, m_join_ex = 0;
        CHECK(novaclr_resolve(ctx, caller_img, "Entry", "SplitCharNone", "i32(i32)", &m_split) == 0);
        CHECK(novaclr_resolve(ctx, caller_img, "Entry", "JoinStringOverloads", "i32(i32)", &m_join) == 0);
        CHECK(novaclr_resolve(ctx, caller_img, "Entry", "ConcatCharSpans", "i32(i32)", &m_concat) == 0);
        CHECK(novaclr_resolve(ctx, caller_img, "Entry", "SplitExceptions", "i32(i32)", &m_split_ex) == 0);
        CHECK(novaclr_resolve(ctx, caller_img, "Entry", "JoinExceptions", "i32(i32)", &m_join_ex) == 0);

        if (stale_handle) {
            int32_t sentinel = 777;
            CHECK(novaclr_invoke_i32(ctx, stale_handle, &arg0, 1, &sentinel) == 2 && sentinel == 777);
        }

        /* Stage 0: bare-load (standalone) works for SplitCharNone, JoinCharOverloads, ConcatCharSpans */
        int32_t out = 0;
        CHECK(novaclr_invoke_i32(ctx, m_split, &arg0, 1, &out) == 0 && out == exp_split); accepted++;
        CHECK(novaclr_invoke_i32(ctx, m_join, &arg0, 1, &out) == 0 && out == exp_join); accepted++;
        CHECK(novaclr_invoke_i32(ctx, m_concat, &arg0, 1, &out) == 0 && out == exp_concat); accepted++;

        /* Stage 1: half-loaded (only facade or only core) MUST fail closed with status 5 */
        uint64_t first = 0;
        CHECK(load_file(ctx, reverse ? core_path : facade_path, &first) == 0 && first);
        out = 12345;
        CHECK(novaclr_invoke_i32(ctx, m_split, &arg0, 1, &out) == 5 && out == 12345); rejected++;
        CHECK(novaclr_invoke_i32(ctx, m_join, &arg0, 1, &out) == 5 && out == 12345); rejected++;
        CHECK(novaclr_invoke_i32(ctx, m_concat, &arg0, 1, &out) == 5 && out == 12345); rejected++;

        /* Stage 2: complete framework in SAME context -> SAME method handles recover & pass full CoreLib IL! */
        uint64_t second = 0;
        CHECK(load_file(ctx, reverse ? facade_path : core_path, &second) == 0 && second);
        CHECK(novaclr_invoke_i32(ctx, m_split, &arg0, 1, &out) == 0 && out == exp_split); accepted++;
        CHECK(novaclr_invoke_i32(ctx, m_join, &arg0, 1, &out) == 0 && out == exp_join); accepted++;
        CHECK(novaclr_invoke_i32(ctx, m_concat, &arg0, 1, &out) == 0 && out == exp_concat); accepted++;
        CHECK(novaclr_invoke_i32(ctx, m_split_ex, &arg0, 1, &out) == 0 && out == exp_split_ex); accepted++;
        CHECK(novaclr_invoke_i32(ctx, m_join_ex, &arg0, 1, &out) == 0 && out == exp_join_ex); accepted++;

        /* Stage 3: duplicate framework image in SAME context -> fail-closed status 5 */
        uint64_t dup = 0;
        CHECK(load_file(ctx, reverse ? core_path : facade_path, &dup) == 0 && dup != first);
        out = 54321;
        CHECK(novaclr_invoke_i32(ctx, m_split, &arg0, 1, &out) == 5 && out == 54321); rejected++;
        CHECK(novaclr_invoke_i32(ctx, m_join, &arg0, 1, &out) == 5 && out == 54321); rejected++;
        CHECK(novaclr_invoke_i32(ctx, m_concat, &arg0, 1, &out) == 5 && out == 54321); rejected++;

        stale_handle = m_split;
        CHECK(novaclr_destroy(ctx) == 0);
    }

    /* Tampered CoreLib refusal + same-context non-CoreLib survival (ConcatCharSpans works even when SplitInternal is tampered) */
    {
        uint64_t ctx = 0, caller_img = 0, f_img = 0, t_img = 0;
        CHECK(novaclr_create(NOVACLR_ABI_V1, &ctx) == 0 && ctx);
        CHECK(load_file(ctx, caller_path, &caller_img) == 0);
        CHECK(load_file(ctx, facade_path, &f_img) == 0);
        CHECK(load_file(ctx, tampered_path, &t_img) == 0);
        uint64_t m_split = 0, m_concat = 0;
        CHECK(novaclr_resolve(ctx, caller_img, "Entry", "SplitCharNone", "i32(i32)", &m_split) == 0);
        CHECK(novaclr_resolve(ctx, caller_img, "Entry", "ConcatCharSpans", "i32(i32)", &m_concat) == 0);
        int32_t out = 9999;
        CHECK(novaclr_invoke_i32(ctx, m_split, &arg0, 1, &out) == 5 && out == 9999); rejected++;
        CHECK(novaclr_invoke_i32(ctx, m_concat, &arg0, 1, &out) == 0 && out == exp_concat); accepted++;
        CHECK(novaclr_destroy(ctx) == 0);
    }

    printf("PASS string_ops_recovery accepted=%u rejected=%u stale=1\n", accepted, rejected);
    return 0;
}
