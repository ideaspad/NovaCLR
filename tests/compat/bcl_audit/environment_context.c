/* Public C ABI v1 lifecycle, refusal (zero downgrade), recovery, batch, and
 * exact in-process ProcessId check for System.Environment. Uses ONLY novaclr.h. */
#ifdef _MSC_VER
#define _CRT_SECURE_NO_WARNINGS
#endif
#include "novaclr.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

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
        fprintf(stderr, "usage: environment_context <EnvironmentReadonlyCases.dll> <CoreLib.dll> <System.Runtime.dll>\n");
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

    uint64_t ctx = 0, app = 0, core = 0, rt = 0;
    if (novaclr_create(NOVACLR_ABI_V1, &ctx) != 0) fail_msg("create ctx1", 1, 0);
    if (novaclr_load(ctx, app_buf, app_len, &app) != 0) fail_msg("load app", 1, 0);

    /* 1. Without any framework, ProcessorCount must refuse cleanly (status=5). */
    int32_t val = 0;
    int32_t st = invoke1(ctx, app, "EnvironmentReadonlyCases", "ProcessorCountExact", 0, &val);
    if (st != 5) fail_msg("ProcessorCount bare-load refuse", st, 5);

    /* 2. Once CoreLib IS loaded without System.Runtime, ALL linked Environment
     *    properties must refuse cleanly (status=5) with ZERO native downgrade! */
    if (novaclr_load(ctx, core_buf, core_len, &core) != 0) fail_msg("load core", 1, 0);
    const char* partial_methods[9] = {
        "TickCountMonotonic", "TickCount64Monotonic", "ProcessorCountExact",
        "ProcessIdStable", "SystemPageSizeExact", "Is64BitFlags",
        "NewLineExactAndInterned", "HasShutdownStartedFalse", "CurrentManagedThreadIdStable"
    };
    for (int i = 0; i < 9; ++i) {
        st = invoke1(ctx, app, "EnvironmentReadonlyCases", partial_methods[i], 0, &val);
        if (st != 5) fail_msg(partial_methods[i], st, 5);
    }

    /* 3. Load System.Runtime into the SAME context -> recover cleanly! */
    if (novaclr_load(ctx, rt_buf, rt_len, &rt) != 0) fail_msg("load runtime", 1, 0);
    st = invoke1(ctx, app, "EnvironmentReadonlyCases", "HasShutdownStartedFalse", 7, &val);
    if (st != 0 || val != 507) fail_msg("recover HasShutdownStarted", st == 0 ? val : st, 507);
    st = invoke1(ctx, app, "EnvironmentReadonlyCases", "NewLineExactAndInterned", 3, &val);
    if (st != 0 || val != 405) fail_msg("recover NewLine", st == 0 ? val : st, 405);
    st = invoke1(ctx, app, "EnvironmentReadonlyCases", "Is64BitFlags", 10, &val);
    if (st != 0 || val != 13) fail_msg("recover Is64Bit", st == 0 ? val : st, 13);

    /* Exact in-process Win32 PID equality */
    st = invoke1(ctx, app, "EnvironmentReadonlyCases", "RawProcessId", 0, &val);
#if defined(_WIN32)
    int32_t expected_pid = (int32_t)GetCurrentProcessId();
    if (st != 0 || val != expected_pid) fail_msg("exact ProcessId", st == 0 ? val : st, expected_pid);
#else
    if (st != 0 || val <= 0) fail_msg("positive ProcessId", st == 0 ? val : st, 1);
#endif

    /* Batch invocation across 4 inputs */
    uint64_t m_page = 0;
    if (novaclr_resolve(ctx, app, "EnvironmentReadonlyCases", "SystemPageSizeExact", "i32(i32)", &m_page) != 0)
        fail_msg("resolve SystemPageSizeExact", 1, 0);
    int32_t batch_in[4] = {0, 1, 2, 3};
    int32_t batch_out[4] = {0, 0, 0, 0};
    st = novaclr_invoke_i32_batch(ctx, m_page, batch_in, 1u, 4u, batch_out);
    if (st != 0 || batch_out[0] <= 0 || batch_out[1] != batch_out[0] + 1 ||
        batch_out[2] != batch_out[0] + 2 || batch_out[3] != batch_out[0] + 3) {
        fail_msg("batch SystemPageSizeExact", st, 0);
    }

    /* Stale handle refusal after destroy */
    if (novaclr_destroy(ctx) != 0) fail_msg("destroy ctx1", 1, 0);
    st = novaclr_invoke_i32(ctx, m_page, batch_in, 1u, &val);
    if (st == 0) fail_msg("stale context handle must fail", st, 2);

    /* 4. Fresh isolated context with reversed framework load order */
    uint64_t ctx2 = 0, a2 = 0, c2 = 0, r2 = 0;
    if (novaclr_create(NOVACLR_ABI_V1, &ctx2) != 0 ||
        novaclr_load(ctx2, app_buf, app_len, &a2) != 0 ||
        novaclr_load(ctx2, rt_buf, rt_len, &r2) != 0 ||
        novaclr_load(ctx2, core_buf, core_len, &c2) != 0) {
        fail_msg("create/load ctx2", 1, 0);
    }
    st = invoke1(ctx2, a2, "EnvironmentReadonlyCases", "CombinedConsistency", 5, &val);
    if (st != 0 || val <= 700) fail_msg("ctx2 CombinedConsistency", st == 0 ? val : st, 701);
    if (novaclr_destroy(ctx2) != 0) fail_msg("destroy ctx2", 1, 0);

    free(app_buf);
    free(core_buf);
    free(rt_buf);
    printf("environment_context: ALL PASS\n");
    return 0;
}
