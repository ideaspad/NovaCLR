#ifdef _MSC_VER
#define _CRT_SECURE_NO_WARNINGS
#endif
#include "novaclr.h"

#include <inttypes.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_diag(const char *tag) {
    uint32_t size = 0;
    if (novaclr_diagnostic(NULL, 0, &size) == 0 && size >= 2) {
        char *buf = (char *)malloc(size);
        if (buf && novaclr_diagnostic(buf, size, &size) == 0) {
            fprintf(stderr, "  [%s] diag: %s\n", tag, buf);
        }
        free(buf);
    }
}

static int load_file(uint64_t ctx, const char *path, uint64_t *out_asm) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        perror(path);
        return 0;
    }
    long len = (fseek(f, 0, SEEK_END) == 0) ? ftell(f) : -1L;
    uint8_t *buf = NULL;
    if (len > 0 && len <= 64L * 1024 * 1024 && fseek(f, 0, SEEK_SET) == 0) {
        buf = (uint8_t *)malloc((size_t)len);
    }
    int ok = buf && fread(buf, 1, (size_t)len, f) == (size_t)len;
    fclose(f);
    if (!ok) {
        free(buf);
        fprintf(stderr, "failed reading %s\n", path);
        return 0;
    }
    uint64_t h = UINT64_MAX;
    int32_t st = novaclr_load(ctx, buf, (uint32_t)len, &h);
    free(buf);
    if (st != 0 || !h || h == UINT64_MAX) {
        fprintf(stderr, "novaclr_load(%s) failed st=%" PRId32 "\n", path, st);
        print_diag("load");
        return 0;
    }
    if (out_asm) *out_asm = h;
    return 1;
}

static int expect_call(uint64_t ctx, uint64_t mod, const char *type, const char *name,
                       int32_t input, int32_t expect_status, int32_t expect_val) {
    uint64_t m = UINT64_MAX;
    int32_t st = novaclr_resolve(ctx, mod, type, name, "i32(i32)", &m);
    if (st != 0 || !m || m == UINT64_MAX) {
        fprintf(stderr, "resolve %s::%s failed st=%" PRId32 "\n", type, name, st);
        print_diag(name);
        return 0;
    }
    int32_t sentinel = (expect_val == INT32_MIN) ? INT32_MAX : INT32_MIN;
    int32_t guard[3] = {0x13572468, sentinel, 0x24681357};
    int32_t rc = novaclr_invoke_i32(ctx, m, &input, 1, &guard[1]);
    if (guard[0] != 0x13572468 || guard[2] != 0x24681357) {
        fprintf(stderr, "%s::%s buffer guard corrupted\n", type, name);
        return 0;
    }
    if (rc != expect_status) {
        fprintf(stderr, "%s::%s(%d) status=%" PRId32 " expected=%" PRId32 " val=%" PRId32 "\n",
                type, name, (int)input, rc, expect_status, guard[1]);
        print_diag(name);
        return 0;
    }
    if (rc != 0) {
        if (guard[1] != sentinel) {
            fprintf(stderr, "%s::%s(%d) error overwrote sentinel\n", type, name, (int)input);
            return 0;
        }
        uint32_t dsize = 0;
        if (novaclr_diagnostic(NULL, 0, &dsize) != 0 || dsize < 2) {
            fprintf(stderr, "%s::%s(%d) missing diagnostic on status=%" PRId32 "\n",
                    type, name, (int)input, rc);
            return 0;
        }
        return 1;
    }
    if (guard[1] != expect_val) {
        fprintf(stderr, "%s::%s(%d) val=%" PRId32 " expected=%" PRId32 "\n",
                type, name, (int)input, guard[1], expect_val);
        return 0;
    }
    return 1;
}

int main(int argc, char **argv) {
    if (argc != 5) {
        fprintf(stderr, "usage: lazy_recovery app.dll System.Runtime.dll System.Private.CoreLib.dll tampered_core.dll\n");
        return 2;
    }
    const char *app = argv[1];
    const char *rt = argv[2];
    const char *core = argv[3];
    const char *tampered = argv[4];

    if (novaclr_abi_version() != NOVACLR_ABI_V1) {
        fprintf(stderr, "unexpected ABI version\n");
        return 1;
    }

    /* Phase 1: Missing CoreLib refuses Lazy<T>, Control succeeds in same context,
       then loading Runtime + CoreLib into the SAME context recovers Lazy<T>. */
    {
        uint64_t ctx = UINT64_MAX, mod = UINT64_MAX;
        if (novaclr_create(NOVACLR_ABI_V1, &ctx) != 0 || !ctx || ctx == UINT64_MAX) return 1;
        if (!load_file(ctx, app, &mod)) return 1;
        if (!expect_call(ctx, mod, "LazyCases", "IntValue", 7, 5, 0)) return 1;
        if (!expect_call(ctx, mod, "LazyCases", "Control", 7, 0, 21)) return 1;
        if (!load_file(ctx, rt, NULL)) return 1;
        if (!load_file(ctx, core, NULL)) return 1;
        if (!expect_call(ctx, mod, "LazyCases", "IntValue", 7, 0, 12)) return 1;
        if (!expect_call(ctx, mod, "LazyCases", "StructFactory", 7, 0, 21)) return 1;
        if (!expect_call(ctx, mod, "LazyCases", "FactoryClosureReleased", 7, 0, 7)) return 1;
        if (novaclr_destroy(ctx) != 0) return 1;
    }

    /* Phase 2: Missing method (status=4), uncaught managed exception (status=6),
       same-context recovery + batch invocation across 5 standard inputs. */
    {
        uint64_t ctx = UINT64_MAX, mod = UINT64_MAX;
        if (novaclr_create(NOVACLR_ABI_V1, &ctx) != 0) return 1;
        if (!load_file(ctx, rt, NULL)) return 1;
        if (!load_file(ctx, core, NULL)) return 1;
        if (!load_file(ctx, app, &mod)) return 1;

        uint64_t missing = UINT64_MAX;
        if (novaclr_resolve(ctx, mod, "LazyCases", "NoSuchMethod", "i32(i32)", &missing) != 4 ||
            missing != UINT64_MAX) {
            fprintf(stderr, "expected status=4 for missing method\n");
            return 1;
        }
        if (!expect_call(ctx, mod, "LazyCases", "UnhandledLazyThrow", 7, 6, 0)) return 1;
        if (!expect_call(ctx, mod, "LazyCases", "RecursiveThrows", 7, 0, 1)) return 1;
        if (!expect_call(ctx, mod, "LazyCases", "ExceptionCacheVsPubOnly", 7, 0, 9)) return 1;
        if (!expect_call(ctx, mod, "LazyCases", "ClassDefaultAndDerived", 7, 0, 84)) return 1;
        if (!expect_call(ctx, mod, "LazyCases", "FactoryClosureReleased", 9, 0, 9)) return 1;

        uint64_t m = UINT64_MAX;
        if (novaclr_resolve(ctx, mod, "LazyCases", "IntValue", "i32(i32)", &m) != 0) return 1;
        const int32_t ins[5] = {0, 1, -1, 100, -50};
        const int32_t exp[5] = {5, 6, 4, 105, -45};
        int32_t outs[5] = {INT32_MIN, INT32_MIN, INT32_MIN, INT32_MIN, INT32_MIN};
        if (novaclr_invoke_i32_batch(ctx, m, ins, 1, 5, outs) != 0) {
            fprintf(stderr, "batch invoke failed\n");
            print_diag("batch");
            return 1;
        }
        for (int i = 0; i < 5; ++i) {
            if (outs[i] != exp[i]) {
                fprintf(stderr, "batch[%d] = %" PRId32 " expected %" PRId32 "\n", i, outs[i], exp[i]);
                return 1;
            }
        }
        if (novaclr_destroy(ctx) != 0) return 1;
    }

    /* Phase 3: Tampered CoreLib (bad opcode) refuses Lazy<T> with status=3, Control still works in same context. */
    {
        uint64_t ctx = UINT64_MAX, mod = UINT64_MAX;
        if (novaclr_create(NOVACLR_ABI_V1, &ctx) != 0) return 1;
        if (!load_file(ctx, rt, NULL)) return 1;
        if (!load_file(ctx, tampered, NULL)) return 1;
        if (!load_file(ctx, app, &mod)) return 1;
        if (!expect_call(ctx, mod, "LazyCases", "IntValue", 7, 3, 0)) return 1;
        if (!expect_call(ctx, mod, "LazyCases", "Control", 7, 0, 21)) return 1;
        if (novaclr_destroy(ctx) != 0) return 1;
    }

    printf("PASS lazy_recovery (missing->reload, status=4, exception->recovery, batch, tampered->control)\n");
    return 0;
}
