/* TASK-031/054. C ABI v1 same-context recovery, batch rollback & reload probe for Memory<T> ops.
 * Usage: memory_ops_context.exe <runtime.dll> <corelib.dll> <memory.dll> <tampered_core.dll>
 *                               <caller.dll> <oracle.tsv>
 */
#ifdef _MSC_VER
#define _CRT_SECURE_NO_WARNINGS
#endif
#include "novaclr.h"

#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    uint8_t *data;
    uint32_t size;
} Blob;

typedef struct {
    char owner[64];
    char name[64];
    int32_t expected[5];
} CaseRow;

static const int32_t INPUTS[5] = {0, 1, -1, INT32_MIN, INT32_MAX};

static int read_blob(const char *path, Blob *out) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return 0; }
    long len = ftell(f);
    if (len <= 0 || len > 128 * 1024 * 1024L) { fclose(f); return 0; }
    rewind(f);
    uint8_t *buf = (uint8_t *)malloc((size_t)len);
    if (!buf) { fclose(f); return 0; }
    if (fread(buf, 1, (size_t)len, f) != (size_t)len) { free(buf); fclose(f); return 0; }
    fclose(f);
    out->data = buf;
    out->size = (uint32_t)len;
    return 1;
}

static int read_oracle(const char *path, CaseRow *rows, size_t max_rows, size_t *count) {
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    size_t n = 0;
    char line[512];
    while (fgets(line, sizeof(line), f)) {
        if (n >= max_rows) { fclose(f); return 0; }
        CaseRow *r = &rows[n];
        long long v[5];
        if (sscanf(line, "%63[^\t]\t%63[^\t]\t%lld\t%lld\t%lld\t%lld\t%lld",
                   r->owner, r->name, &v[0], &v[1], &v[2], &v[3], &v[4]) != 7) {
            fclose(f);
            return 0;
        }
        for (int i = 0; i < 5; ++i) r->expected[i] = (int32_t)v[i];
        ++n;
    }
    fclose(f);
    *count = n;
    return n > 0;
}

static int load_blob(uint64_t ctx, const Blob *b, uint64_t *handle) {
    return novaclr_load(ctx, b->data, b->size, handle) == 0;
}

static int check_all_rows(uint64_t ctx, uint64_t mod, const CaseRow *rows, size_t count, int bare_only) {
    for (size_t i = 0; i < count; ++i) {
        if (bare_only &&
            strcmp(rows[i].name, "CovariantArrayOps") != 0 &&
            strcmp(rows[i].name, "EqualsAndHashOps") != 0) {
            continue;
        }
        uint64_t method = 0;
        if (novaclr_resolve(ctx, mod, rows[i].owner, rows[i].name, "i32(i32)", &method) != 0) {
            fprintf(stderr, "resolve failed for %s::%s\n", rows[i].owner, rows[i].name);
            return 0;
        }
        int32_t batch[5] = {0x13572468, 0x13572468, 0x13572468, 0x13572468, 0x13572468};
        int32_t st = novaclr_invoke_i32_batch(ctx, method, INPUTS, 1, 5, batch);
        if (st != 0) {
            fprintf(stderr, "batch invoke failed for %s::%s status=%d\n", rows[i].owner, rows[i].name, st);
            return 0;
        }
        for (int k = 0; k < 5; ++k) {
            if (batch[k] != rows[i].expected[k]) {
                fprintf(stderr, "batch mismatch %s::%s[%d] got=%d exp=%d\n",
                        rows[i].owner, rows[i].name, k, batch[k], rows[i].expected[k]);
                return 0;
            }
            int32_t single = 0x24681357;
            st = novaclr_invoke_i32(ctx, method, &INPUTS[k], 1, &single);
            if (st != 0 || single != rows[i].expected[k]) {
                fprintf(stderr, "single mismatch %s::%s[%d] st=%d got=%d exp=%d\n",
                        rows[i].owner, rows[i].name, k, st, single, rows[i].expected[k]);
                return 0;
            }
        }
    }
    return 1;
}

int main(int argc, char **argv) {
    if (argc != 7) {
        fprintf(stderr, "usage: memory_ops_context runtime corelib memory tampered caller oracle\n");
        return 2;
    }
    if (novaclr_abi_version() != NOVACLR_ABI_V1) return 3;

    Blob rt = {0}, core = {0}, mem = {0}, bad = {0}, caller = {0};
    CaseRow rows[16];
    size_t nrows = 0;
    if (!read_blob(argv[1], &rt) || !read_blob(argv[2], &core) || !read_blob(argv[3], &mem) ||
        !read_blob(argv[4], &bad) || !read_blob(argv[5], &caller) ||
        !read_oracle(argv[6], rows, 16, &nrows) || nrows != 10) {
        fprintf(stderr, "failed loading inputs\n");
        return 4;
    }

    int rc = 1;
    uint64_t ctx = 0, a1 = 0, a2 = 0, a3 = 0, mod = 0, m_int = 0, m_obj = 0;

    /* 1. Same-context refusal (missing CoreLib) -> sentinel untouched -> load CoreLib -> SAME handle recovery */
    if (novaclr_create(NOVACLR_ABI_V1, &ctx) != 0) goto done;
    if (!load_blob(ctx, &rt, &a1) || !load_blob(ctx, &mem, &a2) || !load_blob(ctx, &caller, &mod)) goto done;
    if (novaclr_resolve(ctx, mod, "MemoryOpsCore", "IntCoreOps", "i32(i32)", &m_int) != 0 ||
        novaclr_resolve(ctx, mod, "MemoryOpsCore", "ObjectMemoryOps", "i32(i32)", &m_obj) != 0) goto done;
    {
        const int32_t sentinel = 0x5A5A3C3C;
        int32_t out = sentinel;
        int32_t bout[5] = {sentinel, sentinel, sentinel, sentinel, sentinel};
        if (novaclr_invoke_i32(ctx, m_int, &INPUTS[0], 1, &out) != 5 || out != sentinel) {
            fprintf(stderr, "expected status=5 and untouched sentinel for IntCoreOps\n");
            goto done;
        }
        if (novaclr_invoke_i32_batch(ctx, m_obj, INPUTS, 1, 5, bout) != 5) {
            fprintf(stderr, "expected batch status=5 for ObjectMemoryOps\n");
            goto done;
        }
        for (int k = 0; k < 5; ++k) {
            if (bout[k] != sentinel) {
                fprintf(stderr, "batch sentinel corrupted on refusal\n");
                goto done;
            }
        }
    }
    /* Load CoreLib into the SAME context and re-invoke the ALREADY resolved handles + full suite */
    if (!load_blob(ctx, &core, &a3)) goto done;
    {
        int32_t out = 0;
        if (novaclr_invoke_i32(ctx, m_int, &INPUTS[0], 1, &out) != 0 || out != rows[0].expected[0]) {
            fprintf(stderr, "same-handle recovery failed for IntCoreOps\n");
            goto done;
        }
    }
    if (!check_all_rows(ctx, mod, rows, nrows, 0)) goto done;
    if (novaclr_destroy(ctx) != 0) goto done;

    /* Stale handle refusal after destroy (status=2) */
    {
        int32_t out = 0x11223344;
        if (novaclr_invoke_i32(ctx, m_int, &INPUTS[0], 1, &out) != 2 || out != 0x11223344) {
            fprintf(stderr, "expected status=2 on destroyed context\n");
            goto done;
        }
    }
    ctx = 0;

    /* 2. Tampered CoreLib refusal -> destroy -> fresh context reverse-order full pass */
    if (novaclr_create(NOVACLR_ABI_V1, &ctx) != 0) goto done;
    if (!load_blob(ctx, &rt, &a1) || !load_blob(ctx, &bad, &a2) || !load_blob(ctx, &mem, &a3) ||
        !load_blob(ctx, &caller, &mod)) goto done;
    if (novaclr_resolve(ctx, mod, "MemoryOpsCore", "EqualsAndHashOps", "i32(i32)", &m_int) != 0) goto done;
    {
        int32_t out = 0x77665544;
        if (novaclr_invoke_i32(ctx, m_int, &INPUTS[0], 1, &out) != 5 || out != 0x77665544) {
            fprintf(stderr, "expected status=5 on tampered CoreLib\n");
            goto done;
        }
    }
    if (novaclr_destroy(ctx) != 0) goto done;
    ctx = 0;

    /* 3. Reverse load order in fresh context */
    if (novaclr_create(NOVACLR_ABI_V1, &ctx) != 0) goto done;
    if (!load_blob(ctx, &mem, &a1) || !load_blob(ctx, &core, &a2) || !load_blob(ctx, &rt, &a3) ||
        !load_blob(ctx, &caller, &mod)) goto done;
    if (!check_all_rows(ctx, mod, rows, nrows, 0)) goto done;
    if (novaclr_destroy(ctx) != 0) goto done;
    ctx = 0;

    /* 4. Bare-load standalone context (no framework images) */
    if (novaclr_create(NOVACLR_ABI_V1, &ctx) != 0) goto done;
    if (!load_blob(ctx, &caller, &mod)) goto done;
    if (!check_all_rows(ctx, mod, rows, nrows, 1)) goto done;
    if (novaclr_destroy(ctx) != 0) goto done;
    ctx = 0;

    printf("PASS memory_ops_context: same-context/same-handle recovery (10x5 single+batch), "
           "sentinel rollback, stale-handle status=2, tampered refusal, reverse-order, bare-load (2x5)\n");
    rc = 0;

done:
    if (ctx) novaclr_destroy(ctx);
    free(rt.data);
    free(core.data);
    free(mem.data);
    free(bad.data);
    free(caller.data);
    return rc;
}
