/* The public ABI owns one active context. Replay the owner-only prefix in
 * two fresh contexts in sequence, with two live image handles in each. */
#ifdef _MSC_VER
#define _CRT_SECURE_NO_WARNINGS
#endif
#include "novaclr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t context;
static void fail(const char *expr, int line) {
    char text[1024] = {0};
    uint32_t needed = 0;
    (void)novaclr_diagnostic(text, sizeof text, &needed);
    fprintf(stderr, "public vector line %d %s\n%s\n", line, expr, text);
    if (context) (void)novaclr_destroy(context);
    exit(EXIT_FAILURE);
}
#define CHECK(x) do { if (!(x)) fail(#x, __LINE__); } while (0)

static uint64_t resolve(uint64_t image, const char *name) {
    uint64_t method = 0;
    CHECK(novaclr_resolve(context, image, "ThreadVectors", name, "i32(i32)", &method) == 0);
    CHECK(method);
    return method;
}

static void refused(uint64_t image, const char *name) {
    const uint64_t method = resolve(image, name);
    const int32_t args[] = {55, 99};
    const int32_t sentinel = 0x543210;
    int32_t output[] = {sentinel, sentinel};
    CHECK(novaclr_invoke_i32(context, method, args, 1, output) == 5);
    CHECK(output[0] == sentinel && output[1] == sentinel);
    CHECK(novaclr_invoke_i32_batch(context, method, args, 1, 2, output) == 5);
    CHECK(output[0] == sentinel && output[1] == sentinel);
}

static void expect(uint64_t image, const char *method, int32_t input, int32_t expected) {
    int32_t output = 0x123456;
    const int32_t status = novaclr_invoke_i32(context, resolve(image, method), &input, 1, &output);
    if (status || output != expected) {
        fprintf(stderr, "%s input=%" PRId32 " status=%" PRId32 " expected=%" PRId32 " actual=%" PRId32 "\n",
                method, input, status, expected, output);
        fail("owner result", __LINE__);
    }
}

void replay_vector_owners(const uint8_t *bytes, uint32_t size, const char *trace) {
    unsigned rows = 0;
    for (unsigned run = 0; run < 2; ++run) {
        CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context);
        uint64_t images[2] = {0};
        for (unsigned i = 0; i < 2; ++i) {
            CHECK(novaclr_load(context, bytes, size, &images[i]) == 0 && images[i]);
            refused(images[i], "Jagged");
            refused(images[i], "Unsigned");
        }
        CHECK(images[0] != images[1]);
        FILE *file = fopen(trace, "rb");
        CHECK(file);
        char line[128];
        int32_t selected[2] = {-1, -1}, results[2] = {-1, -1};
        for (unsigned row = 0; row < 56; ++row) {
            unsigned phase, id;
            char name[32];
            int32_t input, expected, status;
            CHECK(fgets(line, sizeof line, file));
            CHECK(sscanf(line, "%u %u %31s %" SCNd32 " %" SCNd32 " %" SCNd32,
                         &phase, &id, name, &input, &expected, &status) == 6);
            CHECK(phase == 0 && id < 2 && status == 0);
            const unsigned slot = id ^ run;
            expect(images[slot], name, input, expected);
            if (!strcmp(name, "Put")) {
                selected[slot] = input;
                results[slot] = expected;
            }
            ++rows;
        }
        CHECK(fclose(file) == 0);
        for (unsigned i = 0; i < 2; ++i) {
            CHECK(selected[i] >= 0 && results[i] > 0);
            expect(images[i], "Read", selected[i], results[i]);
            expect(images[i], "Read", selected[i] ^ 1, -1);
        }
        CHECK(novaclr_destroy(context) == 0);
        context = 0;
    }
    printf("PublicVectors contexts=2 images_per_context=2 rows=%u unsupported=16\n", rows);
}
