/* C11 public-ABI recovery and stale-handle verification for DateTimeOffset
 * formatting and Unix-time CoreLib IL execution (TASK-042 / TASK-054).
 * Uses ONLY <novaclr.h>; zero internal VM headers or private symbols.
 */
#include <novaclr.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

static uint8_t* read_file_bytes(const char* path, uint32_t* out_size) {
    FILE* f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    long sz = ftell(f);
    if (sz <= 0 || sz > 0x3fffffffL || fseek(f, 0, SEEK_SET) != 0) { fclose(f); return NULL; }
    uint8_t* buf = (uint8_t*)malloc((size_t)sz);
    if (!buf) { fclose(f); return NULL; }
    if (fread(buf, 1, (size_t)sz, f) != (size_t)sz) { free(buf); fclose(f); return NULL; }
    fclose(f);
    *out_size = (uint32_t)sz;
    return buf;
}

static int check_invoke(uint64_t ctx, uint64_t asm_h, const char* method_name,
                        int32_t arg, int32_t expected_status,
                        int check_value, int32_t expected_value, const char* label) {
    uint64_t mh = 0;
    int32_t st = novaclr_resolve(ctx, asm_h, "DateTimeOffsetFormat", method_name, "i32(i32)", &mh);
    if (st != 0) {
        fprintf(stderr, "FAIL [%s] resolve %s status=%d\n", label, method_name, st);
        return 1;
    }
    const int32_t sentinel = (int32_t)0xdeadbeefu;
    int32_t result = sentinel;
    st = novaclr_invoke_i32(ctx, mh, &arg, 1u, &result);
    if (st != expected_status) {
        char diag[256] = {0};
        uint32_t needed = 0;
        (void)novaclr_diagnostic(diag, (uint32_t)sizeof(diag), &needed);
        fprintf(stderr, "FAIL [%s] %s(%d): status=%d expected=%d diag=%s\n",
                label, method_name, arg, st, expected_status, diag);
        return 1;
    }
    if (expected_status != 0 && result != sentinel) {
        fprintf(stderr, "FAIL [%s] %s(%d): sentinel overwritten on error\n", label, method_name, arg);
        return 1;
    }
    if (check_value && result != expected_value) {
        fprintf(stderr, "FAIL [%s] %s(%d): result=%d expected=%d\n",
                label, method_name, arg, result, expected_value);
        return 1;
    }
    return 0;
}

int main(int argc, char** argv) {
    if (argc != 11) {
        fprintf(stderr,
                "usage: %s <app.dll> <System.Runtime.dll> <CoreLib.dll> <TamperedCore.dll> "
                "<exp_std> <exp_off> <exp_utf8> <exp_prov> <exp_unix> <exp_inv>\n",
                argv[0]);
        return 2;
    }
    if (novaclr_abi_version() != NOVACLR_ABI_V1) {
        fprintf(stderr, "FAIL unexpected ABI version %u\n", novaclr_abi_version());
        return 1;
    }

    uint32_t app_sz = 0, rt_sz = 0, core_sz = 0, bad_sz = 0;
    uint8_t* app = read_file_bytes(argv[1], &app_sz);
    uint8_t* rt = read_file_bytes(argv[2], &rt_sz);
    uint8_t* core = read_file_bytes(argv[3], &core_sz);
    uint8_t* bad = read_file_bytes(argv[4], &bad_sz);
    if (!app || !rt || !core || !bad) {
        fprintf(stderr, "FAIL could not read input DLLs\n");
        return 2;
    }

    const int32_t exp_std = (int32_t)strtol(argv[5], NULL, 10);
    const int32_t exp_off = (int32_t)strtol(argv[6], NULL, 10);
    const int32_t exp_utf8 = (int32_t)strtol(argv[7], NULL, 10);
    const int32_t exp_prov = (int32_t)strtol(argv[8], NULL, 10);
    const int32_t exp_unix = (int32_t)strtol(argv[9], NULL, 10);
    const int32_t exp_inv = (int32_t)strtol(argv[10], NULL, 10);

    int fail = 0;

    /* 1. Same-context progression: bare-load -> missing-core refusal (status=5) ->
     *    same-context recovery on CoreLib load -> batch invoke -> duplicate-core refusal ->
     *    destroy + stale-handle rejection (status=1). */
    {
        uint64_t ctx = 0, asm_app = 0, asm_rt = 0, asm_core = 0, asm_dup = 0;
        if (novaclr_create(NOVACLR_ABI_V1, &ctx) != 0 ||
            novaclr_load(ctx, app, app_sz, &asm_app) != 0) {
            fprintf(stderr, "FAIL ctx1 create/load app\n");
            fail = 1;
        } else {
            /* Bare load (deps=[]) preserves standalone fallback */
            fail |= check_invoke(ctx, asm_app, "StandardStrings", 0, 0, 1, exp_std, "ctx1-bare");
            fail |= check_invoke(ctx, asm_app, "UnixTimeConversions", 0, 0, 1, exp_unix, "ctx1-bare");

            /* Adding only System.Runtime -> missing CoreLib => status=5 refusal */
            if (novaclr_load(ctx, rt, rt_sz, &asm_rt) != 0) {
                fprintf(stderr, "FAIL ctx1 load rt\n");
                fail = 1;
            } else {
                fail |= check_invoke(ctx, asm_app, "StandardStrings", 0, 5, 0, 0, "ctx1-missing-core");
                fail |= check_invoke(ctx, asm_app, "TryFormatUtf8", 0, 5, 0, 0, "ctx1-missing-core");
                fail |= check_invoke(ctx, asm_app, "UnixTimeConversions", 0, 5, 0, 0, "ctx1-missing-core");
            }

            /* Adding CoreLib on SAME context => complete same-context recovery! */
            if (novaclr_load(ctx, core, core_sz, &asm_core) != 0) {
                fprintf(stderr, "FAIL ctx1 load core\n");
                fail = 1;
            } else {
                fail |= check_invoke(ctx, asm_app, "StandardStrings", 0, 0, 1, exp_std, "ctx1-recover");
                fail |= check_invoke(ctx, asm_app, "OffsetsAndFractions", 0, 0, 1, exp_off, "ctx1-recover");
                fail |= check_invoke(ctx, asm_app, "TryFormatUtf8", 0, 0, 1, exp_utf8, "ctx1-recover");
                fail |= check_invoke(ctx, asm_app, "CustomProviders", 0, 0, 1, exp_prov, "ctx1-recover");
                fail |= check_invoke(ctx, asm_app, "UnixTimeConversions", 0, 0, 1, exp_unix, "ctx1-recover");
                fail |= check_invoke(ctx, asm_app, "InvalidFormatsAndUnixBounds", 0, 0, 1, exp_inv, "ctx1-recover");

                /* Batch API sanity check on recovered context */
                uint64_t mh = 0;
                int32_t batch_in[2] = { 0, 0 };
                int32_t batch_out[2] = { 0, 0 };
                if (novaclr_resolve(ctx, asm_app, "DateTimeOffsetFormat", "TryFormatUtf8", "i32(i32)", &mh) != 0 ||
                    novaclr_invoke_i32_batch(ctx, mh, batch_in, 1u, 2u, batch_out) != 0 ||
                    batch_out[0] != exp_utf8 || batch_out[1] != exp_utf8) {
                    fprintf(stderr, "FAIL ctx1-batch\n");
                    fail = 1;
                }
            }

            /* Loading duplicate CoreLib on same context => status=5 refusal */
            if (novaclr_load(ctx, core, core_sz, &asm_dup) != 0) {
                fprintf(stderr, "FAIL ctx1 load dup core\n");
                fail = 1;
            } else {
                fail |= check_invoke(ctx, asm_app, "StandardStrings", 0, 5, 0, 0, "ctx1-dup-core");
                fail |= check_invoke(ctx, asm_app, "UnixTimeConversions", 0, 5, 0, 0, "ctx1-dup-core");
            }

            /* Stale handle check after destroy */
            uint64_t stale_mh = 0;
            (void)novaclr_resolve(ctx, asm_app, "DateTimeOffsetFormat", "StandardStrings", "i32(i32)", &stale_mh);
            if (novaclr_destroy(ctx) != 0) {
                fprintf(stderr, "FAIL ctx1 destroy\n");
                fail = 1;
            }
            int32_t dummy = 0;
            int32_t arg0 = 0;
            if (novaclr_invoke_i32(ctx, stale_mh, &arg0, 1u, &dummy) != 2) {
                fprintf(stderr, "FAIL stale handle did not return status=2\n");
                fail = 1;
            }
        }
    }

    /* 2. Missing System.Runtime -> same-context reverse-order recovery */
    {
        uint64_t ctx = 0, asm_app = 0, asm_core = 0, asm_rt = 0;
        if (novaclr_create(NOVACLR_ABI_V1, &ctx) != 0 ||
            novaclr_load(ctx, core, core_sz, &asm_core) != 0 ||
            novaclr_load(ctx, app, app_sz, &asm_app) != 0) {
            fprintf(stderr, "FAIL ctx2 setup\n");
            fail = 1;
        } else {
            fail |= check_invoke(ctx, asm_app, "StandardStrings", 0, 5, 0, 0, "ctx2-missing-rt");
            fail |= check_invoke(ctx, asm_app, "TryFormatUtf8", 0, 5, 0, 0, "ctx2-missing-rt");
            if (novaclr_load(ctx, rt, rt_sz, &asm_rt) != 0) {
                fprintf(stderr, "FAIL ctx2 load rt\n");
                fail = 1;
            } else {
                fail |= check_invoke(ctx, asm_app, "StandardStrings", 0, 0, 1, exp_std, "ctx2-recover-rev");
                fail |= check_invoke(ctx, asm_app, "OffsetsAndFractions", 0, 0, 1, exp_off, "ctx2-recover-rev");
                fail |= check_invoke(ctx, asm_app, "TryFormatUtf8", 0, 0, 1, exp_utf8, "ctx2-recover-rev");
                fail |= check_invoke(ctx, asm_app, "CustomProviders", 0, 0, 1, exp_prov, "ctx2-recover-rev");
                fail |= check_invoke(ctx, asm_app, "UnixTimeConversions", 0, 0, 1, exp_unix, "ctx2-recover-rev");
                fail |= check_invoke(ctx, asm_app, "InvalidFormatsAndUnixBounds", 0, 0, 1, exp_inv, "ctx2-recover-rev");
            }
            (void)novaclr_destroy(ctx);
        }
    }

    /* 3. Tampered CoreLib refusal -> clean fresh context succeeds */
    {
        uint64_t ctx = 0, asm_app = 0, asm_rt = 0, asm_bad = 0;
        if (novaclr_create(NOVACLR_ABI_V1, &ctx) != 0 ||
            novaclr_load(ctx, rt, rt_sz, &asm_rt) != 0 ||
            novaclr_load(ctx, bad, bad_sz, &asm_bad) != 0 ||
            novaclr_load(ctx, app, app_sz, &asm_app) != 0) {
            fprintf(stderr, "FAIL ctx3 setup\n");
            fail = 1;
        } else {
            fail |= check_invoke(ctx, asm_app, "StandardStrings", 0, 5, 0, 0, "ctx3-tampered");
            fail |= check_invoke(ctx, asm_app, "TryFormatUtf8", 0, 5, 0, 0, "ctx3-tampered");
            (void)novaclr_destroy(ctx);
        }
    }

    free(app);
    free(rt);
    free(core);
    free(bad);

    if (fail) {
        fprintf(stderr, "FAIL dto_format_recovery\n");
        return 1;
    }
    printf("PASS dto_format_recovery: bare, missing-core/rt same-ctx recovery, batch, dup-core, tampered, stale-handle\n");
    return 0;
}
