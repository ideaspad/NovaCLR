#ifdef _MSC_VER
#define _CRT_SECURE_NO_WARNINGS
#endif
#include "novaclr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const int32_t inputs[] = {7, -3, 0, INT32_MIN, INT32_MAX, 1, -1, 65537, -65537, 0x23456789};
static const char *const names[] = {
    "Direct", "Argument", "Local", "Aliased", "ReadOnlyAlias", "Element", "OutElement", "Nested",
    "Caught", "Uncaught", "LocationAlias", "UnsignedAlias", "WideSigned", "WideUnsigned", "MixedAlias", "FilterRoot"
};
enum { rows = sizeof inputs / sizeof inputs[0], methods = sizeof names / sizeof names[0] };
static const int32_t sentinel = 0x346789ab;
static uint64_t context;
static const char *phase;
static const char *entry;

static void fail(const char *expr, int line) {
    uint32_t needed = 0;
    char text[1024] = {0};
    (void)novaclr_diagnostic(text, sizeof text, &needed);
    fprintf(stderr, "%s %s line=%d failed %s\n%s\n", phase, entry, line, expr, text);
    if (context) {
        (void)novaclr_destroy(context);
    }
    exit(EXIT_FAILURE);
}

#define CHECK(expr) do { if (!(expr)) fail(#expr, __LINE__); } while (0)

static uint64_t load(const char *path) {
    FILE *file = fopen(path, "rb");
    CHECK(file && fseek(file, 0, SEEK_END) == 0);
    const long size = ftell(file);
    CHECK(size > 0 && size <= 64L * 1024 * 1024 && fseek(file, 0, SEEK_SET) == 0);
    uint8_t *image = malloc((size_t)size);
    CHECK(image && fread(image, 1, (size_t)size, file) == (size_t)size && fclose(file) == 0);
    uint64_t assembly = UINT64_MAX;
    const int32_t status = novaclr_load(context, image, (uint32_t)size, &assembly);
    free(image);
    CHECK(status == 0 && assembly && assembly != UINT64_MAX);
    return assembly;
}

static uint64_t resolve(uint64_t assembly, const char *name) {
    uint64_t method = UINT64_MAX;
    entry = name;
    CHECK(novaclr_resolve(context, assembly, "Borrow.Entry", name, "i32(i32)", &method) == 0);
    CHECK(method && method != UINT64_MAX);
    return method;
}

static void check_error(int32_t status, int batch) {
    uint32_t needed = 0;
    char text[1024];
    CHECK(novaclr_diagnostic(text, sizeof text, &needed) == 0 && needed > 1);
    CHECK(strstr(text, " IL_") != NULL);
    if (strcmp(phase, "mutation") == 0) {
        printf("%s=%s\n", batch ? "batch" : "single", text);
    } else if (status == 6) {
        CHECK(strstr(text, "0x0600000A IL_0006: System.OverflowException "
                           "[ByrefEntry.dll!Borrow.Entry.Uncaught] "
                           "origin=0x06000005 IL_0009 [ByrefLeaf.dll!Borrow.Leaf.Fault]") != NULL);
    } else if (strcmp(phase, "mismatch") == 0) {
        if (strcmp(entry, "Aliased") == 0) {
            CHECK(strstr(text, "0x06000003 IL_0002") != NULL);
            CHECK(strstr(text, "[ByrefMiddle.dll!Borrow.Middle.Pair]") != NULL);
        } else if (strcmp(entry, "Local") == 0 || strcmp(entry, "OutElement") == 0) {
            CHECK(strstr(text, "0x06000002 IL_0003") != NULL);
            CHECK(strstr(text, "[ByrefMiddle.dll!Borrow.Middle.Edit]") != NULL);
        }
    }
    if (batch) {
        CHECK(strstr(text, status == 6 ? "row=4 " : "row=0 ") != NULL);
    } else {
        CHECK(strstr(text, "row=") == NULL);
    }
}

static void rejected(uint64_t method, int32_t expected) {
    int32_t output[rows + 1];
    for (unsigned i = 0; i <= rows; ++i) {
        output[i] = sentinel;
    }
    const int32_t single = novaclr_invoke_i32(context, method, inputs, 1, output);
    CHECK(single == expected && output[0] == sentinel);
    check_error(expected, 0);
    const int32_t batch = novaclr_invoke_i32_batch(context, method, inputs, 1, rows, output);
    CHECK(batch == expected);
    check_error(expected, 1);
    for (unsigned i = 0; i <= rows; ++i) {
        CHECK(output[i] == sentinel);
    }
}

static void reject_all(const uint64_t *handles) {
    for (unsigned i = 0; i < methods; ++i) {
        entry = names[i];
        rejected(handles[i], 5);
    }
}

static int verify(uint64_t method) {
    const int escapes = strcmp(entry, "Uncaught") == 0;
    int32_t singles[rows], batch[rows + 1];
    printf("%s", entry);
    for (unsigned i = 0; i < rows; ++i) {
        int32_t argument = inputs[i];
        singles[i] = sentinel;
        const int32_t status = novaclr_invoke_i32(context, method, &argument, 1, &singles[i]);
        CHECK(argument == inputs[i]);
        CHECK(status == 0 || singles[i] == sentinel);
        if (status != (escapes && inputs[i] == INT32_MAX ? 6 : 0)) {
            char text[1024] = {0};
            uint32_t needed = 0;
            (void)novaclr_diagnostic(text, sizeof text, &needed);
            printf(" input=%" PRId32 " status=%" PRId32 " %s\n", inputs[i], status, text);
            return 0;
        }
        if (status == 6) {
            check_error(status, 0);
            printf(" OverflowException");
        } else {
            CHECK(singles[i] != sentinel);
            printf(" %" PRId32, singles[i]);
        }
    }
    putchar('\n');
    for (unsigned i = 0; i <= rows; ++i) {
        batch[i] = sentinel;
    }
    if (escapes) {
        CHECK(novaclr_invoke_i32_batch(context, method, inputs, 1, rows, batch) == 6);
        check_error(6, 1);
        for (unsigned i = 0; i <= rows; ++i) {
            CHECK(batch[i] == sentinel);
        }
        // Retry a clean suffix on the same handle after the failed row.
        CHECK(novaclr_invoke_i32_batch(context, method, inputs + 5, 1, rows - 5, batch) == 0);
        CHECK(memcmp(batch, singles + 5, sizeof singles - 5 * sizeof *singles) == 0);
        CHECK(batch[rows - 5] == sentinel);
    } else {
        CHECK(novaclr_invoke_i32_batch(context, method, inputs, 1, rows, batch) == 0);
        CHECK(memcmp(batch, singles, sizeof singles) == 0 && batch[rows] == sentinel);
    }
    // A write to an IL argument must not escape to the host's next input row.
    if (escapes || strcmp(entry, "Argument") == 0) {
        memcpy(batch, inputs, sizeof inputs);
        batch[rows] = sentinel;
        const int32_t status = novaclr_invoke_i32_batch(context, method, batch, 1, rows, batch + 1);
        if (escapes) {
            CHECK(status == 6);
            check_error(6, 1);
            CHECK(memcmp(batch, inputs, sizeof inputs) == 0 && batch[rows] == sentinel);
        } else {
            CHECK(status == 0 && batch[0] == inputs[0]);
            CHECK(memcmp(batch + 1, singles, sizeof singles) == 0);
        }
    }
    return 1;
}

static void control(uint64_t assembly, const char *name) {
    const uint64_t good = resolve(assembly, name);
    int32_t value = sentinel;
    CHECK(novaclr_invoke_i32(context, good, &inputs[1], 1, &value) == 0);
    printf("%s %" PRId32 "\n", name, value);
}

int main(int argc, char **argv) {
    uint64_t handles[methods];
    phase = "initial";
    entry = "Entry";
    const int reject = argc == 7 && strcmp(argv[1], "--reject") == 0;
    const int valid = argc == 5 && strcmp(argv[1], "--control") == 0;
    CHECK((argc == 5 || reject) && novaclr_abi_version() == NOVACLR_ABI_V1);
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context);
    if (reject || valid) {
        phase = "mutation";
        const uint64_t mutated = load(argv[2]);
        load(argv[3]);
        load(argv[4]);
        if (reject) {
            CHECK(strcmp(argv[6], "3") == 0 || strcmp(argv[6], "5") == 0);
            rejected(resolve(mutated, argv[5]), argv[6][0] - '0');
            control(mutated, "Direct");
        } else {
            CHECK(verify(resolve(mutated, "Local")));
            CHECK(verify(resolve(mutated, "Nested")));
        }
        CHECK(novaclr_destroy(context) == 0);
        return EXIT_SUCCESS;
    }
    const uint64_t assembly = load(argv[1]);
    for (unsigned i = 0; i < methods; ++i) {
        handles[i] = resolve(assembly, names[i]);
    }
    reject_all(handles);
    phase = "missing leaf";
    load(argv[2]);
    reject_all(handles);
    phase = "complete";
    load(argv[3]);
    printf("Inputs");
    for (unsigned i = 0; i < rows; ++i) {
        printf(" %" PRId32, inputs[i]);
    }
    putchar('\n');
    int passed = 1;
    for (unsigned i = 0; i < methods; ++i) {
        CHECK(resolve(assembly, names[i]) == handles[i]);
        if (!verify(handles[i])) {
            passed = 0;
        }
    }
    phase = "returned address";
    rejected(resolve(assembly, "Returned"), 5);
    phase = "duplicate";
    load(argv[3]);
    reject_all(handles);
    CHECK(novaclr_destroy(context) == 0);
    context = 0;

    phase = "mismatch";
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context);
    const uint64_t other = load(argv[1]);
    load(argv[2]);
    load(argv[4]);
    rejected(resolve(other, "Local"), 5);
    rejected(resolve(other, "Aliased"), 5);
    rejected(resolve(other, "OutElement"), 5);
    rejected(resolve(other, "Nested"), 5);
    rejected(resolve(other, "UnsignedAlias"), 5);
    rejected(resolve(other, "WideSigned"), 5);
    rejected(resolve(other, "WideUnsigned"), 5);
    rejected(resolve(other, "MixedAlias"), 5);
    control(other, "Argument");
    CHECK(novaclr_destroy(context) == 0);
    return passed ? EXIT_SUCCESS : EXIT_FAILURE;
}
