#ifdef _MSC_VER
#define _CRT_SECURE_NO_WARNINGS
#endif
#include "novaclr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t context;
static const int32_t sentinel = 0x36594371;
static const int32_t inputs[] = {17, -9};

static void fail(const char *expression, int line) {
    char text[1024] = {0};
    uint32_t needed = 0;
    (void)novaclr_diagnostic(text, sizeof text, &needed);
    fprintf(stderr, "line %d: %s\n%s\n", line, expression, text);
    if (context) {
        (void)novaclr_destroy(context);
    }
    exit(EXIT_FAILURE);
}

#define CHECK(test) do { if (!(test)) fail(#test, __LINE__); } while (0)

static uint64_t load(const char *path) {
    FILE *file = fopen(path, "rb");
    CHECK(file && !fseek(file, 0, SEEK_END));
    const long size = ftell(file);
    CHECK(size > 0 && size < 64L * 1024 * 1024 && !fseek(file, 0, SEEK_SET));
    uint8_t *bytes = malloc((size_t)size);
    CHECK(bytes && fread(bytes, 1, (size_t)size, file) == (size_t)size);
    CHECK(!fclose(file));
    uint64_t image = 0;
    const int32_t status = novaclr_load(context, bytes, (uint32_t)size, &image);
    free(bytes);
    CHECK(!status && image);
    return image;
}

static uint64_t resolve(uint64_t image, const char *name) {
    uint64_t method = 0;
    CHECK(!novaclr_resolve(context, image, "Registered.Entry", name, "i32(i32)", &method));
    CHECK(method);
    return method;
}

static void report(const char *phase, const char *method, int batch, int32_t status, const int32_t *out) {
    char text[1024] = {0};
    uint32_t needed = 0;
    if (status) {
        CHECK(out[0] == sentinel && out[1] == sentinel);
        CHECK(!novaclr_diagnostic(text, sizeof text, &needed) && needed > 1);
        CHECK(!strpbrk(text, "\t\r\n"));
        CHECK(batch ? strstr(text, "row=0 ") != NULL : strstr(text, "row=") == NULL);
    }
    CHECK(out[2] == sentinel && (batch || out[1] == sentinel));
    printf("%s\t%s\t%s\t%" PRId32 "\t%" PRId32 "\t%" PRId32 "\t%s\n",
           phase, method, batch ? "batch" : "single", status, out[0], out[1], text);
}

static void inspect(const char *phase, int count, char **names, const uint64_t *methods) {
    for (int i = 0; i < count; ++i) {
        int32_t single[3] = {sentinel, sentinel, sentinel};
        int32_t batch[3] = {sentinel, sentinel, sentinel};
        const int32_t first = novaclr_invoke_i32(context, methods[i], inputs, 1, single);
        report(phase, names[i], 0, first, single);
        const int32_t second = novaclr_invoke_i32_batch(context, methods[i], inputs, 1, 2, batch);
        report(phase, names[i], 1, second, batch);
    }
}

/* One process per scenario. Do not perform an implicit name lookup before
 * the first managed call. The registry may contain zero, one or two images. */
static int streams(int argc, char **argv) {
    CHECK(argc >= 7 && argc <= 134 && novaclr_abi_version() == NOVACLR_ABI_V1);
    CHECK(!novaclr_create(NOVACLR_ABI_V1, &context));
    const uint64_t caller = load(argv[3]);
    const int count = argc - 6;
    uint64_t methods[128];
    for (int i = 0; i < count; ++i) {
        methods[i] = resolve(caller, argv[i + 6]);
    }
    uint64_t previous = caller;
    for (int i = 4; i < 6; ++i) {
        if (strcmp(argv[i], "-") != 0) {
            const uint64_t current = load(argv[i]);
            CHECK(current != caller && current != previous);
            previous = current;
        }
    }
    inspect(argv[2], count, argv + 6, methods);
    CHECK(!novaclr_destroy(context));
    return EXIT_SUCCESS;
}

int main(int argc, char **argv) {
    if (argc > 1 && !strcmp(argv[1], "--streams")) {
        return streams(argc, argv);
    }
    CHECK(argc > 4 && argc <= 132 && novaclr_abi_version() == NOVACLR_ABI_V1);
    const int count = argc - 4;
    char **names = argv + 4;
    uint64_t methods[128];
    uint64_t stale = 0;
    for (int reverse = 0; reverse <= 1; ++reverse) {
        CHECK(!novaclr_create(NOVACLR_ABI_V1, &context));
        const uint64_t caller = load(argv[1]);
        for (int i = 0; i < count; ++i) {
            methods[i] = resolve(caller, names[i]);
        }
        if (reverse) {
            int32_t value = sentinel;
            CHECK(novaclr_invoke_i32(context, stale, inputs, 1, &value) == 2 && value == sentinel);
        }
        inspect(reverse ? "reset" : "bare", count, names, methods);
        const uint64_t first = load(argv[2 + reverse]);
        inspect(reverse ? "core" : "runtime", count, names, methods);
        CHECK(load(argv[3 - reverse]) != first);
        inspect(reverse ? "reloaded" : "both", count, names, methods);
        CHECK(load(argv[2 + reverse]) != first);
        inspect(reverse ? "duplicate-core" : "duplicate-runtime", count, names, methods);
        stale = methods[0];
        CHECK(!novaclr_destroy(context));
        context = 0;
    }
    return EXIT_SUCCESS;
}
