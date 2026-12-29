/* Sequential ABI replay only. No claim about inter-thread ordering. */
#ifdef _MSC_VER
#define _CRT_SECURE_NO_WARNINGS
#endif
#include "novaclr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const int32_t sentinel = INT32_C(0x4e6f7661);

static void fail(int line, const char *condition) {
    char message[2048] = {0};
    uint32_t needed = 0;
    (void)novaclr_diagnostic(message, sizeof message, &needed);
    fprintf(stderr, "volatile_exec line %d: %s (%s)\n", line, condition, message);
    exit(EXIT_FAILURE);
}

#define CHECK(test) do { if (!(test)) fail(__LINE__, #test); } while (0)

static uint64_t load(uint64_t context, const char *path) {
    FILE *file = fopen(path, "rb");
    CHECK(file && fseek(file, 0, SEEK_END) == 0);
    long length = ftell(file);
    CHECK(length > 0 && (uint64_t)length <= UINT32_MAX && fseek(file, 0, SEEK_SET) == 0);
    uint8_t *bytes = malloc((size_t)length);
    CHECK(bytes && fread(bytes, 1, (size_t)length, file) == (size_t)length);
    CHECK(fclose(file) == 0);
    uint64_t assembly = 0;
    CHECK(novaclr_load(context, bytes, (uint32_t)length, &assembly) == 0 && assembly);
    free(bytes);
    return assembly;
}

static uint64_t resolve(uint64_t context, uint64_t image, const char *name) {
    uint64_t method = 0;
    CHECK(novaclr_resolve(context, image, "VolatileCases", name, "i32(i32)", &method) == 0);
    CHECK(method);
    return method;
}

static void replay(uint64_t context, const uint64_t images[2], const char *path) {
    FILE *input = fopen(path, "r");
    CHECK(input);
    unsigned calls = 0, executed = 0, faults = 0, batches = 0;
    char line[128];
    while (fgets(line, sizeof line, input)) {
        int image, count, fault;
        char name[32], site[16];
        CHECK(sscanf(line, "%d %31s %d %d %15s", &image, name, &count, &fault, site) == 5);
        CHECK((image == 0 || image == 1) && (count == 1 || count == 3));
        CHECK(fault >= -1 && fault < count);
        const uint64_t method = resolve(context, images[image], name);
        int32_t args[3], expected[3], result[3] = {sentinel, sentinel, sentinel};
        for (int i = 0; i < count; ++i) {
            CHECK(fgets(line, sizeof line, input));
            CHECK(sscanf(line, "%" SCNd32 " %" SCNd32, args + i, expected + i) == 2);
        }
        const int32_t status = count == 1
            ? novaclr_invoke_i32(context, method, args, 1, result)
            : novaclr_invoke_i32_batch(context, method, args, 1, (uint32_t)count, result);
        if (status != (fault < 0 ? 0 : 6)) {
            fprintf(stderr, "image=%d call=%u method=%s status=%" PRId32 "\n",
                    image, calls, name, status);
            fail(__LINE__, "unexpected invocation status");
        }
        if (fault >= 0) {
            char diagnostic[2048];
            uint32_t needed = 0;
            CHECK(novaclr_diagnostic(diagnostic, sizeof diagnostic, &needed) == 0);
            CHECK(strstr(diagnostic, "System.DivideByZeroException"));
            CHECK(strstr(diagnostic, name) && strstr(diagnostic, site));
            if (count > 1) {
                CHECK(fault == 1 && strstr(diagnostic, "row=1 "));
            }
            ++faults;
        }
        for (int i = 0; i < count; ++i) {
            const int32_t want = fault < 0 ? expected[i] : sentinel;
            if (result[i] != want) {
                fprintf(stderr, "image=%d call=%u method=%s row=%d expected=%" PRId32
                        " got=%" PRId32 "\n", image, calls, name, i, want, result[i]);
                fail(__LINE__, "unexpected output");
            }
        }
        ++calls;
        executed += (unsigned)(fault < 0 ? count : fault + 1);
        batches += count > 1;
    }
    CHECK(feof(input) && !ferror(input) && fclose(input) == 0);
    CHECK(calls == 20 && executed == 27 && faults == 2 && batches == 4);
}

int main(int argc, char **argv) {
    CHECK(argc == 8);
    uint64_t context = 0;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context);
    const uint64_t images[] = {load(context, argv[1]), load(context, argv[1])};
    CHECK(images[0] != images[1]);
    replay(context, images, argv[2]);
    for (int i = 3; i < argc; ++i) {
        const uint64_t method = resolve(context, load(context, argv[i]), "Read");
        const int32_t argument = 0;
        int32_t result = sentinel;
        const int32_t status = novaclr_invoke_i32(context, method, &argument, 1, &result);
        if (status != 5 || result != sentinel) {
            fprintf(stderr, "invalid binding %s status=%" PRId32 "\n", argv[i], status);
            fail(__LINE__, "unsupported modifier must leave the result untouched");
        }
    }
    CHECK(novaclr_destroy(context) == 0);
    puts("volatile_exec sequential calls=20 executed=27 batches=4 faults=2 rejected=5");
    return 0;
}
