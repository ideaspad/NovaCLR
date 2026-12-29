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
    fprintf(stderr, "sizeof line %d: %s\n", line, expr);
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

struct sample {
    char method[64];
    char kind[16];
    int32_t expected;
    char method_token[16];
    char type_token[16];
};

static void compare(uint64_t assembly, const struct sample *sample, int rejected) {
    uint64_t method = UINT64_MAX;
    const int32_t status = novaclr_resolve(context, assembly, "SizeCases", sample->method,
                                            "i32()", &method);
    CHECK(status == 0 || method == UINT64_MAX);
    CHECK(status == 0 && method && method != UINT64_MAX);
    for (uint32_t rows = 1; rows <= 3; rows += 2) {
        int32_t values[4] = {sentinel, sentinel, sentinel, sentinel};
        const int32_t actual = rows == 1
            ? novaclr_invoke_i32(context, method, NULL, 0, values)
            : novaclr_invoke_i32_batch(context, method, NULL, 0, rows, values);
        if (actual != (rejected ? 5 : 0) || (!rejected && values[0] != sample->expected)) {
            fprintf(stderr, "%s %s rows=%" PRIu32 " reference=%" PRId32
                    " status=%" PRId32 " result=%" PRId32 "\n",
                    sample->method, sample->type_token, rows, sample->expected, actual, values[0]);
        }
        for (uint32_t i = 0; i < 4; ++i) {
            CHECK(values[i] == (actual == 0 && !rejected && i < rows ? sample->expected : sentinel));
        }
        CHECK(actual == (rejected ? 5 : 0));
        if (rejected) {
            char message[1024];
            uint32_t needed = 0;
            CHECK(novaclr_diagnostic(message, sizeof message, &needed) == 0 && needed > 1);
            CHECK(strstr(message, sample->method) && strstr(message, sample->method_token));
            CHECK(strstr(message, "IL_0000"));
            CHECK(rows == 1 ? !strstr(message, "row=") : strstr(message, "row=0 ") != NULL);
        }
    }
}

int main(int argc, char **argv) {
    CHECK(argc == 3 && novaclr_abi_version() == NOVACLR_ABI_V1);
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context);
    const uint64_t assembly = load_image(argv[1]);
    FILE *cases = fopen(argv[2], "r");
    CHECK(cases);
    unsigned executed = 0, rejected = 0;
    struct sample recovery = {0};
    for (;;) {
        struct sample sample;
        const int fields = fscanf(cases, "%63s %15s %" SCNd32 " %15s %15s", sample.method,
                                  sample.kind, &sample.expected, sample.method_token,
                                  sample.type_token);
        if (fields == EOF && feof(cases)) {
            break;
        }
        CHECK(fields == 5 && sample.expected > 0);
        if (strcmp(sample.kind, "TypeDef") == 0) {
            compare(assembly, &sample, 0);
            recovery = sample;
            ++executed;
        } else {
            CHECK(strcmp(sample.kind, "TypeSpec") == 0);
            compare(assembly, &sample, 1);
            ++rejected;
        }
    }
    CHECK(fclose(cases) == 0 && executed == 10 && rejected == 4);
    compare(assembly, &recovery, 0);
    CHECK(novaclr_destroy(context) == 0);
    context = 0;
    printf("NovaCLR sizeof TypeDef=%u TypeSpec-rejected=%u recovery=1 OK\n", executed, rejected);
    return 0;
}
