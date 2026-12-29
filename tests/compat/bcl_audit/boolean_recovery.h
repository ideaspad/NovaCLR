/* C11 host checks shared by Decimal operators and floating predicates.
 * Each info record is the method, caller MethodDef, IL offset and five
 * expected Boolean digits from the corresponding .NET reference. Signed
 * comparisons can pass the five decoded values to exercise_values. */
#ifndef NOVACLR_TEST_BOOLEAN_RECOVERY_H
#define NOVACLR_TEST_BOOLEAN_RECOVERY_H
#define _CRT_SECURE_NO_WARNINGS
#include <novaclr.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *client_name;
static const char *client_type = "Entry";
static uint64_t context;
static unsigned accepted, rejected;
static const int32_t inputs[5] = {0, 1, -1, INT32_MIN, INT32_MAX};

static void fail(int line, const char *expression) {
    char text[1024] = {0};
    uint32_t length = 0;
    (void)novaclr_diagnostic(text, sizeof(text), &length);
    fprintf(stderr, "FAIL line=%d expression=%s diagnostic=%s\n", line, expression, text);
    exit(1);
}
#define CHECK(e) do { if (!(e)) fail(__LINE__, #e); } while (0)

static uint64_t load_image(const char *path) {
    FILE *file = fopen(path, "rb");
    CHECK(file && fseek(file, 0, SEEK_END) == 0);
    long bytes = ftell(file);
    CHECK(bytes > 0 && bytes <= 64 * 1024 * 1024 && fseek(file, 0, SEEK_SET) == 0);
    uint8_t *data = malloc((size_t)bytes);
    CHECK(data && fread(data, 1, (size_t)bytes, file) == (size_t)bytes);
    CHECK(fclose(file) == 0);
    uint64_t image = 0;
    CHECK(novaclr_load(context, data, (uint32_t)bytes, &image) == 0 && image);
    free(data);
    return image;
}

static void diagnostic(char **info, int batch, const char *reason) {
    char actual[1024], expected[1024];
    uint32_t size = 0;
    CHECK(novaclr_diagnostic(actual, sizeof(actual), &size) == 0);
    CHECK(size > 1 && size <= sizeof(actual) && actual[size - 1] == 0);
    int n = snprintf(expected, sizeof(expected), "invoke: %s0x%s %s: %s [%s!%s.%s]",
                     batch ? "row=0 " : "", info[1], info[2], reason, client_name, client_type, info[0]);
    CHECK(n > 0 && (size_t)n < sizeof(expected) && size == (uint32_t)n + 1);
    CHECK(memcmp(actual, expected, size) == 0);
    if (batch) printf("%s\n", actual);
}

static void exercise_values(uint64_t method, char **info, const char *reason, const int32_t values[5]) {
    int status = reason ? 5 : 0;
    int32_t batch[7] = {0x13572468, 0, 0, 0, 0, 0, 0x24681357};
    memcpy(batch + 1, inputs, sizeof(inputs));
    CHECK(novaclr_invoke_i32_batch(context, method, batch + 1, 1, 5, batch + 1) == status);
    if (status) diagnostic(info, 1, reason);
    CHECK(batch[0] == 0x13572468 && batch[6] == 0x24681357);
    for (int i = 0; i < 5; ++i) {
        int32_t wanted = values[i];
        CHECK(batch[i + 1] == (status ? inputs[i] : wanted));
        int32_t result = INT32_MIN;
        CHECK(novaclr_invoke_i32(context, method, &inputs[i], 1, &result) == status);
        if (status) diagnostic(info, 0, reason);
        CHECK(result == (status ? INT32_MIN : wanted));
    }
    if (status) rejected += 6;
    else accepted += 6;
}

static void exercise(uint64_t method, char **info, const char *reason) {
    int32_t values[5];
    CHECK(strlen(info[3]) == 5 && strspn(info[3], "01") == 5);
    for (int i = 0; i < 5; ++i) values[i] = info[3][i] - '0';
    exercise_values(method, info, reason, values);
}

static uint64_t resolve_entry(uint64_t image, const char *name) {
    uint64_t method = 0;
    CHECK(novaclr_resolve(context, image, client_type, name, "i32(i32)", &method) == 0 && method);
    return method;
}

#endif
