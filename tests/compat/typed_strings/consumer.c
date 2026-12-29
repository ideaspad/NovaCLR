/* TASK-032. Read only a standard DLL and the independent .NET oracle rows. */
#ifdef _MSC_VER
#define _CRT_SECURE_NO_WARNINGS
#endif
#include "novaclr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const int32_t sentinel = INT32_C(0x4e6f7661);

static void fail(int line, const char *condition) {
    char diagnostic[2048] = {0};
    uint32_t needed = 0;
    (void)novaclr_diagnostic(diagnostic, sizeof diagnostic, &needed);
    fprintf(stderr, "typed_strings line %d: %s (%s)\n", line, condition, diagnostic);
    exit(EXIT_FAILURE);
}

#define CHECK(expr) do { if (!(expr)) fail(__LINE__, #expr); } while (0)

struct row {
    char name[32];
    int32_t args[2];
    char outcome[64];
    int32_t expected;
    char offset[16];
};

static uint64_t load(uint64_t context, const char *path) {
    FILE *file = fopen(path, "rb");
    CHECK(file && fseek(file, 0, SEEK_END) == 0);
    long length = ftell(file);
    CHECK(length > 0 && (uint64_t)length <= UINT32_MAX && fseek(file, 0, SEEK_SET) == 0);
    uint8_t *data = malloc((size_t)length);
    CHECK(data && fread(data, 1, (size_t)length, file) == (size_t)length);
    CHECK(fclose(file) == 0);
    uint64_t assembly = 0;
    CHECK(novaclr_load(context, data, (uint32_t)length, &assembly) == 0 && assembly);
    free(data);
    return assembly;
}

static struct row read_row(FILE *input, const char *name) {
    char line[256];
    struct row row;
    CHECK(fgets(line, sizeof line, input));
    CHECK(sscanf(line, "%31s %" SCNd32 " %" SCNd32 " %63s %" SCNd32 " %15s",
                 row.name, row.args, row.args + 1, row.outcome, &row.expected, row.offset) == 6);
    CHECK(strcmp(row.name, name) == 0);
    return row;
}

static void check_fault(const struct row *row, int batch) {
    char diagnostic[2048];
    uint32_t needed = 0;
    CHECK(novaclr_diagnostic(diagnostic, sizeof diagnostic, &needed) == 0 && needed > 1);
    CHECK(strstr(diagnostic, row->name));
    CHECK(strstr(diagnostic, row->offset));
    CHECK(strstr(diagnostic, row->outcome));
    if (batch) {
        CHECK(strstr(diagnostic, "row=1 "));
    }
}

static unsigned compare(FILE *input, uint64_t context, uint64_t assembly,
                        const char *name, uint32_t count, unsigned rows) {
    const char *signature = count == 1 ? "i32(i32)" : "i32(i32,i32)";
    uint64_t method = 0;
    CHECK(novaclr_resolve(context, assembly, "Strings", name, signature, &method) == 0 && method);
    unsigned faults = 0;
    struct row control = {0};
    for (unsigned i = 0; i < rows; ++i) {
        const struct row row = read_row(input, name);
        int32_t value = sentinel;
        const int32_t status = novaclr_invoke_i32(context, method, row.args, count, &value);
        const int success = strcmp(row.outcome, "OK") == 0;
        if (i == 0) {
            CHECK(success);
            control = row;
        }
        if (status != (success ? 0 : 6) || value != (success ? row.expected : sentinel)) {
            fprintf(stderr, "%s(%" PRId32 ",%" PRId32 ") expected %s %" PRId32
                    ", got status=%" PRId32 " value=%" PRId32 "\n", name, row.args[0],
                    row.args[1], row.outcome, row.expected, status, value);
            fail(__LINE__, "differential");
        }
        if (!success) {
            CHECK(strcmp(row.outcome, "System.NullReferenceException") == 0 ||
                  strcmp(row.outcome, "System.IndexOutOfRangeException") == 0);
            check_fault(&row, 0);
            ++faults;
        }

        int32_t args[4], results[2] = {sentinel, sentinel};
        const size_t bytes = count * sizeof(int32_t);
        memcpy(args, control.args, bytes);
        memcpy(args + count, row.args, bytes);
        const int32_t batch = novaclr_invoke_i32_batch(context, method, args, count, 2, results);
        if (success) {
            CHECK(batch == 0 && results[0] == control.expected && results[1] == row.expected);
        } else {
            CHECK(batch == 6 && results[0] == sentinel && results[1] == sentinel);
            check_fault(&row, 1);
            CHECK(novaclr_invoke_i32(context, method, control.args, count, &value) == 0);
            CHECK(value == control.expected);
        }
    }
    return faults;
}

static void reject_scope(uint64_t context, uint64_t assembly) {
    static const char *const names[] = {"Length", "CharAt", "Equal"};
    const int32_t args[2] = {1, 0};
    for (unsigned i = 0; i < 3; ++i) {
        uint64_t method = 0;
        const char *signature = i == 0 ? "i32(i32)" : "i32(i32,i32)";
        CHECK(novaclr_resolve(context, assembly, "Strings", names[i], signature, &method) == 0);
        int32_t result = sentinel;
        CHECK(novaclr_invoke_i32(context, method, args, i == 0 ? 1u : 2u, &result) == 5);
        CHECK(result == sentinel);
    }
}

int main(int argc, char **argv) {
    CHECK(argc == 3);
    uint64_t context = 0;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0);
    const uint64_t assembly = load(context, argv[1]);
    if (strcmp(argv[2], "--wrong-scope") == 0) {
        reject_scope(context, assembly);
        CHECK(novaclr_destroy(context) == 0);
        puts("TASK-032 wrong System.Runtime key rejected=3");
        return 0;
    }
    FILE *input = fopen(argv[2], "r");
    CHECK(input);
    CHECK(compare(input, context, assembly, "Length", 1, 14) == 1);
    CHECK(compare(input, context, assembly, "CharAt", 2, 168) == 143);
    CHECK(compare(input, context, assembly, "Equal", 2, 196) == 0);
    CHECK(compare(input, context, assembly, "Same", 2, 196) == 0);
    CHECK(compare(input, context, assembly, "SameLiteral", 1, 14) == 0);
    CHECK(fgetc(input) == EOF && feof(input));
    CHECK(fclose(input) == 0);
    CHECK(novaclr_destroy(context) == 0);
    puts("TASK-032 typed strings OK rows=588 exceptions=144 batches=588");
    return 0;
}
