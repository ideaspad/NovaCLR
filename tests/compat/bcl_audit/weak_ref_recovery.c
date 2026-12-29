/* Same-context C ABI recovery probe for z788 WeakReference / WeakReference<T>.
 * Uses ONLY the public novaclr.h C ABI. Verifies:
 *   1. Tampered CoreLib refuses WeakReference pre-execution (status=5, sentinel intact)
 *      and pure non-weak calls in the SAME context still succeed cleanly.
 *   2. Official Runtime + CoreLib executes throwing null-receiver, finalized-wrapper,
 *      GC stress, missing-method refusal, and normal WeakReference methods in the SAME context.
 */
#ifdef _MSC_VER
#define _CRT_SECURE_NO_WARNINGS
#endif
#include "novaclr.h"

#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

static uint8_t *read_all(const char *path, uint32_t *out_len) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "cannot open %s\n", path);
        return NULL;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    long len = ftell(f);
    if (len <= 0 || len > 64L * 1024 * 1024 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    uint8_t *buf = (uint8_t *)malloc((size_t)len);
    if (!buf || fread(buf, 1, (size_t)len, f) != (size_t)len) {
        free(buf);
        fclose(f);
        return NULL;
    }
    fclose(f);
    *out_len = (uint32_t)len;
    return buf;
}

static int load_path(uint64_t ctx, const char *path, uint64_t *out_asm) {
    uint32_t len = 0;
    uint8_t *bytes = read_all(path, &len);
    if (!bytes) return 0;
    *out_asm = UINT64_MAX;
    int32_t st = novaclr_load(ctx, bytes, len, out_asm);
    free(bytes);
    if (st != 0 || *out_asm == 0 || *out_asm == UINT64_MAX) {
        fprintf(stderr, "load %s failed status=%d\n", path, st);
        return 0;
    }
    return 1;
}

static int call_one(uint64_t ctx, uint64_t asm_h, const char *type, const char *method,
                    int32_t input, int32_t expect_status, int32_t expect_result) {
    uint64_t m = UINT64_MAX;
    int32_t rst = novaclr_resolve(ctx, asm_h, type, method, "i32(i32)", &m);
    if (rst != 0 || m == 0 || m == UINT64_MAX) {
        fprintf(stderr, "FAIL resolve %s::%s status=%d\n", type, method, rst);
        return 0;
    }
    const int32_t sentinel = (expect_result == INT32_MIN) ? INT32_MAX : INT32_MIN;
    int32_t actual = sentinel;
    int32_t st = novaclr_invoke_i32(ctx, m, &input, 1, &actual);
    if (st != expect_status) {
        fprintf(stderr, "FAIL %s::%s(%d) status=%d expected=%d\n", type, method, input, st, expect_status);
        return 0;
    }
    if (expect_status != 0) {
        if (actual != sentinel) {
            fprintf(stderr, "FAIL %s::%s(%d) sentinel overwritten: %d != %d\n", type, method, input, actual, sentinel);
            return 0;
        }
    } else if (actual != expect_result) {
        fprintf(stderr, "FAIL %s::%s(%d) result=%d expected=%d\n", type, method, input, actual, expect_result);
        return 0;
    }
    return 1;
}

int main(int argc, char **argv) {
    if (argc != 5) {
        fprintf(stderr, "usage: %s <System.Runtime.dll> <CoreLib.dll> <TamperedCoreLib.dll> <WeakReferenceCases.dll>\n",
                argv[0]);
        return 2;
    }
    const char *runtime_dll = argv[1];
    const char *core_dll = argv[2];
    const char *tampered_dll = argv[3];
    const char *cases_dll = argv[4];

    if (novaclr_abi_version() != NOVACLR_ABI_V1) return 3;

    /* Phase 1: Tampered CoreLib refuses WeakReference, and SAME context recovers cleanly on PureControl. */
    uint64_t ctx1 = 0, a_rt1 = 0, a_bad = 0, a_cases1 = 0;
    if (novaclr_create(NOVACLR_ABI_V1, &ctx1) != 0) return 10;
    if (!load_path(ctx1, runtime_dll, &a_rt1) ||
        !load_path(ctx1, tampered_dll, &a_bad) ||
        !load_path(ctx1, cases_dll, &a_cases1)) {
        novaclr_destroy(ctx1);
        return 11;
    }
    if (!call_one(ctx1, a_cases1, "WeakReferenceCases", "UntypedLifecycle", 42, 5, 0) ||
        !call_one(ctx1, a_cases1, "WeakReferenceCases", "PureControl", 42, 0, 42 ^ 123) ||
        !call_one(ctx1, a_cases1, "WeakReferenceCases", "UntypedLifecycle", -7, 5, 0) ||
        !call_one(ctx1, a_cases1, "WeakReferenceCases", "PureControl", -7, 0, (-7) ^ 123)) {
        novaclr_destroy(ctx1);
        return 12;
    }
    if (novaclr_destroy(ctx1) != 0) return 13;

    /* Phase 2: Official Runtime + CoreLib in a fresh context: run fault-throwing,
     * GC-stress, missing-method refusal, and normal WeakReference methods in the SAME context. */
    uint64_t ctx2 = 0, a_rt2 = 0, a_core = 0, a_cases2 = 0;
    if (novaclr_create(NOVACLR_ABI_V1, &ctx2) != 0) return 20;
    if (!load_path(ctx2, runtime_dll, &a_rt2) ||
        !load_path(ctx2, core_dll, &a_core) ||
        !load_path(ctx2, cases_dll, &a_cases2)) {
        novaclr_destroy(ctx2);
        return 21;
    }
    const int32_t inputs[5] = {0, 1, -1, INT32_MIN, INT32_MAX};
    for (int i = 0; i < 5; ++i) {
        int32_t x = inputs[i];
        if (!call_one(ctx2, a_cases2, "WeakReferenceCases", "UntypedNullReceiver", x, 0, x ^ 15) ||
            !call_one(ctx2, a_cases2, "WeakReferenceCases", "TypedNullReceiver", x, 0, x ^ 3) ||
            !call_one(ctx2, a_cases2, "WeakReferenceCases", "FinalizedWrapperSetTarget", x, 0, x ^ 15) ||
            !call_one(ctx2, a_cases2, "WeakReferenceCases", "ShortVsLongFinalizer", x, 0, x ^ 63) ||
            !call_one(ctx2, a_cases2, "WeakReferenceCases", "TypedStringTargets", x, 0, x ^ 31) ||
            !call_one(ctx2, a_cases2, "WeakReferenceCases", "TypedArrayTargets", x, 0, x ^ 31) ||
            !call_one(ctx2, a_cases2, "WeakReferenceCases", "TypedNestedAndDelegate", x, 0, x ^ 15) ||
            !call_one(ctx2, a_cases2, "WeakReferenceCases", "GcHeapIntegrityStress", x, 0, x ^ 31) ||
            !call_one(ctx2, a_cases2, "WeakReferenceCases", "RecoveryControl", x, 0, x ^ 77)) {
            novaclr_destroy(ctx2);
            return 22;
        }
    }
    /* Missing method resolve (status=4 per ABI.md) then recover on the SAME context handle. */
    uint64_t bad_m = UINT64_MAX;
    if (novaclr_resolve(ctx2, a_cases2, "WeakReferenceCases", "DoesNotExist", "i32(i32)", &bad_m) != 4 ||
        bad_m != UINT64_MAX ||
        !call_one(ctx2, a_cases2, "WeakReferenceCases", "RecoveryControl", 123, 0, 123 ^ 77)) {
        novaclr_destroy(ctx2);
        return 23;
    }
    if (novaclr_destroy(ctx2) != 0) return 24;

    puts("PASS weak_ref_recovery (tamper refusal + same-context recovery + 50/50 calls)");
    return 0;
}
