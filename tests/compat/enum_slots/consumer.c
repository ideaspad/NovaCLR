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
    CHECK(novaclr_resolve(context, image, "Slots.Entry", name, "i32(i32)", &method) == 0 && method);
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
        CHECK(actual == 5 && strstr(text, " IL_") && strstr(text, reason));
        CHECK(strstr(text, entry) || strcmp(entry, "Chain") == 0);
        CHECK(batch ? strstr(text, "row=0 ") != NULL : strstr(text, "row=") == NULL);
        for (size_t i = 0; i <= rows; ++i) CHECK(values[i] == sentinel);
    }
    printf("%s rejected\n", entry);
}

int main(int argc, char **argv) {
    CHECK(argc == 2 || argc == 4);
    const int strict = strcmp(argv[1], "strict") == 0;
    const int wrong = strcmp(argv[1], "wrong") == 0;
    const int missing = strcmp(argv[1], "missing") == 0;
    const int late = strcmp(argv[1], "late") == 0;
    const int broken = strcmp(argv[1], "broken") == 0;
    CHECK(strict || wrong || missing || (broken && argc == 2) || (late && argc == 4) ||
          strcmp(argv[1], "normal") == 0);
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context);
    const uint64_t image = load("Caller.dll");
    load("Relay.dll");
    load("Leaf.dll");
    if (argc == 4 && !late) {
        load(argv[2]);
        load(argv[3]);
    }
    if (!missing && argc == 4) load("Mirror.dll");
    load("Codes.dll");
    if (!missing && argc == 2) load("Mirror.dll");
    if (broken) {
        const uint64_t control = resolve(image, "ReadCode");
        success(control);
        reject(resolve(image, "ReadOther"), "unsupported call reference [Caller.dll!Slots.Entry.ReadOther]");
        entry = "ReadCode";
        success(control);
        CHECK(novaclr_destroy(context) == 0);
        return 0;
    }
    enum Condition { plain, mirror, requires_struct, original, unsupported, framework };
    const struct { const char *name; enum Condition mode; } cases[] = {
        {"ReadCode", plain}, {"ReadOther", mirror}, {"ReadPeer", plain}, {"ReadOwn", plain},
        {"ReadI8", plain}, {"ReadU8", plain}, {"ReadI16", plain}, {"ReadU16", plain}, {"ReadU32", plain},
        {"ReadI64", plain}, {"ReadU64", plain}, {"Direct", original}, {"Strict", requires_struct},
        {"Relay", mirror}, {"Chain", requires_struct}, {"Foreign", plain}, {"OnlyLocal", plain},
        {"Guard", unsupported}, {"Day", framework}, {"Kind", framework}
    };
    enum { count = sizeof cases / sizeof cases[0] };
    uint64_t methods[count];
    for (unsigned i = 0; i < count; ++i) {
        methods[i] = resolve(image, cases[i].name);
        if (missing && (cases[i].mode == mirror || cases[i].mode == requires_struct)) {
            reject(methods[i], "unsupported call reference [Caller.dll!Slots.Entry.");
        }
    }
    if (missing) load("Mirror.dll");
    if (late) {
        // Retry the same two method handles after each registration. The
        // facade alone cannot supply an enum's defining TypeDef or storage.
        for (int module = 2; module < 4; ++module) {
            for (unsigned i = 0; i < count; ++i) {
                if (cases[i].mode != framework) continue;
                entry = cases[i].name;
                reject(methods[i], "unsupported call reference [Caller.dll!Slots.Entry.");
            }
            load(argv[module]);
        }
    }
    for (unsigned i = 0; i < count; ++i) {
        entry = cases[i].name;
        if (cases[i].mode == framework && argc == 2) {
            reject(methods[i], "unsupported call reference [Caller.dll!Slots.Entry.");
        } else if (cases[i].mode == unsupported) {
            reject(methods[i], "unsupported method, sections or locals [Caller.dll!Slots.Entry.Guard]");
        } else if (wrong && cases[i].mode == original) {
            reject(methods[i], "unsupported call reference [Caller.dll!Slots.Entry.Direct]");
        } else if (strict && cases[i].mode == requires_struct) {
            // Direct calls report the initiating IL site. The graph probe
            // checks the binding cause for both direct and nested calls.
            reject(methods[i], strcmp(entry, "Strict") == 0
                   ? "unsupported call reference [Caller.dll!Slots.Entry.Strict]"
                   : "generic type constraint failed [Relay.dll!Slots.Hop`1.Switch]");
        } else {
            success(methods[i]);
        }
    }
    entry = cases[0].name;
    success(methods[0]);
    CHECK(novaclr_destroy(context) == 0);
    return 0;
}
