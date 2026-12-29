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

static uint64_t resolve(uint64_t image, const char *name) {
    uint64_t method = 0;
    CHECK(novaclr_resolve(context, image, "Guest", name, "i32(i32)", &method) == 0);
    return method;
}

static void refuse(uint64_t method, int expected) {
    int32_t arg = 1, result = 111111;
    CHECK(novaclr_invoke_i32(context, method, &arg, 1, &result) == expected && result == 111111);
}

int main(int argc, char **argv) {
    CHECK(argc == 6);
    const int right = strcmp(argv[5], "right") == 0;
    const char *first = right ? "RightType" : "LeftType";
    uint64_t stale = 0;
    for (int round = 0; round < 3; ++round) {
        CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0);
        const int order = round == 2 ? right : round;
        (void)load(argv[1 + order]);
        const uint64_t client = load(argv[3]);
        if (round) refuse(stale, 2);
        const uint64_t handle = resolve(client, first);
        if (round == 2) refuse(handle, 5);
        (void)load(argv[2 - order]);

        FILE *trace = fopen(argv[4], "r");
        CHECK(trace != NULL);
        char name[32];
        int count = 0;
        int32_t x, status, expected;
        while (fscanf(trace, "%31s %" SCNd32 " %" SCNd32 " %" SCNd32, name, &x, &status, &expected) == 4) {
            const uint64_t method = strcmp(name, first) == 0 ? handle : resolve(client, name);
            int32_t result = 111111;
            const int32_t code = novaclr_invoke_i32(context, method, &x, 1, &result);
            if (code != status || result != expected)
                fprintf(stderr, "%s round=%d expected=%d actual=%d status=%d\n", name, round, expected, result, code);
            CHECK(code == status && result == expected);
            if (status == 6) {
                char message[1024] = {0};
                uint32_t size = 0;
                CHECK(novaclr_diagnostic(message, sizeof message, &size) == 0);
                CHECK(strstr(message, "System.TypeInitializationException") != NULL);
            }
            ++count;
        }
        CHECK(feof(trace) && fclose(trace) == 0 && count == 11);
        stale = handle;
        CHECK(novaclr_destroy(context) == 0);
        context = 0;
    }
    puts("ModuleCycle contexts=3 rows=33 stale=2 recovered=1");
    return 0;
}
