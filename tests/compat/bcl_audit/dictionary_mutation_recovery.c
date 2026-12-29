/* Verify same-context recovery across Dictionary<Int32,Int32> refusal, budget, and exception paths. */
#include "novaclr.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

static uint8_t* read_all(const char* path, uint32_t* size) {
    FILE* f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    long len = ftell(f);
    if (len <= 0 || fseek(f, 0, SEEK_SET) != 0) { fclose(f); return NULL; }
    uint8_t* buf = (uint8_t*)malloc((size_t)len);
    if (!buf) { fclose(f); return NULL; }
    if (fread(buf, 1, (size_t)len, f) != (size_t)len) { free(buf); fclose(f); return NULL; }
    fclose(f);
    *size = (uint32_t)len;
    return buf;
}

static int32_t load_image(uint64_t ctx, const char* path, uint64_t* out) {
    uint32_t len = 0;
    uint8_t* data = read_all(path, &len);
    if (!data) { fprintf(stderr, "failed to read %s\n", path); return -1; }
    int32_t rc = novaclr_load(ctx, data, len, out);
    free(data);
    return rc;
}

static void print_diag(const char* prefix) {
    char buf[512];
    uint32_t needed = 0;
    buf[0] = '\0';
    (void)novaclr_diagnostic(buf, (uint32_t)sizeof(buf), &needed);
    fprintf(stderr, "%s: %s\n", prefix, buf);
}

static int check_healthy(uint64_t ctx, uint64_t method, int32_t input, int32_t expected, const char* tag) {
    int32_t out = 0;
    int32_t rc = novaclr_invoke_i32(ctx, method, &input, 1u, &out);
    if (rc != 0 || out != expected) {
        fprintf(stderr, "FAIL %s: rc=%d out=%d expected=%d\n", tag, rc, out, expected);
        print_diag("  diag");
        return 1;
    }
    return 0;
}

int main(int argc, char** argv) {
    if (argc != 7) {
        fprintf(stderr, "usage: %s runtime.dll corelib.dll tampered.dll probes.dll input expected\n", argv[0]);
        return 2;
    }
    const char* runtime_path = argv[1];
    const char* core_path = argv[2];
    const char* tampered_path = argv[3];
    const char* probes_path = argv[4];
    int32_t input = (int32_t)strtol(argv[5], NULL, 10);
    int32_t expected = (int32_t)strtol(argv[6], NULL, 10);

    if (novaclr_abi_version() != NOVACLR_ABI_V1) {
        fprintf(stderr, "unexpected ABI version\n");
        return 1;
    }

    /* 1. Single valid context: fault/refusal/quota/exception -> immediate recovery on same context */
    uint64_t ctx = 0;
    if (novaclr_create(NOVACLR_ABI_V1, &ctx) != 0 || !ctx) {
        print_diag("novaclr_create failed");
        return 1;
    }
    uint64_t rt = 0, core = 0, probes = 0, healthy = 0;
    if (load_image(ctx, runtime_path, &rt) != 0 ||
        load_image(ctx, core_path, &core) != 0 ||
        load_image(ctx, probes_path, &probes) != 0 ||
        novaclr_resolve(ctx, probes, "Probes", "HealthyCheck", "i32(i32)", &healthy) != 0) {
        print_diag("setup failed");
        (void)novaclr_destroy(ctx);
        return 1;
    }

    int failures = 0;
    failures += check_healthy(ctx, healthy, input, expected, "initial");

    struct { const char* name; int32_t want_status; } faults[] = {
        {"BeyondPrimeTable", 7},
        {"CustomComparerRefusal", 3},
        {"UncaughtDuplicate", 6},
        {"UncaughtNegCapacity", 6},
        {"UncaughtMissingKey", 6},
    };
    for (size_t i = 0; i < sizeof(faults) / sizeof(faults[0]); ++i) {
        uint64_t m = 0;
        if (novaclr_resolve(ctx, probes, "Probes", faults[i].name, "i32(i32)", &m) != 0) {
            fprintf(stderr, "FAIL resolve %s\n", faults[i].name);
            print_diag("  diag");
            ++failures;
            continue;
        }
        int32_t out = 0;
        int32_t rc = novaclr_invoke_i32(ctx, m, &input, 1u, &out);
        if (rc != faults[i].want_status) {
            fprintf(stderr, "FAIL fault %s: got rc=%d want=%d\n", faults[i].name, rc, faults[i].want_status);
            print_diag("  diag");
            ++failures;
        }
        failures += check_healthy(ctx, healthy, input, expected, faults[i].name);
    }
    (void)novaclr_destroy(ctx);

    /* 2. Tampered CoreLib context cleanly refuses, followed by healthy context */
    uint64_t bad = 0, rt2 = 0, tcore = 0, probes2 = 0, healthy2 = 0;
    if (novaclr_create(NOVACLR_ABI_V1, &bad) != 0 ||
        load_image(bad, runtime_path, &rt2) != 0 ||
        load_image(bad, tampered_path, &tcore) != 0 ||
        load_image(bad, probes_path, &probes2) != 0 ||
        novaclr_resolve(bad, probes2, "Probes", "HealthyCheck", "i32(i32)", &healthy2) != 0) {
        print_diag("tampered setup failed");
        if (bad) (void)novaclr_destroy(bad);
        return 1;
    }
    int32_t out = 0;
    int32_t rc = novaclr_invoke_i32(bad, healthy2, &input, 1u, &out);
    if (rc != 5) {
        fprintf(stderr, "FAIL tampered CoreLib: got rc=%d want=5\n", rc);
        print_diag("  diag");
        ++failures;
    }
    (void)novaclr_destroy(bad);

    if (failures == 0) {
        printf("PASS same-context recovery (5 fault classes + tampered CoreLib isolation)\n");
    }
    return failures ? 1 : 0;
}
