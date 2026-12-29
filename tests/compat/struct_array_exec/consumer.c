#include "novaclr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { case_count = 10 * 10, sentinel = 0x46381267 };
static char method_name[64], origin[64];
static unsigned origin_token;
static unsigned row;
static unsigned failed_batches;

static void fail(const char* test, int line) {
    char text[2048] = "";
    uint32_t needed = 0;
    novaclr_diagnostic(text, (uint32_t)sizeof text, &needed);
    fprintf(stderr, "%s row %u check line %d %s, diagnostic %s\n", method_name, row, line, test, text);
    exit(1);
}
#define CHECK(test) do { if (!(test)) fail(#test, __LINE__); } while (0)

static FILE* open_file(const char* path) {
    FILE* file = NULL;
#ifdef _MSC_VER
    CHECK(fopen_s(&file, path, "rb") == 0);
#else
    file = fopen(path, "rb");
#endif
    CHECK(file);
    return file;
}

static uint64_t load(uint64_t context, const char* path) {
    FILE* file = open_file(path);
    CHECK(fseek(file, 0, SEEK_END) == 0);
    long size = ftell(file);
    CHECK(size > 0 && size <= 64 * 1024 * 1024 && fseek(file, 0, SEEK_SET) == 0);
    uint8_t* bytes = malloc((size_t)size);
    CHECK(bytes && fread(bytes, 1, (size_t)size, file) == (size_t)size);
    CHECK(fclose(file) == 0);
    uint64_t assembly = 0;
    CHECK(novaclr_load(context, bytes, (uint32_t)size, &assembly) == 0 && assembly);
    free(bytes);
    return assembly;
}

static void diagnostic(char* message, uint32_t size) {
    uint32_t needed = 0;
    CHECK(novaclr_diagnostic(message, size, &needed) == 0);
    CHECK(needed && needed <= size && message[needed - 1] == 0);
}

static void fault(int offset, const char* reason, int batch) {
    char message[2048], expected[192];
    diagnostic(message, sizeof message);
    const int length = snprintf(expected, sizeof expected, "invoke: %s0x%08X IL_%04X: %s [StructArray.dll!ArrayCases.%s]",
                                batch ? "row=1 " : "", origin_token, (unsigned)offset, reason, origin);
    CHECK(length > 0 && (size_t)length < sizeof expected);
    CHECK(strcmp(message, expected) == 0);
}

static unsigned compare(uint64_t context, uint64_t method, FILE* input) {
    int32_t good[case_count * 2], expected[case_count], output[case_count];
    unsigned count = 0, exceptions = 0;
    for (row = 0; row < case_count; ++row) {
        char line[256], reason[64];
        int32_t pair[2], value;
        int offset;
        CHECK(fgets(line, sizeof line, input));
        const char* format = "%" SCNd32 " %" SCNd32 " %" SCNd32 " %d %63s";
#ifdef _MSC_VER
        CHECK(sscanf_s(line, format, &pair[0], &pair[1], &value, &offset, reason, (unsigned)sizeof reason) == 5);
#else
        CHECK(sscanf(line, format, &pair[0], &pair[1], &value, &offset, reason) == 5);
#endif
        int32_t actual = value == sentinel ? -sentinel : sentinel;
        const int32_t status = novaclr_invoke_i32(context, method, pair, 2, &actual);
        if (offset >= 0) {
            CHECK(status == 6 && actual == sentinel);
            fault(offset, reason, 0);
            ++exceptions;
            CHECK(count); /* The first pair must succeed for every entry. */
            int32_t args[] = {good[0], good[1], pair[0], pair[1], good[0], good[1]};
            int32_t buffer[] = {sentinel, sentinel, sentinel};
            CHECK(novaclr_invoke_i32_batch(context, method, args, 2, 3, buffer) == 6);
            CHECK(buffer[0] == sentinel && buffer[1] == sentinel && buffer[2] == sentinel);
            fault(offset, reason, 1);
            ++failed_batches;
            continue;
        }
        if (status || actual != value) {
            fprintf(stderr, "x=%" PRId32 " y=%" PRId32 " expected=%" PRId32
                    " actual=%" PRId32 " status=%" PRId32 "\n", pair[0], pair[1], value, actual, status);
            fail("result mismatch", __LINE__);
        }
        good[2 * count] = pair[0];
        good[2 * count + 1] = pair[1];
        output[count] = value == sentinel ? -sentinel : sentinel;
        expected[count++] = value;
    }
    CHECK(count && novaclr_invoke_i32_batch(context, method, good, 2, count, output) == 0);
    for (row = 0; row < count; ++row) {
        CHECK(output[row] == expected[row]);
    }
    return exceptions;
}

int main(int argc, char** argv) {
    CHECK(argc == 3 && novaclr_abi_version() == NOVACLR_ABI_V1);
    uint64_t context = 0;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0);
    const uint64_t assembly = load(context, argv[1]);
    FILE* input = open_file(argv[2]);
    unsigned methods = 0, failures = 0;
    char line[160];
    while (fgets(line, sizeof line, input)) {
        unsigned count = 0;
#ifdef _MSC_VER
        CHECK(sscanf_s(line, "%63s %u %63s %x", method_name, (unsigned)sizeof method_name, &count,
                       origin, (unsigned)sizeof origin, &origin_token) == 4);
#else
        CHECK(sscanf(line, "%63s %u %63s %x", method_name, &count, origin, &origin_token) == 4);
#endif
        CHECK(count == case_count);
        uint64_t method = 0;
        CHECK(novaclr_resolve(context, assembly, "ArrayCases", method_name, "i32(i32,i32)", &method) == 0);
        failures += compare(context, method, input);
        ++methods;
    }
    CHECK(feof(input) && !ferror(input) && fclose(input) == 0);
    CHECK(novaclr_destroy(context) == 0);
    printf("struct array methods=%u rows=%u faults=%u batches=%u failed_batches=%u\n",
           methods, methods * case_count, failures, methods, failed_batches);
    return methods == 126 && failures == 2521 && failed_batches == 2521 ? 0 : 1;
}
