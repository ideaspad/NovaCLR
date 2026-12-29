#ifdef _MSC_VER
#define _CRT_SECURE_NO_WARNINGS
#endif
#include "novaclr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t context;
static const int32_t guard = -77112233;

static void stop_test(const char *expr, int line) {
    char message[1024];
    uint32_t size = 0;
    fprintf(stderr, "fnptr_local:%d %s\n", line, expr);
    if (!novaclr_diagnostic(message, sizeof message, &size) && size > 1) {
        fprintf(stderr, "%s\n", message);
    }
    if (context) {
        (void)novaclr_destroy(context);
    }
    exit(EXIT_FAILURE);
}

#define CHECK(expr) do { if (!(expr)) stop_test(#expr, __LINE__); } while (0)

static uint64_t load_image(const char *path) {
    FILE *file = fopen(path, "rb");
    CHECK(file && !fseek(file, 0, SEEK_END));
    const long length = ftell(file);
    CHECK(length > 0 && length <= 64L * 1024 * 1024 && !fseek(file, 0, SEEK_SET));
    const uint32_t size = (uint32_t)length;
    uint8_t *bytes = malloc(size);
    CHECK(bytes && fread(bytes, 1, size, file) == size && !fclose(file));
    uint64_t image = 0;
    CHECK(!novaclr_load(context, bytes, size, &image) && image);
    free(bytes);
    return image;
}

static uint64_t resolve(uint64_t image, const char *owner, const char *name) {
    uint64_t method = 0;
    CHECK(!novaclr_resolve(context, image, owner, name, "i32(i32)", &method) && method);
    return method;
}

static void diagnostic(const char *site, const char *target, const char *detail) {
    char message[1024];
    uint32_t size = 0;
    CHECK(!novaclr_diagnostic(message, sizeof message, &size) && size > 1);
    CHECK(strstr(message, site) && strstr(message, target) && strstr(message, detail));
}

static void replay(uint64_t image, const char *path) {
    static const char *const names[] = {"Select", "Reuse", "Copy", "Divide"};
    static const int32_t inputs[] = {INT32_MIN, -37, -2, -1, 0, 1, 2, 5, INT32_MAX};
    FILE *file = fopen(path, "r");
    CHECK(file);
    unsigned matched = 0, exceptions = 0;
    for (size_t i = 0; i < sizeof names / sizeof names[0]; ++i) {
        const uint64_t method = resolve(image, "PointerCases", names[i]);
        int32_t expected[9], batch[9];
        for (size_t j = 0; j < sizeof inputs / sizeof inputs[0]; ++j) {
            char name[64];
            int32_t input, status;
            CHECK(fscanf(file, "%63s %" SCNd32 " %" SCNd32 " %" SCNd32,
                         name, &input, &expected[j], &status) == 4);
            CHECK(!strcmp(name, names[i]) && input == inputs[j]);
            CHECK(status == ((!strcmp(name, "Divide") && !input) ? 6 : 0));
            int32_t value = guard;
            const int32_t actual = novaclr_invoke_i32(context, method, &input, 1, &value);
            if (actual != status || value != (status ? guard : expected[j])) {
                fprintf(stderr, "%s(%" PRId32 ") status %" PRId32 " value %" PRId32 "\n",
                        name, input, actual, value);
                stop_test("single invoke mismatch", __LINE__);
            }
            if (status) {
                diagnostic("0x06000003 IL_0006", "PointerCases.Quotient", "System.DivideByZeroException");
                ++exceptions;
            } else {
                ++matched;
            }
            batch[j] = guard;
        }
        const int32_t status = novaclr_invoke_i32_batch(context, method, inputs, 1, 9, batch);
        if (!strcmp(names[i], "Divide")) {
            CHECK(status == 6);
            diagnostic("row=4 0x06000003 IL_0006", "PointerCases.Quotient", "System.DivideByZeroException");
            for (size_t j = 0; j < 9; ++j) {
                CHECK(batch[j] == guard);
            }
            CHECK(!novaclr_invoke_i32_batch(context, method, inputs + 5, 1, 4, batch));
            CHECK(!memcmp(batch, expected + 5, 4 * sizeof(int32_t)));
        } else {
            CHECK(!status && !memcmp(batch, expected, sizeof batch));
        }
    }
    char extra;
    CHECK(fscanf(file, " %c", &extra) == EOF && feof(file) && !fclose(file));
    CHECK(matched == 35 && exceptions == 1);
    printf("function locals: %u matched, %u managed exception, batches and recovery OK\n", matched, exceptions);
}

static void reject(uint64_t invalid) {
    static const struct { const char *name, *site; int32_t status; } cases[] = {
        {"WrongTarget", "0x06000003 IL_000A", 3},
        {"ZeroInit", "0x06000004 IL_0005", 3},
        {"MaybeAssigned", "0x06000005 IL_000F", 3},
        {"WrongCall", "0x06000006 IL_000E", 3},
        {"WrongSource", "0x06000007 IL_0005", 3},
        {"Unmanaged", "0x06000008", 5}
    };
    const int32_t inputs[2] = {1, 0};
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        const uint64_t method = resolve(invalid, "BadLocals", cases[i].name);
        int32_t values[2] = {guard, guard};
        CHECK(novaclr_invoke_i32(context, method, inputs, 1, values) == cases[i].status);
        CHECK(values[0] == guard && values[1] == guard);
        diagnostic(cases[i].site, "Rejected.dll", cases[i].name);
        CHECK(novaclr_invoke_i32_batch(context, method, inputs, 1, 2, values) == cases[i].status);
        CHECK(values[0] == guard && values[1] == guard);
        diagnostic(cases[i].site, "row=0", cases[i].name);
    }
    puts("function locals: 5 invalid shapes and 1 unsupported convention rejected before execution");
}

int main(int argc, char **argv) {
    CHECK(argc == 4 && novaclr_abi_version() == NOVACLR_ABI_V1);
    CHECK(!novaclr_create(NOVACLR_ABI_V1, &context) && context);
    const uint64_t image = load_image(argv[1]);
    replay(image, argv[2]);
    reject(load_image(argv[3]));
    int32_t input = -37, result = guard;
    CHECK(!novaclr_invoke_i32(context, resolve(image, "PointerCases", "Select"), &input, 1, &result));
    CHECK(result == -168);
    CHECK(!novaclr_destroy(context));
    context = 0;
    return EXIT_SUCCESS;
}
