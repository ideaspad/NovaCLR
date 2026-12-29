/* TASK-042. The Microsoft reference process has exited before this program starts. */
#include "novaclr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "calendar ABI failure at line %d: %s\n", __LINE__, #expr); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

enum { Chunk = 1000, Samples = 16 };

typedef struct {
    uint64_t context, method;
    char name[32];
    unsigned arity;
    int32_t inputs[2 * Chunk], values[Chunk];
    unsigned failures[Chunk];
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

static unsigned read_rows(FILE *file, Cases *cases, unsigned count) {
    unsigned errors = 0;
    const char *format = "%" SCNd32 " %" SCNd32 " %" SCNd32 " %u";
    for (unsigned i = 0; i < count; ++i) {
        int32_t year, month;
        char line[128];
        CHECK(fgets(line, sizeof line, file) != NULL);
#ifdef _MSC_VER
        const int fields = sscanf_s(line, format, &year, &month, &cases->values[i], &cases->failures[i]);
#else
        const int fields = sscanf(line, format, &year, &month, &cases->values[i], &cases->failures[i]);
#endif
        CHECK(fields == 4 && cases->failures[i] <= 1);
        cases->inputs[i * cases->arity] = year;
        if (cases->arity == 2) {
            cases->inputs[i * 2 + 1] = month;
        }
        errors += cases->failures[i];
    }
    return errors;
}

static void compare(const Cases *cases, unsigned start, unsigned count) {
    int32_t results[Chunk];
    unsigned failed = count;
    for (unsigned i = 0; i < count; ++i) {
        results[i] = INT32_MIN + (int32_t)i;
        if (failed == count && cases->failures[start + i]) {
            failed = i;
        }
    }
    const int32_t *args = cases->inputs + start * cases->arity;
    const int32_t status = count == 1
        ? novaclr_invoke_i32(cases->context, cases->method, args, cases->arity, results)
        : novaclr_invoke_i32_batch(cases->context, cases->method, args, cases->arity, count, results);
    int match = status == (failed == count ? 0 : 6);
    char message[2048] = "";
    if (status != 0) {
        uint32_t needed = 0;
        CHECK(novaclr_diagnostic(message, (uint32_t)sizeof message, &needed) == 0);
        CHECK(needed > 1 && needed <= sizeof message && message[needed - 1] == '\0');
        match = match && strstr(message, "System.ArgumentOutOfRangeException")
            && strstr(message, cases->arity == 1 ? "IL_0001" : "IL_0002")
            && strstr(message, cases->name);
        if (count > 1) {
            char row[32];
            CHECK(snprintf(row, sizeof row, "row=%u ", failed) > 0);
            match = match && strstr(message, row);
        }
    }
    for (unsigned i = 0; i < count; ++i) {
        const int32_t expected = failed == count ? cases->values[start + i] : INT32_MIN + (int32_t)i;
        if (!match || results[i] != expected) {
            fprintf(stderr, "%s count=%u row=%u year=%" PRId32 " month=%" PRId32
                    " expected=%" PRId32 " actual=%" PRId32 " status=%" PRId32 " %s\n",
                    cases->name, count, i, args[i * cases->arity],
                    cases->arity == 2 ? args[i * 2 + 1] : 0, expected, results[i], status, message);
            exit(EXIT_FAILURE);
        }
    }
}

int main(int argc, char **argv) {
    CHECK(argc == 3 && novaclr_abi_version() == NOVACLR_ABI_V1);
    Cases cases = {0};
    CHECK(novaclr_create(NOVACLR_ABI_V1, &cases.context) == 0);
    const uint64_t assembly = load(cases.context, argv[1]);
    FILE *file = open_input(argv[2]);
    unsigned valid = 0, methods = 0, errors = 0;
    char line[128];
    while (fgets(line, sizeof line, file)) {
        unsigned remaining;
#ifdef _MSC_VER
        const int fields = sscanf_s(line, "%31s %u %u", cases.name, (unsigned)sizeof cases.name,
                                    &cases.arity, &remaining);
#else
        const int fields = sscanf(line, "%31s %u %u", cases.name, &cases.arity, &remaining);
#endif
        CHECK(fields == 3 && (cases.arity == 1 || cases.arity == 2));
        const char *signature = cases.arity == 1 ? "i32(i32)" : "i32(i32,i32)";
        CHECK(novaclr_resolve(cases.context, assembly, "CalendarCases", cases.name, signature,
                              &cases.method) == 0 && cases.method != 0);
        while (remaining) {
            const unsigned count = remaining < Chunk ? remaining : Chunk;
            CHECK(read_rows(file, &cases, count) == 0);
            compare(&cases, 0, count);
            remaining -= count;
            valid += count;
        }
        errors += read_rows(file, &cases, Samples);
        for (unsigned i = 0; i < Samples; ++i) {
            compare(&cases, i, 1);
        }
        compare(&cases, 0, Samples);
        compare(&cases, Samples - 2, 2);
        ++methods;
    }
    CHECK(feof(file) && !ferror(file));
    CHECK(fclose(file) == 0 && novaclr_destroy(cases.context) == 0);
    CHECK(methods == 4 && valid == 139986 && errors == 18);
    printf("methods=%u valid=%u samples=%u errors=%u\n", methods, valid, methods * Samples, errors);
    return 0;
}
