#include "novaclr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define REQUIRE(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "language_host line %d failed: %s\n", __LINE__, #expr); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

static void diagnostic(char *text, uint32_t capacity) {
    uint32_t needed = 0, copied = 0;
    REQUIRE(novaclr_diagnostic(NULL, 0, &needed) == 0);
    REQUIRE(needed > 1 && needed <= capacity);
    memset(text, 1, capacity);
    REQUIRE(novaclr_diagnostic(text, needed, &copied) == 0);
    REQUIRE(copied == needed && text[needed - 1] == '\0' && strlen(text) == needed - 1);
    REQUIRE(strpbrk(text, "\r\n\t") == NULL);
}

static uint8_t *read_image(const char *path, uint32_t *size) {
    FILE *file = NULL;
#ifdef _MSC_VER
    REQUIRE(fopen_s(&file, path, "rb") == 0);
#else
    file = fopen(path, "rb");
#endif
    REQUIRE(file != NULL && fseek(file, 0, SEEK_END) == 0);
    const long length = ftell(file);
    REQUIRE(length > 0 && length <= 64L * 1024 * 1024);
    *size = (uint32_t)length;
    REQUIRE(fseek(file, 0, SEEK_SET) == 0);
    uint8_t *data = malloc(*size);
    REQUIRE(data != NULL && fread(data, 1, *size, file) == *size);
    REQUIRE(fclose(file) == 0);
    return data;
}

static void run_case(uint64_t context, uint64_t assembly, const char *name) {
    uint64_t method = UINT64_MAX;
    char error[1024];
    int32_t status = novaclr_resolve(context, assembly, "Language14", name, "i32()", &method);
    if (status != 0) {
        REQUIRE(method == UINT64_MAX);
        diagnostic(error, sizeof(error));
        printf("%s\tresolve\t%" PRId32 "\t\t%s\n", name, status, error);
        return;
    }
    REQUIRE(method != 0 && method != UINT64_MAX);
    int32_t value = INT32_MIN;
    status = novaclr_invoke_i32(context, method, NULL, 0, &value);
    if (status != 0) {
        REQUIRE(value == INT32_MIN);
        diagnostic(error, sizeof(error));
        printf("%s\tinvoke\t%" PRId32 "\t\t%s\n", name, status, error);
        return;
    }
    printf("%s\tinvoke\t0\t%" PRId32 "\t\n", name, value);
}

int main(int argc, char **argv) {
    REQUIRE(argc >= 3 && novaclr_abi_version() == NOVACLR_ABI_V1);
    uint32_t size = 0;
    uint8_t *image = read_image(argv[1], &size);
    uint64_t context = UINT64_MAX, assembly = UINT64_MAX;
    REQUIRE(novaclr_create(NOVACLR_ABI_V1, &context) == 0);
    REQUIRE(context != 0 && context != UINT64_MAX);
    const int32_t status = novaclr_load(context, image, size, &assembly);
    free(image);
    char error[1024];
    if (status != 0) {
        REQUIRE(assembly == UINT64_MAX);
        diagnostic(error, sizeof(error));
    } else {
        REQUIRE(assembly != 0 && assembly != UINT64_MAX);
    }
    for (int i = 2; i < argc; ++i) {
        if (status != 0) {
            printf("%s\tload\t%" PRId32 "\t\t%s\n", argv[i], status, error);
        } else {
            run_case(context, assembly, argv[i]);
        }
        REQUIRE(fflush(stdout) == 0);
    }
    REQUIRE(novaclr_destroy(context) == 0);
    return EXIT_SUCCESS;
}
