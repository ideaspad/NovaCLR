#include "novaclr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "calli ABI check failed at line %d: %s\n", __LINE__, #expr); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

static FILE* open_file(const char* path) {
    FILE* file = NULL;
#ifdef _MSC_VER
    CHECK(fopen_s(&file, path, "rb") == 0);
#else
    file = fopen(path, "rb");
#endif
    CHECK(file != NULL);
    return file;
}

static uint64_t load(uint64_t context, const char* path) {
    FILE* file = open_file(path);
    CHECK(fseek(file, 0, SEEK_END) == 0);
    const long length = ftell(file);
    CHECK(length > 0 && (uint64_t)length <= UINT32_MAX);
    CHECK(fseek(file, 0, SEEK_SET) == 0);
    uint8_t* bytes = malloc((size_t)length);
    CHECK(bytes && fread(bytes, 1, (size_t)length, file) == (size_t)length);
    CHECK(fclose(file) == 0);
    uint64_t assembly = 0;
    CHECK(novaclr_load(context, bytes, (uint32_t)length, &assembly) == 0 && assembly != 0);
    free(bytes);
    return assembly;
}

static void compare(uint64_t context, uint64_t assembly, const char* entry, int32_t input,
                    int32_t expected_status, int32_t expected, const char* site) {
    uint64_t method = 0;
    CHECK(novaclr_resolve(context, assembly, "IndirectCases", entry, "i32(i32)", &method) == 0);
    CHECK(method != 0);
    const int32_t sentinel = expected == INT32_MIN ? INT32_MAX : INT32_MIN;
    int32_t output = sentinel;
    const int32_t status = novaclr_invoke_i32(context, method, &input, 1, &output);
    char message[2048] = "";
    if (status != 0) {
        uint32_t needed = 0;
        CHECK(novaclr_diagnostic(message, (uint32_t)sizeof message, &needed) == 0);
        CHECK(needed > 1 && needed <= sizeof message && !message[needed - 1]);
    }
    if (status == expected_status) {
        if (!status && output == expected) {
            return;
        }
        if (status && output == sentinel && strstr(message, site)) {
            if (status == 6 && strstr(message, "System.DivideByZeroException") && strstr(message, "IL_0003")) {
                return;
            }
            if (status == 5 || (status == 3 && strstr(message, "IL_000B"))) {
                return;
            }
        }
    }
    fprintf(stderr, "%s(%" PRId32 ") expected status=%" PRId32 " output=%" PRId32
            " site=%s actual status=%" PRId32 " output=%" PRId32 " %s\n",
            entry, input, expected_status, expected_status ? sentinel : expected, site, status, output, message);
    exit(EXIT_FAILURE);
}

int main(int argc, char** argv) {
    CHECK(argc == 4);
    uint64_t context = 0;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0);
    const uint64_t valid = load(context, argv[1]);
    const uint64_t invalid = load(context, argv[2]);
    compare(context, invalid, "Cdecl", 42, 5, 0, "Cdecl");
    compare(context, invalid, "WrongArity", 42, 3, 0, "WrongArity");
    compare(context, invalid, "WrongReturn", 42, 3, 0, "WrongReturn");

    FILE* rows = open_file(argv[3]);
    char line[160];
    size_t returned = 0, exceptions = 0;
    while (fgets(line, sizeof line, rows)) {
        char entry[32], site[32];
        int32_t input, expected;
        const char* format = "%31s %" SCNd32 " %" SCNd32 " %31s";
#ifdef _MSC_VER
        CHECK(sscanf_s(line, format, entry, (unsigned)sizeof entry, &input, &expected,
                       site, (unsigned)sizeof site) == 4);
#else
        CHECK(sscanf(line, format, entry, &input, &expected, site) == 4);
#endif
        if (strcmp(site, "ok") == 0) {
            compare(context, valid, entry, input, 0, expected, site);
            ++returned;
        } else {
            CHECK(strcmp(site, "Quotient") == 0 || strcmp(site, "Guard") == 0);
            compare(context, valid, entry, input, 6, 0, site);
            ++exceptions;
        }
    }
    CHECK(feof(rows) && returned == 54 && exceptions == 2);
    CHECK(fclose(rows) == 0 && novaclr_destroy(context) == 0);
    printf("returns=%zu exceptions=%zu rejected=3\n", returned, exceptions);
    return 0;
}
