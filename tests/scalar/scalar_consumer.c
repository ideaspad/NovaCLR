/* TASK-004/052. The same C11 and C++17 host uses only the installed public ABI. */
#include "novaclr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "scalar consumer failed at line %d: %s\n", __LINE__, #expr); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

static uint64_t load_probe(uint64_t context, const char *path) {
    FILE *file = NULL;
#ifdef _MSC_VER
    CHECK(fopen_s(&file, path, "rb") == 0);
#else
    file = fopen(path, "rb");
#endif
    CHECK(file != NULL);
    CHECK(fseek(file, 0, SEEK_END) == 0);
    const long length = ftell(file);
    CHECK(length > 0 && (uint64_t)length <= UINT32_MAX);
    CHECK(fseek(file, 0, SEEK_SET) == 0);
    const uint32_t size = (uint32_t)length;
    uint8_t *bytes = (uint8_t *)malloc(size);
    CHECK(bytes != NULL);
    CHECK(fread(bytes, 1, size, file) == size);
    CHECK(fclose(file) == 0);
    uint64_t assembly = 0;
    CHECK(novaclr_load(context, bytes, size, &assembly) == 0 && assembly != 0);
    volatile uint8_t *borrowed = bytes;
    for (uint32_t i = 0; i < size; ++i) {
        borrowed[i] = 0;
    }
    free(bytes);
    return assembly;
}

static uint64_t resolve(uint64_t context, uint64_t assembly, const char *name,
                        const char *signature) {
    uint64_t method = 0;
    CHECK(novaclr_resolve(context, assembly, "Probe", name, signature, &method) == 0);
    CHECK(method != 0);
    return method;
}

static void expect_value(uint64_t context, uint64_t method, const char *name,
                         int32_t x, int32_t top, uint32_t count, int32_t expected) {
    const int32_t args[] = {x, top};
    int32_t result = expected == 0 ? 1 : 0;
    const int32_t status = novaclr_invoke_i32(context, method, args, count, &result);
    if (status != 0 || result != expected) {
        fprintf(stderr, "%s x=%" PRId32 " top=%" PRId32 " expected=%" PRId32
                " status=%" PRId32 " actual=%" PRId32 "\n",
                name, x, top, expected, status, result);
        exit(EXIT_FAILURE);
    }
}

/* Mirrors Program.cs, including the early return when x and top are both negative. */
static int32_t reference_clamp(int32_t x, int32_t top) {
    if (x < 0) {
        return 0;
    }
    return x > top ? top : x;
}

static int32_t next_i32(uint32_t *state) {
    *state = *state * UINT32_C(1664525) + UINT32_C(1013904223);
    return (int32_t)((int64_t)*state + INT32_MIN);
}

static void check_values(uint64_t context, uint64_t clamp, const char *name,
                         uint64_t extension) {
    const int32_t edges[] = {INT32_MIN, -2, -1, 0, 1, 10, INT32_MAX};
    const size_t count = sizeof edges / sizeof edges[0];
    expect_value(context, clamp, name, -1, 10, 2, 0);
    expect_value(context, clamp, name, 4, 10, 2, 4);
    expect_value(context, clamp, name, 11, 10, 2, 10);
    expect_value(context, extension, "ViaExtension", 12, 10, 1, 10);
    for (size_t i = 0; i < count; ++i) {
        for (size_t j = 0; j < count; ++j) {
            expect_value(context, clamp, name, edges[i], edges[j], 2,
                         reference_clamp(edges[i], edges[j]));
        }
        expect_value(context, extension, "ViaExtension", edges[i], 10, 1,
                     reference_clamp(edges[i], 10));
    }
    uint32_t state = UINT32_C(0x4e434c52);
    for (int i = 0; i < 256; ++i) {
        const int32_t x = next_i32(&state);
        const int32_t top = next_i32(&state);
        expect_value(context, clamp, name, x, top, 2, reference_clamp(x, top));
        expect_value(context, extension, "ViaExtension", x, 10, 1, reference_clamp(x, 10));
    }
}

static void expect_invalid(uint64_t context, uint64_t method, const int32_t *args,
                           uint32_t count) {
    int32_t result = INT32_C(0x12345678);
    CHECK(novaclr_invoke_i32(context, method, args, count, &result) == 2);
    CHECK(result == INT32_C(0x12345678));
    uint32_t needed = 0;
    CHECK(novaclr_diagnostic(NULL, 0, &needed) == 0 && needed > 1);
}

int main(int argc, char **argv) {
    CHECK(argc == 2 || argc == 3);
    const char *name = argc == 3 ? argv[2] : "Clamp";
    CHECK(novaclr_abi_version() == NOVACLR_ABI_V1);
    uint64_t context = 0;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context != 0);
    const uint64_t assembly = load_probe(context, argv[1]);
    const uint64_t clamp = resolve(context, assembly, name, "i32(i32,i32)");
    const uint64_t extension = resolve(context, assembly, "ViaExtension", "i32(i32)");
    check_values(context, clamp, name, extension);

    const int32_t args[] = {4, 10, 42};
    expect_invalid(context, clamp, NULL, 0);
    expect_invalid(context, clamp, NULL, 2);
    expect_invalid(context, clamp, args, 1);
    expect_invalid(context, clamp, args, 3);
    expect_invalid(context, extension, args, 2);
    CHECK(novaclr_invoke_i32(context, clamp, args, 2, NULL) == 2);
    expect_invalid(context, 0, args, 2);
    expect_invalid(context, assembly, args, 2);
    expect_invalid(context, context, args, 2);
    expect_invalid(0, clamp, args, 2);
    uint64_t unsupported = UINT64_MAX;
    CHECK(novaclr_resolve(context, assembly, "Probe", "ViaSpan", "i32(i32[])",
                          &unsupported) == 5 && unsupported == UINT64_MAX);
    expect_value(context, clamp, name, 4, 10, 2, 4);
    CHECK(novaclr_destroy(context) == 0);
    expect_invalid(context, clamp, args, 2);

    uint64_t next = 0;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &next) == 0 && next != 0 && next != context);
    const uint64_t fresh = resolve(next, load_probe(next, argv[1]), name, "i32(i32,i32)");
    expect_invalid(next, clamp, args, 2);
    expect_value(next, fresh, name, 4, 10, 2, 4);
    CHECK(novaclr_destroy(next) == 0);
    printf("TASK-004 NovaCLR %s C01=0,4,10 C02=10 edges=49 seed=0x4e434c52 pairs=256 OK\n",
           name);
    return 0;
}
