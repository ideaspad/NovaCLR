/* C11 ABI observer for sum_public.py. No reference table or private VM headers. */
#define _CRT_SECURE_NO_WARNINGS
#include <novaclr.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "FAIL line=%d %s\n", __LINE__, #expr); exit(2); \
} } while (0)

enum { ROWS = 6, MAX_METHODS = 256 };
static const int32_t inputs[ROWS] = {0, 1, -1, INT32_MIN, INT32_MAX, 2};
static const int32_t sentinels[ROWS] = {12571, -5314, 7201, 14987, -23178, 39187};
static uint64_t context;
static uint64_t guard;

static uint64_t load_image(const char *path) {
    FILE *file = fopen(path, "rb");
    CHECK(file && fseek(file, 0, SEEK_END) == 0);
    long size = ftell(file);
    CHECK(size > 0 && size <= 64 * 1024 * 1024 && fseek(file, 0, SEEK_SET) == 0);
    uint8_t *data = malloc((size_t)size);
    CHECK(data && fread(data, 1, (size_t)size, file) == (size_t)size);
    CHECK(fclose(file) == 0);
    uint64_t image = 0;
    CHECK(novaclr_load(context, data, (uint32_t)size, &image) == 0 && image);
    free(data);
    return image;
}

static uint64_t resolve(uint64_t caller, const char *name) {
    uint64_t method = 0;
    CHECK(novaclr_resolve(context, caller, "SumPublic", name, "i32(i32)", &method) == 0 && method);
    return method;
}

static void observe(const char *phase, const char *name, const char *kind, int row, int32_t status,
                    const int32_t *results, size_t count) {
    char diagnostic[1024] = "";
    if (status != 0) {
        uint32_t size = 0;
        CHECK(memcmp(results, sentinels, count * sizeof(*results)) == 0);
        CHECK(novaclr_diagnostic(diagnostic, sizeof(diagnostic), &size) == 0);
        CHECK(size > 1 && size <= sizeof(diagnostic) && diagnostic[size - 1] == 0);
        /* A valid scalar invocation must still work and preserve the first diagnostic. */
        int32_t x = 27, value = 0;
        CHECK(novaclr_invoke_i32(context, guard, &x, 1, &value) == 0 && value == 46);
        char after[1024];
        uint32_t needed = 0;
        CHECK(novaclr_diagnostic(after, sizeof(after), &needed) == 0);
        CHECK(needed == size && memcmp(diagnostic, after, size) == 0);
    }
    printf("%s\t%s\t%s\t%d\t%d\t", phase, name, kind, row, (int)status);
    for (size_t i = 0; i < count; ++i) {
        printf("%s%d", i ? "," : "", (int)results[i]);
    }
    printf("\t%s\n", diagnostic);
}

static void probe(const char *phase, const char *name, uint64_t method) {
    int32_t batch[ROWS];
    memcpy(batch, sentinels, sizeof(batch));
    for (int i = 0; i < ROWS; ++i) {
        int32_t result = sentinels[0];
        int32_t status = novaclr_invoke_i32(context, method, &inputs[i], 1, &result);
        observe(phase, name, "single", i, status, &result, 1);
    }
    int32_t status = novaclr_invoke_i32_batch(context, method, inputs, 1, ROWS, batch);
    observe(phase, name, "batch", -1, status, batch, ROWS);
    int32_t retry = sentinels[0];
    status = novaclr_invoke_i32(context, method, &inputs[0], 1, &retry);
    observe(phase, name, "retry", 0, status, &retry, 1);
    CHECK(fflush(stdout) == 0);
}

int main(int argc, char **argv) {
    CHECK(argc >= 4 && novaclr_abi_version() == NOVACLR_ABI_V1);
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context);
    for (int i = 3; i < argc; ++i) {
        (void)load_image(argv[i]);
    }
    uint64_t caller = load_image(argv[2]);
    guard = resolve(caller, "Guard");
    char names[MAX_METHODS][96];
    uint64_t handles[MAX_METHODS];
    int count = 0;
    int delay = strcmp(argv[1], "full") != 0;
    while (count < MAX_METHODS && scanf("%95s", names[count]) == 1) {
        handles[count] = resolve(caller, names[count]);
        probe(delay ? "missing" : "full", names[count], handles[count]);
        ++count;
    }
    CHECK(feof(stdin) && count > 0);
    if (delay) {
        (void)load_image(argv[1]);
        for (int i = 0; i < count; ++i) {
            probe("restored", names[i], handles[i]);
        }
    }
    CHECK(novaclr_destroy(context) == 0);
    return 0;
}
