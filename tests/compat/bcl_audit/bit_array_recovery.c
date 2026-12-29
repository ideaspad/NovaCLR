#include "novaclr.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t* read_file(const char* path, uint32_t* out_size) {
    FILE* f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    long sz = ftell(f);
    if (sz <= 0) { fclose(f); return NULL; }
    rewind(f);
    uint8_t* buf = (uint8_t*)malloc((size_t)sz);
    if (!buf) { fclose(f); return NULL; }
    if (fread(buf, 1, (size_t)sz, f) != (size_t)sz) { free(buf); fclose(f); return NULL; }
    fclose(f);
    *out_size = (uint32_t)sz;
    return buf;
}

static int32_t load_image(uint64_t ctx, const char* path, uint64_t* out_asm) {
    uint32_t sz = 0;
    uint8_t* bytes = read_file(path, &sz);
    if (!bytes) {
        fprintf(stderr, "failed to read %s\n", path);
        return -1;
    }
    int32_t st = novaclr_load(ctx, bytes, sz, out_asm);
    free(bytes);
    return st;
}

static void get_diag(char* buf, uint32_t cap) {
    uint32_t needed = 0;
    buf[0] = '\0';
    (void)novaclr_diagnostic(buf, cap, &needed);
}

int main(int argc, char** argv) {
    if (argc != 5) {
        fprintf(stderr, "usage: bit_array_recovery <Runtime.dll> <CoreLib.dll> <Collections.dll> <BitArrayCases.dll>\n");
        return 2;
    }
    if (novaclr_abi_version() != NOVACLR_ABI_V1) {
        fprintf(stderr, "ABI version mismatch\n");
        return 3;
    }

    char diag[2048];
    uint64_t ctx = 0;
    int32_t st = novaclr_create(NOVACLR_ABI_V1, &ctx);
    if (st != 0 || !ctx) {
        fprintf(stderr, "novaclr_create failed: %d\n", st);
        return 4;
    }

    uint64_t rt = 0, core = 0, col = 0, app = 0;
    if (load_image(ctx, argv[1], &rt) != 0 ||
        load_image(ctx, argv[2], &core) != 0 ||
        load_image(ctx, argv[3], &col) != 0 ||
        load_image(ctx, argv[4], &app) != 0) {
        get_diag(diag, sizeof(diag));
        fprintf(stderr, "load failed: %s\n", diag);
        novaclr_destroy(ctx);
        return 5;
    }

    uint64_t m_escape = 0, m_ex = 0, m_gc = 0;
    if (novaclr_resolve(ctx, app, "Entry", "EscapeRange", "i32(i32)", &m_escape) != 0 ||
        novaclr_resolve(ctx, app, "Entry", "ExceptionParity", "i32(i32)", &m_ex) != 0 ||
        novaclr_resolve(ctx, app, "Entry", "ClonePropsGc", "i32(i32)", &m_gc) != 0) {
        get_diag(diag, sizeof(diag));
        fprintf(stderr, "resolve failed: %s\n", diag);
        novaclr_destroy(ctx);
        return 6;
    }

    // 1. Positive call before fault
    int32_t arg = 37, res = 0;
    st = novaclr_invoke_i32(ctx, m_escape, &arg, 1, &res);
    if (st != 0 || res != 37) {
        get_diag(diag, sizeof(diag));
        fprintf(stderr, "pre-fault EscapeRange(37) failed: st=%d res=%d diag=%s\n", st, res, diag);
        novaclr_destroy(ctx);
        return 7;
    }

    // 2. Unhandled ArgumentOutOfRangeException from CoreLib BitArray..ctor(int)
    arg = -5;
    res = 0x55555555;
    st = novaclr_invoke_i32(ctx, m_escape, &arg, 1, &res);
    get_diag(diag, sizeof(diag));
    if (st != 6 ||
        strstr(diag, "System.ArgumentOutOfRangeException") == NULL ||
        strstr(diag, "System.Private.CoreLib.dll!System.ArgumentOutOfRangeException.ThrowNegative") == NULL) {
        fprintf(stderr, "expected CoreLib ArgumentOutOfRangeException: st=%d diag=%s\n", st, diag);
        novaclr_destroy(ctx);
        return 8;
    }

    // 3. Same-context recovery after unhandled fault
    arg = 37;
    res = 0;
    st = novaclr_invoke_i32(ctx, m_escape, &arg, 1, &res);
    if (st != 0 || res != 37) {
        get_diag(diag, sizeof(diag));
        fprintf(stderr, "post-fault recovery EscapeRange(37) failed: st=%d res=%d diag=%s\n", st, res, diag);
        novaclr_destroy(ctx);
        return 9;
    }

    // 4. Batch invocation after recovery (all positive)
    const int32_t batch_in[6] = { 0, 1, 31, 32, 33, 63 };
    int32_t batch_out[6] = { 0 };
    st = novaclr_invoke_i32_batch(ctx, m_escape, batch_in, 1, 6, batch_out);
    if (st != 0) {
        get_diag(diag, sizeof(diag));
        fprintf(stderr, "post-fault batch failed: st=%d diag=%s\n", st, diag);
        novaclr_destroy(ctx);
        return 10;
    }
    for (int i = 0; i < 6; ++i) {
        if (batch_out[i] != batch_in[i]) {
            fprintf(stderr, "batch[%d] mismatch: got %d expected %d\n", i, batch_out[i], batch_in[i]);
            novaclr_destroy(ctx);
            return 11;
        }
    }

    // 5. Batch transactional atomicity: fault on row 2 must NOT clobber output buffer
    const int32_t bad_batch[3] = { 5, 10, -3 };
    int32_t sentinel[3] = { 111, 222, 333 };
    st = novaclr_invoke_i32_batch(ctx, m_escape, bad_batch, 1, 3, sentinel);
    if (st != 6 || sentinel[0] != 111 || sentinel[1] != 222 || sentinel[2] != 333) {
        fprintf(stderr, "batch atomicity failed: st=%d out=[%d,%d,%d]\n", st, sentinel[0], sentinel[1], sentinel[2]);
        novaclr_destroy(ctx);
        return 12;
    }

    // 6. Full ExceptionParity + ClonePropsGc on same handle after 2 unhandled faults
    arg = 0;
    st = novaclr_invoke_i32(ctx, m_ex, &arg, 1, &res);
    if (st != 0 || res != 67108863) {
        get_diag(diag, sizeof(diag));
        fprintf(stderr, "ExceptionParity failed: st=%d res=%d diag=%s\n", st, res, diag);
        novaclr_destroy(ctx);
        return 13;
    }
    arg = 1;
    st = novaclr_invoke_i32(ctx, m_gc, &arg, 1, &res);
    if (st != 0 || res != 127) {
        get_diag(diag, sizeof(diag));
        fprintf(stderr, "ClonePropsGc failed: st=%d res=%d diag=%s\n", st, res, diag);
        novaclr_destroy(ctx);
        return 14;
    }
    novaclr_destroy(ctx);

    // 7. Refusal check in fresh context: missing System.Collections.dll must refuse cleanly
    uint64_t ctx2 = 0;
    if (novaclr_create(NOVACLR_ABI_V1, &ctx2) != 0 || !ctx2) return 15;
    uint64_t rt2 = 0, core2 = 0, app2 = 0;
    if (load_image(ctx2, argv[1], &rt2) != 0 ||
        load_image(ctx2, argv[2], &core2) != 0 ||
        load_image(ctx2, argv[4], &app2) != 0) {
        novaclr_destroy(ctx2);
        return 16;
    }
    uint64_t m2 = 0;
    st = novaclr_resolve(ctx2, app2, "Entry", "EscapeRange", "i32(i32)", &m2);
    if (st == 0) {
        arg = 5;
        st = novaclr_invoke_i32(ctx2, m2, &arg, 1, &res);
    }
    if (st == 0) {
        fprintf(stderr, "expected refusal without System.Collections.dll\n");
        novaclr_destroy(ctx2);
        return 17;
    }
    novaclr_destroy(ctx2);

    printf("PASS bit_array_recovery C ABI (positive + fault + recovery + batch + atomicity + refusal)\n");
    return 0;
}
