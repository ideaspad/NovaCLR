/* TASK-015/016. No headers from the source checkout or the managed build. */
#include "novaclr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { valid_count = 11, total_count = 16, arity = 4 };
static const int32_t sentinel = -7070707;

static void failure(const char *check, int line) {
    char text[1024] = {0};
    uint32_t needed = 0;
    (void)novaclr_diagnostic(text, sizeof(text), &needed);
    fprintf(stderr, "Stock line %d: %s; last diagnostic: %s\n", line, check, text);
    exit(EXIT_FAILURE);
}

#define CHECK(expr) do { if (!(expr)) { failure(#expr, __LINE__); } } while (0)

static uint64_t load(uint64_t context, const char *name) {
    FILE *file = NULL;
    if (fopen_s(&file, name, "rb") != 0) {
        failure(name, __LINE__);
    }
    CHECK(fseek(file, 0, SEEK_END) == 0);
    const long length = ftell(file);
    CHECK(length > 0 && length <= 64 * 1024 * 1024);
    CHECK(fseek(file, 0, SEEK_SET) == 0);
    const uint32_t size = (uint32_t)length;
    uint8_t *bytes = malloc(size);
    CHECK(bytes && fread(bytes, 1, size, file) == size);
    CHECK(fclose(file) == 0);
    uint64_t assembly = 0;
    const int32_t status = novaclr_load(context, bytes, size, &assembly);
    free(bytes);
    CHECK(status == 0 && assembly);
    return assembly;
}

static void expect_error(int token, int offset, int kind, int row) {
    char message[1024], expected[64];
    uint32_t needed = 0;
    CHECK(novaclr_diagnostic(message, sizeof(message), &needed) == 0);
    CHECK(needed == strlen(message) + 1);
    CHECK(snprintf(expected, sizeof(expected), "0x%08X IL_%04X:",
                   (unsigned)token, (unsigned)offset) > 0);
    CHECK(strstr(message, expected) != NULL);
    CHECK(strstr(message, "Stock.dll!Inventory.Adjust") != NULL);
    CHECK(strstr(message, kind == 1 ? "System.OverflowException" : "System.ArgumentException"));
    if (row < 0) {
        CHECK(strstr(message, "row=") == NULL);
    } else {
        CHECK(snprintf(expected, sizeof(expected), "row=%d ", row) > 0);
        CHECK(strstr(message, expected) != NULL);
    }
    puts(message);
}

int main(void) {
    CHECK(novaclr_abi_version() == NOVACLR_ABI_V1);
    uint64_t context = 0, method = 0;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0);
    load(context, "System.Runtime.dll");
    load(context, "System.Private.CoreLib.dll");
    const uint64_t assembly = load(context, "Stock.dll");
    CHECK(novaclr_resolve(context, assembly, "Inventory", "Adjust",
                          "i32(i32,i32,i32,i32)", &method) == 0 && method);
    FILE *reference = NULL;
    CHECK(fopen_s(&reference, "reference.txt", "r") == 0);
    int token, switch_offset;
    CHECK(fscanf_s(reference, "%d %d", &token, &switch_offset) == 2 && switch_offset >= 0);
    int32_t args[total_count * arity], values[total_count], results[valid_count];
    int kinds[total_count], offsets[total_count];
    for (int i = 0; i < total_count; ++i) {
        int32_t *a = args + arity * i;
        CHECK(fscanf_s(reference, "%" SCNd32 " %" SCNd32 " %" SCNd32 " %" SCNd32
                       " %" SCNd32 " %d %d", a, a + 1, a + 2, a + 3,
                       &values[i], &kinds[i], &offsets[i]) == 7);
        int32_t result = sentinel;
        const int32_t status = novaclr_invoke_i32(context, method, a, arity, &result);
        if (i < valid_count) {
            CHECK(kinds[i] == 0 && status == 0 && result == values[i]);
        } else {
            CHECK(kinds[i] == (i == 14 ? 2 : 1));
            CHECK(status == 6 && result == sentinel);
            expect_error(token, offsets[i], kinds[i], -1);
        }
    }
    CHECK(fscanf_s(reference, "%d", &token) == EOF);
    CHECK(fclose(reference) == 0);

    // Place the fault after successful work. The last row must not mask it.
    for (int i = valid_count; i < total_count; ++i) {
        int32_t mixed[3 * arity];
        memcpy(mixed, args, arity * sizeof(*args));
        memcpy(mixed + arity, args + i * arity, arity * sizeof(*args));
        memcpy(mixed + 2 * arity, args + valid_count * arity, arity * sizeof(*args));
        int32_t saved[] = {-11, -12, -13};
        CHECK(novaclr_invoke_i32_batch(context, method, mixed, arity, 3, saved) == 6);
        CHECK(saved[0] == -11 && saved[1] == -12 && saved[2] == -13);
        expect_error(token, offsets[i], kinds[i], 1);
    }
    CHECK(novaclr_invoke_i32_batch(context, method, args, arity, valid_count, results) == 0);
    CHECK(memcmp(results, values, sizeof(results)) == 0);
    CHECK(novaclr_destroy(context) == 0);
    puts("NovaCLR Stock OK scalar=16 batch=11 rejected_batches=5");
    return 0;
}
