/* BM-602. One installed C ABI invocation per batch of row-major argument pairs. */
#include "novaclr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "SDK measurement failed at line %d: %s\n", __LINE__, #expr); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

enum { items = 65536, arity = 2, passes = 16 };

static int16_t input[items];
static int16_t output[items];
static int32_t packed[items * arity];
static int32_t copied[items * arity];
static int32_t results[items];

static uint64_t now(void) {
    LARGE_INTEGER value;
    CHECK(QueryPerformanceCounter(&value));
    return (uint64_t)value.QuadPart;
}

static uint64_t prepare(uint64_t context) {
    FILE *file = NULL;
    CHECK(fopen_s(&file, "Probe.dll", "rb") == 0 && file != NULL);
    CHECK(fseek(file, 0, SEEK_END) == 0);
    const long length = ftell(file);
    CHECK(length > 0 && fseek(file, 0, SEEK_SET) == 0);
    uint8_t *bytes = malloc((size_t)length);
    CHECK(bytes != NULL && fread(bytes, 1, (size_t)length, file) == (size_t)length);
    CHECK(fclose(file) == 0);
    uint64_t assembly = 0;
    CHECK(novaclr_load(context, bytes, (uint32_t)length, &assembly) == 0 && assembly != 0);
    free(bytes);
    uint64_t method = 0;
    CHECK(novaclr_resolve(context, assembly, "Probe", "Clamp", "i32(i32,i32)", &method) == 0);
    CHECK(method != 0);
    return method;
}

/* Exactly five timestamps for all widths. Keep clock overhead independent
 * of the number of ABI crossings. Verify every output after the final tick. */
static void measure(uint64_t context, uint64_t method, uint32_t width) {
    uint32_t calls = 0;
    memset(results, 0xff, sizeof(results));
    const uint64_t a = now();
    for (uint32_t i = 0; i < items; ++i) {
        packed[arity * i] = input[i];
        packed[arity * i + 1] = 100;
    }
    const uint64_t b = now();
    memcpy(copied, packed, sizeof(packed));
    const uint64_t c = now();
    for (uint32_t base = 0; base < items; base += width) {
        CHECK(novaclr_invoke_i32_batch(context, method, copied + arity * base,
                                       arity, width, results + base) == 0);
        ++calls;
    }
    const uint64_t d = now();
    for (uint32_t i = 0; i < items; ++i) {
        CHECK(results[i] >= 0 && results[i] <= 100);
        output[i] = (int16_t)results[i];
    }
    const uint64_t e = now();
    CHECK(calls == items / width);
    uint32_t checksum = 0;
    uint64_t weighted = 0;
    for (uint32_t i = 0; i < items; ++i) {
        const int x = input[i];
        const int expected = x <= 0 ? 0 : (x >= 100 ? 100 : x);
        if (output[i] != expected) {
            fprintf(stderr, "item=%u expected=%d actual=%d\n", i, expected, output[i]);
            exit(EXIT_FAILURE);
        }
        checksum += (uint32_t)output[i];
        weighted += (uint64_t)(i + 1) * (uint32_t)output[i];
    }
    printf("%u %u %u %" PRIu64 " %" PRIu64 " %" PRIu64 " %" PRIu64 " %" PRIu64 " %" PRIu64 "\n",
           width, calls, checksum, b - a, c - b, d - c, e - d, e - a, weighted);
}

int main(int argc, char **argv) {
    CHECK(argc == 2);
    const uint32_t width = (uint32_t)strtoul(argv[1], NULL, 10);
    CHECK(width == 1 || width == 64 || width == 1024);
    LARGE_INTEGER frequency;
    CHECK(QueryPerformanceFrequency(&frequency) && frequency.QuadPart > 0);
    printf("%" PRIu64 "\n", (uint64_t)frequency.QuadPart);
    for (uint32_t i = 0; i < items; ++i) {
        input[i] = (int16_t)((int)((37u * i + 37u) & 255u) - 64);
    }
    uint64_t context = 0;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context != 0);
    const uint64_t method = prepare(context);
    for (int i = 0; i < passes; ++i) {
        measure(context, method, width);
    }
    CHECK(novaclr_destroy(context) == 0);
    return 0;
}
