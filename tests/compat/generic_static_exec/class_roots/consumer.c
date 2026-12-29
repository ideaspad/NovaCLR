#define _CRT_SECURE_NO_WARNINGS
#include "novaclr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t context;

static void check(int ok, int line) {
    if (!ok) {
        char message[1024] = {0};
        uint32_t size = 0;
        (void)novaclr_diagnostic(message, sizeof message, &size);
        fprintf(stderr, "line %d %s\n", line, message);
        if (context) (void)novaclr_destroy(context);
        exit(1);
    }
}
#define CHECK(expr) check((expr), __LINE__)

static uint64_t load(const char *path) {
    FILE *input = fopen(path, "rb");
    CHECK(input != NULL && fseek(input, 0, SEEK_END) == 0);
    const long size = ftell(input);
    CHECK(size > 0 && fseek(input, 0, SEEK_SET) == 0);
    uint8_t *bytes = malloc((size_t)size);
    CHECK(bytes != NULL && fread(bytes, 1, (size_t)size, input) == (size_t)size);
    CHECK(fclose(input) == 0);
    uint64_t image = 0;
    CHECK(novaclr_load(context, bytes, (uint32_t)size, &image) == 0);
    free(bytes);
    return image;
}

static uint64_t resolve(uint64_t image, unsigned client, const char *name) {
    uint64_t method = 0;
    CHECK(novaclr_resolve(context, image, client ? "Guest" : "Shared.Home", name, "i32(i32)", &method) == 0);
    return method;
}

static void refuse(uint64_t method, int expected) {
    int32_t arg = 1, result = 111111;
    CHECK(novaclr_invoke_i32(context, method, &arg, 1, &result) == expected && result == 111111);
}

int main(int argc, char **argv) {
    CHECK(argc == 4 || (argc == 5 && strcmp(argv[3], "plain") == 0));
    uint64_t stale = 0;
    for (unsigned run = 0; run != 2; ++run) {
        CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0);
        uint64_t images[2];
        images[run] = load(argv[1 + run]);
        images[run ^ 1] = load(argv[1 + (run ^ 1)]);
        if (run) refuse(stale, 2);
        FILE *trace = fopen(argv[argc - 1], "r");
        CHECK(trace != NULL);
        char name[32];
        unsigned client, count = 0;
        int32_t x, status, expected;
        while (fscanf(trace, "%u %31s %" SCNd32 " %" SCNd32 " %" SCNd32, &client, name, &x, &status, &expected) == 5) {
            CHECK(client <= 1);
            const uint64_t method = resolve(images[client], client, name);
            int32_t result = 111111;
            const int32_t code = novaclr_invoke_i32(context, method, &x, 1, &result);
            if (code != status || result != expected)
                fprintf(stderr, "%s input=%d expected=%d actual=%d status=%d\n", name, x, expected, result, code);
            CHECK(code == status && result == expected);
            if (++count == 4 && argc == 4) refuse(resolve(images[1], 1, "Unsupported"), 5);
        }
        CHECK(feof(trace) && fclose(trace) == 0 && count == (argc == 4 ? 44u : 7u));
        stale = resolve(images[1], 1, "Make");
        CHECK(novaclr_destroy(context) == 0);
        context = 0;
    }
    puts(argc == 4 ? "ClassReferenceStatics contexts=2 rows=88 stale=1 unsupported=2"
                   : "PlainClassStatics contexts=2 rows=14 stale=1");
    return 0;
}
