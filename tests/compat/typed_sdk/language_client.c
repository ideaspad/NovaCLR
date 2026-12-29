/* Public C ABI only. The driver supplies entry names, never expected results. */
#include "novaclr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define REQUIRE(expr) do { \
    if (!(expr)) { \
        char error[1024] = {0}; \
        uint32_t length = 0; \
        (void)novaclr_diagnostic(error, sizeof(error), &length); \
        fprintf(stderr, "language client line %d: %s\n%s\n", __LINE__, #expr, error); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

static uint64_t load(uint64_t context, const char *name) {
    FILE *file = NULL;
#ifdef _MSC_VER
    REQUIRE(fopen_s(&file, name, "rb") == 0);
#else
    file = fopen(name, "rb");
#endif
    REQUIRE(file != NULL && fseek(file, 0, SEEK_END) == 0);
    const long bytes = ftell(file);
    REQUIRE(bytes >= 64 && bytes <= 64 * 1024 * 1024 && fseek(file, 0, SEEK_SET) == 0);
    const uint32_t size = (uint32_t)bytes;
    uint8_t *image = (uint8_t *)malloc(size);
    REQUIRE(image != NULL && fread(image, 1, size, file) == size && fclose(file) == 0);
    uint64_t assembly = UINT64_MAX;
    REQUIRE(novaclr_load(context, image, 32, &assembly) == 3 && assembly == UINT64_MAX);
    REQUIRE(novaclr_load(context, image, size, &assembly) == 0);
    free(image);
    REQUIRE(assembly != 0 && assembly != UINT64_MAX);
    return assembly;
}

static uint64_t resolve(uint64_t context, uint64_t assembly, const char *type,
                        const char *name, const char *signature) {
    uint64_t method = UINT64_MAX;
    REQUIRE(novaclr_resolve(context, assembly, type, name, signature, &method) == 0);
    REQUIRE(method != 0 && method != UINT64_MAX);
    return method;
}

static void diagnostic(char *message, uint32_t capacity) {
    uint32_t needed = 0, written = 0;
    REQUIRE(novaclr_diagnostic(NULL, 0, &needed) == 0 && needed > 1 && needed <= capacity);
    memset(message, '#', capacity);
    REQUIRE(novaclr_diagnostic(message, needed - 1, &written) == 9 && written == needed);
    for (uint32_t i = 0; i < capacity; ++i) {
        REQUIRE(message[i] == '#');
    }
    REQUIRE(novaclr_diagnostic(message, needed, &written) == 0 && written == needed);
    REQUIRE(message[needed - 1] == '\0' && strlen(message) == needed - 1);
}

static void earlier(uint64_t context, uint64_t assembly, const char *name) {
    const int32_t inputs[] = {0, 1, -1, INT32_MIN, INT32_MAX};
    const uint64_t method = resolve(context, assembly, "Earlier", name, "i32(i32)");
    int32_t batch[5];
    memcpy(batch, inputs, sizeof(batch));
    REQUIRE(novaclr_invoke_i32_batch(context, method, batch, 1, 5, batch) == 0);
    printf("Earlier\t%s", name);
    for (int i = 0; i < 5; ++i) {
        int32_t scalar = 0;
        REQUIRE(novaclr_invoke_i32(context, method, inputs + i, 1, &scalar) == 0);
        REQUIRE(scalar == batch[i]);
        printf("\t%" PRId32, scalar);
    }
    puts("");
}

static void current(uint64_t context, uint64_t assembly, const char *name) {
    const uint64_t method = resolve(context, assembly, "Language14", name, "i32()");
    int32_t scalar = 0, batch[] = {-101, -102};
    REQUIRE(novaclr_invoke_i32(context, method, NULL, 0, &scalar) == 0);
    REQUIRE(novaclr_invoke_i32_batch(context, method, NULL, 0, 2, batch) == 0);
    REQUIRE(batch[0] == scalar && batch[1] == scalar);
    printf("Language14\t%s\t%" PRId32 "\n", name, scalar);
}

int main(int argc, char **argv) {
    int divider = 1;
    while (divider < argc && strcmp(argv[divider], "--") != 0) {
        ++divider;
    }
    REQUIRE(divider > 1 && divider + 1 < argc && novaclr_abi_version() == NOVACLR_ABI_V1);
    uint64_t context = 0;
    REQUIRE(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context != 0);
    const uint64_t orders = load(context, "Orders.dll");
    const uint64_t share = resolve(context, orders, "Shop.Invoice", "Share", "i32(i32,i32)");
    const uint64_t old = load(context, "Earlier.dll");
    const uint64_t modern = load(context, "CSharp14.dll");
    REQUIRE(orders != old && orders != modern && old != modern);
    uint64_t missing = UINT64_MAX;
    REQUIRE(novaclr_resolve(context, old, "Language14", argv[divider + 1], "i32()", &missing) == 4);
    REQUIRE(missing == UINT64_MAX);
    REQUIRE(novaclr_resolve(context, modern, "Earlier", argv[1], "i32(i32)", &missing) == 4);
    REQUIRE(missing == UINT64_MAX);

    /* Preserve the input and the last diagnostic across successful calls in both DLLs. */
    const int32_t invoices[] = {17, 3, -19, 4, 101, 0};
    int32_t rows[6];
    memcpy(rows, invoices, sizeof(rows));
    REQUIRE(novaclr_invoke_i32_batch(context, share, rows, 2, 3, rows + 2) == 6);
    REQUIRE(memcmp(rows, invoices, sizeof(rows)) == 0);
    char first[1024], after[1024];
    diagnostic(first, sizeof(first));
    REQUIRE(strstr(first, "[Orders.dll!Shop.Invoice.Share]") && strstr(first, "IL_"));
    puts(first);

    for (int i = 1; i < divider; ++i) {
        earlier(context, old, argv[i]);
    }
    for (int i = divider + 1; i < argc; ++i) {
        current(context, modern, argv[i]);
    }
    REQUIRE(resolve(context, orders, "Shop.Invoice", "Share", "i32(i32,i32)") == share);
    rows[5] = 8;
    REQUIRE(novaclr_invoke_i32_batch(context, share, rows, 2, 3, rows + 2) == 0);
    for (int i = 2; i < 5; ++i) {
        printf("%" PRId32 "\n", rows[i]);
    }
    diagnostic(after, sizeof(after));
    REQUIRE(strcmp(first, after) == 0);
    REQUIRE(novaclr_destroy(context) == 0);

    /* An expired method cannot become valid again when its assembly is reloaded. */
    uint64_t next = 0;
    REQUIRE(novaclr_create(NOVACLR_ABI_V1, &next) == 0 && next != context);
    const uint64_t reloaded = load(next, "Orders.dll");
    const uint64_t fresh = resolve(next, reloaded, "Shop.Invoice", "Share", "i32(i32,i32)");
    REQUIRE(reloaded != orders && fresh != share);
    int32_t answer = -93;
    REQUIRE(novaclr_invoke_i32(next, share, invoices, 2, &answer) == 2 && answer == -93);
    REQUIRE(novaclr_invoke_i32(next, fresh, invoices, 2, &answer) == 0 && answer == rows[2]);
    REQUIRE(novaclr_destroy(next) == 0);
    return EXIT_SUCCESS;
}
