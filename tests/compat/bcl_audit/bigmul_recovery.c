/* Run after bigmul_out.py --phase removed. Pass BigMulOut.dll,
 * System.Runtime.dll, System.Private.CoreLib.dll, oracle.tsv and sites.tsv.
 * The same resolved handles span failed calls, dependency loads and duplicates. */
#define _CRT_SECURE_NO_WARNINGS
#include <novaclr.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { words = 12, cases = words + 1, rows = 5 };
static const int32_t inputs[rows] = {0, 1, -1, INT32_MIN, INT32_MAX};
static uint64_t context;
static const char *stage = "inputs", *name = "-";
static unsigned accepted, denied;

typedef struct {
    char method[32], token[9], offset[8];
    int32_t expected[rows];
    uint64_t handle;
} Case;

static void fail(int line, const char *condition) {
    char message[1024] = {0};
    uint32_t needed = 0;
    (void)novaclr_diagnostic(message, sizeof(message), &needed);
    fprintf(stderr, "FAIL %d %s %s %s diagnostic=%s\n", line, stage, name, condition, message);
    exit(1);
}
#define CHECK(expr) do { if (!(expr)) fail(__LINE__, #expr); } while (0)

/* Join the independent .NET rows to their actual MemberRefs, including
 * the signed control, before opening the runtime. */
static void read_cases(Case *samples, const char *oracle, const char *sites) {
    FILE *values = fopen(oracle, "r"), *meta = fopen(sites, "r");
    const char *groups[] = {"Boundary", "Carry", "Alias"};
    CHECK(values && meta);
    for (int i = 0; i < cases; ++i) {
        Case *c = &samples[i];
        char site[32], raw[9], target[9], signature[15], expected[32] = "SignedOut";
        if (i < words) {
            CHECK(snprintf(expected, sizeof(expected), "%sWord%d", groups[i / 4], i % 4) > 0);
        }
        CHECK(fscanf(values, " Entry %31s", c->method) == 1 && strcmp(c->method, expected) == 0);
        for (int j = 0; j < rows; ++j) {
            CHECK(fscanf(values, "%" SCNd32, &c->expected[j]) == 1);
        }
        CHECK(fscanf(meta, "%31s%8s%7s%8s%8s%14s", site, c->token, c->offset, raw, target, signature) == 6);
        CHECK(strcmp(site, c->method) == 0 && strncmp(raw, "0A", 2) == 0);
        CHECK(strcmp(target, i == words ? "0600063F" : "0600063E") == 0);
        CHECK(strcmp(signature, i == words ? "00030A0A0A100A" : "00030B0B0B100B") == 0);
    }
    char extra;
    CHECK(fscanf(values, " %c", &extra) == EOF && feof(values));
    CHECK(fscanf(meta, " %c", &extra) == EOF && feof(meta));
    CHECK(fclose(values) == 0 && fclose(meta) == 0);
}

static uint64_t load_image(const char *path) {
    FILE *file = fopen(path, "rb");
    CHECK(file && fseek(file, 0, SEEK_END) == 0);
    long length = ftell(file);
    CHECK(length > 0 && length <= 64 * 1024 * 1024 && fseek(file, 0, SEEK_SET) == 0);
    uint8_t *data = malloc((size_t)length);
    CHECK(data && fread(data, 1, (size_t)length, file) == (size_t)length);
    CHECK(fclose(file) == 0);
    uint64_t image = 0;
    CHECK(novaclr_load(context, data, (uint32_t)length, &image) == 0 && image);
    free(data);
    return image;
}

static void diagnostic(const Case *c, int batch, const char *reason) {
    char actual[1024], expected[512];
    uint32_t size = 0;
    int n = snprintf(expected, sizeof(expected), "invoke: %s0x%s %s: %s [BigMulOut.dll!Entry.%s]",
                     batch ? "row=0 " : "", c->token, c->offset, reason, name);
    CHECK(n > 0 && (size_t)n < sizeof(expected));
    CHECK(novaclr_diagnostic(actual, sizeof(actual), &size) == 0);
    CHECK(size == (uint32_t)n + 1 && memcmp(actual, expected, size) == 0);
}

static void exercise(const Case *c, const char *reason) {
    int32_t status = reason ? 5 : 0;
    for (int i = 0; i < rows; ++i) {
        int32_t sentinel = c->expected[i] == INT32_MIN ? INT32_MAX : INT32_MIN;
        int32_t value = sentinel;
        CHECK(novaclr_invoke_i32(context, c->handle, &inputs[i], 1, &value) == status);
        if (reason) diagnostic(c, 0, reason);
        CHECK(value == (reason ? sentinel : c->expected[i]));
    }
    /* The output overlaps four unread inputs. Failure must preserve every byte. */
    int32_t buffer[rows + 3] = {0x13572468, 0, 0, 0, 0, 0, 0x43211234, 0x24681357};
    int32_t expected[rows + 3];
    memcpy(buffer + 1, inputs, sizeof(inputs));
    memcpy(expected, buffer, sizeof(buffer));
    if (!reason) memcpy(expected + 2, c->expected, sizeof(c->expected));
    CHECK(novaclr_invoke_i32_batch(context, c->handle, buffer + 1, 1, rows, buffer + 2) == status);
    if (reason) diagnostic(c, 1, reason);
    CHECK(memcmp(buffer, expected, sizeof(buffer)) == 0);
    if (reason) denied += rows + 1;
    else accepted += rows + 1;
}

int main(int argc, char **argv) {
    Case samples[cases] = {0};
    CHECK(argc == 6 && novaclr_abi_version() == NOVACLR_ABI_V1);
    read_cases(samples, argv[4], argv[5]);
    for (int order = 0; order < 2; ++order) {
        context = 0;
        CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context);
        uint64_t image = load_image(argv[1]), first = 0;
        for (int k = 0; k < cases; ++k) {
            name = samples[k].method;
            uint64_t handle = 0;
            CHECK(novaclr_resolve(context, image, "Entry", name, "i32(i32)", &handle) == 0 && handle);
            if (order) {
                int32_t value = 123;
                CHECK(novaclr_invoke_i32(context, samples[k].handle, inputs, 1, &value) == 2 && value == 123);
            }
            samples[k].handle = handle;
        }
        const char *steps[] = {"bare", order ? "core-only" : "facade-only", "recovered",
                               order ? "duplicate-core" : "duplicate-facade"};
        const char *reasons[] = {"unbound external method",
                                 order ? "unbound external method" : "assembly: missing identity",
                                 NULL, "assembly: ambiguous identity"};
        for (int step = 0; step < 4; ++step) {
            stage = steps[step];
            if (step == 1) first = load_image(argv[2 + order]);
            if (step == 2) (void)load_image(argv[3 - order]);
            if (step == 3) CHECK(load_image(argv[2 + order]) != first);
            for (int k = 0; k < cases; ++k) {
                name = samples[k].method;
                exercise(&samples[k], k == words ? NULL : reasons[step]);
                uint64_t current = 0;
                CHECK(novaclr_resolve(context, image, "Entry", name, "i32(i32)", &current) == 0);
                CHECK(current == samples[k].handle);
            }
            printf("PASS order=%d stage=%s unsigned_status=%d signed_status=0\n",
                   order, stage, reasons[step] ? 5 : 0);
        }
        CHECK(novaclr_destroy(context) == 0);
    }
    printf("PASS accepted_calls=%u rejected_calls=%u stale_handles=%d\n", accepted, denied, cases);
    return 0;
}
