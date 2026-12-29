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
    fprintf(stderr, "static refs line %d: %s\n", line, expr);
    if (novaclr_diagnostic(message, sizeof message, &needed) == 0 && needed > 1) {
        fprintf(stderr, "%s\n", message);
    }
    if (context) {
        (void)novaclr_destroy(context);
    }
    exit(EXIT_FAILURE);
}

#define CHECK(expr) do { if (!(expr)) stop_test(#expr, __LINE__); } while (0)

static void load_pair(const char *path, uint64_t *assemblies) {
    FILE *file = fopen(path, "rb");
    CHECK(file && fseek(file, 0, SEEK_END) == 0);
    const long length = ftell(file);
    CHECK(length > 0 && length <= 64L * 1024 * 1024);
    CHECK(fseek(file, 0, SEEK_SET) == 0);
    const uint32_t size = (uint32_t)length;
    uint8_t *bytes = malloc(size);
    CHECK(bytes && fread(bytes, 1, size, file) == size && fclose(file) == 0);
    for (unsigned i = 0; i < 2; ++i) {
        assemblies[i] = UINT64_MAX;
        const int32_t status = novaclr_load(context, bytes, size, &assemblies[i]);
        CHECK(status == 0 || assemblies[i] == UINT64_MAX);
        CHECK(status == 0 && assemblies[i] != 0 && assemblies[i] != UINT64_MAX);
    }
    free(bytes);
    CHECK(assemblies[0] != assemblies[1]);
}

struct row {
    char method[64];
    uint32_t count;
    int32_t status;
    int32_t args[3];
    int32_t expected[3];
    char token[16];
    char offset[16];
};

static int next(FILE *file, struct row *row) {
    const int read = fscanf(file, "%63s %" SCNu32 " %" SCNd32, row->method, &row->count,
                            &row->status);
    if (read == EOF && feof(file)) {
        return 0;
    }
    CHECK(read == 3 && (row->count == 1 || row->count == 3));
    CHECK(row->status == 0 || row->status == 6);
    for (uint32_t i = 0; i < row->count; ++i) {
        CHECK(fscanf(file, "%" SCNd32, &row->args[i]) == 1);
    }
    if (row->status == 6) {
        CHECK(fscanf(file, "%15s %15s", row->token, row->offset) == 2);
    } else {
        for (uint32_t i = 0; i < row->count; ++i) {
            CHECK(fscanf(file, "%" SCNd32, &row->expected[i]) == 1);
        }
    }
    return 1;
}

static void compare(uint64_t assembly, const struct row *row, unsigned image, unsigned step) {
    uint64_t method = UINT64_MAX;
    int32_t status = novaclr_resolve(context, assembly, "StaticRefs", row->method, "i32(i32)", &method);
    if (status != 0) {
        fprintf(stderr, "step=%u image=%u resolve %s status=%" PRId32 "\n",
                step, image, row->method, status);
        CHECK(method == UINT64_MAX);
        CHECK(status == 0);
    }
    CHECK(method != 0 && method != UINT64_MAX);
    int32_t result[4] = {sentinel, sentinel, sentinel, sentinel};
    status = row->count == 1
        ? novaclr_invoke_i32(context, method, row->args, 1, result)
        : novaclr_invoke_i32_batch(context, method, row->args, 1, row->count, result);
    if (status != row->status) {
        fprintf(stderr, "step=%u image=%u invoke %s expected status=%" PRId32
                " actual=%" PRId32 "\n", step, image, row->method, row->status, status);
    }
    for (uint32_t i = 0; i < 4; ++i) {
        const int32_t expected = status == 0 && row->status == 0 && i < row->count
            ? row->expected[i] : sentinel;
        if (result[i] != expected) {
            fprintf(stderr, "step=%u image=%u %s row=%" PRIu32 " expected=%" PRId32
                    " actual=%" PRId32 "\n", step, image, row->method, i, expected, result[i]);
            CHECK(result[i] == expected);
        }
    }
    CHECK(status == row->status);
    if (status == 6) {
        char message[1024];
        uint32_t needed = 0;
        CHECK(novaclr_diagnostic(message, sizeof message, &needed) == 0 && needed > 1);
        CHECK(strstr(message, "System.TypeInitializationException"));
        CHECK(strstr(message, "StaticRefs.dll!BrokenRefs..cctor]"));
        CHECK(strstr(message, row->token) && strstr(message, row->offset));
        CHECK(row->count == 1 ? !strstr(message, "row=") : strstr(message, "row=0 ") != NULL);
    }
}

int main(int argc, char **argv) {
    CHECK(argc == 4 && novaclr_abi_version() == NOVACLR_ABI_V1);
    unsigned calls = 0, rows = 0;
    for (unsigned order = 0; order < 2; ++order) {
        CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context);
        uint64_t assemblies[2];
        load_pair(argv[1], assemblies);
        FILE *files[] = {fopen(argv[2 + order], "r"), fopen(argv[3 - order], "r")};
        CHECK(files[0] && files[1]);
        unsigned step = 0;
        for (;;) {
            struct row pair[2];
            const int found = next(files[0], &pair[0]);
            CHECK(next(files[1], &pair[1]) == found);
            if (!found) {
                break;
            }
            for (unsigned i = 0; i < 2; ++i) {
                compare(assemblies[i], &pair[i], i, step);
                ++calls;
                rows += pair[i].count;
            }
            ++step;
        }
        CHECK(step > 0 && fclose(files[0]) == 0 && fclose(files[1]) == 0);
        CHECK(novaclr_destroy(context) == 0);
        context = 0;
    }
    printf("replays=4 calls=%u rows=%u\n", calls, rows);
    return 0;
}
