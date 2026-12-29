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

static uint64_t resolve(uint64_t image, const char *type, const char *name) {
    uint64_t method = 0;
    CHECK(novaclr_resolve(context, image, type, name, "i32(i32)", &method) == 0);
    return method;
}

static uint64_t unresolved(uint64_t image, const char *name, const char *owner, const char *reason) {
    const uint64_t method = resolve(image, "Guest", name);
    int32_t x = 7, result = 88444;
    CHECK(novaclr_invoke_i32(context, method, &x, 1, &result) == 5);
    CHECK(result == 88444);
    char message[1024] = {0};
    uint32_t size = 0;
    CHECK(novaclr_diagnostic(message, sizeof message, &size) == 0);
    if ((owner && !strstr(message, owner)) || (reason && !strstr(message, reason))) {
        fprintf(stderr, "wrong missing dependency diagnostic for %s: %s\n", name, message);
        CHECK(0);
    }
    return method;
}

int main(int argc, char **argv) {
    CHECK(argc == 6);
    uint64_t stale = 0;
    unsigned late = 0;
    for (unsigned order = 0; order < 2; ++order) {
        CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0);
        uint64_t images[4] = {0};
        uint64_t cold_handle = 0;
        uint64_t fail_handle = 0;
        for (unsigned i = 0; i < 4; ++i) {
            const unsigned slot = order ? 3 - i : i;
            if (order && slot == 1) {
                /* Client and Leaf loaded; Middle and Root missing. */
                cold_handle = unresolved(images[3], "Cold", "Leaf.dll!Chain.Box+Cold..cctor",
                                         "unavailable imported static owner");
                ++late;
            }
            if (order && slot == 0) {
                /* Client, Leaf, Middle loaded; Root still missing. */
                int32_t x = 7, result = 88444;
                CHECK(novaclr_invoke_i32(context, cold_handle, &x, 1, &result) == 5);
                CHECK(result == 88444);
                char message[1024] = {0};
                uint32_t size = 0;
                CHECK(novaclr_diagnostic(message, sizeof message, &size) == 0);
                if (!strstr(message, "Middle.dll!Chain.Bridge+Step..cctor") ||
                    !strstr(message, "unavailable imported static owner")) {
                    fprintf(stderr, "wrong transitive base diagnostic: %s\n", message);
                    CHECK(0);
                }
                fail_handle = unresolved(images[3], "FailEnd", "Middle.dll!Chain.Bridge+FailingStep..cctor",
                                         "unavailable imported static owner");
                ++late;
            }
            images[slot] = load(argv[1 + slot]);
        }
        if (order && stale) {
            int32_t x = 12, result = 77333;
            CHECK(novaclr_invoke_i32(context, stale, &x, 1, &result) == 2);
            CHECK(result == 77333);
        }
        FILE *trace = fopen(argv[5], "r");
        CHECK(trace != NULL);
        char name[32];
        unsigned count = 0;
        int32_t x, expected, status;
        while (fscanf(trace, "%31s %" SCNd32 " %" SCNd32 " %" SCNd32,
                      name, &x, &expected, &status) == 4) {
            CHECK(status == 0 || status == 6);
            uint64_t method;
            if (cold_handle && strcmp(name, "Cold") == 0) method = cold_handle;
            else if (fail_handle && strcmp(name, "FailEnd") == 0) method = fail_handle;
            else method = resolve(images[3], "Guest", name);
            int32_t result = 11223344;
            const int32_t code = novaclr_invoke_i32(context, method, &x, 1, &result);
            if (code != status || result != (status ? 11223344 : expected)) {
                fprintf(stderr, "row %u %s(%d) expected=%d status=%d, actual=%d status=%d\n",
                        count + 1, name, x, expected, status, result, code);
                CHECK(0);
            }
            if (code == 6) {
                char message[1024] = {0};
                uint32_t size = 0;
                CHECK(novaclr_diagnostic(message, sizeof message, &size) == 0);
                if (strcmp(name, "FailEnd") == 0 || strcmp(name, "FailEndSibling") == 0) {
                    if (!strstr(message, "System.TypeInitializationException") ||
                        !strstr(message, "Root.dll!Chain.Frame+Group+Failing..cctor")) {
                        fprintf(stderr, "wrong FailEnd diagnostic: %s\n", message);
                        CHECK(0);
                    }
                } else if (strcmp(name, "FailLazy") == 0 || strcmp(name, "FailLazySibling") == 0) {
                    if (!strstr(message, "System.TypeInitializationException") ||
                        !strstr(message, "Root.dll!Chain.Frame+Group+LazyFail.Build")) {
                        fprintf(stderr, "wrong FailLazy diagnostic: %s\n", message);
                        CHECK(0);
                    }
                } else {
                    if (!strstr(message, "System.MissingFieldException")) {
                        fprintf(stderr, "wrong MissingField diagnostic for %s: %s\n", name, message);
                        CHECK(0);
                    }
                }
            }
            ++count;
        }
        CHECK(feof(trace) && fclose(trace) == 0 && count == 42);
        stale = resolve(images[3], "Guest", "Cold");
        CHECK(novaclr_destroy(context) == 0);
        context = 0;
    }
    printf("NestedReadonly contexts=2 rows=84 stale=1 late=%u\n", late);
    return 0;
}
