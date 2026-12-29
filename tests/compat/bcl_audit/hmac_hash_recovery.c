#include "novaclr.h"

#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

static uint8_t* read_all(const char* path, uint32_t* out_size) {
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

static int check_fail_status5(uint64_t ctx, uint64_t method, const char* label) {
    int32_t arg = 0, result = 0;
    int32_t rc = novaclr_invoke_i32(ctx, method, &arg, 1, &result);
    if (rc != 5) {
        fprintf(stderr, "FAIL %s: expected status=5, got %d\n", label, rc);
        return 1;
    }
    printf("PASS %s -> status=5\n", label);
    return 0;
}

int main(int argc, char** argv) {
    if (argc != 7) return 2;
    uint32_t app_sz = 0, core_sz = 0, rt_sz = 0, cry_sz = 0, tmp_sz = 0;
    uint8_t* app = read_all(argv[1], &app_sz);
    uint8_t* core = read_all(argv[2], &core_sz);
    uint8_t* rt = read_all(argv[3], &rt_sz);
    uint8_t* cry = read_all(argv[4], &cry_sz);
    uint8_t* tmp = read_all(argv[5], &tmp_sz);
    if (!app || !core || !rt || !cry || !tmp) return 2;

    int32_t exp256[5] = {0}, exp512[5] = {0};
    {
        FILE* f = fopen(argv[6], "r");
        if (!f) return 2;
        char line[512];
        int g256 = 0, g512 = 0;
        while (fgets(line, sizeof(line), f)) {
            char t[128], m[128];
            int32_t v[5];
            if (sscanf(line, "%127s %127s %d %d %d %d %d", t, m, &v[0], &v[1], &v[2], &v[3], &v[4]) == 7) {
                if (m[0] == 'R' && m[12] == '1' && m[19] == '2') {
                    for (int i = 0; i < 5; ++i) exp256[i] = v[i];
                    g256 = 1;
                } else if (m[0] == 'R' && m[12] == '1' && m[19] == '5') {
                    for (int i = 0; i < 5; ++i) exp512[i] = v[i];
                    g512 = 1;
                }
            }
        }
        fclose(f);
        if (!g256 || !g512) return 2;
    }

    int32_t inputs[5] = {0, 1, -1, INT32_MIN, INT32_MAX};

    uint64_t ctx = 0, h_app = 0, h_core = 0, h_rt = 0, h_cry = 0, m256 = 0, m512 = 0;
    if (novaclr_create(NOVACLR_ABI_V1, &ctx) != 0 || !ctx) return 1;
    if (novaclr_load(ctx, app, app_sz, &h_app) != 0) return 1;
    if (novaclr_resolve(ctx, h_app, "NovaClr.Tests.Compat.Cases.HmacHashCases",
                        "Rfc4231Cases1To4Sha256", "i32(i32)", &m256) != 0) return 1;
    if (novaclr_resolve(ctx, h_app, "NovaClr.Tests.Compat.Cases.HmacHashCases",
                        "Rfc4231Cases1To4Sha512", "i32(i32)", &m512) != 0) return 1;

    if (check_fail_status5(ctx, m256, "step1_app_only_hmac256")) return 1;
    if (check_fail_status5(ctx, m512, "step1_app_only_hmac512")) return 1;

    if (novaclr_load(ctx, core, core_sz, &h_core) != 0) return 1;
    if (check_fail_status5(ctx, m256, "step2_plus_corelib")) return 1;

    if (novaclr_load(ctx, rt, rt_sz, &h_rt) != 0) return 1;
    if (check_fail_status5(ctx, m256, "step3_plus_runtime")) return 1;

    if (novaclr_load(ctx, cry, cry_sz, &h_cry) != 0) return 1;
    for (int i = 0; i < 5; ++i) {
        int32_t out = 0;
        if (novaclr_invoke_i32(ctx, m256, &inputs[i], 1, &out) != 0 || out != exp256[i]) return 1;
    }
    int32_t batch_out[5] = {0};
    if (novaclr_invoke_i32_batch(ctx, m512, inputs, 1, 5, batch_out) != 0) return 1;
    for (int i = 0; i < 5; ++i) if (batch_out[i] != exp512[i]) return 1;
    printf("PASS step4 same-context recovery (identical handles, single + batch): 10/10 exact match\n");
    if (novaclr_destroy(ctx) != 0) return 1;

    /* Phase 2: Tampered crypto refusal */
    ctx = 0;
    uint64_t ha2 = 0, hc2 = 0, hr2 = 0, ht2 = 0, m2 = 0;
    if (novaclr_create(NOVACLR_ABI_V1, &ctx) != 0) return 1;
    if (novaclr_load(ctx, app, app_sz, &ha2) != 0 || novaclr_load(ctx, core, core_sz, &hc2) != 0 ||
        novaclr_load(ctx, rt, rt_sz, &hr2) != 0 || novaclr_load(ctx, tmp, tmp_sz, &ht2) != 0) return 1;
    if (novaclr_resolve(ctx, ha2, "NovaClr.Tests.Compat.Cases.HmacHashCases",
                        "Rfc4231Cases1To4Sha256", "i32(i32)", &m2) != 0) return 1;
    if (check_fail_status5(ctx, m2, "phase2_tampered_crypto")) return 1;
    if (novaclr_destroy(ctx) != 0) return 1;

    /* Phase 3: Clean context recovery */
    ctx = 0;
    uint64_t ha3 = 0, hc3 = 0, hr3 = 0, hy3 = 0, m3 = 0;
    if (novaclr_create(NOVACLR_ABI_V1, &ctx) != 0) return 1;
    if (novaclr_load(ctx, app, app_sz, &ha3) != 0 || novaclr_load(ctx, core, core_sz, &hc3) != 0 ||
        novaclr_load(ctx, rt, rt_sz, &hr3) != 0 || novaclr_load(ctx, cry, cry_sz, &hy3) != 0) return 1;
    if (novaclr_resolve(ctx, ha3, "NovaClr.Tests.Compat.Cases.HmacHashCases",
                        "Rfc4231Cases1To4Sha256", "i32(i32)", &m3) != 0) return 1;
    int32_t out3[5] = {0};
    if (novaclr_invoke_i32_batch(ctx, m3, inputs, 1, 5, out3) != 0) return 1;
    for (int i = 0; i < 5; ++i) if (out3[i] != exp256[i]) return 1;
    printf("PASS phase3 clean context recovery after tampered refusal: 5/5 exact match\n");
    if (novaclr_destroy(ctx) != 0) return 1;

    free(app); free(core); free(rt); free(cry); free(tmp);
    return 0;
}
