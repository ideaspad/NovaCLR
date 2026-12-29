/* TASK-040. Enumerable on managed int arrays. Only i32 values cross the public ABI. */
#include "novaclr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "LINQ ABI failure at line %d: %s\n", __LINE__, #expr); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

enum { Rows = 22 };

typedef struct {
    unsigned arity;
    int32_t inputs[2 * Rows], values[Rows];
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

static const char *call_site(const char *name, unsigned arity) {
    if (strcmp(name, "SequenceEqual") == 0) return "IL_000C";
    if (strcmp(name, "ToArray") == 0) return "IL_0008";
    if (strcmp(name, "TryGetNonEnumeratedCount") == 0) return "IL_000E";
    return arity == 1 ? "IL_0006" : "IL_0007";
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
    const int32_t *args = cases->inputs + start * cases->arity;
    const int32_t status = count == 1
        ? novaclr_invoke_i32(context, method, args, cases->arity, results)
        : novaclr_invoke_i32_batch(context, method, args, cases->arity, count, results);
    int match = status == (first == count ? 0 : 6);
    char message[2048] = "";
    if (status != 0) {
        uint32_t needed = 0;
        CHECK(novaclr_diagnostic(message, (uint32_t)sizeof message, &needed) == 0);
        CHECK(needed > 1 && needed <= sizeof message && message[needed - 1] == '\0');
        static const char *exceptions[] = {
            "", "System.ArgumentNullException", "System.InvalidOperationException", "System.OverflowException",
            "System.ArgumentOutOfRangeException"
        };
        char site[64];
        CHECK(snprintf(site, sizeof site, "LinqCases.%s]", name) > 0);
        match = match && first < count && strstr(message, exceptions[cases->failures[start + first]])
            && strstr(message, site) && strstr(message, call_site(name, cases->arity));
        if (count > 1) {
            char row[32];
            CHECK(snprintf(row, sizeof row, "row=%u ", first) > 0);
            match = match && strstr(message, row);
        }
    }
    for (unsigned i = 0; i < count; ++i) {
        if (!match || results[i] != expected[i]) {
            fprintf(stderr, "%s arity=%u count=%u row=%u x=%" PRId32 " extra=%" PRId32 " expected=%" PRId32
                    " actual=%" PRId32 " status=%" PRId32 " %s\n",
                    name, cases->arity, count, i, args[i * cases->arity],
                    cases->arity == 2 ? args[2 * i + 1] : 0, expected[i], results[i], status, message);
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
    unsigned methods = 0, errors[5] = {0};
    while (fgets(line, sizeof line, file)) {
        Cases cases;
#ifdef _MSC_VER
        CHECK(sscanf_s(line, "%63s %u", name, (unsigned)sizeof name, &cases.arity) == 2);
#else
        CHECK(sscanf(line, "%63s %u", name, &cases.arity) == 2);
#endif
        CHECK(cases.arity == 1 || cases.arity == 2);
        const char *signature = cases.arity == 1 ? "i32(i32)" : "i32(i32,i32)";
        uint64_t method = 0;
        CHECK(novaclr_resolve(context, assembly, "LinqCases", name, signature, &method) == 0);
        CHECK(method != 0);
        for (unsigned i = 0; i < Rows; ++i) {
            int32_t key, extra;
            const char *format = "%" SCNd32 " %" SCNd32 " %" SCNd32 " %u";
            CHECK(fgets(line, sizeof line, file) != NULL);
#ifdef _MSC_VER
            const int fields = sscanf_s(line, format, &key, &extra, &cases.values[i], &cases.failures[i]);
#else
            const int fields = sscanf(line, format, &key, &extra, &cases.values[i], &cases.failures[i]);
#endif
            CHECK(fields == 4 && cases.failures[i] <= 4);
            cases.inputs[i * cases.arity] = key;
            if (cases.arity == 2) cases.inputs[i * 2 + 1] = extra;
            ++errors[cases.failures[i]];
            compare(context, method, name, &cases, i, 1);
        }
        compare(context, method, name, &cases, 0, Rows);
        /* Skip null to expose empty/multiple/overflow errors, then recover. */
        compare(context, method, name, &cases, 3, Rows - 3);
        compare(context, method, name, &cases, Rows - 3, 3);
        ++methods;
    }
    CHECK(feof(file) && !ferror(file));
    CHECK(fclose(file) == 0 && novaclr_destroy(context) == 0);
    CHECK(methods == 23 && errors[1] == 45 && errors[2] == 48 && errors[3] == 4 && errors[4] == 11);
    printf("methods=%u rows=%u nulls=%u invalid=%u overflows=%u bounds=%u\n",
           methods, methods * Rows, errors[1], errors[2], errors[3], errors[4]);
    return 0;
}
