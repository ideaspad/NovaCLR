/* Synthetic berth tariff client. Public C ABI v1 only.
 * No expected values or reference executable are supplied. */
#define _CRT_SECURE_NO_WARNINGS
#include "novaclr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { width = 3, count = 30, untouched = -123456789 };
static const char *phase = "startup";

static void fail(int line, const char *check) {
    uint32_t size = 0;
    char error[1024] = {0};
    (void)novaclr_diagnostic(error, sizeof error, &size);
    fprintf(stderr, "%s line %d: %s\n%s\n", phase, line, check, error);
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

static uint64_t resolve(uint64_t context, uint64_t image, const char *method) {
    uint64_t handle = 0;
    CHECK(novaclr_resolve(context, image, "HarborDesk.Terminal", method,
                         "i32(i32,i32,i32)", &handle) == 0 && handle);
    return handle;
}

static void diagnostic(const char *label, char *text) {
    uint32_t needed = 0;
    CHECK(novaclr_diagnostic(text, 1024, &needed) == 0);
    CHECK(needed > 1 && needed <= 1024 && text[needed - 1] == '\0');
    CHECK(strstr(text, "IL_") != NULL);
    fprintf(stderr, "%s\t%s\n", label, text);
}

static void missing(uint64_t context, uint64_t quote, const int32_t *input) {
    int32_t result = untouched;
    CHECK(novaclr_invoke_i32(context, quote, input, width, &result) == 5);
    CHECK(result == untouched);
    char error[1024];
    diagnostic("missing-scalar", error);
    int32_t rows[width * 2];
    memcpy(rows, input, sizeof rows);
    CHECK(novaclr_invoke_i32_batch(context, quote, rows, width, 2, rows) == 5);
    CHECK(memcmp(rows, input, sizeof rows) == 0);
    diagnostic(phase, error);
    CHECK(strstr(error, "row=0 ") != NULL);
}

static void repair(uint64_t context, uint64_t quote, const int32_t *input,
                   uint32_t n, const char *failed_row) {
    int32_t rows[3 * width];
    CHECK(n >= 2 && n <= 3);
    const size_t bytes = n * width * sizeof(int32_t);
    memcpy(rows, input, bytes);
    /* The last row faults. A partial write would corrupt another input. */
    CHECK(novaclr_invoke_i32_batch(context, quote, rows, width, n, rows + width) == 6);
    CHECK(memcmp(rows, input, bytes) == 0);
    char error[1024];
    diagnostic(phase, error);
    CHECK(strstr(error, failed_row) != NULL);
    memcpy(rows + (n - 1) * width, input + n * width, width * sizeof(int32_t));
    CHECK(novaclr_invoke_i32_batch(context, quote, rows, width, n, rows + width) == 0);
    printf("%s", phase);
    for (uint32_t i = 0; i < n; ++i) {
        printf("\t%" PRId32, rows[width + i]);
    }
    puts("");
}

int main(void) {
    int32_t requests[count * width];
    FILE *stream = fopen("requests.txt", "r");
    CHECK(stream != NULL);
    for (int i = 0; i < count * width; ++i) {
        CHECK(fscanf(stream, "%" SCNd32, &requests[i]) == 1);
    }
    int extra = 0;
    CHECK(fscanf(stream, "%d", &extra) == EOF && fclose(stream) == 0);
    CHECK(novaclr_abi_version() == NOVACLR_ABI_V1);
    uint64_t context = 0;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0);
    const uint64_t desk = load(context, "HarborDesk.dll");
    const uint64_t quote = resolve(context, desk, "Quote");
    const uint64_t review = resolve(context, desk, "QuoteOrReview");
    phase = "without-tariff";
    missing(context, quote, requests);
    const uint64_t tariff = load(context, "BerthTariffs.dll");
    CHECK(tariff != desk);
    phase = "without-clock";
    missing(context, quote, requests);
    const uint64_t clock = load(context, "DockClock.dll");
    CHECK(clock != desk && clock != tariff);

    phase = "divide-retry";
    repair(context, quote, requests, 3, "row=2 ");
    phase = "overflow-retry";
    repair(context, quote, requests + 3 * width, 2, "row=1 ");

    phase = "quotes";
    for (int i = 0; i < count; ++i) {
        const int32_t *args = requests + i * width;
        int32_t value = untouched;
        const int32_t status = novaclr_invoke_i32(context, quote, args, width, &value);
        if (status == 6) {
            char error[1024];
            CHECK(value == untouched);
            diagnostic("scalar", error);
            printf("quote\t%d\t%s\n", i, error);
        } else {
            CHECK(status == 0);
            printf("quote\t%d\t%" PRId32 "\n", i, value);
        }
    }
    phase = "reviews";
    int32_t batch[count];
    CHECK(novaclr_invoke_i32_batch(context, review, requests, width, count, batch) == 0);
    for (int i = 0; i < count; ++i) {
        int32_t value = untouched;
        CHECK(novaclr_invoke_i32(context, review, requests + i * width, width, &value) == 0);
        CHECK(batch[i] == value);
        printf("review\t%d\t%" PRId32 "\n", i, value);
    }
    CHECK(novaclr_destroy(context) == 0);
    return 0;
}
