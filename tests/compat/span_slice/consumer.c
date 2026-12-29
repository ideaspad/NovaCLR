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
        fprintf(stderr, "span_slice failed at line %d: %s\n", __LINE__, #expr); \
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
    {"Tail", 1, 11, 0},        {"ReadOnlyTail", 1, 11, 0},
    {"Window", 2, 121, 0},     {"ReadOnlyWindow", 2, 121, 0},
    {"Range", 2, 121, 0},      {"ReadOnlyRange", 2, 121, 0},
    {"NullRange", 2, 121, 0},  {"ReadOnlyNullRange", 2, 121, 0},
    {"Null", 1, 11, 0},        {"ReadOnlyNull", 1, 11, 0},
    {"Empty", 1, 11, 0},       {"ReadOnlyEmpty", 1, 11, 0},
    {"Alias", 2, 36, 0},       {"ReadOnlyAlias", 2, 36, 0}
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
        NULL, "i32(i32)", "i32(i32,i32)"
    };
    for (size_t i = 0; i < entry_count; ++i) {
        struct entry *entry = &entries[i];
        CHECK(novaclr_resolve(context, assembly, "SliceProbe", entry->name,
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
    const int32_t start = 2;
    int32_t result = sentinel;
    CHECK(novaclr_invoke_i32(context, find_entry("Tail")->method, &start, 1, &result) == 0);
    CHECK(result == 4);
}

static void compare(uint64_t context, const char *path) {
    FILE *file = fopen(path, "r");
    CHECK(file);
    unsigned rows = 0, faults = 0;
    char line[256];
    while (fgets(line, sizeof line, file)) {
        char name[32], outcome[64], offset[16];
        uint32_t count;
        int32_t args[2], expected;
        CHECK(sscanf(line, "%31s %" SCNu32 " %" SCNd32 " %" SCNd32
                     " %63s %" SCNd32 " %15s", name, &count, args, args + 1,
                     outcome, &expected, offset) == 7);
        struct entry *entry = find_entry(name);
        CHECK(entry && entry->count == count && entry->remaining > 0);
        --entry->remaining;
        ++rows;
        const int fault = strcmp(outcome, "OK") != 0;
        int32_t result = sentinel;
        int32_t status = novaclr_invoke_i32(context, entry->method, args,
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
    CHECK(rows == 864 && faults == 744);
    printf("NovaCLR span_slice %zu wrappers %u rows %u exceptions\n", entry_count, rows, faults);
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
