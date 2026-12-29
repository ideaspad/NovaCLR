/* TASK-010. This file must work alone with the installed C header and library. */
#include "novaclr.h"

#include <stdio.h>
#include <stdlib.h>

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "batch consumer failed at line %d: %s\n", __LINE__, #expr); \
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
    CHECK(file != NULL && fseek(file, 0, SEEK_END) == 0);
    const long length = ftell(file);
    CHECK(length > 0 && (uint64_t)length <= UINT32_MAX);
    CHECK(fseek(file, 0, SEEK_SET) == 0);
    const uint32_t size = (uint32_t)length;
    uint8_t *bytes = (uint8_t *)malloc(size);
    CHECK(bytes != NULL && fread(bytes, 1, size, file) == size);
    CHECK(fclose(file) == 0);
    uint64_t assembly = 0;
    CHECK(novaclr_load(context, bytes, size, &assembly) == 0 && assembly != 0);
    free(bytes);
    return assembly;
}

static void check_row_limits(uint64_t context, uint64_t extension) {
    const uint32_t limit = 65536;
    int32_t *args = (int32_t *)malloc((limit + 1) * sizeof *args);
    int32_t *results = (int32_t *)malloc((limit + 1) * sizeof *results);
    CHECK(args != NULL && results != NULL);
    for (uint32_t i = 0; i <= limit; ++i) {
        args[i] = (int32_t)(i % 17) - 3;
        results[i] = -99;
    }
    CHECK(novaclr_invoke_i32_batch(context, extension, args, 1, 0, results) == 2);
    CHECK(novaclr_invoke_i32_batch(context, extension, args, 1, limit + 1, results) == 2);
    for (uint32_t i = 0; i <= limit; ++i) {
        CHECK(results[i] == -99);
    }
    CHECK(novaclr_invoke_i32_batch(context, extension, args, 1, limit, results) == 0);
    for (uint32_t i = 0; i < limit; ++i) {
        const int32_t x = (int32_t)(i % 17) - 3;
        CHECK(args[i] == x);
        CHECK(results[i] == (x < 0 ? 0 : x > 10 ? 10 : x));
    }
    CHECK(results[limit] == -99);
    free(results);
    free(args);
}

int main(int argc, char **argv) {
    CHECK(argc == 2 && novaclr_abi_version() == NOVACLR_ABI_V1);
    uint64_t context = 0, clamp = 0, extension = 0;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0);
    const uint64_t assembly = load_probe(context, argv[1]);
    CHECK(novaclr_resolve(context, assembly, "Probe", "Clamp", "i32(i32,i32)", &clamp) == 0);
    CHECK(novaclr_resolve(context, assembly, "Probe", "ViaExtension", "i32(i32)", &extension) == 0);
    const int32_t args[] = {-1, 10, 4, 10, 11, 10};
    int32_t results[] = {-1, -2, -3};
    CHECK(novaclr_invoke_i32_batch(context, clamp, args, 2, 1, results) == 0);
    CHECK(results[0] == 0 && results[1] == -2 && results[2] == -3);
    CHECK(novaclr_invoke_i32_batch(context, clamp, args, 2, 3, results) == 0);
    CHECK(results[0] == 0 && results[1] == 4 && results[2] == 10);

    /* An early write of row 0 would change the x of row 1 from 4 to 0. */
    int32_t overlap[] = {-1, 10, 4, 10, 11, 10};
    CHECK(novaclr_invoke_i32_batch(context, clamp, overlap, 2, 3, overlap + 2) == 0);
    CHECK(overlap[0] == -1 && overlap[1] == 10 && overlap[5] == 10);
    CHECK(overlap[2] == 0 && overlap[3] == 4 && overlap[4] == 10);
    int32_t in_place[] = {INT32_MIN, -1, 6, INT32_MAX};
    CHECK(novaclr_invoke_i32_batch(context, extension, in_place, 1, 4, in_place) == 0);
    CHECK(in_place[0] == 0 && in_place[1] == 0 && in_place[2] == 6 && in_place[3] == 10);
    check_row_limits(context, extension);
    CHECK(novaclr_destroy(context) == 0);
    results[0] = -1;
    results[1] = -2;
    results[2] = -3;
    CHECK(novaclr_invoke_i32_batch(context, clamp, args, 2, 3, results) == 2);
    CHECK(results[0] == -1 && results[1] == -2 && results[2] == -3);
    uint64_t next = 0, fresh = 0;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &next) == 0 && next != context);
    const uint64_t reloaded = load_probe(next, argv[1]);
    CHECK(novaclr_resolve(next, reloaded, "Probe", "Clamp", "i32(i32,i32)", &fresh) == 0);
    CHECK(novaclr_invoke_i32_batch(next, clamp, args, 2, 3, results) == 2);
    CHECK(results[0] == -1 && results[1] == -2 && results[2] == -3);
    CHECK(novaclr_invoke_i32_batch(next, fresh, args, 2, 3, results) == 0);
    CHECK(results[0] == 0 && results[1] == 4 && results[2] == 10);
    CHECK(novaclr_destroy(next) == 0);
    puts("TASK-010 batch consumer OK");
    return 0;
}
