/* C ABI v1 same-context refusal, recovery, uncaught-exception rollback,
 * batch invocation, reverse load-order, and stale-handle check for z815. */
#define _CRT_SECURE_NO_WARNINGS
#include "novaclr.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t* read_file(const char* path, uint32_t* size_out) {
    FILE* f = fopen(path, "rb");
    if (!f) { fprintf(stderr, "cannot open %s\n", path); exit(2); }
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); exit(2); }
    long len = ftell(f);
    if (len <= 0 || fseek(f, 0, SEEK_SET) != 0) { fclose(f); exit(2); }
    uint8_t* buf = (uint8_t*)malloc((size_t)len);
    if (!buf) { fclose(f); exit(2); }
    if (fread(buf, 1, (size_t)len, f) != (size_t)len) { free(buf); fclose(f); exit(2); }
    fclose(f);
    *size_out = (uint32_t)len;
    return buf;
}

static void check(int cond, const char* msg, int32_t st) {
    if (!cond) {
        char diag[512];
        uint32_t needed = 0;
        diag[0] = '\0';
        (void)novaclr_diagnostic(diag, sizeof(diag), &needed);
        fprintf(stderr, "FAIL: %s (status=%d, diag=%s)\n", msg, st, diag);
        exit(1);
    }
}

int main(int argc, char** argv) {
    if (argc != 11) {
        fprintf(stderr,
                "usage: %s <caller> <runtime> <corelib> <numerics> "
                "<exp_arith0> <exp_gc0> <exp_exc0> <exp_pow0> <exp_arith1> <exp_arith_m1>\n",
                argv[0]);
        return 2;
    }
    check(novaclr_abi_version() == NOVACLR_ABI_V1, "abi version", 0);

    uint32_t sz_caller = 0, sz_rt = 0, sz_core = 0, sz_num = 0;
    uint8_t* b_caller = read_file(argv[1], &sz_caller);
    uint8_t* b_rt = read_file(argv[2], &sz_rt);
    uint8_t* b_core = read_file(argv[3], &sz_core);
    uint8_t* b_num = read_file(argv[4], &sz_num);
    const int32_t exp_arith0 = (int32_t)strtol(argv[5], NULL, 10);
    const int32_t exp_gc0 = (int32_t)strtol(argv[6], NULL, 10);
    const int32_t exp_exc0 = (int32_t)strtol(argv[7], NULL, 10);
    const int32_t exp_pow0 = (int32_t)strtol(argv[8], NULL, 10);
    const int32_t exp_arith1 = (int32_t)strtol(argv[9], NULL, 10);
    const int32_t exp_arith_m1 = (int32_t)strtol(argv[10], NULL, 10);

    /* Context 1: Numerics-only refusal -> same-context load Runtime+CoreLib -> full recovery */
    uint64_t ctx = 0, asm_caller = 0, asm_num = 0, asm_rt = 0, asm_core = 0;
    int32_t st = novaclr_create(NOVACLR_ABI_V1, &ctx);
    check(st == 0 && ctx != 0, "create ctx1", st);
    st = novaclr_load(ctx, b_num, sz_num, &asm_num);
    check(st == 0 && asm_num != 0, "load numerics", st);
    st = novaclr_load(ctx, b_caller, sz_caller, &asm_caller);
    check(st == 0 && asm_caller != 0, "load caller", st);

    uint64_t m_arith = 0, m_gc = 0, m_exc = 0, m_pow = 0, m_div0 = 0;
    check(novaclr_resolve(ctx, asm_caller, "BigIntegerCases", "ArithmeticAndNormalization", "i32(i32)", &m_arith) == 0,
          "resolve arith", 0);
    check(novaclr_resolve(ctx, asm_caller, "BigIntegerCases", "GcRootingAndReclamation", "i32(i32)", &m_gc) == 0,
          "resolve gc", 0);
    check(novaclr_resolve(ctx, asm_caller, "BigIntegerCases", "ExceptionContracts", "i32(i32)", &m_exc) == 0,
          "resolve exc", 0);
    check(novaclr_resolve(ctx, asm_caller, "BigIntegerCases", "MultiLimbPowDivGcd", "i32(i32)", &m_pow) == 0,
          "resolve pow", 0);
    check(novaclr_resolve(ctx, asm_caller, "BigIntegerCases", "UncaughtDivZero", "i32(i32)", &m_div0) == 0,
          "resolve div0", 0);

    /* Refusal with Numerics-only: must return status=5 and not touch result */
    int32_t arg0 = 0, out = 0x5A5A5A5A;
    st = novaclr_invoke_i32(ctx, m_arith, &arg0, 1, &out);
    check(st == 5 && out == 0x5A5A5A5A, "numerics-only refusal", st);

    /* Same-context recovery: load Runtime + CoreLib, retry */
    st = novaclr_load(ctx, b_rt, sz_rt, &asm_rt);
    check(st == 0 && asm_rt != 0, "load runtime in same ctx", st);
    st = novaclr_load(ctx, b_core, sz_core, &asm_core);
    check(st == 0 && asm_core != 0, "load corelib in same ctx", st);

    out = 0x5A5A5A5A;
    st = novaclr_invoke_i32(ctx, m_arith, &arg0, 1, &out);
    check(st == 0 && out == exp_arith0, "recovered arith(0)", st);
    out = 0x5A5A5A5A;
    st = novaclr_invoke_i32(ctx, m_gc, &arg0, 1, &out);
    check(st == 0 && out == exp_gc0, "recovered gc(0)", st);
    out = 0x5A5A5A5A;
    st = novaclr_invoke_i32(ctx, m_exc, &arg0, 1, &out);
    check(st == 0 && out == exp_exc0, "recovered exc(0)", st);
    out = 0x5A5A5A5A;
    st = novaclr_invoke_i32(ctx, m_pow, &arg0, 1, &out);
    check(st == 0 && out == exp_pow0, "recovered pow(0)", st);

    /* Uncaught DivideByZeroException: status=6, out untouched, followed by clean batch */
    out = 0x5A5A5A5A;
    st = novaclr_invoke_i32(ctx, m_div0, &arg0, 1, &out);
    check(st == 6 && out == 0x5A5A5A5A, "uncaught DivideByZeroException", st);

    int32_t batch_in[3] = {0, 1, -1};
    int32_t batch_out[3] = {0x11111111, 0x22222222, 0x33333333};
    st = novaclr_invoke_i32_batch(ctx, m_arith, batch_in, 1, 3, batch_out);
    check(st == 0 && batch_out[0] == exp_arith0 && batch_out[1] == exp_arith1 && batch_out[2] == exp_arith_m1,
          "batch recovery after uncaught exception", st);

    /* Batch atomic rollback when one row throws */
    int32_t fail_out[3] = {0x12345678, 0x23456789, 0x3456789A};
    st = novaclr_invoke_i32_batch(ctx, m_div0, batch_in, 1, 3, fail_out);
    check(st == 6 && fail_out[0] == 0x12345678 && fail_out[1] == 0x23456789 && fail_out[2] == 0x3456789A,
          "batch atomic rollback on DivideByZero", st);

    check(novaclr_destroy(ctx) == 0, "destroy ctx1", 0);

    /* Stale handle check after destroy */
    out = 0x5A5A5A5A;
    st = novaclr_invoke_i32(ctx, m_arith, &arg0, 1, &out);
    check(st == 2 && out == 0x5A5A5A5A, "stale context refused", st);

    /* Context 2: reverse load order [Numerics, CoreLib, Runtime, Caller] */
    uint64_t ctx2 = 0, a1 = 0, a2 = 0, a3 = 0, a4 = 0, m2 = 0;
    check(novaclr_create(NOVACLR_ABI_V1, &ctx2) == 0, "create ctx2", 0);
    check(novaclr_load(ctx2, b_num, sz_num, &a1) == 0, "ctx2 load num", 0);
    check(novaclr_load(ctx2, b_core, sz_core, &a2) == 0, "ctx2 load core", 0);
    check(novaclr_load(ctx2, b_rt, sz_rt, &a3) == 0, "ctx2 load rt", 0);
    check(novaclr_load(ctx2, b_caller, sz_caller, &a4) == 0, "ctx2 load caller", 0);
    check(novaclr_resolve(ctx2, a4, "BigIntegerCases", "ArithmeticAndNormalization", "i32(i32)", &m2) == 0,
          "ctx2 resolve", 0);
    out = 0x5A5A5A5A;
    st = novaclr_invoke_i32(ctx2, m2, &arg0, 1, &out);
    check(st == 0 && out == exp_arith0, "ctx2 reverse-order arith(0)", st);
    check(novaclr_destroy(ctx2) == 0, "destroy ctx2", 0);

    free(b_caller); free(b_rt); free(b_core); free(b_num);
    printf("PASS big_integer_context (C ABI v1 recovery + rollback + reverse-order + stale-handle)\n");
    return 0;
}
