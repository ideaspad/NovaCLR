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
    fprintf(stderr, "module initialization line %d: %s\n", line, expr);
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
    unsigned image;
    char method[64];
    uint32_t count;
    int32_t status;
    int32_t args[3];
    int32_t expected[3];
    char token[16];
    char offset[16];
};

static int next(FILE *file, struct row *row) {
    const int read = fscanf(file, "%u %63s %" SCNu32, &row->image, row->method, &row->count);
    if (read == EOF && feof(file)) {
        return 0;
    }
    CHECK(read == 3 && (row->count == 1 || row->count == 3));
    CHECK(row->image < 4);
    for (uint32_t i = 0; i < row->count; ++i) {
        CHECK(fscanf(file, "%" SCNd32, &row->args[i]) == 1);
    }
    CHECK(fscanf(file, "%" SCNd32, &row->status) == 1);
    CHECK(row->status == (row->image < 2 ? 0 : 6));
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
    int32_t status = novaclr_resolve(context, assembly, "Entry", row->method, "i32(i32)", &method);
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
        CHECK(strstr(message, "ModuleCases.dll!Bootstrap.Divide]"));
        CHECK(strstr(message, row->token) && strstr(message, row->offset));
        CHECK(row->count == 1 ? !strstr(message, "row=") : strstr(message, "row=0 ") != NULL);
    }
}

static void preflight(uint64_t image) {
    uint64_t method = UINT64_MAX;
    CHECK(novaclr_resolve(context, image, "<Module>", ".cctor", "void()", &method) == 5);
    CHECK(method == UINT64_MAX);
    CHECK(novaclr_resolve(context, image, "Bootstrap", "Init", "void()", &method) == 5);
    CHECK(method == UINT64_MAX);
    CHECK(novaclr_resolve(context, image, "Entry", "Plain", "i32(i32)", &method) == 0);
    CHECK(method && method != UINT64_MAX);
    int32_t result = sentinel;
    CHECK(novaclr_invoke_i32(context, method, NULL, 0, &result) == 2);
    CHECK(result == sentinel);
}

int main(int argc, char **argv) {
    CHECK(argc == 4 && novaclr_abi_version() == NOVACLR_ABI_V1);
    for (unsigned order = 0; order < 2; ++order) {
        CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context);
        uint64_t images[4];
        load_pair(argv[1 + order], images + 2 * order);
        load_pair(argv[2 - order], images + 2 * (1 - order));
        for (unsigned i = 0; i < 4; ++i) {
            preflight(images[i]);
            for (unsigned j = 0; j < i; ++j) {
                CHECK(images[i] != images[j]);
            }
        }
        FILE *trace = fopen(argv[3], "r");
        CHECK(trace);
        struct row row;
        unsigned calls = 0, rows = 0, failures = 0;
        while (next(trace, &row)) {
            compare(images[row.image ^ order], &row, row.image, calls);
            ++calls;
            rows += row.count;
            failures += row.status == 6;
        }
        CHECK(fclose(trace) == 0 && calls == 19 && rows == 31 && failures == 6);
        CHECK(novaclr_destroy(context) == 0);
        context = 0;
    }
    puts("NovaCLR modules replays=2 calls=38 rows=62 failures=12");
    return 0;
}
