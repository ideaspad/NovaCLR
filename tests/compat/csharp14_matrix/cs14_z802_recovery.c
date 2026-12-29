#include "novaclr.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void diag(char* buf, uint32_t cap) {
    uint32_t needed = 0;
    buf[0] = '\0';
    (void)novaclr_diagnostic(buf, cap, &needed);
}

static uint8_t* load_bytes(const char* path, uint32_t* out_size) {
    FILE* f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "open failed: %s\n", path);
        exit(2);
    }
    if (fseek(f, 0, SEEK_END) != 0) exit(2);
    long len = ftell(f);
    if (len <= 0) exit(2);
    if (fseek(f, 0, SEEK_SET) != 0) exit(2);
    uint8_t* buf = (uint8_t*)malloc((size_t)len);
    if (!buf) exit(2);
    if (fread(buf, 1, (size_t)len, f) != (size_t)len) exit(2);
    fclose(f);
    *out_size = (uint32_t)len;
    return buf;
}

static uint64_t load_asm(uint64_t ctx, const char* path) {
    uint32_t sz = 0;
    uint8_t* bytes = load_bytes(path, &sz);
    uint64_t a = 0;
    int32_t rc = novaclr_load(ctx, bytes, sz, &a);
    free(bytes);
    if (rc != 0 || !a) {
        char msg[256];
        diag(msg, sizeof(msg));
        fprintf(stderr, "novaclr_load failed on %s: rc=%d msg=%s\n", path, rc, msg);
        exit(3);
    }
    return a;
}

typedef struct {
    const char* name;
    int32_t expected[5];
    uint64_t handle;
} Entry;

static void check_entries(uint64_t ctx, const Entry* entries, size_t count, const char* phase) {
    static const int32_t inputs[5] = { 0, 1, -1, (-2147483647 - 1), 2147483647 };
    char msg[256];
    for (size_t i = 0; i < count; ++i) {
        for (int k = 0; k < 5; ++k) {
            int32_t out = -123456789;
            int32_t rc = novaclr_invoke_i32(ctx, entries[i].handle, &inputs[k], 1, &out);
            if (rc != 0 || out != entries[i].expected[k]) {
                diag(msg, sizeof(msg));
                fprintf(stderr, "[%s] single FAIL %s(%d): rc=%d actual=%d expected=%d msg=%s\n",
                        phase, entries[i].name, inputs[k], rc, out, entries[i].expected[k], msg);
                exit(4);
            }
        }
        int32_t batch_out[5] = { -111, -222, -333, -444, -555 };
        int32_t rc = novaclr_invoke_i32_batch(ctx, entries[i].handle, inputs, 1, 5, batch_out);
        if (rc != 0) {
            diag(msg, sizeof(msg));
            fprintf(stderr, "[%s] batch FAIL %s: rc=%d msg=%s\n", phase, entries[i].name, rc, msg);
            exit(4);
        }
        for (int k = 0; k < 5; ++k) {
            if (batch_out[k] != entries[i].expected[k]) {
                fprintf(stderr, "[%s] batch mismatch %s[%d]: actual=%d expected=%d\n",
                        phase, entries[i].name, k, batch_out[k], entries[i].expected[k]);
                exit(4);
            }
        }
    }
}

static void check_refusal(uint64_t ctx, const char* bad_dll, const char* type_name,
                          const char* method_name, const char* label) {
    uint32_t sz = 0;
    uint8_t* bytes = load_bytes(bad_dll, &sz);
    uint64_t bad_asm = 0;
    char msg[256];
    int32_t rc = novaclr_load(ctx, bytes, sz, &bad_asm);
    free(bytes);
    if (rc != 0) {
        diag(msg, sizeof(msg));
        if (bad_asm != 0) {
            fprintf(stderr, "[refusal:%s] published handle on load failure\n", label);
            exit(5);
        }
        printf("REFUSAL_OK %s stage=load status=%d msg=%s\n", label, rc, msg);
        return;
    }
    uint64_t bad_m = 0;
    rc = novaclr_resolve(ctx, bad_asm, type_name, method_name, "i32(i32)", &bad_m);
    if (rc != 0) {
        diag(msg, sizeof(msg));
        if (bad_m != 0) {
            fprintf(stderr, "[refusal:%s] published handle on resolve failure\n", label);
            exit(5);
        }
        printf("REFUSAL_OK %s stage=resolve status=%d msg=%s\n", label, rc, msg);
        return;
    }
    const int32_t sentinel = 0x13572468;
    int32_t out = sentinel;
    int32_t arg = 1;
    rc = novaclr_invoke_i32(ctx, bad_m, &arg, 1, &out);
    diag(msg, sizeof(msg));
    if (rc == 0 || out != sentinel) {
        fprintf(stderr, "[refusal:%s] invoke rc=%d out=0x%x sentinel=0x%x msg=%s\n",
                label, rc, (unsigned)out, (unsigned)sentinel, msg);
        exit(5);
    }
    static const int32_t batch_in[5] = { 0, 1, -1, (-2147483647 - 1), 2147483647 };
    int32_t batch_out[5] = { sentinel, sentinel, sentinel, sentinel, sentinel };
    int32_t brc = novaclr_invoke_i32_batch(ctx, bad_m, batch_in, 1, 5, batch_out);
    if (brc != rc) {
        fprintf(stderr, "[refusal:%s] batch rc=%d != single rc=%d\n", label, brc, rc);
        exit(5);
    }
    for (int k = 0; k < 5; ++k) {
        if (batch_out[k] != sentinel) {
            fprintf(stderr, "[refusal:%s] batch sentinel clobbered at %d: 0x%x\n",
                    label, k, (unsigned)batch_out[k]);
            exit(5);
        }
    }
    printf("REFUSAL_OK %s stage=invoke status=%d msg=%s\n", label, rc, msg);
}

int main(int argc, char** argv) {
    if (argc < 10) {
        fprintf(stderr, "usage: cs14_z802_recovery core rt mem good_dll cases_tsv mut1 mut2 mut3 mut4\n");
        return 1;
    }
    if (novaclr_abi_version() != NOVACLR_ABI_V1) {
        fprintf(stderr, "unexpected ABI version %u\n", novaclr_abi_version());
        return 1;
    }

    Entry entries[32];
    size_t nentries = 0;
    char names_buf[32][96];
    {
        FILE* f = fopen(argv[5], "r");
        if (!f) { fprintf(stderr, "cannot open %s\n", argv[5]); return 2; }
        char line[512];
        while (fgets(line, sizeof(line), f)) {
            char type[64], method[96];
            long long e[5] = { 0, 0, 0, 0, 0 };
            if (sscanf(line, "%63[^\t]\t%95[^\t]\t%lld\t%lld\t%lld\t%lld\t%lld",
                       type, method, &e[0], &e[1], &e[2], &e[3], &e[4]) != 7) continue;
            if (nentries >= 32) break;
            strncpy(names_buf[nentries], method, sizeof(names_buf[nentries]) - 1);
            names_buf[nentries][sizeof(names_buf[nentries]) - 1] = '\0';
            entries[nentries].name = names_buf[nentries];
            entries[nentries].handle = 0;
            for (int k = 0; k < 5; ++k) entries[nentries].expected[k] = (int32_t)e[k];
            ++nentries;
        }
        fclose(f);
    }
    if (nentries == 0) { fprintf(stderr, "no entries loaded\n"); return 2; }

    uint64_t ctx = 0;
    char msg[256];
    if (novaclr_create(NOVACLR_ABI_V1, &ctx) != 0 || !ctx) {
        diag(msg, sizeof(msg));
        fprintf(stderr, "novaclr_create failed: %s\n", msg);
        return 3;
    }

    (void)load_asm(ctx, argv[1]);
    (void)load_asm(ctx, argv[2]);
    (void)load_asm(ctx, argv[3]);
    uint64_t good_asm = load_asm(ctx, argv[4]);

    for (size_t i = 0; i < nentries; ++i) {
        int32_t rc = novaclr_resolve(ctx, good_asm, "CSharp14Matrix", entries[i].name, "i32(i32)",
                                     &entries[i].handle);
        if (rc != 0 || !entries[i].handle) {
            diag(msg, sizeof(msg));
            fprintf(stderr, "resolve %s failed: rc=%d msg=%s\n", entries[i].name, rc, msg);
            return 3;
        }
    }

    check_entries(ctx, entries, nentries, "baseline");
    printf("PHASE_OK baseline methods=%zu rows=%zu\n", nentries, nentries * 5);

    check_refusal(ctx, argv[6], "CSharp14Matrix", "ParamsSpanIntFull", "tampered_inline_elemref");
    check_entries(ctx, entries, nentries, "recovery_after_mut1");

    check_refusal(ctx, argv[7], "CSharp14Matrix", "ParamsSpanIntFull", "tampered_inline_asrospan");
    check_entries(ctx, entries, nentries, "recovery_after_mut2");

    check_refusal(ctx, argv[8], "CSharp14Matrix", "NullCondArraysAndExceptions", "tampered_string_ldelema");
    check_entries(ctx, entries, nentries, "recovery_after_mut3");

    check_refusal(ctx, argv[9], "CSharp14Matrix", "LambdaModifiersStructAndRef", "tampered_readonly_string_write");
    check_entries(ctx, entries, nentries, "recovery_after_mut4");

    printf("PHASE_OK same_context_recovery_all_4_refusals methods=%zu rows=%zu\n", nentries, nentries * 5);

    uint64_t ctx2 = 0;
    int32_t second_rc = novaclr_create(NOVACLR_ABI_V1, &ctx2);
    if (second_rc == 0 || ctx2 != 0) {
        fprintf(stderr, "second simultaneous context accepted: rc=%d ctx2=%llu\n",
                second_rc, (unsigned long long)ctx2);
        return 6;
    }
    diag(msg, sizeof(msg));
    printf("REFUSAL_OK second_context_slot status=%d msg=%s\n", second_rc, msg);

    if (novaclr_destroy(ctx) != 0) return 7;
    if (novaclr_create(NOVACLR_ABI_V1, &ctx2) != 0 || !ctx2) return 6;
    int32_t stale_out = 0x55AA55AA;
    int32_t arg = 0;
    int32_t stale_rc = novaclr_invoke_i32(ctx2, entries[0].handle, &arg, 1, &stale_out);
    diag(msg, sizeof(msg));
    if (stale_rc == 0 || stale_out != 0x55AA55AA) {
        fprintf(stderr, "cross-context stale handle accepted: rc=%d out=0x%x\n", stale_rc, (unsigned)stale_out);
        return 6;
    }
    printf("REFUSAL_OK cross_context_stale_handle status=%d msg=%s\n", stale_rc, msg);

    if (novaclr_destroy(ctx2) != 0) return 7;
    printf("CS14_Z802_RECOVERY_PASS\n");
    return 0;
}
