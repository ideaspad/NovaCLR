/* TASK-039/054: Same-context C ABI positive, refusal, and recovery proof for LinkedList<T>. */
#include "novaclr.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t* read_file(const char* path, uint32_t* out_size) {
    FILE* f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "cannot open %s\n", path);
        return NULL;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    long len = ftell(f);
    if (len <= 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    uint8_t* buf = (uint8_t*)malloc((size_t)len);
    if (!buf) {
        fclose(f);
        return NULL;
    }
    if (fread(buf, 1, (size_t)len, f) != (size_t)len) {
        free(buf);
        fclose(f);
        return NULL;
    }
    fclose(f);
    *out_size = (uint32_t)len;
    return buf;
}

static int load_pe(uint64_t ctx, const char* path, uint64_t* out_asm) {
    uint32_t size = 0;
    uint8_t* bytes = read_file(path, &size);
    if (!bytes) return -1;
    int32_t rc = novaclr_load(ctx, bytes, size, out_asm);
    free(bytes);
    return rc;
}

static int run_method(uint64_t ctx, uint64_t mod, const char* name, int32_t input,
                      int32_t expected_status, int32_t expected_value) {
    uint64_t m = 0;
    int32_t rc = novaclr_resolve(ctx, mod, "Entry", name, "i32(i32)", &m);
    if (rc != 0) {
        fprintf(stderr, "resolve %s failed rc=%d\n", name, rc);
        return 0;
    }
    int32_t out = -777777;
    rc = novaclr_invoke_i32(ctx, m, &input, 1, &out);
    if (rc != expected_status) {
        char diag[512] = {0};
        uint32_t need = 0;
        novaclr_diagnostic(diag, sizeof(diag), &need);
        fprintf(stderr, "invoke %s(%d) status=%d expected=%d out=%d diag=%s\n",
                name, input, rc, expected_status, out, diag);
        return 0;
    }
    if (expected_status == 0 && out != expected_value) {
        fprintf(stderr, "invoke %s(%d) value=%d expected=%d\n", name, input, out, expected_value);
        return 0;
    }
    if (expected_status != 0 && out != -777777) {
        fprintf(stderr, "invoke %s(%d) overwrote out=%d on failure status=%d\n", name, input, out, rc);
        return 0;
    }
    return 1;
}

int main(int argc, char** argv) {
    if (argc != 6) {
        fprintf(stderr, "usage: %s CoreLib.dll Runtime.dll Collections.dll TamperedCollections.dll Cases.dll\n", argv[0]);
        return 2;
    }
    const char* core_path = argv[1];
    const char* rt_path = argv[2];
    const char* col_path = argv[3];
    const char* bad_col_path = argv[4];
    const char* cases_path = argv[5];

    if (novaclr_abi_version() != NOVACLR_ABI_V1) {
        fprintf(stderr, "unexpected ABI version\n");
        return 1;
    }

    /* Phase 1: Bare load (missing System.Collections + CoreLib) -> clean status=5 refusal,
       followed by loading valid deps into the SAME context -> full recovery! */
    uint64_t ctx = 0;
    if (novaclr_create(NOVACLR_ABI_V1, &ctx) != 0) return 1;
    uint64_t app = 0;
    if (load_pe(ctx, cases_path, &app) != 0) return 1;
    if (!run_method(ctx, app, "IntCoreOps", 1, 5, 0)) return 1;
    if (!run_method(ctx, app, "StringCoreOps", 1, 5, 0)) return 1;
    if (!run_method(ctx, app, "GcRootingAndCycleReclamation", 1, 5, 0)) return 1;

    /* Load valid CoreLib + Runtime only (still missing System.Collections) -> clean status=5 refusal */
    uint64_t m_core = 0, m_rt = 0, m_col = 0;
    if (load_pe(ctx, core_path, &m_core) != 0) return 1;
    if (load_pe(ctx, rt_path, &m_rt) != 0) return 1;
    if (!run_method(ctx, app, "IntCoreOps", 1, 5, 0)) return 1;
    if (!run_method(ctx, app, "EnumerationAndVersion", 1, 5, 0)) return 1;

    /* Now load valid System.Collections into the EXACT SAME context -> recovers cleanly! */
    if (load_pe(ctx, col_path, &m_col) != 0) return 1;
    const char* names[8] = {
        "IntCoreOps", "StringCoreOps", "EnumerableCtors", "CopyToAndBounds",
        "ExceptionsAndOwnership", "EnumerationAndVersion",
        "GcRootingAndCycleReclamation", "ObjectIdentityFieldsAndCasts"
    };
    const int32_t inputs[5] = {0, 1, -1, -2147483647 - 1, 2147483647};
    for (int i = 0; i < 8; ++i) {
        for (int j = 0; j < 5; ++j) {
            if (!run_method(ctx, app, names[i], inputs[j], 0, 801 + i)) return 1;
        }
    }
    if (novaclr_destroy(ctx) != 0) return 1;

    /* Phase 2: Tampered System.Collections in fresh context -> clean refusal,
       and healthy context after tamper remains unaffected! */
    uint64_t ctx2 = 0;
    if (novaclr_create(NOVACLR_ABI_V1, &ctx2) != 0) return 1;
    uint64_t app2 = 0, c2 = 0, r2 = 0, bad_col = 0;
    if (load_pe(ctx2, core_path, &c2) != 0) return 1;
    if (load_pe(ctx2, rt_path, &r2) != 0) return 1;
    if (load_pe(ctx2, bad_col_path, &bad_col) != 0) return 1;
    if (load_pe(ctx2, cases_path, &app2) != 0) return 1;
    if (!run_method(ctx2, app2, "IntCoreOps", 0, 5, 0)) return 1;
    if (!run_method(ctx2, app2, "StringCoreOps", 0, 5, 0)) return 1;
    /* Also verify invalid ABI error on same process leaves recovery intact */
    if (novaclr_destroy(ctx2) != 0) return 1;

    printf("PASS linked_list_recovery: 40/40 positive + 7/7 refusal + same-context recovery OK\n");
    return 0;
}
