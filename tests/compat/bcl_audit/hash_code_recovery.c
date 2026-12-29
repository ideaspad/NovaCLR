#include "novaclr.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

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

static int load_dll(uint64_t ctx, const char* path, uint64_t* out_asm) {
    uint32_t size = 0;
    uint8_t* bytes = read_file(path, &size);
    if (!bytes) return 0;
    int32_t st = novaclr_load(ctx, bytes, size, out_asm);
    free(bytes);
    if (st != 0) {
        fprintf(stderr, "load failed for %s: status=%d\n", path, st);
        return 0;
    }
    return 1;
}

int main(int argc, char** argv) {
    if (argc != 4) {
        fprintf(stderr, "usage: recovery_probe HashCodeCases.dll CoreLib.dll System.Runtime.dll\n");
        return 1;
    }
    const char* app_path = argv[1];
    const char* core_path = argv[2];
    const char* rt_path = argv[3];

    if (novaclr_abi_version() != NOVACLR_ABI_V1) {
        fprintf(stderr, "wrong ABI version\n");
        return 1;
    }

    uint64_t ctx = 0, app = 0, core = 0, rt = 0;
    if (novaclr_create(NOVACLR_ABI_V1, &ctx) != 0) {
        fprintf(stderr, "novaclr_create failed\n");
        return 1;
    }
    if (!load_dll(ctx, app_path, &app)) return 1;

    const char* names[3] = {
        "CombineAllEightArities",
        "AddBytesHeapAndStackalloc",
        "NotSupportedAndExceptions",
    };
    const int32_t masks[3] = { 0x3FF, 0x3F, 0x7F };
    uint64_t methods[3] = { 0, 0, 0 };
    uint64_t raw_seed_method = 0;

    for (int i = 0; i < 3; ++i) {
        if (novaclr_resolve(ctx, app, "Entry", names[i], "i32(i32)", &methods[i]) != 0) {
            fprintf(stderr, "resolve failed for %s\n", names[i]);
            return 1;
        }
    }
    if (novaclr_resolve(ctx, app, "Entry", "RawSeedSample", "i32(i32)", &raw_seed_method) != 0) {
        fprintf(stderr, "resolve failed for RawSeedSample\n");
        return 1;
    }

    // 1. Bare-load refusal (must fail with status=5 for all methods)
    int32_t refused = 0;
    for (int i = 0; i < 3; ++i) {
        int32_t arg = 17, out = -999;
        int32_t st = novaclr_invoke_i32(ctx, methods[i], &arg, 1, &out);
        if (st != 5 || out != -999) {
            fprintf(stderr, "expected status=5 bare refusal for %s, got st=%d out=%d\n", names[i], st, out);
            return 1;
        }
        ++refused;
    }

    // 2. Load CoreLib + System.Runtime into the SAME context and recover on the EXACT same handles
    if (!load_dll(ctx, core_path, &core)) return 1;
    if (!load_dll(ctx, rt_path, &rt)) return 1;

    int32_t recovered = 0;
    for (int i = 0; i < 3; ++i) {
        int32_t arg = 17, out = 0;
        int32_t st = novaclr_invoke_i32(ctx, methods[i], &arg, 1, &out);
        if (st != 0 || out != (masks[i] ^ arg)) {
            fprintf(stderr, "same-context recovery failed for %s: st=%d out=%d expected=%d\n",
                    names[i], st, out, masks[i] ^ arg);
            return 1;
        }
        ++recovered;
    }

    // 3. Batch invocation on recovered handle
    int32_t inputs[5] = { 0, 1, -1, INT32_MIN, INT32_MAX };
    int32_t batch_out[5] = { 0 };
    int32_t bst = novaclr_invoke_i32_batch(ctx, methods[0], inputs, 1, 5, batch_out);
    if (bst != 0) {
        fprintf(stderr, "batch invocation failed: st=%d\n", bst);
        return 1;
    }
    for (int j = 0; j < 5; ++j) {
        if (batch_out[j] != (masks[0] ^ inputs[j])) {
            fprintf(stderr, "batch row %d mismatch: got=%d expected=%d\n", j, batch_out[j], masks[0] ^ inputs[j]);
            return 1;
        }
    }

    // 4. Cross-invocation deterministic seed stability in the SAME context
    int32_t seed_arg = 42, h1 = 0, h2 = 0;
    if (novaclr_invoke_i32(ctx, raw_seed_method, &seed_arg, 1, &h1) != 0 ||
        novaclr_invoke_i32(ctx, raw_seed_method, &seed_arg, 1, &h2) != 0 ||
        h1 != h2) {
        fprintf(stderr, "cross-invocation seed instability in context 1: h1=%d h2=%d\n", h1, h2);
        return 1;
    }

    if (novaclr_destroy(ctx) != 0) {
        fprintf(stderr, "novaclr_destroy(ctx1) failed\n");
        return 1;
    }

    // 5. Fresh context #2: deterministic within context #2
    uint64_t ctx2 = 0, app2 = 0, core2 = 0, rt2 = 0, raw2 = 0;
    if (novaclr_create(NOVACLR_ABI_V1, &ctx2) != 0 ||
        !load_dll(ctx2, core_path, &core2) ||
        !load_dll(ctx2, rt_path, &rt2) ||
        !load_dll(ctx2, app_path, &app2) ||
        novaclr_resolve(ctx2, app2, "Entry", "RawSeedSample", "i32(i32)", &raw2) != 0) {
        fprintf(stderr, "context 2 setup failed\n");
        return 1;
    }
    int32_t h3 = 0, h4 = 0;
    if (novaclr_invoke_i32(ctx2, raw2, &seed_arg, 1, &h3) != 0 ||
        novaclr_invoke_i32(ctx2, raw2, &seed_arg, 1, &h4) != 0 ||
        h3 != h4) {
        fprintf(stderr, "cross-invocation seed instability in context 2: h3=%d h4=%d\n", h3, h4);
        return 1;
    }
    if (novaclr_destroy(ctx2) != 0) {
        fprintf(stderr, "novaclr_destroy(ctx2) failed\n");
        return 1;
    }

    printf("RECOVERY_PROBE_PASS refused=%d recovered=%d batch=5 ctx1_seed_hash=%d ctx2_seed_hash=%d\n",
           refused, recovered, h1, h3);
    return 0;
}
