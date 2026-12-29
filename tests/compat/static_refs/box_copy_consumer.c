#ifdef _MSC_VER
#define _CRT_SECURE_NO_WARNINGS
#endif
#include "novaclr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t context;
static const int32_t sentinel = 0x23456789;

static void stop_test(const char *expr, int line) {
    char message[1024];
    uint32_t needed = 0;
    fprintf(stderr, "static box copy line %d: %s\n", line, expr);
    if (novaclr_diagnostic(message, sizeof message, &needed) == 0 && needed > 1) {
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

struct call {
    char method[64];
    int32_t arg;
    int32_t status;
    int32_t result;
    char reason[80];
};

static int next(FILE *input, struct call *row) {
    int n = fscanf(input, "%63s %" SCNd32 " %" SCNd32 " %" SCNd32 " %79s",
                   row->method, &row->arg, &row->status, &row->result, row->reason);
    if (n == EOF && feof(input)) return 0;
    CHECK(n == 5 && (row->status == 0 || row->status == 5 || row->status == 6 || row->status == 7));
    CHECK((row->status == 0) == (strcmp(row->reason, "-") == 0));
    return 1;
}

static void compare(uint64_t assembly, const struct call *row, unsigned step, unsigned image) {
    uint64_t method = UINT64_MAX;
    int32_t status = novaclr_resolve(context, assembly, "StaticRefs", row->method, "i32(i32)", &method);
    CHECK(status == 0 || method == UINT64_MAX);
    CHECK(status == 0 && method != 0 && method != UINT64_MAX);
    int32_t output[] = {sentinel, sentinel, sentinel};
    status = novaclr_invoke_i32(context, method, &row->arg, 1, &output[1]);
    const int32_t expected = row->status ? sentinel : row->result;
    if (status != row->status || output[1] != expected) {
        fprintf(stderr, "step=%u image=%u %s expected status=%" PRId32 " result=%" PRId32
                " actual status=%" PRId32 " result=%" PRId32 "\n",
                step, image, row->method, row->status, expected, status, output[1]);
    }
    CHECK(output[0] == sentinel && output[2] == sentinel && (!status || output[1] == sentinel));
    CHECK(status == row->status && output[1] == expected);
    if (status) {
        char message[1024];
        uint32_t needed = 0;
        CHECK(novaclr_diagnostic(message, sizeof message, &needed) == 0 && needed > 1);
        CHECK(strstr(message, row->reason) && strstr(message, "IL_") && !strstr(message, "IL_0000"));
        CHECK(strstr(message, "StaticRefs.dll!StaticRefs.") && strstr(message, row->method));
        printf("fault %s %" PRId32 " %s\n", row->method, status, message);
    }
}

int main(int argc, char **argv) {
    CHECK(argc == 6 && novaclr_abi_version() == NOVACLR_ABI_V1);
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context);
    uint64_t dependencies[2];
    dependencies[0] = load_image(argv[1]);
    dependencies[1] = load_image(argv[2]);
    CHECK(dependencies[0] != dependencies[1]);
    uint64_t images[] = {load_image(argv[3]), load_image(argv[3])};
    CHECK(images[0] != images[1]);
    FILE *input[] = {fopen(argv[4], "r"), fopen(argv[5], "r")};
    CHECK(input[0] && input[1]);
    unsigned step = 0;
    for (;;) {
        struct call rows[2];
        int present = next(input[0], &rows[0]);
        CHECK(present == next(input[1], &rows[1]));
        if (!present) break;
        CHECK(strcmp(rows[0].method, rows[1].method) == 0);
        for (unsigned image = 0; image < 2; ++image)
            compare(images[image], &rows[image], step, image);
        ++step;
    }
    CHECK(step && !fclose(input[0]) && !fclose(input[1]));
    CHECK(novaclr_destroy(context) == 0);
    context = 0;
    printf("images=2 calls=%u\n", step * 2);
    return 0;
}
