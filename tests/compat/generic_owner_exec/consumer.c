#ifdef _MSC_VER
#define _CRT_SECURE_NO_WARNINGS
#endif
#include "novaclr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t context;
static const int32_t sentinel = 0x23456789;

static void stop_test(const char *expr, int line) {
    char message[1024];
    uint32_t needed = 0;
    fprintf(stderr, "generic owner line %d: %s\n", line, expr);
    if (novaclr_diagnostic(message, sizeof message, &needed) == 0 && needed > 1) {
        fprintf(stderr, "%s\n", message);
    }
    if (context) {
        (void)novaclr_destroy(context);
    }
    exit(EXIT_FAILURE);
}

#define CHECK(expr) do { if (!(expr)) stop_test(#expr, __LINE__); } while (0)

static uint64_t load_image(const char *path) {
    FILE *file = fopen(path, "rb");
    CHECK(file && fseek(file, 0, SEEK_END) == 0);
    const long length = ftell(file);
    CHECK(length > 0 && length <= 64L * 1024 * 1024);
    CHECK(fseek(file, 0, SEEK_SET) == 0);
    const uint32_t size = (uint32_t)length;
    uint8_t *bytes = malloc(size);
    CHECK(bytes && fread(bytes, 1, size, file) == size && fclose(file) == 0);
    uint64_t assembly = UINT64_MAX;
    int32_t status = novaclr_load(context, bytes, size, &assembly);
    free(bytes);
    CHECK(status == 0 || assembly == UINT64_MAX);
    CHECK(status == 0 && assembly && assembly != UINT64_MAX);
    return assembly;
}

enum { rows = 9 };
static const char *const entries[] = {
    "Word", "Text", "Record", "Ordered", "Reversed", "PickText", "PickWord", "PickRecord",
    "Exchange", "ReverseExchange", "EmptyWord", "EmptyText", "EmptyRecord", "Defaults",
    "RelayWord", "RelayRecord", "Clear", "Reinitialize",
    "ExceptionWord", "ExceptionText", "ExceptionDirect",
    "Marks", "Flipped", "ParcelRelay", "VectorRelay", "MixedRelay", "VectorDefault"
};

static int verify_method(uint64_t assembly, const char *name, const int32_t *args,
                         const int32_t *expected) {
    uint64_t method = UINT64_MAX;
    const int32_t rc = novaclr_resolve(context, assembly, "OwnerCases", name, "i32(i32)", &method);
    CHECK(rc == 0 || method == UINT64_MAX);
    CHECK(rc == 0 && method && method != UINT64_MAX);

    for (unsigned step = 0; step <= rows; ++step) {
        const int batch = step == rows;
        const unsigned count = batch ? rows : 1;
        const unsigned start = batch ? 0 : step;
        int32_t values[rows + 1];
        for (unsigned i = 0; i <= rows; ++i) {
            values[i] = sentinel;
        }
        const int32_t status = batch
            ? novaclr_invoke_i32_batch(context, method, args, 1, rows, values)
            : novaclr_invoke_i32(context, method, args + start, 1, values);
        for (unsigned i = status == 0 ? count : 0; i <= rows; ++i) {
            CHECK(values[i] == sentinel);
        }
        if (status) {
            char message[1024];
            uint32_t needed = 0;
            CHECK(novaclr_diagnostic(message, sizeof message, &needed) == 0 && needed > 1);
            fprintf(stderr, "%s step=%u status=%" PRId32 " %s\n", name, step, status, message);
            return 0;
        }
        for (unsigned i = 0; i < count; ++i) {
            if (values[i] != expected[start + i]) {
                fprintf(stderr, "%s step=%u input=%" PRId32 " expected=%" PRId32 " actual=%" PRId32 "\n",
                        name, step, args[start + i], expected[start + i], values[i]);
                return 0;
            }
        }
    }
    return 1;
}

int main(int argc, char **argv) {
    CHECK(argc == 3 && novaclr_abi_version() == NOVACLR_ABI_V1);
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context);
    const unsigned total = sizeof entries / sizeof entries[0];
    const uint64_t assembly = load_image(argv[1]);
    FILE *file = fopen(argv[2], "r");
    CHECK(file);
    char name[64];
    unsigned passed = 0;
    for (unsigned n = 0; n < total; ++n) {
        CHECK(fscanf(file, "%63s", name) == 1 && strcmp(entries[n], name) == 0);
        int32_t args[rows], expected[rows];
        for (unsigned i = 0; i < rows; ++i) {
            CHECK(fscanf(file, "%" SCNd32 " %" SCNd32, &args[i], &expected[i]) == 2);
            CHECK(expected[i] != sentinel);
        }
        if (verify_method(assembly, name, args, expected)) {
            ++passed;
        }
    }
    CHECK(fscanf(file, "%63s", name) == EOF && feof(file) && fclose(file) == 0);
    CHECK(novaclr_destroy(context) == 0);
    context = 0;
    printf("OwnerCases methods=%u/%u single=%u batch=%u\n", passed, total, rows * passed, passed);
    return passed == total ? EXIT_SUCCESS : EXIT_FAILURE;
}
