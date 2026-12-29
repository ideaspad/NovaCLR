/* TASK-016 public C11 consumer, independent of the reference process. */
#ifdef _MSC_VER
#define _CRT_SECURE_NO_WARNINGS
#endif
#include "novaclr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "intrinsics failed at line %d: %s\n", __LINE__, #expr); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

enum { wrappers = 28, rows_per_wrapper = 64 };
static const int32_t sentinel = INT32_C(0x12345678);

struct row {
    char name[40];
    uint32_t count;
    int32_t args[3];
    char outcome[64];
    int32_t expected;
    char offset[16];
};

static uint64_t load(uint64_t context, const char *path) {
    FILE *file = fopen(path, "rb");
    CHECK(file && fseek(file, 0, SEEK_END) == 0);
    long size = ftell(file);
    CHECK(size > 0 && (uint64_t)size <= UINT32_MAX && fseek(file, 0, SEEK_SET) == 0);
    uint8_t *bytes = malloc((size_t)size);
    CHECK(bytes && fread(bytes, 1, (size_t)size, file) == (size_t)size);
    CHECK(fclose(file) == 0);
    uint64_t assembly = 0;
    CHECK(novaclr_load(context, bytes, (uint32_t)size, &assembly) == 0 && assembly);
    free(bytes);
    return assembly;
}

static uint64_t resolve(uint64_t context, uint64_t assembly, const char *name, uint32_t count) {
    static const char *const signatures[] = {"i32(i32)", "i32(i32,i32)", "i32(i32,i32,i32)"};
    CHECK(count >= 1 && count <= 3);
    uint64_t method = 0;
    CHECK(novaclr_resolve(context, assembly, "IntrinsicProbe", name, signatures[count - 1],
                          &method) == 0 && method);
    return method;
}

static void diagnostic_contains(const char *name, const char *offset, const char *reason) {
    char diagnostic[2048];
    uint32_t size = 0;
    CHECK(novaclr_diagnostic(diagnostic, sizeof diagnostic, &size) == 0 && size > 1);
    if (!strstr(diagnostic, name) || !strstr(diagnostic, offset) || !strstr(diagnostic, reason)) {
        fprintf(stderr, "expected %s %s %s, got %s\n", name, offset, reason, diagnostic);
        exit(EXIT_FAILURE);
    }
}

/* A missing CoreLib also yields status 5 for MathAbs. Keep the same
   dependencies in separate contexts for the real and altered callers. */
static uint64_t create_context(const char *facade, const char *core) {
    uint64_t context = 0;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0);
    load(context, facade);
    load(context, core);
    return context;
}

static void check_forged_scope(const char *path, const char *name, const char *facade, const char *core) {
    uint64_t context = create_context(facade, core);
    uint64_t method = resolve(context, load(context, path), name, 1);
    const int32_t arg = -17;
    int32_t result = sentinel;
    CHECK(novaclr_invoke_i32(context, method, &arg, 1, &result) == 5 && result == sentinel);
    diagnostic_contains(name, "IL_0001", "");
    CHECK(novaclr_destroy(context) == 0);
}

static struct row read_row(FILE *file) {
    char line[256];
    struct row row;
    CHECK(fgets(line, sizeof line, file) != NULL);
    CHECK(sscanf(line, "%39s %" SCNu32 " %" SCNd32 " %" SCNd32 " %" SCNd32
                 " %63s %" SCNd32 " %15s", row.name, &row.count, row.args, row.args + 1,
                 row.args + 2, row.outcome, &row.expected, row.offset) == 8);
    return row;
}

static void check_exception(uint64_t context, uint64_t method, const struct row *control,
                            const struct row *fault) {
    diagnostic_contains(fault->name, fault->offset, fault->outcome);
    /* Row 0 succeeds, but a fault in row 1 must prevent publishing either result. */
    int32_t args[6], results[2] = {sentinel, sentinel};
    size_t bytes = control->count * sizeof(int32_t);
    memcpy(args, control->args, bytes);
    memcpy(args + control->count, fault->args, bytes);
    CHECK(novaclr_invoke_i32_batch(context, method, args, control->count, 2, results) == 6);
    CHECK(results[0] == sentinel && results[1] == sentinel);
    diagnostic_contains(fault->name, fault->offset, fault->outcome);
    CHECK(novaclr_invoke_i32(context, method, control->args, control->count, results) == 0);
    CHECK(results[0] == control->expected);
}

static void compare(const char *path, const char *reference, const char *facade, const char *core) {
    uint64_t context = create_context(facade, core);
    uint64_t assembly = load(context, path);
    FILE *file = fopen(reference, "r");
    CHECK(file);
    uint64_t methods[wrappers];
    unsigned faults = 0;
    for (int i = 0; i < wrappers; ++i) {
        struct row control = read_row(file);
        CHECK(strcmp(control.outcome, "OK") == 0);
        methods[i] = resolve(context, assembly, control.name, control.count);
        for (int previous = 0; previous < i; ++previous) {
            CHECK(methods[i] != methods[previous]);
        }
        for (int j = 0; j < rows_per_wrapper; ++j) {
            struct row row = j ? read_row(file) : control;
            CHECK(row.count == control.count && strcmp(row.name, control.name) == 0);
            int32_t value = sentinel;
            int32_t status = novaclr_invoke_i32(context, methods[i], row.args, row.count, &value);
            int failed = strcmp(row.outcome, "OK") != 0;
            if (status != (failed ? 6 : 0) || value != (failed ? sentinel : row.expected)) {
                char diagnostic[2048];
                uint32_t size = 0;
                if (status && novaclr_diagnostic(diagnostic, sizeof diagnostic, &size) == 0 && size > 1)
                    fprintf(stderr, "diagnostic: %s\n", diagnostic);
                fprintf(stderr, "%s row %d expected %s %" PRId32 ", got status=%" PRId32
                        " value=%" PRId32 "\n", row.name, j, row.outcome, row.expected, status, value);
                exit(EXIT_FAILURE);
            }
            if (failed) {
                ++faults;
                check_exception(context, methods[i], &control, &row);
            }
        }
    }
    CHECK(fgetc(file) == EOF && feof(file) && !ferror(file));
    CHECK(fclose(file) == 0);
    CHECK(faults == 97);
    CHECK(novaclr_destroy(context) == 0);
    printf("NovaCLR intrinsics %d wrappers %d rows %u exceptions, two forged scopes rejected\n",
           wrappers, wrappers * rows_per_wrapper, faults);
}

/* Int32.IsPow2 now needs both framework images. Keep the distinct UInt32
   BitOperations overload available while a missing dependency is supplied. */
static void check_pow2_recovery(const char *path, const char *first, const char *second) {
    uint64_t context = 0;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0);
    const uint64_t assembly = load(context, path);
    const uint64_t integer = resolve(context, assembly, "IntIsPow2", 1);
    const uint64_t bits = resolve(context, assembly, "BitIsPow2", 1);
    const int32_t inputs[] = {INT32_MIN, 1 << 30, 0, -1};
    int32_t output[4] = {sentinel, sentinel, sentinel, sentinel};
    for (int step = 0; step < 2; ++step) {
        int32_t result = sentinel;
        CHECK(novaclr_invoke_i32(context, integer, inputs, 1, &result) == 5 && result == sentinel);
        CHECK(novaclr_invoke_i32_batch(context, integer, inputs, 1, 4, output) == 5);
        for (int k = 0; k < 4; ++k) CHECK(output[k] == sentinel);
        CHECK(novaclr_invoke_i32(context, bits, inputs, 1, &result) == 0 && result == 1);
        load(context, step == 0 ? first : second);
    }
    CHECK(novaclr_invoke_i32_batch(context, integer, inputs, 1, 4, output) == 0);
    CHECK(output[0] == 0 && output[1] == 1 && output[2] == 0 && output[3] == 0);
    CHECK(novaclr_invoke_i32(context, bits, inputs, 1, output) == 0 && output[0] == 1);
    CHECK(novaclr_destroy(context) == 0);
}

int main(int argc, char **argv) {
    CHECK(argc == 7 && novaclr_abi_version() == NOVACLR_ABI_V1);
    check_forged_scope(argv[3], "MathAbs", argv[5], argv[6]);
    check_forged_scope(argv[4], "ReverseSigned", argv[5], argv[6]);
    check_pow2_recovery(argv[1], argv[5], argv[6]);
    check_pow2_recovery(argv[1], argv[6], argv[5]);
    compare(argv[1], argv[2], argv[5], argv[6]);
    return 0;
}
