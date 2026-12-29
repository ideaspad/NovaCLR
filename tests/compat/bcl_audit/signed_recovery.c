/* Reuse the signed_cases.py fixture. Inputs are SignedClient, System.Runtime,
 * CoreLib, the genuine SignedBridge and its wrong-signature peer, in that order. */
#define _CRT_SECURE_NO_WARNINGS
#include <novaclr.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t context;
static unsigned checks, accepted, rejected;
static const char *step;
static const char *entry;

static void failed(const char *what, int line) {
    char message[1024] = {0};
    uint32_t length = 0;
    (void)novaclr_diagnostic(message, sizeof(message), &length);
    fprintf(stderr, "FAIL line=%d step=%s method=%s expr=%s diagnostic=%s\n",
            line, step, entry, what, message);
    exit(1);
}

#define CHECK(expr) do { ++checks; if (!(expr)) failed(#expr, __LINE__); } while (0)

static uint64_t load_image(const char *path) {
    FILE *file = fopen(path, "rb");
    CHECK(file && fseek(file, 0, SEEK_END) == 0);
    const long size = ftell(file);
    CHECK(size > 0 && size <= 64 * 1024 * 1024 && fseek(file, 0, SEEK_SET) == 0);
    uint8_t *data = malloc((size_t)size);
    CHECK(data && fread(data, 1, (size_t)size, file) == (size_t)size);
    CHECK(fclose(file) == 0);
    uint64_t image = 0;
    CHECK(novaclr_load(context, data, (uint32_t)size, &image) == 0 && image);
    free(data);
    return image;
}

/* Tokens and offsets come from sites.tsv. Check -0, infinities, quiet and
 * signaling NaNs, their signs and payloads. Each 64-bit word is observed. */
enum { rows = 5, methods = 5 };
static const int32_t inputs[rows] = {0, 1, -1, INT32_MIN, INT32_MAX};
static const struct {
    const char *suffix, *direct, *foreign;
    int32_t values[rows];
} cases[methods] = {
    {"NegativeS_0_0", "06000001 IL_0031", "06000002 IL_0031", {0, 1, 0, 1, 0}},
    {"NegativeD_0_0", "06000015 IL_003F", "06000016 IL_003F", {0, 1, 0, 1, 0}},
    {"BitsS_1_0", "0600002D IL_0039", "0600002E IL_0039", {2143363909, -3840119, 2139095041, -8314043, -2147483647}},
    {"BitsD_1_0", "06000045 IL_004D", "06000047 IL_004D", {-559038737, -1985229329, 1, 1985229328, 1}},
    {"BitsD_1_1", "06000046 IL_004D", "06000048 IL_004D", {2146959360, -261853, 2146435072, -786432, INT32_MIN}}
};
static uint64_t caller, handles[2][methods];
static char names[2][methods][64];

static uint64_t resolve(void) {
    uint64_t handle = 0;
    CHECK(novaclr_resolve(context, caller, "Entry", entry, "i32(i32)", &handle) == 0 && handle);
    return handle;
}

static void start(const char *path) {
    context = 0;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context);
    caller = load_image(path);
    for (int i = 0; i < 2; ++i) {
        for (int k = 0; k < methods; ++k) {
            const int size = snprintf(names[i][k], sizeof(names[i][k]), "%s_%s",
                                      i ? "Foreign" : "Direct", cases[k].suffix);
            CHECK(size > 0 && (size_t)size < sizeof(names[i][k]));
            entry = names[i][k];
            handles[i][k] = resolve();
        }
    }
}

static void diagnostic(int batch, const char *place, const char *reason) {
    char want[512], got[1024];
    uint32_t length = 0;
    const int size = snprintf(want, sizeof(want), "invoke: %s0x%s: %s [SignedClient.dll!Entry.%s]",
                              batch ? "row=0 " : "", place, reason, entry);
    CHECK(size > 0 && (size_t)size < sizeof(want));
    CHECK(novaclr_diagnostic(got, sizeof(got), &length) == 0);
    CHECK(length == (uint32_t)size + 1 && memcmp(got, want, length) == 0);
}

/* Invoke the same handles acquired before any dependency was loaded. Probe
 * both separate result buffers and in-place batch publication on failure. */
static void exercise(const char *label, int foreign, const char *reason) {
    step = label;
    for (int k = 0; k < methods; ++k) {
        const char *place = foreign ? cases[k].foreign : cases[k].direct;
        const uint64_t method = handles[foreign][k];
        entry = names[foreign][k];
        const int32_t expected = reason ? 5 : 0;
        for (int i = 0; i < rows; ++i) {
            const int32_t sentinel = cases[k].values[i] == INT32_MIN ? INT32_MAX : INT32_MIN;
            int32_t result[3] = {0x13572468, sentinel, 0x24681357};
            CHECK(novaclr_invoke_i32(context, method, &inputs[i], 1, result + 1) == expected);
            CHECK(result[0] == 0x13572468 && result[2] == 0x24681357);
            CHECK(result[1] == (reason ? sentinel : cases[k].values[i]));
            if (reason) {
                diagnostic(0, place, reason);
            }
        }
        int32_t batch[rows + 2] = {0x13572468, 0, 0, 0, 0, 0, 0x24681357};
        memcpy(batch + 1, inputs, sizeof(inputs));
        CHECK(novaclr_invoke_i32_batch(context, method, batch + 1, 1, rows, batch + 1) == expected);
        CHECK(batch[0] == 0x13572468 && batch[rows + 1] == 0x24681357);
        CHECK(memcmp(batch + 1, reason ? inputs : cases[k].values, sizeof(inputs)) == 0);
        if (reason) {
            diagnostic(1, place, reason);
            rejected += rows + 1;
        } else {
            accepted += rows + 1;
        }
        CHECK(resolve() == method);
    }
    printf("PASS %s %s status=%d singles=%d batches=%d\n", label, foreign ? "via" : "direct",
           reason ? 5 : 0, methods * rows, methods);
}

int main(int argc, char **argv) {
    const char *unbound = "unbound external method";
    const char *ambiguous = "assembly: ambiguous identity";
    step = "initial";
    entry = "-";
    CHECK(argc == 6 && novaclr_abi_version() == NOVACLR_ABI_V1);
    uint64_t retired = 0;
    for (int i = 0; i < 2; ++i) {
        start(argv[1]);
        exercise("missing-both", 0, unbound);
        const uint64_t first = load_image(argv[2 + i]);
        exercise(i ? "core-only" : "facade-only", 0, i ? unbound : "assembly: missing identity");
        (void)load_image(argv[3 - i]);
        exercise("recovered", 0, NULL);
        exercise("no-bridge", 1, unbound);
        (void)load_image(argv[4]);
        exercise("bridge-recovered", 1, NULL);
        exercise("after-bridge", 0, NULL);
        CHECK(load_image(argv[2 + i]) != first);
        exercise(i ? "duplicate-core" : "duplicate-facade", 0, ambiguous);
        exercise(i ? "duplicate-core" : "duplicate-facade", 1, ambiguous);
        retired = handles[0][0];
        CHECK(novaclr_destroy(context) == 0);
    }
    start(argv[1]);
    int32_t result = 12345678;
    CHECK(novaclr_invoke_i32(context, retired, inputs, 1, &result) == 2 && result == 12345678);
    (void)load_image(argv[2]);
    (void)load_image(argv[3]);
    (void)load_image(argv[5]);
    exercise("mismatch", 1, "missing managed method signature");
    exercise("mismatch", 0, NULL);
    (void)load_image(argv[4]);
    exercise("duplicate-bridge", 1, ambiguous);
    exercise("duplicate-bridge", 0, NULL);
    CHECK(novaclr_destroy(context) == 0);
    start(argv[1]);
    (void)load_image(argv[4]);
    exercise("bridge-only", 1, "assembly: missing identity");
    (void)load_image(argv[3]);
    (void)load_image(argv[2]);
    exercise("fresh", 1, NULL);
    exercise("fresh", 0, NULL);
    CHECK(novaclr_destroy(context) == 0);
    printf("PASS checks=%u accepted_calls=%u rejected_calls=%u stale_handle=1\n", checks, accepted, rejected);
    return 0;
}
