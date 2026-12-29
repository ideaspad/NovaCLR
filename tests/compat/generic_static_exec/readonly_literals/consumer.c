#define _CRT_SECURE_NO_WARNINGS
#include "novaclr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t context;

static void check(int ok, int line) {
    if (ok) return;
    char message[1024] = {0};
    uint32_t size = 0;
    (void)novaclr_diagnostic(message, sizeof message, &size);
    fprintf(stderr, "line %d %s\n", line, message);
    if (context) (void)novaclr_destroy(context);
    exit(1);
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

static void invoke(uint64_t method, const char *name, int32_t x, int32_t expected, int32_t status) {
    const int32_t sentinel = 11223344;
    int32_t result = sentinel;
    const int32_t code = novaclr_invoke_i32(context, method, &x, 1, &result);
    if (code != status || result != (status ? sentinel : expected)) {
        fprintf(stderr, "%s(%d) expected value=%d status=%d, got value=%d status=%d\n",
                name, x, expected, status, result, code);
        CHECK(0);
    }
    if (code == 6) {
        char message[1024] = {0};
        uint32_t size = 0;
        CHECK(novaclr_diagnostic(message, sizeof message, &size) == 0);
        CHECK(strstr(message, "System.MissingFieldException") != NULL);
    }
}

int main(int argc, char **argv) {
    CHECK(argc == 5);
    uint64_t stale = 0;
    for (unsigned order = 0; order < 2; ++order) {
        CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0);
        uint64_t client;
        uint64_t left = 0, number = 0;
        if (order == 0) {
            (void)load(argv[1]);
            (void)load(argv[2]);
            client = load(argv[3]);
        } else {
            client = load(argv[3]);
            (void)load(argv[2]);
            // Peer exposes identically named fields and colliding FieldDefs.
            // It cannot satisfy the missing Store AssemblyRef.
            left = resolve(client, "Left");
            number = resolve(client, "Number");
            invoke(left, "Left before Store", 7, 0, 5);
            invoke(number, "Number before Store", 7, 0, 5);
            (void)load(argv[1]);
            invoke(stale, "stale", 12, 0, 2);
        }
        FILE *trace = fopen(argv[4], "r");
        CHECK(trace != NULL);
        char name[32];
        unsigned count = 0;
        int32_t x, expected, status;
        while (fscanf(trace, "%31s %" SCNd32 " %" SCNd32 " %" SCNd32,
                      name, &x, &expected, &status) == 4) {
            CHECK(status == 0 || status == 6);
            uint64_t method;
            if (left && strcmp(name, "Left") == 0) method = left;
            else if (number && strcmp(name, "Number") == 0) method = number;
            else method = resolve(client, name);
            invoke(method, name, x, expected, status);
            ++count;
        }
        CHECK(feof(trace) && fclose(trace) == 0 && count == 29);
        stale = resolve(client, "Number");
        CHECK(novaclr_destroy(context) == 0);
        context = 0;
    }
    puts("ReadonlyLiterals contexts=2 rows=58 stale=1 late=2");
    return 0;
}
