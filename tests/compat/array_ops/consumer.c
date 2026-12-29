/* The managed array and its addresses never leave the public i32 invocation. */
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
        fprintf(stderr, "array_ops failed at line %d: %s\n", __LINE__, #expr); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

struct entry {
    const char *name;
    uint32_t count;
    uint32_t remaining;
    uint64_t method;
};

static struct entry entries[] = {
    {"Prefix", 1, 10, 0},
    {"Separate", 3, 1000, 0},
    {"Overlap", 3, 1000, 0},
    {"ClearAll", 0, 1, 0},
    {"ClearRange", 2, 100, 0},
    {"CopyEmpty", 1, 10, 0},
    {"ClearEmpty", 2, 100, 0},
    {"NullClear", 0, 1, 0},
    {"NullClearRange", 2, 100, 0},
    {"NullSource", 1, 10, 0},
    {"NullSourceRange", 2, 100, 0},
    {"NullDestination", 1, 10, 0},
    {"NullDestinationRange", 2, 100, 0},
    {"ReverseAll", 0, 1, 0},
    {"ReverseRange", 2, 100, 0},
    {"ReverseArrayAll", 0, 1, 0},
    {"ReverseArrayRange", 2, 100, 0},
    {"ReverseEmpty", 2, 100, 0},
    {"ReverseArrayEmpty", 2, 100, 0},
    {"ReverseNull", 0, 1, 0},
    {"ReverseArrayNull", 0, 1, 0},
    {"ReverseNullRange", 2, 100, 0},
    {"ReverseArrayNullRange", 2, 100, 0},
    {"EmptyIdentity", 0, 1, 0},
    {"FillAll", 1, 10, 0},
    {"FillRange", 3, 1000, 0},
    {"FillEmpty", 2, 100, 0},
    {"FillNull", 0, 1, 0},
    {"FillNullRange", 2, 100, 0},
    {"FindAll", 1, 10, 0},
    {"FindStart", 2, 100, 0},
    {"FindRange", 3, 1000, 0},
    {"FindEmptyStart", 1, 10, 0},
    {"FindEmpty", 2, 100, 0},
    {"FindNull", 0, 1, 0},
    {"FindNullStart", 1, 10, 0},
    {"FindNullRange", 2, 100, 0},
    {"LastAll", 1, 10, 0},
    {"LastStart", 2, 100, 0},
    {"LastRange", 3, 1000, 0},
    {"LastEmptyStart", 1, 10, 0},
    {"LastEmpty", 2, 100, 0},
    {"LastNull", 0, 1, 0},
    {"LastNullStart", 1, 10, 0},
    {"LastNullRange", 2, 100, 0}
};

static const size_t entry_count = sizeof entries / sizeof entries[0];
static const int32_t sentinel = INT32_C(0x5beef00d);

static void load_methods(uint64_t context, const char *path) {
    FILE *file = fopen(path, "rb");
    CHECK(file && fseek(file, 0, SEEK_END) == 0);
    long length = ftell(file);
    CHECK(length > 0 && (uint64_t)length <= UINT32_MAX);
    CHECK(fseek(file, 0, SEEK_SET) == 0);
    uint8_t *bytes = malloc((size_t)length);
    CHECK(bytes && fread(bytes, 1, (size_t)length, file) == (size_t)length);
    CHECK(fclose(file) == 0);
    uint64_t assembly = 0;
    CHECK(novaclr_load(context, bytes, (uint32_t)length, &assembly) == 0 && assembly != 0);
    free(bytes);

    static const char *const signatures[] = {
        "i32()", "i32(i32)", "i32(i32,i32)", "i32(i32,i32,i32)"
    };
    for (size_t i = 0; i < entry_count; ++i) {
        struct entry *entry = &entries[i];
        CHECK(novaclr_resolve(context, assembly, "ArrayProbe", entry->name,
                              signatures[entry->count], &entry->method) == 0);
        CHECK(entry->method != 0);
    }
}

static struct entry *find_entry(const char *name) {
    for (size_t i = 0; i < entry_count; ++i) {
        if (strcmp(entries[i].name, name) == 0) {
            return &entries[i];
        }
    }
    return NULL;
}

static void check_recovery(uint64_t context) {
    const int32_t count = 2;
    int32_t result = sentinel;
    CHECK(novaclr_invoke_i32(context, find_entry("Prefix")->method, &count, 1, &result) == 0);
    CHECK(result == 12000);
}

static void compare(uint64_t context, const char *path) {
    FILE *file = fopen(path, "r");
    CHECK(file);
    unsigned rows = 0, faults = 0;
    char line[256];
    while (fgets(line, sizeof line, file)) {
        char name[32], outcome[64], offset[16];
        uint32_t count;
        int32_t args[3], expected;
        CHECK(sscanf(line, "%31s %" SCNu32 " %" SCNd32 " %" SCNd32 " %" SCNd32
                     " %63s %" SCNd32 " %15s", name, &count, args, args + 1, args + 2,
                     outcome, &expected, offset) == 8);
        struct entry *entry = find_entry(name);
        CHECK(entry && entry->count == count && entry->remaining > 0);
        --entry->remaining;
        ++rows;
        const int fault = strcmp(outcome, "OK") != 0;
        int32_t result = sentinel;
        int32_t status = novaclr_invoke_i32(context, entry->method, count ? args : NULL,
                                            count, &result);
        char diagnostic[2048] = {0};
        if (status != 0) {
            uint32_t size = 0;
            CHECK(novaclr_diagnostic(diagnostic, sizeof diagnostic, &size) == 0 && size > 1);
        }
        if (status != (fault ? 6 : 0) || result != (fault ? sentinel : expected) ||
            (fault && (!strstr(diagnostic, outcome) || !strstr(diagnostic, offset) ||
                       !strstr(diagnostic, name)))) {
            fprintf(stderr, "row %u expected %sactual status=%" PRId32 " result=%" PRId32
                    " diagnostic=%s\n", rows, line, status, result, diagnostic);
            exit(EXIT_FAILURE);
        }
        if (fault) {
            ++faults;
            check_recovery(context);
        }
    }
    CHECK(feof(file) && !ferror(file));
    CHECK(fclose(file) == 0);
    for (size_t i = 0; i < entry_count; ++i) {
        CHECK(entries[i].remaining == 0);
    }
    CHECK(rows == 7020 && faults == 5994);
    printf("NovaCLR array_ops %zu wrappers %u rows %u exceptions\n", entry_count, rows, faults);
}

int main(int argc, char **argv) {
    CHECK(argc == 3 && novaclr_abi_version() == NOVACLR_ABI_V1);
    uint64_t context = 0;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context);
    load_methods(context, argv[1]);
    compare(context, argv[2]);
    CHECK(novaclr_destroy(context) == 0);
    return 0;
}
