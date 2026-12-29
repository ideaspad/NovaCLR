#include "novaclr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "typed_negative line %d: %s\n", __LINE__, #expr); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

static uint64_t load(uint64_t context, const char *path) {
    FILE *file = NULL;
#ifdef _MSC_VER
    CHECK(fopen_s(&file, path, "rb") == 0);
#else
    file = fopen(path, "rb");
#endif
    CHECK(file != NULL && fseek(file, 0, SEEK_END) == 0);
    const long length = ftell(file);
    CHECK(length > 0 && length <= 64L * 1024 * 1024);
    CHECK(fseek(file, 0, SEEK_SET) == 0);
    const uint32_t size = (uint32_t)length;
    uint8_t *bytes = malloc(size);
    CHECK(bytes != NULL && fread(bytes, 1, size, file) == size);
    CHECK(fclose(file) == 0);
    uint64_t assembly = UINT64_MAX;
    const int32_t status = novaclr_load(context, bytes, size, &assembly);
    free(bytes);
    CHECK(status == 0 && assembly != 0 && assembly != UINT64_MAX);
    return assembly;
}

static uint64_t resolve(uint64_t context, uint64_t assembly, const char *name) {
    uint64_t method = UINT64_MAX;
    CHECK(novaclr_resolve(context, assembly, "TypedCases", name, "i32(i32)", &method) == 0);
    CHECK(method && method != UINT64_MAX);
    return method;
}

static void diagnostic(char *dest, uint32_t capacity) {
    uint32_t size = 0, copied = 0;
    CHECK(novaclr_diagnostic(NULL, 0, &size) == 0 && size > 1 && size <= capacity);
    CHECK(novaclr_diagnostic(dest, size, &copied) == 0 && copied == size);
    CHECK(dest[size - 1] == '\0' && strlen(dest) == size - 1);
}

static void expect_success(uint64_t context, uint64_t method, int32_t arg, int32_t expected) {
    int32_t value = INT32_MIN;
    const int32_t status = novaclr_invoke_i32(context, method, &arg, 1, &value);
    if (status != 0) {
        char error[1024];
        diagnostic(error, sizeof(error));
        fprintf(stderr, "legal call failed with %" PRId32 " %s\n", status, error);
    }
    CHECK(status == 0 && value == expected);
}

static void check_location(const char *message, const char *culprit, const char *location, int batch) {
    char prefix[128], suffix[128];
    const int head = snprintf(prefix, sizeof(prefix), "invoke: %s%s: ", batch ? "row=0 " : "", location);
    const int tail = snprintf(suffix, sizeof(suffix), " [TypedFixture.dll!%s]", culprit);
    CHECK(head > 0 && (size_t)head < sizeof(prefix));
    CHECK(tail > 0 && (size_t)tail < sizeof(suffix));
    const size_t length = strlen(message);
    CHECK(length > (size_t)head + (size_t)tail);
    CHECK(strncmp(message, prefix, (size_t)head) == 0);
    CHECK(strcmp(message + (length - (size_t)tail), suffix) == 0);
}

static int32_t reference_result(const char *name, int32_t arg) {
    if (strcmp(name, "Build") == 0 || strcmp(name, "Wide") == 0) {
        return arg;
    }
    if (strcmp(name, "Choose") == 0) {
        return arg == 0 ? 7 : 9;
    }
    CHECK(strcmp(name, "Property") == 0);
    return arg + 1;
}

static void check_variant(uint64_t context, uint64_t clean, const char *path,
                          const char *name, const char *location, const char *culprit) {
    const uint64_t original = resolve(context, clean, name);
    const uint64_t changed = load(context, path);
    CHECK(changed != clean);
    const uint64_t method = resolve(context, changed, name);
    CHECK(method != original);
    char previous[1024];
    const int32_t inputs[] = {0, 1};
    for (unsigned i = 0; i < 2; ++i) {
        char error[1024];
        int32_t value = INT32_MIN;
        const int32_t status = novaclr_invoke_i32(context, method, &inputs[i], 1, &value);
        CHECK(status != 0 && value == INT32_MIN);
        diagnostic(error, sizeof(error));
        printf("%s %" PRId32 " %s\n", path, status, error);
        CHECK(status == 3);
        check_location(error, culprit, location, 0);
        if (i == 0) {
            memcpy(previous, error, strlen(error) + 1);
        } else {
            CHECK(strcmp(previous, error) == 0);
        }
        expect_success(context, original, inputs[i], reference_result(name, inputs[i]));
    }

    int32_t outputs[] = {INT32_MIN, INT32_MAX};
    const int32_t status = novaclr_invoke_i32_batch(context, method, inputs, 1, 2, outputs);
    CHECK(status == 3 && outputs[0] == INT32_MIN && outputs[1] == INT32_MAX);
    char error[1024];
    diagnostic(error, sizeof(error));
    check_location(error, culprit, location, 1);
    CHECK(novaclr_invoke_i32_batch(context, original, inputs, 1, 2, outputs) == 0);
    for (unsigned i = 0; i < 2; ++i) {
        CHECK(outputs[i] == reference_result(name, inputs[i]));
    }
}

int main(int argc, char **argv) {
    CHECK(argc == 2 + 13 * 4);
    uint64_t context = UINT64_MAX;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context && context != UINT64_MAX);
    const uint64_t clean = load(context, argv[1]);
    const uint64_t build = resolve(context, clean, "Build");
    const uint64_t choose = resolve(context, clean, "Choose");
    const uint64_t property = resolve(context, clean, "Property");
    expect_success(context, build, -17, -17);
    expect_success(context, build, 8, 8);
    expect_success(context, choose, 0, 7);
    expect_success(context, choose, 1, 9);
    expect_success(context, property, 13, 14);
    for (int i = 2; i < argc; i += 4) {
        check_variant(context, clean, argv[i], argv[i + 1], argv[i + 2], argv[i + 3]);
    }
    expect_success(context, property, 13, 14);
    CHECK(novaclr_destroy(context) == 0);
    puts("TASK-026/027 public typed rejection and recovery OK");
    return EXIT_SUCCESS;
}
