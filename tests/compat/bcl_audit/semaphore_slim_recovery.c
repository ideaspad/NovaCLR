/* C11 public ABI v1 same-context recovery test for LinkedSemaphoreSlim (z812).
 * Verifies:
 *   1. Out-of-scope refusals (blocking Wait, timed WaitAsync(50), live non-empty
 *      CancellationToken registration) return status=5 without corrupting Monitor
 *      state or subsequent SemaphoreSlim operations in the exact same context.
 *   2. Missing/tampered CoreLib refusal returns status=5, and a fresh context
 *      with authentic CoreLib recovers cleanly.
 *   3. Batch invocation and repeated invocations across the same handles succeed.
 */
#include "novaclr.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t* read_file(const char* path, uint32_t* size_out) {
    FILE* f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    long len = ftell(f);
    if (len <= 0) { fclose(f); return NULL; }
    rewind(f);
    uint8_t* buf = (uint8_t*)malloc((size_t)len);
    if (!buf) { fclose(f); return NULL; }
    if (fread(buf, 1, (size_t)len, f) != (size_t)len) {
        free(buf);
        fclose(f);
        return NULL;
    }
    fclose(f);
    *size_out = (uint32_t)len;
    return buf;
}

static void print_diag(const char* label, int32_t rc) {
    char buf[512];
    uint32_t needed = 0;
    buf[0] = '\0';
    (void)novaclr_diagnostic(buf, (uint32_t)sizeof(buf), &needed);
    fprintf(stderr, "FAIL %s: rc=%d diag=%s\n", label, rc, buf);
}

int main(int argc, char** argv) {
    if (argc != 7) {
        fprintf(stderr,
                "usage: %s CoreLib.dll System.Runtime.dll System.Threading.dll "
                "TamperedCoreLib.dll Cases.dll Refusals.dll\n",
                argv[0]);
        return 2;
    }
    if (novaclr_abi_version() != NOVACLR_ABI_V1) return 3;

    uint32_t core_sz = 0, rt_sz = 0, th_sz = 0, bad_sz = 0, cases_sz = 0, ref_sz = 0;
    uint8_t* core = read_file(argv[1], &core_sz);
    uint8_t* rt = read_file(argv[2], &rt_sz);
    uint8_t* th = read_file(argv[3], &th_sz);
    uint8_t* bad = read_file(argv[4], &bad_sz);
    uint8_t* cases = read_file(argv[5], &cases_sz);
    uint8_t* refs = read_file(argv[6], &ref_sz);
    if (!core || !rt || !th || !bad || !cases || !refs) {
        fprintf(stderr, "failed to read input PEs\n");
        return 4;
    }

    int failures = 0;
    int refused = 0;
    int recovered = 0;

    /* Phase 1: Single context — interleaved out-of-scope status=5 refusals and full recovery. */
    {
        uint64_t ctx = 0, a_core = 0, a_rt = 0, a_th = 0, a_cases = 0, a_refs = 0;
        int32_t rc = novaclr_create(NOVACLR_ABI_V1, &ctx);
        if (rc != 0) { print_diag("create1", rc); return 5; }
        if ((rc = novaclr_load(ctx, core, core_sz, &a_core)) != 0 ||
            (rc = novaclr_load(ctx, rt, rt_sz, &a_rt)) != 0 ||
            (rc = novaclr_load(ctx, th, th_sz, &a_th)) != 0 ||
            (rc = novaclr_load(ctx, cases, cases_sz, &a_cases)) != 0 ||
            (rc = novaclr_load(ctx, refs, ref_sz, &a_refs)) != 0) {
            print_diag("load1", rc);
            return 6;
        }

        const char* refuse_methods[] = {
            "BlockingSyncWait",
            "TimedAsyncWait",
            "LiveCancelTokenWait",
            "LiveCancelTokenWaitAsync"
        };
        const char* ok_methods[] = {
            "ImmediateAndCounts",
            "AsyncFifoSingleAndBatch",
            "FullExceptionNoCorrupt",
            "GcWaiterRooting"
        };
        uint64_t m_ref[4] = {0}, m_ok[4] = {0};
        for (int i = 0; i < 4; ++i) {
            if ((rc = novaclr_resolve(ctx, a_refs, "RefusalEntry", refuse_methods[i], "i32(i32)", &m_ref[i])) != 0) {
                print_diag(refuse_methods[i], rc);
                return 7;
            }
            if ((rc = novaclr_resolve(ctx, a_cases, "Entry", ok_methods[i], "i32(i32)", &m_ok[i])) != 0) {
                print_diag(ok_methods[i], rc);
                return 8;
            }
        }

        const int32_t inputs[5] = { 0, 1, -1, -2147483647 - 1, 2147483647 };
        for (int i = 0; i < 4; ++i) {
            int32_t sentinel = 0x13579bdf;
            int32_t out = sentinel;
            rc = novaclr_invoke_i32(ctx, m_ref[i], &inputs[i], 1, &out);
            if (rc != 5 || out != sentinel) {
                print_diag("expected_refusal", rc);
                ++failures;
            } else {
                ++refused;
            }

            /* Immediately invoke real SemaphoreSlim methods on the EXACT SAME context. */
            int32_t batch_out[5] = { -99, -99, -99, -99, -99 };
            rc = novaclr_invoke_i32_batch(ctx, m_ok[i], inputs, 1, 5, batch_out);
            if (rc != 0) {
                print_diag("same_context_recovery", rc);
                ++failures;
            } else {
                for (int k = 0; k < 5; ++k) {
                    int32_t expected = inputs[k] & 255;
                    if (batch_out[k] != expected) {
                        fprintf(stderr, "FAIL mismatch method=%s k=%d exp=%d act=%d\n",
                                ok_methods[i], k, expected, batch_out[k]);
                        ++failures;
                    } else {
                        ++recovered;
                    }
                }
            }
        }

        if ((rc = novaclr_destroy(ctx)) != 0) { print_diag("destroy1", rc); ++failures; }
    }

    /* Phase 2: Tampered CoreLib context must refuse status=5; fresh authentic context recovers. */
    {
        uint64_t ctx = 0, a_bad = 0, a_rt = 0, a_th = 0, a_cases = 0, m_fifo = 0;
        int32_t rc = novaclr_create(NOVACLR_ABI_V1, &ctx);
        if (rc != 0) { print_diag("create2", rc); return 9; }
        if ((rc = novaclr_load(ctx, bad, bad_sz, &a_bad)) != 0 ||
            (rc = novaclr_load(ctx, rt, rt_sz, &a_rt)) != 0 ||
            (rc = novaclr_load(ctx, th, th_sz, &a_th)) != 0 ||
            (rc = novaclr_load(ctx, cases, cases_sz, &a_cases)) != 0 ||
            (rc = novaclr_resolve(ctx, a_cases, "Entry", "AsyncFifoSingleAndBatch", "i32(i32)", &m_fifo)) != 0) {
            print_diag("load2", rc);
            return 10;
        }
        int32_t arg = 42, sentinel = 0x2468ace0, out = sentinel;
        rc = novaclr_invoke_i32(ctx, m_fifo, &arg, 1, &out);
        if (rc != 5 || out != sentinel) {
            print_diag("tampered_corelib_refusal", rc);
            ++failures;
        } else {
            ++refused;
        }
        if ((rc = novaclr_destroy(ctx)) != 0) { print_diag("destroy2", rc); ++failures; }
    }

    /* Phase 3: Authentic CoreLib context after tampered context succeeds cleanly. */
    {
        uint64_t ctx = 0, a_core = 0, a_rt = 0, a_th = 0, a_cases = 0, m_fifo = 0;
        int32_t rc = novaclr_create(NOVACLR_ABI_V1, &ctx);
        if (rc != 0) { print_diag("create3", rc); return 11; }
        if ((rc = novaclr_load(ctx, core, core_sz, &a_core)) != 0 ||
            (rc = novaclr_load(ctx, rt, rt_sz, &a_rt)) != 0 ||
            (rc = novaclr_load(ctx, th, th_sz, &a_th)) != 0 ||
            (rc = novaclr_load(ctx, cases, cases_sz, &a_cases)) != 0 ||
            (rc = novaclr_resolve(ctx, a_cases, "Entry", "AsyncFifoSingleAndBatch", "i32(i32)", &m_fifo)) != 0) {
            print_diag("load3", rc);
            return 12;
        }
        int32_t arg = 123, out = -1;
        rc = novaclr_invoke_i32(ctx, m_fifo, &arg, 1, &out);
        if (rc != 0 || out != 123) {
            print_diag("post_tamper_recovery", rc);
            ++failures;
        } else {
            ++recovered;
        }
        if ((rc = novaclr_destroy(ctx)) != 0) { print_diag("destroy3", rc); ++failures; }
    }

    free(core); free(rt); free(th); free(bad); free(cases); free(refs);
    if (failures != 0) {
        fprintf(stderr, "FAIL semaphore_slim_recovery failures=%d\n", failures);
        return 1;
    }
    printf("PASS semaphore_slim_recovery refused=%d recovered=%d\n", refused, recovered);
    return 0;
}
