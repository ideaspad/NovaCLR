#ifdef _MSC_VER
#define _CRT_SECURE_NO_WARNINGS
#endif
#include "novaclr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const int32_t inputs[] = {7, -3, 0, INT32_MIN, INT32_MAX, 1, -1, 65537, -65537, 0x23456789};
enum { rows = sizeof inputs / sizeof inputs[0] };
static const int32_t sentinel = 0x346789ab;
static uint64_t context;
static const char *entry = "startup";

static void fail(int line) {
    uint32_t needed;
    char text[1024] = {0};
    (void)novaclr_diagnostic(text, sizeof text, &needed);
    fprintf(stderr, "%s line=%d %s\n", entry, line, text);
    if (context) (void)novaclr_destroy(context);
    exit(EXIT_FAILURE);
}

#define CHECK(expr) do { if (!(expr)) fail(__LINE__); } while (0)

static uint64_t load(const char *name) {
    FILE *file = fopen(name, "rb");
    CHECK(file && fseek(file, 0, SEEK_END) == 0);
    long size = ftell(file);
    CHECK(size > 0 && size < 64000000 && fseek(file, 0, SEEK_SET) == 0);
    uint8_t *data = malloc((size_t)size);
    CHECK(data && fread(data, 1, (size_t)size, file) == (size_t)size && fclose(file) == 0);
    uint64_t image = 0;
    int32_t status = novaclr_load(context, data, (uint32_t)size, &image);
    free(data);
    CHECK(status == 0 && image);
    return image;
}

static uint64_t resolve(uint64_t image, const char *name) {
    uint64_t method = 0;
    entry = name;
    CHECK(novaclr_resolve(context, image, "Transfer.Entry", name, "i32(i32)", &method) == 0 && method);
    return method;
}

static void success(uint64_t method) {
    int32_t values[rows], batch[rows + 1];
    for (size_t i = 0; i < rows; ++i) {
        CHECK(novaclr_invoke_i32(context, method, &inputs[i], 1, &values[i]) == 0);
    }
    batch[rows] = sentinel;
    CHECK(novaclr_invoke_i32_batch(context, method, inputs, 1, rows, batch) == 0);
    CHECK(memcmp(values, batch, sizeof values) == 0 && batch[rows] == sentinel);
    printf("%s", entry);
    for (size_t i = 0; i < rows; ++i) printf(" %" PRId32, values[i]);
    putchar('\n');
}

static void reject(uint64_t method, const char *reason) {
    int32_t values[rows + 1];
    for (size_t i = 0; i <= rows; ++i) values[i] = sentinel;
    for (int batch = 0; batch < 2; ++batch) {
        const int32_t actual = batch ? novaclr_invoke_i32_batch(context, method, inputs, 1, rows, values)
                                     : novaclr_invoke_i32(context, method, inputs, 1, values);
        char text[1024] = {0};
        uint32_t needed;
        CHECK(novaclr_diagnostic(text, sizeof text, &needed) == 0 && needed > 1);
        fprintf(stderr, "%s status=%" PRId32 " %s\n", entry, actual, text);
        CHECK(actual == 5 && strstr(text, " IL_") && (!reason || strstr(text, reason)));
        CHECK(batch ? strstr(text, "row=0 ") != NULL : strstr(text, "row=") == NULL);
        for (size_t i = 0; i <= rows; ++i) CHECK(values[i] == sentinel);
    }
    printf("%s rejected\n", entry);
}

// Keep the same handles after restoring the missing assembly. A failed
// closure or failed batch must not publish a partial linked plan.
int main(int argc, char **argv) {
    CHECK(argc == 2 || argc == 4);
    const int strict = strcmp(argv[1], "strict") == 0;
    const int missing = strcmp(argv[1], "missing") == 0;
    const int concrete = strcmp(argv[1], "explicit") == 0;
    CHECK(strict || missing || concrete || strcmp(argv[1], "normal") == 0);
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context);
    uint64_t image = load("Caller.dll");
    load("Relay.dll");
    load("Shadow.dll");
    if (concrete) {
        CHECK(argc == 4);
        load("Leaf.dll");
        const char *names[] = {"Explicit", "ExplicitWide", "ExplicitNested"};
        uint64_t methods[3];
        for (unsigned i = 0; i < 3; ++i) {
            methods[i] = resolve(image, names[i]);
            reject(methods[i], "missing identity");
        }
        load(argv[2]);
        load(argv[3]);
        for (unsigned i = 0; i < 3; ++i) {
            entry = names[i];
            success(methods[i]);
        }
        CHECK(novaclr_destroy(context) == 0);
        return 0;
    }
    if (argc == 4) {
        load(argv[2]);
        load(argv[3]);
    }
    if (!missing) load("Leaf.dll");
    enum Mode { always, constrained, unsupported };
    const struct { const char *name; enum Mode mode; } cases[] = {
        {"Direct", constrained}, {"Owner", always}, {"Forward", constrained}, {"Wide", constrained},
        {"Reuse", constrained}, {"Single", constrained}, {"Mixed", constrained}, {"Chain", constrained},
        {"Same", always}, {"RestEdit", always}, {"LowHigh", constrained}, {"HighLow", constrained},
        {"LeftNested", constrained}, {"RightNested", constrained}, {"BothNested", constrained},
        {"NestedRewrite", constrained}, {"TwoOwners", constrained},
        {"Rewrite", always}, {"Across", always}, {"Compare", always}, {"Zero", always},
        {"Unsigned", unsupported}, {"Impostor", unsupported},
        {"Nested", unsupported}, {"Rest", unsupported}, {"UnsignedWide", unsupported},
        {"UnsignedNarrow", unsupported}, {"AsEnum", unsupported}, {"OtherPair", unsupported},
        {"ImpostorWide", unsupported}, {"TooDeep", unsupported}, {"MixedImpostor", unsupported}
    };
    enum { count = sizeof cases / sizeof cases[0] };
    uint64_t targets[count];
    for (unsigned i = 0; i < count; ++i) {
        targets[i] = resolve(image, cases[i].name);
        if (missing) reject(targets[i], NULL);
    }
    if (missing) load("Leaf.dll");
    for (unsigned i = 0; i < count; ++i) {
        entry = cases[i].name;
        if (cases[i].mode == unsupported) reject(targets[i], NULL);
        else if (strict && cases[i].mode == constrained) reject(targets[i], "generic type constraint failed");
        else success(targets[i]);
    }
    entry = cases[1].name;
    success(targets[1]);
    CHECK(novaclr_destroy(context) == 0);
    return 0;
}
