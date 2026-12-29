#ifdef _MSC_VER
#define _CRT_SECURE_NO_WARNINGS
#endif
#include "novaclr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t context;
static const int32_t sentinel = -123456789;

static void stop_test(const char *expr, int line) {
    char diagnostic[1024];
    uint32_t needed = 0;
    fprintf(stderr, "blocks line %d: %s\n", line, expr);
    if (novaclr_diagnostic(diagnostic, sizeof diagnostic, &needed) == 0 && needed > 1) {
        fprintf(stderr, "%s\n", diagnostic);
    }
    if (context) {
        (void)novaclr_destroy(context);
    }
    exit(EXIT_FAILURE);
}

#define CHECK(expr) do { if (!(expr)) stop_test(#expr, __LINE__); } while (0)

static uint64_t load_image(const char *path) {
    FILE *file = fopen(path, "rb");
    CHECK(file && fseek(file, 0, SEEK_END) == 0);
    const long length = ftell(file);
    CHECK(length > 0 && length <= 64L * 1024 * 1024);
    CHECK(fseek(file, 0, SEEK_SET) == 0);
    const uint32_t size = (uint32_t)length;
    uint8_t *bytes = malloc(size);
    CHECK(bytes && fread(bytes, 1, size, file) == size && fclose(file) == 0);
    uint64_t assembly = UINT64_MAX;
    const int32_t status = novaclr_load(context, bytes, size, &assembly);
    free(bytes);
    CHECK(status == 0 || assembly == UINT64_MAX);
    CHECK(status == 0 && assembly != 0 && assembly != UINT64_MAX);
    return assembly;
}

enum { rows = 5 };
static const int32_t sentinel_tail = 123456789;
static const char *const names[] = {
    "StackWord", "StackByte", "StackWide", "Fill", "CopyIn", "CopyStack",
    "PrefixFill", "PrefixCopy", "LocalCopy", "LocalFill"
};
static const char *const stack_names[] = {
    "Dynamic", "Nested", "ReadOnly", "View", "Interior", "Pointer"
};

static int compare(const char *type, const char *name, uint64_t assembly, const int32_t *args,
                   const int32_t *expected) {
    uint64_t method = UINT64_MAX;
    const int32_t rc = novaclr_resolve(context, assembly, type, name, "i32(i32)", &method);
    CHECK(rc == 0 || method == UINT64_MAX);
    CHECK(rc == 0 && method && method != UINT64_MAX);
    for (unsigned step = 0; step <= rows; ++step) {
        const int batch = step == rows;
        const unsigned count = batch ? rows : 1;
        const unsigned start = batch ? 0 : step;
        int32_t outputs[rows + 1];
        for (unsigned i = 0; i < rows; ++i) {
            outputs[i] = sentinel;
        }
        outputs[rows] = sentinel_tail;
        const int32_t status = batch
            ? novaclr_invoke_i32_batch(context, method, args, 1, rows, outputs)
            : novaclr_invoke_i32(context, method, args + start, 1, outputs);
        CHECK(outputs[rows] == sentinel_tail);
        for (unsigned i = status == 0 ? count : 0; i < rows; ++i) {
            CHECK(outputs[i] == sentinel);
        }
        if (status != 0) {
            char diagnostic[1024];
            uint32_t needed = 0;
            CHECK(novaclr_diagnostic(diagnostic, sizeof diagnostic, &needed) == 0 && needed > 1);
            fprintf(stderr, "%s step=%u status=%" PRId32 " %s\n", name, step, status, diagnostic);
            return 0;
        }
        for (unsigned i = 0; i < count; ++i) {
            if (outputs[i] != expected[start + i]) {
                fprintf(stderr, "%s step=%u input=%" PRId32 " expected=%" PRId32
                        " actual=%" PRId32 "\n", name, step, args[start + i],
                        expected[start + i], outputs[i]);
                return 0;
            }
        }
    }
    return 1;
}

static int suite(const char *label, const char *type, const char *const *methods,
                 unsigned count, uint64_t assembly, const char *path) {
    FILE *cases = fopen(path, "r");
    CHECK(cases);
    unsigned passed = 0;
    char name[64];
    for (unsigned n = 0; n < count; ++n) {
        CHECK(fscanf(cases, "%63s", name) == 1 && strcmp(name, methods[n]) == 0);
        int32_t args[rows], expected[rows];
        for (unsigned i = 0; i < rows; ++i) {
            CHECK(fscanf(cases, "%" SCNd32 " %" SCNd32, &args[i], &expected[i]) == 2);
            CHECK(expected[i] != sentinel);
        }
        if (compare(type, name, assembly, args, expected)) {
            ++passed;
        }
    }
    CHECK(fscanf(cases, "%63s", name) == EOF && feof(cases) && fclose(cases) == 0);
    printf("NovaCLR %s methods=%u/%u single=%u batch=%u\n", label, passed,
           count, rows * passed, passed);
    return passed == count;
}

// NovaCLR's logical allocation budget is an internal limit. Never send this
// oversized request to the Microsoft runtime's physical stack allocator.
static void check_budget(uint64_t assembly) {
    uint64_t method = 0;
    CHECK(novaclr_resolve(context, assembly, "StackCases", "Dynamic", "i32(i32)", &method) == 0);
    const int32_t input[] = {2, 4 * 1024 * 1024 + 1};
    int32_t result[] = {sentinel, sentinel_tail};
    CHECK(novaclr_invoke_i32(context, method, input + 1, 1, result) == 7);
    CHECK(result[0] == sentinel && result[1] == sentinel_tail);
    char diagnostic[1024];
    uint32_t needed = 0;
    CHECK(novaclr_diagnostic(diagnostic, sizeof diagnostic, &needed) == 0 && needed > 1);
    CHECK(strstr(diagnostic, "Dynamic") && strstr(diagnostic, "local block budget"));
    CHECK(novaclr_invoke_i32_batch(context, method, input, 1, 2, result) == 7);
    CHECK(result[0] == sentinel && result[1] == sentinel_tail);
    CHECK(novaclr_invoke_i32(context, method, input, 1, result) == 0);
    CHECK(result[0] == 21 && result[1] == sentinel_tail);
}

int main(int argc, char **argv) {
    CHECK((argc == 3 || argc == 5) && novaclr_abi_version() == NOVACLR_ABI_V1);
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context);
    int passed = suite("blocks", "BlockCases", names, sizeof names / sizeof names[0],
                       load_image(argv[1]), argv[2]);
    if (argc == 5) {
        const uint64_t assembly = load_image(argv[3]);
        passed &= suite("stackalloc", "StackCases", stack_names,
                        sizeof stack_names / sizeof stack_names[0], assembly, argv[4]);
        check_budget(assembly);
    }
    CHECK(novaclr_destroy(context) == 0);
    context = 0;
    return passed ? EXIT_SUCCESS : EXIT_FAILURE;
}
