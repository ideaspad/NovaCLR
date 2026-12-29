#include "novaclr.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t* read_file_bytes(const char* path, uint32_t* out_size) {
    FILE* f = fopen(path, "rb");
    if (!f) { fprintf(stderr, "cannot open %s\n", path); exit(2); }
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); exit(2); }
    long sz = ftell(f);
    if (sz < 0) { fclose(f); exit(2); }
    rewind(f);
    uint8_t* buf = (uint8_t*)malloc((size_t)sz);
    if (!buf) { fclose(f); exit(2); }
    if (fread(buf, 1, (size_t)sz, f) != (size_t)sz) { free(buf); fclose(f); exit(2); }
    fclose(f);
    *out_size = (uint32_t)sz;
    return buf;
}

static void read_diag(char* buf, uint32_t cap) {
    uint32_t needed = 0;
    buf[0] = '\0';
    (void)novaclr_diagnostic(buf, cap, &needed);
}

static void check(int cond, const char* msg) {
    if (!cond) {
        char diag[1024];
        read_diag(diag, sizeof(diag));
        fprintf(stderr, "FAIL: %s | diag=%s\n", msg, diag);
        exit(1);
    }
}

static uint64_t resolve(uint64_t ctx, uint64_t app, const char* name) {
    uint64_t method = 0;
    check(novaclr_resolve(ctx, app, "Entry", name, "i32(i32)", &method) == 0 && method != 0, name);
    return method;
}

static int32_t invoke(uint64_t ctx, uint64_t method, int32_t arg, int32_t* out) {
    return novaclr_invoke_i32(ctx, method, &arg, 1, out);
}

int main(int argc, char** argv) {
    if (argc != 4) {
        fprintf(stderr, "usage: math_helpers_recovery.exe Runtime.dll CoreLib.dll MathHelpersCases.dll\n");
        return 2;
    }
    uint32_t rt_sz = 0, core_sz = 0, app_sz = 0;
    uint8_t* rt = read_file_bytes(argv[1], &rt_sz);
    uint8_t* core = read_file_bytes(argv[2], &core_sz);
    uint8_t* app = read_file_bytes(argv[3], &app_sz);

    uint64_t ctx = 0;
    check(novaclr_create(NOVACLR_ABI_V1, &ctx) == 0 && ctx != 0, "create ctx");

    uint64_t h_rt = 0, h_core = 0, h_app = 0;
    check(novaclr_load(ctx, rt, rt_sz, &h_rt) == 0 && h_rt != 0, "load Runtime");
    check(novaclr_load(ctx, app, app_sz, &h_app) == 0 && h_app != 0, "load app");

    const uint64_t m_DivRemOutCore = resolve(ctx, h_app, "DivRemOutCore");
    const uint64_t m_BigMulSignedOut = resolve(ctx, h_app, "BigMulSignedOut");
    const uint64_t m_FmaCore = resolve(ctx, h_app, "FmaCore");
    const uint64_t m_EscapeDivRemZero = resolve(ctx, h_app, "EscapeDivRemZero");
    const uint64_t m_EscapeDivRemOverflow = resolve(ctx, h_app, "EscapeDivRemOverflow");
    const uint64_t m_EscapeClampMinMax = resolve(ctx, h_app, "EscapeClampMinMax");
    const uint64_t m_ExceptionParity = resolve(ctx, h_app, "ExceptionParity");

    /* Stage 1: Partial framework (Runtime only, missing CoreLib) MUST fail closed (status=5)! */
    int32_t out = 0x13572468;
    int32_t st = invoke(ctx, m_DivRemOutCore, 0, &out);
    check(st == 5 && out == 0x13572468, "partial framework missing CoreLib must refuse with status=5 and preserve sentinel");

    /* Stage 2: Register CoreLib on the SAME context -> same-handle recovery must succeed! */
    check(novaclr_load(ctx, core, core_sz, &h_core) == 0 && h_core != 0, "load CoreLib");

    int32_t base_divrem = 0;
    st = invoke(ctx, m_DivRemOutCore, 0, &base_divrem);
    check(st == 0, "same-handle recovery DivRemOutCore(0)");

    int32_t base_bigmul = 0;
    st = invoke(ctx, m_BigMulSignedOut, 1, &base_bigmul);
    check(st == 0, "same-handle recovery BigMulSignedOut(1)");

    int32_t base_fma = 0;
    st = invoke(ctx, m_FmaCore, 0, &base_fma);
    check(st == 0, "same-handle recovery FmaCore(0)");

    /* Stage 3: Unhandled DivideByZeroException from CoreLib Math.DivRem -> physical CoreLib origin */
    out = 0x24681357;
    st = invoke(ctx, m_EscapeDivRemZero, 0, &out);
    check(st == 6 && out == 0x24681357, "EscapeDivRemZero must fault status=6 and keep sentinel");
    char diag[1024];
    read_diag(diag, sizeof(diag));
    check(strstr(diag, "System.DivideByZeroException") != NULL, "diag mentions DivideByZeroException");
    check(strstr(diag, "System.Private.CoreLib.dll!System.Math.DivRem") != NULL, "diag reports physical CoreLib Math.DivRem origin");

    /* Stage 4: Unhandled OverflowException from CoreLib Math.DivRem(int.MinValue, -1) */
    out = 0x35792468;
    st = invoke(ctx, m_EscapeDivRemOverflow, 0, &out);
    check(st == 6 && out == 0x35792468, "EscapeDivRemOverflow must fault status=6 and keep sentinel");
    read_diag(diag, sizeof(diag));
    check(strstr(diag, "System.OverflowException") != NULL, "diag mentions OverflowException");
    check(strstr(diag, "System.Private.CoreLib.dll!System.Math.DivRem") != NULL, "diag reports physical CoreLib Math.DivRem overflow origin");

    /* Stage 5: Unhandled ArgumentException from CoreLib Math.Clamp(min > max) */
    out = 0x46801357;
    st = invoke(ctx, m_EscapeClampMinMax, 0, &out);
    check(st == 6 && out == 0x46801357, "EscapeClampMinMax must fault status=6 and keep sentinel");
    read_diag(diag, sizeof(diag));
    check(strstr(diag, "System.ArgumentException") != NULL, "diag mentions ArgumentException");

    /* Stage 6: Same-context recovery after 3 unhandled faults (single + batch) */
    int32_t post_divrem = 0, post_bigmul = 0, post_fma = 0;
    check(invoke(ctx, m_DivRemOutCore, 0, &post_divrem) == 0 && post_divrem == base_divrem,
          "post-fault recovery DivRemOutCore exact match");
    check(invoke(ctx, m_BigMulSignedOut, 1, &post_bigmul) == 0 && post_bigmul == base_bigmul,
          "post-fault recovery BigMulSignedOut exact match");
    check(invoke(ctx, m_FmaCore, 0, &post_fma) == 0 && post_fma == base_fma,
          "post-fault recovery FmaCore exact match");

    /* Stage 7: Batch execution + transactional atomicity on fault */
    int32_t ins[3] = {0, 1, -1};
    int32_t outs[3] = {0x11111111, 0x22222222, 0x33333333};
    st = novaclr_invoke_i32_batch(ctx, m_DivRemOutCore, ins, 1, 3, outs);
    check(st == 0 && outs[0] == base_divrem, "batch DivRemOutCore");

    int32_t fault_ins[3] = {1, 0, -1};
    int32_t atomic_outs[3] = {0x12345678, 0x23456789, 0x3456789A};
    st = novaclr_invoke_i32_batch(ctx, m_EscapeDivRemZero, fault_ins, 1, 3, atomic_outs);
    check(st == 6 && atomic_outs[0] == 0x12345678 && atomic_outs[1] == 0x23456789 && atomic_outs[2] == 0x3456789A,
          "batch fault must preserve ALL output slots transactionally");

    read_diag(diag, sizeof(diag));
    check(strstr(diag, "row=1") != NULL, "failed batch reports its second row");

    /* Stage 8: Post-batch-fault recovery on Clamp/Abs/Sign/IEEE helpers */
    int32_t exc_mask = 0;
    check(invoke(ctx, m_ExceptionParity, 0, &exc_mask) == 0 && exc_mask != 0,
          "post-batch-fault ExceptionParity succeeds");

    /* Stage 9: Fresh context with CoreLib only (missing Runtime facade) MUST fail closed */
    uint64_t ctx2 = 0, h2_core = 0, h2_app = 0;
    check(novaclr_create(NOVACLR_ABI_V1, &ctx2) == 8 && ctx2 == 0, "second active context refused");
    check(novaclr_destroy(ctx) == 0, "destroy ctx");
    check(novaclr_create(NOVACLR_ABI_V1, &ctx2) == 0 && ctx2 != 0, "create ctx2");
    check(novaclr_load(ctx2, core, core_sz, &h2_core) == 0, "load CoreLib in ctx2");
    check(novaclr_load(ctx2, app, app_sz, &h2_app) == 0, "load app in ctx2");
    out = 0x55AA55AA;
    st = invoke(ctx2, resolve(ctx2, h2_app, "DivRemOutCore"), 0, &out);
    check(st == 5 && out == 0x55AA55AA, "missing Runtime facade must refuse with status=5");

    /* Stale cross-context handle must be rejected */
    st = invoke(ctx2, m_DivRemOutCore, 0, &out);
    check(st == 2 && out == 0x55AA55AA, "cross-context stale handle rejected");

    check(novaclr_destroy(ctx2) == 0, "destroy ctx2");
    free(rt);
    free(core);
    free(app);
    printf("PASS math_helpers_recovery C ABI (partial-refusal + same-handle-recovery + 3-faults + corelib-origin + batch-atomicity + cross-ctx)\n");
    return 0;
}
