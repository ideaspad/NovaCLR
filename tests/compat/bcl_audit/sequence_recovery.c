#include "novaclr.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t* read_all(const char* path, uint32_t* out_size) {
    FILE* f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    long n = ftell(f);
    if (n <= 0 || fseek(f, 0, SEEK_SET) != 0) { fclose(f); return NULL; }
    uint8_t* buf = (uint8_t*)malloc((size_t)n);
    if (!buf) { fclose(f); return NULL; }
    if (fread(buf, 1, (size_t)n, f) != (size_t)n) { free(buf); fclose(f); return NULL; }
    fclose(f);
    *out_size = (uint32_t)n;
    return buf;
}

static int load_file(uint64_t ctx, const char* path, uint64_t* handle) {
    uint32_t sz = 0;
    uint8_t* buf = read_all(path, &sz);
    if (!buf) { fprintf(stderr, "read failed: %s\n", path); return -1; }
    int32_t rc = novaclr_load(ctx, buf, sz, handle);
    free(buf);
    return rc;
}

static void check(int cond, const char* msg) {
    if (!cond) {
        char diag[512] = {0};
        uint32_t needed = 0;
        (void)novaclr_diagnostic(diag, (uint32_t)sizeof(diag), &needed);
        fprintf(stderr, "FAIL: %s (diag=%s)\n", msg, diag);
        exit(1);
    }
}

int main(int argc, char** argv) {
    /* argv: <fx_dir> <contains_dll> <skip_take_dll> <tampered_linq_dll> */
    check(argc == 5, "expected 4 args");
    check(novaclr_abi_version() == NOVACLR_ABI_V1, "abi version");

    const char* fx = argv[1];
    const char* contains_dll = argv[2];
    const char* skiptake_dll = argv[3];
    const char* tampered_linq = argv[4];

    static const char* deps[] = {
        "System.Private.CoreLib.dll",
        "System.Runtime.dll",
        "System.Linq.dll",
        "System.Collections.dll",
        "System.Memory.dll",
        "System.Numerics.Vectors.dll",
        "System.Runtime.Intrinsics.dll",
        "System.Runtime.InteropServices.dll",
    };

    /* Phase 1: Single context exercises faults, recovery, and batch invocation across both DLLs. */
    uint64_t ctx = 0;
    check(novaclr_create(NOVACLR_ABI_V1, &ctx) == 0, "create ctx1");
    for (size_t i = 0; i < sizeof(deps) / sizeof(deps[0]); ++i) {
        char path[512];
        snprintf(path, sizeof(path), "%s/%s", fx, deps[i]);
        uint64_t h = 0;
        check(load_file(ctx, path, &h) == 0 && h != 0, path);
    }

    uint64_t asm_c = 0, asm_s = 0;
    check(load_file(ctx, contains_dll, &asm_c) == 0 && asm_c != 0, "load contains dll");
    check(load_file(ctx, skiptake_dll, &asm_s) == 0 && asm_s != 0, "load skiptake dll");

    uint64_t m_null_c = 0, m_arr_hit = 0, m_st_hit = 0, m_null_s = 0, m_gc_enum = 0;
    check(novaclr_resolve(ctx, asm_c, "SumCases", "NullSourceRecovery", "i32(i32)", &m_null_c) == 0, "resolve NullSourceRecovery");
    check(novaclr_resolve(ctx, asm_c, "SumCases", "ArrayHit", "i32(i32)", &m_arr_hit) == 0, "resolve ArrayHit");
    check(novaclr_resolve(ctx, asm_c, "SumCases", "SkipTakeArrayHit", "i32(i32)", &m_st_hit) == 0, "resolve SkipTakeArrayHit");
    check(novaclr_resolve(ctx, asm_s, "SumCases", "NullSkipTakeRecovery", "i32(i32)", &m_null_s) == 0, "resolve NullSkipTakeRecovery");
    check(novaclr_resolve(ctx, asm_s, "SumCases", "UserEnumGcRoot", "i32(i32)", &m_gc_enum) == 0, "resolve UserEnumGcRoot");

    const int32_t inputs[5] = {0, 1, -1, -2147483647 - 1, 2147483647};
    int32_t out = 0;
    check(novaclr_invoke_i32(ctx, m_null_c, &inputs[1], 1, &out) == 0 && out == 110, "NullSourceRecovery");
    check(novaclr_invoke_i32(ctx, m_null_s, &inputs[1], 1, &out) == 0 && out == 615, "NullSkipTakeRecovery");

    int32_t batch[5] = {0};
    check(novaclr_invoke_i32_batch(ctx, m_arr_hit, inputs, 1, 5, batch) == 0, "batch ArrayHit");
    for (int i = 0; i < 5; ++i) check(batch[i] == 1, "ArrayHit batch value");

    check(novaclr_invoke_i32_batch(ctx, m_st_hit, inputs, 1, 5, batch) == 0, "batch SkipTakeArrayHit");
    for (int i = 0; i < 5; ++i) check(batch[i] == 1, "SkipTakeArrayHit batch value");

    check(novaclr_invoke_i32_batch(ctx, m_gc_enum, inputs, 1, 5, batch) == 0, "batch UserEnumGcRoot");
    check(batch[0] == 30 && batch[1] == 31 && batch[2] == 93 && batch[3] == 30 && batch[4] == 93, "UserEnumGcRoot values");

    check(novaclr_destroy(ctx) == 0, "destroy ctx1");

    /* Phase 2: Fresh context with tampered System.Linq.dll refuses status=5 cleanly, preserving out=sentinel. */
    uint64_t ctx2 = 0;
    check(novaclr_create(NOVACLR_ABI_V1, &ctx2) == 0, "create ctx2");
    for (size_t i = 0; i < sizeof(deps) / sizeof(deps[0]); ++i) {
        char path[512];
        if (strcmp(deps[i], "System.Linq.dll") == 0) snprintf(path, sizeof(path), "%s", tampered_linq);
        else snprintf(path, sizeof(path), "%s/%s", fx, deps[i]);
        uint64_t h = 0;
        check(load_file(ctx2, path, &h) == 0 && h != 0, path);
    }
    uint64_t asm_c2 = 0, m_arr2 = 0;
    check(load_file(ctx2, contains_dll, &asm_c2) == 0 && asm_c2 != 0, "load contains in ctx2");
    check(novaclr_resolve(ctx2, asm_c2, "SumCases", "ArrayHit", "i32(i32)", &m_arr2) == 0, "resolve ArrayHit in ctx2");
    int32_t sentinel = 77777;
    int32_t rc_bad = novaclr_invoke_i32(ctx2, m_arr2, &inputs[0], 1, &sentinel);
    check(rc_bad == 5 && sentinel == 77777, "tampered refusal status=5 and sentinel untouched");
    check(novaclr_destroy(ctx2) == 0, "destroy ctx2");

    printf("PASS z792_abi_recovery (C11 /std:c11 /W4 /WX: single-ctx recovery + batch + tampered refusal)\n");
    return 0;
}
