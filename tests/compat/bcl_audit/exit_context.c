/* Windows x64 child for the ExitCode context and batch contracts.
 * Compile against the same library as priority_plain. Arguments are supplied
 * by exit_code.py. Managed writes must never control this C process's return. */
#ifdef _MSC_VER
#define _CRT_SECURE_NO_WARNINGS
#endif
#include "novaclr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t load(uint64_t context, const char *path) {
    uint64_t image = 0;
    FILE *file = fopen(path, "rb");
    if (!file) return 0;
    const long size = fseek(file, 0, SEEK_END) ? -1L : ftell(file);
    uint8_t *bytes = size > 0 && size <= 64 * 1024 * 1024 ? malloc((size_t)size) : NULL;
    if (bytes && !fseek(file, 0, SEEK_SET) && fread(bytes, 1, (size_t)size, file) == (size_t)size &&
        novaclr_load(context, bytes, (uint32_t)size, &image)) image = 0;
    free(bytes);
    fclose(file);
    return image;
}

static uint64_t resolve(uint64_t context, uint64_t image, const char *name) {
    uint64_t method = 0;
    if (!image || novaclr_resolve(context, image, "Entry", name, "i32(i32)", &method)) return 0;
    return method;
}

static int check(uint64_t context, uint64_t method, int32_t x, int32_t code, int32_t expected) {
    int32_t result = 0x365421;
    const int32_t status = novaclr_invoke_i32(context, method, &x, 1, &result);
    if (method && status == code && result == (code ? 0x365421 : expected)) return 1;
    fprintf(stderr, "status=%" PRId32 " result=%" PRId32 "\n", status, result);
    return 0;
}

#define CHECK(expression) do { if (!(expression)) { \
    fprintf(stderr, "failed line %d: %s\n", __LINE__, #expression); \
    return 1; \
} } while (0)

int main(int argc, char **argv) {
    if (argc != 7 || strcmp(argv[1], "--isolated-guest")) return 77;
    uint64_t context = 0;
    CHECK(!novaclr_create(NOVACLR_ABI_V1, &context));
    const uint64_t app = load(context, argv[2]);
    const uint64_t read = resolve(context, app, "Read");
    const uint64_t set = resolve(context, app, "Set");
    const uint64_t swap = resolve(context, app, "Exchange");
    const uint64_t fault = resolve(context, app, "Fault");
    CHECK(read && set && swap && fault);
    CHECK(check(context, set, 77, 5, 0));
    CHECK(load(context, argv[3]));
    CHECK(check(context, set, 88, 5, 0));
    CHECK(load(context, argv[4]));
    CHECK(check(context, read, 0, 0, 0));
    CHECK(check(context, set, INT32_MIN, 0, INT32_MIN));

    /* Loading another DLL rebuilds the bindings, not the guest process. */
    const uint64_t a = resolve(context, load(context, argv[5]), "ExitRead");
    CHECK(check(context, a, 1, 0, INT32_MIN));
    CHECK(check(context, set, INT32_MAX, 0, INT32_MAX));
    const uint64_t b = resolve(context, load(context, argv[6]), "State");
    CHECK(check(context, b, -1, 0, INT32_MAX));
    CHECK(check(context, a, 0, 0, INT32_MAX));
    const int32_t values[3] = {9, -11, 12};
    int32_t results[3] = {44, 55, 66};
    CHECK(!novaclr_invoke_i32_batch(context, swap, values, 1, 3, results));
    CHECK(results[0] == INT32_MAX && results[1] == ~9 && results[2] == ~-11);
    CHECK(check(context, b, 0, 0, ~12));

    /* Failure rolls back publication of host results. The managed service
     * write immediately preceding the exception remains observable. */
    CHECK(novaclr_invoke_i32_batch(context, fault, values, 1, 3, results) == 6);
    CHECK(results[0] == INT32_MAX && results[1] == ~9 && results[2] == ~-11);
    CHECK(check(context, read, 0, 0, -11));
    CHECK(check(context, fault, -31, 6, 0));
    CHECK(check(context, a, 0, 0, -31));
    CHECK(!novaclr_destroy(context));

    uint64_t next = 0;
    CHECK(!novaclr_create(NOVACLR_ABI_V1, &next) && next != context);
    CHECK(load(next, argv[4]) && load(next, argv[3]));
    const uint64_t fresh = load(next, argv[2]);
    CHECK(check(next, set, 29, 2, 0));
    CHECK(check(next, resolve(next, fresh, "Read"), 0, 0, 0));
    CHECK(check(next, resolve(next, fresh, "Set"), 23, 0, 23));
    CHECK(!novaclr_destroy(next));
    puts("PASS linked reads, side effects, batch publication, teardown and host isolation");
    return 0;
}
