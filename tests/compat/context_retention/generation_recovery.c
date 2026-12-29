/* Public ABI only. The two Catalog payloads have the same assembly identity. */
#include "novaclr.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const int32_t inputs[] = {0, 1, -1, INT32_MIN, INT32_MAX};
static const char *const names[] = {"ExplicitFirst", "ImplicitFirst"};
enum { rows = 5, entries = 2, generations = 3, sentinel = 12345678 };

static void failure(int line, const char *check) {
    char text[1024] = {0};
    uint32_t needed = 0;
    novaclr_diagnostic(text, sizeof text, &needed);
    fprintf(stderr, "generation recovery line %d failed (%s), last ABI diagnostic: %s\n",
            line, check, text);
    exit(1);
}

#define CHECK(test) do { if (!(test)) failure(__LINE__, #test); } while (0)

static uint64_t load(uint64_t context, const char *path) {
    FILE *file = NULL;
#ifdef _MSC_VER
    CHECK(fopen_s(&file, path, "rb") == 0);
#else
    file = fopen(path, "rb");
#endif
    CHECK(file && fseek(file, 0, SEEK_END) == 0);
    const long size = ftell(file);
    CHECK(size > 0 && size <= 64 * 1024 * 1024 && fseek(file, 0, SEEK_SET) == 0);
    uint8_t *data = malloc((size_t)size);
    CHECK(data && fread(data, 1, (size_t)size, file) == (size_t)size && fclose(file) == 0);
    uint64_t image = 0;
    CHECK(novaclr_load(context, data, (uint32_t)size, &image) == 0 && image);
    free(data);
    return image;
}

static uint64_t resolve(uint64_t context, uint64_t image, int entry) {
    uint64_t method = 0;
    CHECK(novaclr_resolve(context, image, "Registered", names[entry], "i32(i32)", &method) == 0);
    CHECK(method);
    return method;
}

static void diagnostic(const char *location, int batch) {
    char text[1024];
    uint32_t needed = 0;
    CHECK(novaclr_diagnostic(text, sizeof text, &needed) == 0 && needed > 1);
    CHECK(strstr(text, location));
    CHECK(batch ? strstr(text, "row=0 ") != NULL : strstr(text, "row=") == NULL);
}

static void exercise(uint64_t context, uint64_t image, const uint64_t *methods,
                     int32_t mask, const char *reason) {
    for (int i = 0; i < entries; ++i) {
        CHECK(resolve(context, image, i) == methods[i]);
        int32_t value = sentinel;
        CHECK(novaclr_invoke_i32(context, methods[i], inputs, 1, &value) == (reason ? 5 : 0));
        CHECK(value == (reason ? sentinel : (inputs[0] ^ mask)));
        if (reason) diagnostic(reason, 0);

        int32_t output[rows + 2];
        for (int k = 0; k < rows + 2; ++k) output[k] = sentinel;
        CHECK(novaclr_invoke_i32_batch(context, methods[i], inputs, 1, rows, output + 1) == (reason ? 5 : 0));
        CHECK(output[0] == sentinel && output[rows + 1] == sentinel);
        for (int k = 0; k < rows; ++k) {
            CHECK(output[k + 1] == (reason ? sentinel : (inputs[k] ^ mask)));
        }
        if (reason) diagnostic(reason, 1);
    }
}

int main(int argc, char **argv) {
    CHECK(argc == 5 && novaclr_abi_version() == NOVACLR_ABI_V1);
    uint64_t contexts[generations], images[generations], methods[generations][entries];
    for (int g = 0; g < generations; ++g) {
        uint64_t context = 0;
        CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context);
        contexts[g] = context;
        images[g] = load(context, argv[1]);
        for (int i = 0; i < entries; ++i) methods[g][i] = resolve(context, images[g], i);

        // Resolve matching fresh rows before testing every retired generation.
        for (int old = 0; old < g; ++old) {
            uint64_t method = UINT64_MAX;
            CHECK(contexts[old] != context && images[old] != images[g]);
            CHECK(novaclr_resolve(context, images[old], "Registered", names[0],
                                  "i32(i32)", &method) == 2 && method == UINT64_MAX);
            for (int i = 0; i < entries; ++i) {
                int32_t value = sentinel;
                CHECK(novaclr_invoke_i32(context, methods[old][i], inputs, 1, &value) == 2);
                CHECK(novaclr_invoke_i32(contexts[old], methods[g][i], inputs, 1, &value) == 2);
                CHECK(value == sentinel);
            }
        }

        exercise(context, images[g], methods[g], 0,
                 "IL_0001: unbound external method [Registered.dll!Registered.Probe]");
        load(context, argv[2]);
        exercise(context, images[g], methods[g], 0,
                 "0x06000001 IL_0001: assembly: missing identity [Referenced.dll!Loaded.Referenced.Invoke]");
        load(context, argv[3 + g % 2]);
        exercise(context, images[g], methods[g], g % 2 ? 70 : 28, NULL);

        // A second definition makes the static edge ambiguous, including for
        // handles that just successfully executed the previous call graph.
        load(context, argv[4 - g % 2]);
        exercise(context, images[g], methods[g], 0,
                 "0x06000001 IL_0001: assembly: ambiguous identity [Referenced.dll!Loaded.Referenced.Invoke]");
        CHECK(novaclr_destroy(context) == 0);
        int32_t closed = sentinel;
        CHECK(novaclr_invoke_i32(context, methods[g][0], inputs, 1, &closed) == 2 && closed == sentinel);
    }
    puts("Registered recovery generations=3 payloads=original,replacement,original entries=2");
    return 0;
}
