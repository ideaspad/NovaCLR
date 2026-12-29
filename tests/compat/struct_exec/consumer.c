/* TASK-028. Only i32 arguments and results cross the public ABI. */
#include "novaclr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "struct ABI failure at line %d: %s\n", __LINE__, #expr); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

enum { Rows = 12 };

typedef struct {
    int32_t inputs[Rows], values[Rows];
    char outcomes[Rows][16];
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
                    const Cases *cases, int start, int count) {
    int32_t results[Rows], expected[Rows];
    int failed = -1;
    for (int i = 0; i < count; ++i) {
        const int row = start + i;
        if (failed < 0 && strcmp(cases->outcomes[row], "ok") != 0) {
            failed = i;
        }
        results[i] = cases->values[row] == INT32_MIN + i ? INT32_MAX : INT32_MIN + i;
    }
    for (int i = 0; i < count; ++i) {
        expected[i] = failed < 0 ? cases->values[start + i] : results[i];
    }
    const int32_t *args = cases->inputs + start;
    const int32_t status = count == 1
        ? novaclr_invoke_i32(context, method, args, 1, results)
        : novaclr_invoke_i32_batch(context, method, args, 1, (uint32_t)count, results);
    int match = status == (failed < 0 ? 0 : 6);
    char message[2048] = "";
    if (status != 0) {
        uint32_t needed = 0;
        CHECK(novaclr_diagnostic(message, (uint32_t)sizeof message, &needed) == 0);
        CHECK(needed > 1 && needed <= sizeof message && message[needed - 1] == '\0');
    }
    if (failed >= 0) {
        const char *exception = strcmp(cases->outcomes[start + failed], "null") == 0
            ? "System.NullReferenceException" : "System.InvalidCastException";
        match = match && strstr(message, exception) && strstr(message, "Unpack")
            && strstr(message, "IL_0001");
        if (count > 1) {
            char row[32];
            CHECK(snprintf(row, sizeof row, "row=%d ", failed) > 0);
            match = match && strstr(message, row);
        }
    }
    for (int i = 0; i < count; ++i) {
        if (!match || results[i] != expected[i]) {
            fprintf(stderr, "%s count=%d row=%d x=%" PRId32 " first_error=%d expected=%" PRId32
                    " actual=%" PRId32 " status=%" PRId32 " %s\n",
                    name, count, i, args[i], failed, expected[i], results[i], status, message);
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
    unsigned methods = 0, invalid = 0, nulls = 0;
    while (fgets(name, sizeof name, file)) {
        name[strcspn(name, "\r\n")] = '\0';
        uint64_t method = 0;
        CHECK(novaclr_resolve(context, assembly, "StructCases", name, "i32(i32)", &method) == 0);
        CHECK(method != 0);
        Cases cases;
        for (int i = 0; i < Rows; ++i) {
            const char *format = "%" SCNd32 " %" SCNd32 " %15s";
            CHECK(fgets(line, sizeof line, file) != NULL);
#ifdef _MSC_VER
            const int fields = sscanf_s(line, format, &cases.inputs[i], &cases.values[i],
                                        cases.outcomes[i], (unsigned)sizeof cases.outcomes[i]);
#else
            const int fields = sscanf(line, format, &cases.inputs[i], &cases.values[i], cases.outcomes[i]);
#endif
            CHECK(fields == 3);
            invalid += strcmp(cases.outcomes[i], "invalid") == 0;
            nulls += strcmp(cases.outcomes[i], "null") == 0;
            compare(context, method, name, &cases, i, 1);
        }
        compare(context, method, name, &cases, 0, Rows);
        ++methods;
    }
    CHECK(feof(file) && !ferror(file));
    CHECK(fclose(file) == 0 && novaclr_destroy(context) == 0);
    CHECK(((methods == 4 || methods == 7) && invalid == 0 && nulls == 0) ||
          ((methods == 6 || methods == 21) && invalid == 5 && nulls == 2));
    printf("methods=%u rows=%u invalid=%u nulls=%u\n", methods, methods * Rows, invalid, nulls);
    return 0;
}
