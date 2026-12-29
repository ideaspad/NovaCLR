/* Plain C11 public-ABI differential, including failure publication rules. */
#ifdef _MSC_VER
#define _CRT_SECURE_NO_WARNINGS
#endif
#include "novaclr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(test) do { if (!(test)) { \
    char message[2048] = {0}; \
    uint32_t size = 0; \
    (void)novaclr_diagnostic(message, sizeof message, &size); \
    fprintf(stderr, "typed handlers line %d: %s (%s)\n", __LINE__, #test, message); \
    exit(EXIT_FAILURE); \
} } while (0)

static const int32_t sentinel = INT32_C(0x13579bdf);

static uint64_t load(uint64_t context, const char *path, int malformed) {
    FILE *file = fopen(path, "rb");
    CHECK(file && fseek(file, 0, SEEK_END) == 0);
    long length = ftell(file);
    CHECK(length > 0 && (uint64_t)length <= UINT32_MAX && fseek(file, 0, SEEK_SET) == 0);
    uint8_t *bytes = malloc((size_t)length);
    CHECK(bytes && fread(bytes, 1, (size_t)length, file) == (size_t)length);
    CHECK(fclose(file) == 0);
    uint64_t assembly = malformed ? (uint64_t)sentinel : 0;
    const int32_t status = novaclr_load(context, bytes, (uint32_t)length, &assembly);
    free(bytes);
    if (malformed) {
        CHECK(status == 3 && assembly == (uint64_t)sentinel);
        return 0;
    }
    CHECK(status == 0 && assembly);
    return assembly;
}

static uint64_t resolve(uint64_t context, uint64_t assembly, const char *name) {
    uint64_t method = 0;
    CHECK(novaclr_resolve(context, assembly, "Cases", name, "i32(i32)", &method) == 0 && method);
    return method;
}

static void check_diagnostic(const char *expected) {
    char diagnostic[2048];
    uint32_t needed = 0;
    CHECK(novaclr_diagnostic(diagnostic, sizeof diagnostic, &needed) == 0 && needed > 1);
    CHECK(strstr(diagnostic, expected) != NULL);
}

static void compare_sections(uint64_t context, uint64_t assembly, int split) {
    const uint64_t method = resolve(context, assembly, "Sections");
    const int32_t args[] = {0, INT32_MAX, 4, 27};
    for (size_t i = 0; i < sizeof args / sizeof args[0]; ++i) {
        int32_t value = sentinel;
        const int32_t status = novaclr_invoke_i32(context, method, &args[i], 1, &value);
        if (split && (i == 1 || i == 3)) {
            const char *reason = i == 1 ? "System.OverflowException" : "System.NullReferenceException";
            CHECK(status == 6 && value == sentinel);
            check_diagnostic(reason);
            puts(reason);
        } else {
            CHECK(status == 0);
            printf("%" PRId32 "\n", value);
        }
    }
}

static void compare(uint64_t context, uint64_t assembly) {
    uint64_t span = 0;
    int32_t value = sentinel;
    CHECK(novaclr_resolve(context, assembly, "Language14", "SpanEmpty", "i32()", &span) == 0);
    CHECK(novaclr_invoke_i32(context, span, NULL, 0, &value) == 0);
    printf("%" PRId32 "\n", value);

    static const int32_t inputs[] = {0, INT32_MAX, 4};
    const uint64_t distinct = resolve(context, assembly, "Distinct");
    CHECK(novaclr_invoke_i32(context, distinct, inputs, 1, &value) == 0);
    printf("%" PRId32 "\n", value);
    static const char *const names[] = {
        "Nested", "Ordered", "CatchAll", "Null", "InHandler", "Large",
        "Cleanup", "Rethrow", "CleanupReplace", "CrossCleanup",
        "NestedInCleanup", "RethrowAfterCatch", "FilterOrder", "FilterThrows",
        "FilterLocal", "FilterCross", "ThrowExisting", "ThrowNew",
        "FilterRecovery", "FilterCleanupOrder", "FilterWritesLocal",
        "CustomOrder", "CustomIdentity", "CustomFilter", "CustomFramework"
    };
    for (size_t i = 0; i < sizeof inputs / sizeof inputs[0]; ++i) {
        for (size_t j = 0; j < sizeof names / sizeof names[0]; ++j) {
            const uint64_t method = resolve(context, assembly, names[j]);
            value = sentinel;
            CHECK(novaclr_invoke_i32(context, method, &inputs[i], 1, &value) == 0);
            printf("%" PRId32 "\n", value);
        }
    }

    const uint64_t method = resolve(context, assembly, "Mismatch");
    const char *reason = "System.DivideByZeroException";
    const int32_t args[] = {4, 0};
    int32_t results[] = {sentinel, sentinel};
    value = sentinel;
    const uint64_t custom = resolve(context, assembly, "CustomEscape");
    CHECK(novaclr_invoke_i32(context, custom, &args[1], 1, &value) == 6 && value == sentinel);
    check_diagnostic("LocalFailures.Leaf");
    check_diagnostic("Cases.ThrowLocal]");
    puts("LocalFailures.Leaf");
    const uint64_t rethrow = resolve(context, assembly, "EscapeRethrow");
    CHECK(novaclr_invoke_i32(context, rethrow, &args[1], 1, &value) == 6 && value == sentinel);
    check_diagnostic(reason);
    check_diagnostic("Cases.Fault]");
    check_diagnostic("IL_0003");
    puts(reason);
    const uint64_t null_throw = resolve(context, assembly, "EscapeNull");
    CHECK(novaclr_invoke_i32(context, null_throw, &args[1], 1, &value) == 6 && value == sentinel);
    check_diagnostic("System.NullReferenceException");
    puts("System.NullReferenceException");
    CHECK(novaclr_invoke_i32(context, method, &args[1], 1, &value) == 6 && value == sentinel);
    check_diagnostic(reason);
    puts(reason);
    CHECK(novaclr_invoke_i32_batch(context, method, args, 1, 2, results) == 6);
    CHECK(results[0] == sentinel && results[1] == sentinel);
    check_diagnostic(reason);
    check_diagnostic("row=1 ");
    CHECK(novaclr_invoke_i32(context, method, args, 1, &value) == 0);
    printf("%" PRId32 "\n", value);
}

int main(int argc, char **argv) {
    CHECK(argc == 3 || argc == 4);
    uint64_t context = 0;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0);
    const int malformed = argc == 4 && strcmp(argv[2], "invalid-image") == 0;
    const uint64_t assembly = load(context, argv[1], malformed);
    if (argc == 3) {
        compare(context, assembly);
        compare_sections(context, assembly, 0);
        CHECK(novaclr_destroy(context) == 0);
        CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0);
        const uint64_t modified = load(context, argv[2], 0);
        const uint64_t method = resolve(context, modified, "Cleanup");
        const int32_t args[] = {0, INT32_MAX, 4};
        int32_t values[3] = {sentinel, sentinel, sentinel};
        CHECK(novaclr_invoke_i32_batch(context, method, args, 1, 3, values) == 0);
        for (size_t i = 0; i < 3; ++i) {
            printf("%" PRId32 "\n", values[i]);
        }
        compare_sections(context, modified, 1);
    } else if (!malformed) {
        const uint64_t method = resolve(context, assembly, argv[2]);
        const int32_t arg = 0;
        int32_t value = sentinel;
        CHECK(novaclr_invoke_i32(context, method, &arg, 1, &value) == atoi(argv[3]));
        CHECK(value == sentinel);
        check_diagnostic(argv[2]);
    }
    CHECK(novaclr_destroy(context) == 0);
    return EXIT_SUCCESS;
}
