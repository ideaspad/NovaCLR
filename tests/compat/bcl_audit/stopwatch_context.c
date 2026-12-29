/* Public C ABI v1 lifecycle, recovery, isolation, and batch test for
 * System.Diagnostics.Stopwatch. Uses ONLY docs/contracts/novaclr.h. */
#ifdef _MSC_VER
#define _CRT_SECURE_NO_WARNINGS
#endif
#include "novaclr.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

static uint8_t* read_file_bytes(const char* path, uint32_t* out_size) {
    FILE* f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    long len = ftell(f);
    if (len <= 0 || fseek(f, 0, SEEK_SET) != 0) { fclose(f); return NULL; }
    uint8_t* buf = (uint8_t*)malloc((size_t)len);
    if (!buf) { fclose(f); return NULL; }
    if (fread(buf, 1, (size_t)len, f) != (size_t)len) { free(buf); fclose(f); return NULL; }
    fclose(f);
    *out_size = (uint32_t)len;
    return buf;
}

static void fail_msg(const char* msg, int32_t got, int32_t expected) {
    char diag[512];
    uint32_t needed = 0;
    diag[0] = '\0';
    (void)novaclr_diagnostic(diag, (uint32_t)sizeof(diag), &needed);
    fprintf(stderr, "FAIL: %s (got=%d expected=%d) diag=%s\n", msg, (int)got, (int)expected, diag);
    exit(1);
}

static int32_t invoke1(uint64_t ctx, uint64_t asm_h, const char* type_name,
                       const char* method_name, int32_t arg, int32_t* out_val) {
    uint64_t m = 0;
    int32_t st = novaclr_resolve(ctx, asm_h, type_name, method_name, "i32(i32)", &m);
    if (st != 0) return st;
    int32_t args[1] = {arg};
    return novaclr_invoke_i32(ctx, m, args, 1u, out_val);
}

int main(int argc, char** argv) {
    if (argc != 4) {
        fprintf(stderr, "usage: stopwatch_context <StopwatchCases.dll> <CoreLib.dll> <System.Runtime.dll>\n");
        return 2;
    }
    if (novaclr_abi_version() != NOVACLR_ABI_V1) {
        fail_msg("abi version", (int32_t)novaclr_abi_version(), (int32_t)NOVACLR_ABI_V1);
    }
    uint32_t app_len = 0, core_len = 0, rt_len = 0;
    uint8_t* app_buf = read_file_bytes(argv[1], &app_len);
    uint8_t* core_buf = read_file_bytes(argv[2], &core_len);
    uint8_t* rt_buf = read_file_bytes(argv[3], &rt_len);
    if (!app_buf || !core_buf || !rt_buf) {
        fprintf(stderr, "failed to read input DLLs\n");
        return 2;
    }

    /* 1. Incremental loading & same-context recovery:
     *    (a) App alone -> status=5
     *    (b) App + CoreLib (missing System.Runtime) -> status=5
     *    (c) App + CoreLib + System.Runtime -> recovers & succeeds (status=0) */
    uint64_t ctx = 0, app = 0, core = 0, rt = 0;
    int32_t st = novaclr_create(NOVACLR_ABI_V1, &ctx);
    if (st != 0) fail_msg("create ctx1", st, 0);
    st = novaclr_load(ctx, app_buf, app_len, &app);
    if (st != 0) fail_msg("load app", st, 0);

    int32_t val = 0;
    st = invoke1(ctx, app, "StopwatchCases", "ReadFrequency", 3, &val);
    if (st != 5) fail_msg("refuse without framework (field)", st, 5);
    st = invoke1(ctx, app, "StopwatchCases", "ElapsedTimeTwoArgExact", 2, &val);
    if (st != 5) fail_msg("refuse without framework (call)", st, 5);

    st = novaclr_load(ctx, core_buf, core_len, &core);
    if (st != 0) fail_msg("load core", st, 0);
    st = invoke1(ctx, app, "StopwatchCases", "ReadFrequency", 3, &val);
    if (st != 5) fail_msg("refuse without runtime facade (field)", st, 5);
    st = invoke1(ctx, app, "StopwatchCases", "StartNewResetRestart", 1, &val);
    if (st != 5) fail_msg("refuse without runtime facade (call)", st, 5);

    st = novaclr_load(ctx, rt_buf, rt_len, &rt);
    if (st != 0) fail_msg("load runtime", st, 0);

    /* Same-context recovery after refusals */
    st = invoke1(ctx, app, "StopwatchCases", "ReadFrequency", 3, &val);
    if (st != 0 || val != 10003) fail_msg("recover ReadFrequency", st == 0 ? val : st, 10003);
    st = invoke1(ctx, app, "StopwatchCases", "ElapsedTimeTwoArgExact", 2, &val);
    if (st != 0 || val != 1202) fail_msg("recover ElapsedTimeTwoArgExact", st == 0 ? val : st, 1202);

    /* Batch invocation across 4 inputs */
    uint64_t m_exact = 0;
    st = novaclr_resolve(ctx, app, "StopwatchCases", "ElapsedTimeTwoArgExact", "i32(i32)", &m_exact);
    if (st != 0) fail_msg("resolve batch", st, 0);
    int32_t batch_in[4] = {0, 1, 2, 3};
    int32_t batch_out[4] = {0, 0, 0, 0};
    st = novaclr_invoke_i32_batch(ctx, m_exact, batch_in, 1u, 4u, batch_out);
    if (st != 0 || batch_out[0] != 1000 || batch_out[1] != 1101 ||
        batch_out[2] != 1202 || batch_out[3] != 1303) {
        fail_msg("batch ElapsedTimeTwoArgExact", st == 0 ? batch_out[3] : st, 1303);
    }

    /* 2. Cross-invocation static Stopwatch persistence within ctx1 */
    st = invoke1(ctx, app, "StopwatchCases", "ReadSavedAcrossInvocations", 5, &val);
    if (st != 0 || val != 0) fail_msg("initial saved null", st == 0 ? val : st, 0);
    st = invoke1(ctx, app, "StopwatchCases", "HelperAndGcRootPreservation", 5, &val);
    if (st != 0 || val != 905) fail_msg("HelperAndGcRootPreservation", st == 0 ? val : st, 905);
    st = invoke1(ctx, app, "StopwatchCases", "ReadSavedAcrossInvocations", 5, &val);
    if (st != 0 || val != 1005) fail_msg("saved persists across invocations", st == 0 ? val : st, 1005);

    /* 3. Invalid method handle refusal */
    st = novaclr_invoke_i32(ctx, 0u, NULL, 0u, &val);
    if (st == 0) fail_msg("invalid handle must fail", st, 2);

    /* Stale handle check after context destroy */
    st = novaclr_destroy(ctx);
    if (st != 0) fail_msg("destroy ctx1", st, 0);
    st = novaclr_invoke_i32(ctx, m_exact, batch_in, 1u, &val);
    if (st == 0) fail_msg("stale context handle must fail", st, 2);

    /* 4. Fresh context isolation (reversed framework load order, s_saved == null) */
    uint64_t ctx2 = 0, a2 = 0, c2 = 0, r2 = 0;
    if (novaclr_create(NOVACLR_ABI_V1, &ctx2) != 0 ||
        novaclr_load(ctx2, app_buf, app_len, &a2) != 0 ||
        novaclr_load(ctx2, rt_buf, rt_len, &r2) != 0 ||
        novaclr_load(ctx2, core_buf, core_len, &c2) != 0) {
        fail_msg("create/load ctx2", 1, 0);
    }
    st = invoke1(ctx2, a2, "StopwatchCases", "ReadSavedAcrossInvocations", 7, &val);
    if (st != 0 || val != 0) fail_msg("fresh ctx2 isolated static", st == 0 ? val : st, 0);
    st = invoke1(ctx2, a2, "StopwatchCases", "NullReceiverExceptions", 1, &val);
    if (st != 0 || val != 709) fail_msg("ctx2 NullReceiverExceptions", st == 0 ? val : st, 709);
    st = invoke1(ctx2, a2, "StopwatchCases", "ObjectCastAndArrayRoundTrip", 2, &val);
    if (st != 0 || val != 802) fail_msg("ctx2 ObjectCastAndArrayRoundTrip", st == 0 ? val : st, 802);
    if (novaclr_destroy(ctx2) != 0) fail_msg("destroy ctx2", 1, 0);

    free(app_buf);
    free(core_buf);
    free(rt_buf);
    printf("stopwatch_context: ALL PASS\n");
    return 0;
}
