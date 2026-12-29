/* Compile as C11 or C++17 against the public installation only. */
#include "novaclr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "Orders line %d failed: %s\n", __LINE__, #expr); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

static uint64_t load_orders(uint64_t context, const char *path) {
    FILE *file = NULL;
#ifdef _MSC_VER
    CHECK(fopen_s(&file, path, "rb") == 0);
#else
    file = fopen(path, "rb");
#endif
    CHECK(file && fseek(file, 0, SEEK_END) == 0);
    const long length = ftell(file);
    CHECK(length >= 64 && length <= 64 * 1024 * 1024);
    CHECK(fseek(file, 0, SEEK_SET) == 0);
    const uint32_t size = (uint32_t)length;
    uint8_t *bytes = (uint8_t *)malloc(size);
    CHECK(bytes && fread(bytes, 1, size, file) == size && fclose(file) == 0);
    uint64_t assembly = UINT64_MAX;
    CHECK(novaclr_load(context, bytes, 32, &assembly) == 3 && assembly == UINT64_MAX);
    CHECK(novaclr_load(context, bytes, size, &assembly) == 0 && assembly != 0);
    free(bytes);
    return assembly;
}

static uint64_t resolve(uint64_t context, uint64_t assembly, const char *name, const char *signature) {
    uint64_t method = 0;
    CHECK(novaclr_resolve(context, assembly, "Shop.Invoice", name, signature, &method) == 0);
    CHECK(method != 0);
    return method;
}

static void check_fault(const char *row, const char *method, const char *exception) {
    uint32_t size = 0, written = 0;
    CHECK(novaclr_diagnostic(NULL, 0, &size) == 0 && size > 1);
    char *message = (char *)malloc(size);
    CHECK(message != NULL);
    memset(message, '#', size);
    CHECK(novaclr_diagnostic(message, size - 1, &written) == 9 && written == size);
    for (uint32_t i = 0; i < size; ++i) {
        CHECK(message[i] == '#');
    }
    CHECK(novaclr_diagnostic(message, size, &written) == 0 && written == size);
    CHECK(message[size - 1] == '\0' && strstr(message, row) && strstr(message, "IL_"));
    CHECK(strstr(message, method) && strstr(message, exception));
    printf("%s%s\n", row, exception);
    free(message);
}

static void replay(uint64_t context, uint64_t assembly, uint64_t adjust) {
    const uint64_t fee = resolve(context, assembly, "Adjust", "i32(i32)");
    const uint64_t share = resolve(context, assembly, "Share", "i32(i32,i32)");
    CHECK(fee != adjust);
    uint64_t missing = UINT64_MAX;
    CHECK(novaclr_resolve(context, assembly, "Shop.Invoice", "Adjust",
                          "i32(i32,i32)", &missing) == 4 && missing == UINT64_MAX);
    const int32_t subtotal = 31;
    int32_t result = -91;
    CHECK(novaclr_invoke_i32(context, adjust, &subtotal, 1, &result) == 2 && result == -91);
    CHECK(novaclr_invoke_i32(context, fee, &subtotal, 1, &result) == 0);
    printf("%" PRId32 "\n", result);

    /* Rows 1 and 2 overflow. No earlier output may overwrite later input. */
    const int32_t original[] = {11, 2, 7, INT32_MAX, 1, 1, 17, INT32_MAX, 2};
    int32_t rows[9];
    memcpy(rows, original, sizeof rows);
    CHECK(novaclr_invoke_i32_batch(context, adjust, rows, 3, 3, rows + 3) == 6);
    CHECK(memcmp(rows, original, sizeof rows) == 0);
    check_fault("row=1 ", "Adjust", "System.OverflowException");
    rows[3] = -11;
    rows[7] = -3;
    CHECK(novaclr_invoke_i32_batch(context, adjust, rows, 3, 3, rows + 3) == 0);
    for (int i = 3; i < 6; ++i) {
        printf("%" PRId32 "\n", rows[i]);
    }

    int32_t split[] = {17, 3, -19, 4, 101, 0};
    int32_t results[] = {-71, -72, -73};
    CHECK(novaclr_invoke_i32_batch(context, share, split, 2, 3, results) == 6);
    CHECK(results[0] == -71 && results[1] == -72 && results[2] == -73);
    check_fault("row=2 ", "Share", "System.DivideByZeroException");
    split[5] = 8;
    CHECK(novaclr_invoke_i32_batch(context, share, split, 2, 3, results) == 0);
    for (int i = 0; i < 3; ++i) {
        printf("%" PRId32 "\n", results[i]);
    }
}

int main(int argc, char **argv) {
    CHECK(argc == 2 && novaclr_abi_version() == NOVACLR_ABI_V1);
    uint64_t context = UINT64_MAX;
    CHECK(novaclr_create(NOVACLR_ABI_V1 + 1, &context) == 1 && context == UINT64_MAX);
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0);
    const uint64_t assembly = load_orders(context, argv[1]);
    const uint64_t adjust = resolve(context, assembly, "Adjust", "i32(i32,i32,i32)");
    replay(context, assembly, adjust);
    CHECK(novaclr_destroy(context) == 0 && novaclr_destroy(context) == 2);
    uint64_t fresh = 0;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &fresh) == 0 && fresh != context);
    const int32_t values[] = {13, 2, 1};
    int32_t result = -93;
    CHECK(novaclr_invoke_i32_batch(fresh, adjust, values, 3, 1, &result) == 2 && result == -93);
    CHECK(novaclr_destroy(fresh) == 0);
    return 0;
}
