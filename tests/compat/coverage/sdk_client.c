/* TASK-049. Compile the same ABI client as C11 and C++17.
 * The driver supplies entry names only. Output comparison is external. */
#define _CRT_SECURE_NO_WARNINGS
#include "novaclr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char entry[256];

static void fail(int line, const char *check) {
    uint32_t size = 0;
    char error[1024] = {0};
    (void)novaclr_diagnostic(error, sizeof error, &size);
    fprintf(stderr, "%s line %d: %s\n%s\n", entry, line, check, error);
    exit(EXIT_FAILURE);
}

#define CHECK(expr) do { if (!(expr)) fail(__LINE__, #expr); } while (0)

static uint64_t load(uint64_t context, const char *file) {
    FILE *stream = fopen(file, "rb");
    CHECK(stream && fseek(stream, 0, SEEK_END) == 0);
    const long n = ftell(stream);
    CHECK(n >= 64 && n <= 64 * 1024 * 1024 && fseek(stream, 0, SEEK_SET) == 0);
    uint8_t *bytes = (uint8_t *)malloc((size_t)n);
    CHECK(bytes && fread(bytes, 1, (size_t)n, stream) == (size_t)n && fclose(stream) == 0);
    uint64_t handle = 0;
    CHECK(novaclr_load(context, bytes, (uint32_t)n, &handle) == 0 && handle);
    free(bytes);
    return handle;
}

int main(int argc, char **argv) {
    CHECK(argc == 2);
    const int batch = strcmp(argv[1], "batch") == 0;
    CHECK(batch || strcmp(argv[1], "scalar") == 0);
    CHECK(novaclr_abi_version() == NOVACLR_ABI_V1);
    uint64_t context = 0;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context);
    (void)load(context, "Microsoft.VisualBasic.Core.dll");
    (void)load(context, "System.Runtime.dll");
    (void)load(context, "System.Private.CoreLib.dll");
    const uint64_t image = load(context, "Priority.dll");
    FILE *stream = fopen("entries.tsv", "r");
    CHECK(stream != NULL);

    while (fgets(entry, sizeof entry, stream)) {
        char *name = strchr(entry, '\t');
        char *end = strchr(entry, '\n');
        CHECK(name && name != entry && end && end > name + 1 && !strchr(name + 1, '\t'));
        *name++ = '\0';
        *end = '\0';
        uint64_t method = 0;
        CHECK(novaclr_resolve(context, image, entry, name, "i32(i32)", &method) == 0 && method);
        name[-1] = '\t';
        static const int32_t seeds[] = {0, 1, -1, INT32_MIN, INT32_MAX};
        int32_t values[] = {INT32_MIN, 0, 0, 0, 0, 0, INT32_MAX};
        if (batch) {
            CHECK(novaclr_invoke_i32_batch(context, method, seeds, 1, 5, values + 1) == 0);
        } else {
            for (int i = 0; i < 5; ++i) {
                CHECK(novaclr_invoke_i32(context, method, seeds + i, 1, values + i + 1) == 0);
            }
        }
        CHECK(values[0] == INT32_MIN && values[6] == INT32_MAX);
        printf("%s", entry);
        for (int i = 1; i <= 5; ++i) {
            printf("\t%" PRId32, values[i]);
        }
        puts("");
    }
    CHECK(feof(stream) && !ferror(stream) && fclose(stream) == 0);
    CHECK(novaclr_destroy(context) == 0);
    return 0;
}
