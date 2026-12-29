/* Stack-only typed references. Only i32 values cross the public ABI. */
#include "novaclr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "typedref ABI failure at line %d: %s\n", __LINE__, #expr); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

enum { Rows = 8 };

typedef struct {
    int32_t inputs[Rows], values[Rows];
    unsigned failures[Rows];
} Cases;

static FILE *open_input(const char *path) {
    FILE *file = NULL;
#ifdef _MSC_VER
    CHECK(fopen_s(&file, path, "rb") == 0);
#else
    file = fopen(path, "rb");
#endif
    CHECK(file != NULL);
    return file;
}

static uint64_t load(uint64_t context, const char *path) {
    FILE *file = open_input(path);
    CHECK(fseek(file, 0, SEEK_END) == 0);
    const long length = ftell(file);
    CHECK(length > 0 && (uint64_t)length <= UINT32_MAX);
    CHECK(fseek(file, 0, SEEK_SET) == 0);
    const uint32_t size = (uint32_t)length;
    uint8_t *bytes = malloc(size);
    CHECK(bytes != NULL && fread(bytes, 1, size, file) == size);
    CHECK(fclose(file) == 0);
    uint64_t assembly = 0;
    CHECK(novaclr_load(context, bytes, size, &assembly) == 0 && assembly != 0);
    free(bytes);
    return assembly;
}

static void compare(uint64_t context, uint64_t method, const char *name,
                    const Cases *cases, unsigned start, unsigned count) {
    int32_t results[Rows], expected[Rows];
    unsigned first = count;
    for (unsigned i = 0; i < count; ++i) {
        const unsigned row = start + i;
        if (cases->failures[row] && first == count) {
            first = i;
        }
        results[i] = cases->values[row] == INT32_MIN + (int32_t)i ? INT32_MAX : INT32_MIN + (int32_t)i;
    }
    for (unsigned i = 0; i < count; ++i) {
        expected[i] = first == count ? cases->values[start + i] : results[i];
    }
    const int32_t *args = cases->inputs + start;
    const int32_t status = count == 1
        ? novaclr_invoke_i32(context, method, args, 1, results)
        : novaclr_invoke_i32_batch(context, method, args, 1, count, results);
    int match = status == (first == count ? 0 : 6);
    char message[2048] = "";
    if (status != 0) {
        uint32_t needed = 0;
        CHECK(novaclr_diagnostic(message, (uint32_t)sizeof message, &needed) == 0);
        CHECK(needed > 1 && needed <= sizeof message && message[needed - 1] == '\0');
        match = match && strstr(message, "System.InvalidCastException")
            && strstr(message, "Wrong") && strstr(message, "IL_000B");
        if (count > 1) {
            char row[32];
            CHECK(snprintf(row, sizeof row, "row=%u ", first) > 0);
            match = match && strstr(message, row);
        }
    }
    for (unsigned i = 0; i < count; ++i) {
        if (!match || results[i] != expected[i]) {
            fprintf(stderr, "%s count=%u row=%u x=%" PRId32 " expected=%" PRId32
                    " actual=%" PRId32 " status=%" PRId32 " %s\n",
                    name, count, i, args[i], expected[i], results[i], status, message);
            exit(EXIT_FAILURE);
        }
    }
}

int main(int argc, char **argv) {
    CHECK(argc == 3 && novaclr_abi_version() == NOVACLR_ABI_V1);
    uint64_t context = 0;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0);
    const uint64_t assembly = load(context, argv[1]);
    FILE *file = open_input(argv[2]);
    char name[64], line[128];
    unsigned methods = 0, invalid = 0;
    while (fgets(name, sizeof name, file)) {
        name[strcspn(name, "\r\n")] = '\0';
        uint64_t method = 0;
        CHECK(novaclr_resolve(context, assembly, "TypedCases", name, "i32(i32)", &method) == 0);
        CHECK(method != 0);
        Cases cases;
        for (unsigned i = 0; i < Rows; ++i) {
            const char *format = "%" SCNd32 " %" SCNd32 " %u";
            CHECK(fgets(line, sizeof line, file) != NULL);
#ifdef _MSC_VER
            const int fields = sscanf_s(line, format, &cases.inputs[i], &cases.values[i], &cases.failures[i]);
#else
            const int fields = sscanf(line, format, &cases.inputs[i], &cases.values[i], &cases.failures[i]);
#endif
            CHECK(fields == 3 && cases.failures[i] <= 1);
            invalid += cases.failures[i];
            compare(context, method, name, &cases, i, 1);
        }
        compare(context, method, name, &cases, 0, Rows);
        compare(context, method, name, &cases, 0, 2);
        ++methods;
    }
    CHECK(feof(file) && !ferror(file));
    CHECK(fclose(file) == 0 && novaclr_destroy(context) == 0);
    CHECK(methods == 6 && invalid == 3);
    printf("methods=%u rows=%u invalid=%u\n", methods, methods * Rows, invalid);
    return 0;
}
