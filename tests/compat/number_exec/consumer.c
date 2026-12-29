#include "novaclr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned row;
static char operation[64];

static void report(const char* assertion, int line) {
    char message[2048] = "";
    uint32_t needed = 0;
    novaclr_diagnostic(message, sizeof message, &needed);
    fprintf(stderr, "row %u %s line %d failed %s [%s]\n", row, operation, line, assertion, message);
    exit(EXIT_FAILURE);
}

#define CHECK(condition) do { if (!(condition)) report(#condition, __LINE__); } while (0)

static FILE* open_input(const char* path) {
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
    FILE* dll = open_input(path);
    CHECK(fseek(dll, 0, SEEK_END) == 0);
    const long size = ftell(dll);
    CHECK(size > 0 && size <= 64 * 1024 * 1024 && fseek(dll, 0, SEEK_SET) == 0);
    uint8_t* bytes = malloc((size_t)size);
    CHECK(bytes && fread(bytes, 1, (size_t)size, dll) == (size_t)size);
    CHECK(fclose(dll) == 0);
    uint64_t assembly = 0;
    CHECK(novaclr_load(context, bytes, (uint32_t)size, &assembly) == 0 && assembly != 0);
    free(bytes);
    return assembly;
}

static void check_fault(const char* owner, int offset, const char* reason, int batch) {
    char message[2048], symbol[100], location[100];
    uint32_t needed = 0;
    CHECK(novaclr_diagnostic(message, sizeof message, &needed) == 0);
    CHECK(needed > 0 && needed <= sizeof message && message[needed - 1] == 0);
    CHECK(snprintf(symbol, sizeof symbol, "!%s.%s]", owner, operation) > 0);
    CHECK(snprintf(location, sizeof location, "IL_%04X: %s ", (unsigned)offset, reason) > 0);
    CHECK(strstr(message, symbol) && strstr(message, location));
    CHECK(!batch || strstr(message, "row=1 "));
}

static void run_ledger(uint64_t context, uint64_t assembly, const char* reference) {
    FILE* stream = open_input(reference);
    char line[256];
    unsigned calls = 0, batches = 0, faults = 0;
    while (fgets(line, sizeof line, stream)) {
        int count, failure, offset;
        row = ++calls;
#ifdef _MSC_VER
        CHECK(sscanf_s(line, "%63s %d %d %d", operation, (unsigned)sizeof operation,
                       &count, &failure, &offset) == 4);
#else
        CHECK(sscanf(line, "%63s %d %d %d", operation, &count, &failure, &offset) == 4);
#endif
        CHECK(count > 0 && count <= 9 && failure >= -1 && failure < count);
        uint64_t method = 0;
        CHECK(novaclr_resolve(context, assembly, "Ledger", operation, "i32(i32,i32)", &method) == 0);
        int32_t args[18], expected[9], result[9];
        const int32_t sentinel = 0x13795531;
        for (int i = 0; i < count; ++i) {
            CHECK(fgets(line, sizeof line, stream));
            const char* format = "%" SCNd32 " %" SCNd32 " %" SCNd32;
#ifdef _MSC_VER
            CHECK(sscanf_s(line, format, &args[i * 2], &args[i * 2 + 1], &expected[i]) == 3);
#else
            CHECK(sscanf(line, format, &args[i * 2], &args[i * 2 + 1], &expected[i]) == 3);
#endif
            result[i] = sentinel;
        }
        const int32_t status = count == 1 ? novaclr_invoke_i32(context, method, args, 2, result)
            : novaclr_invoke_i32_batch(context, method, args, 2, (uint32_t)count, result);
        if (count > 1) ++batches;
        if (failure >= 0) {
            CHECK(status == 6 && failure == (count == 1 ? 0 : 1));
            check_fault("Ledger", offset, "System.DivideByZeroException", count > 1);
            ++faults;
        } else {
            CHECK(status == 0);
        }
        for (int i = 0; i < count; ++i) {
            if (result[i] != (failure < 0 ? expected[i] : sentinel)) {
                fprintf(stderr, "lane %d expected %" PRId32 " actual %" PRId32 "\n",
                        i, failure < 0 ? expected[i] : sentinel, result[i]);
                report("ledger state mismatch", __LINE__);
            }
        }
    }
    CHECK(feof(stream) && !ferror(stream) && fclose(stream) == 0);
    CHECK(calls == 21 && batches == 14 && faults == 2);
    printf("ledger calls=%u batches=%u faults=%u\n", calls, batches, faults);
}

int main(int argc, char** argv) {
    const int finite_only = argc == 4 && strcmp(argv[3], "finite") == 0;
    const int ledger = argc == 4 && strcmp(argv[3], "ledger") == 0;
    CHECK((argc == 3 || finite_only || ledger) && novaclr_abi_version() == NOVACLR_ABI_V1);
    uint64_t context = 0, method = 0;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context != 0);
    const uint64_t assembly = load(context, argv[1]);
    if (ledger) {
        run_ledger(context, assembly, argv[2]);
        // Two loads in one context have distinct image-local statics.
        const uint64_t second = load(context, argv[1]);
        CHECK(second != assembly);
        run_ledger(context, second, argv[2]);
        CHECK(novaclr_destroy(context) == 0);
        uint64_t other = 0;
        CHECK(novaclr_create(NOVACLR_ABI_V1, &other) == 0 && other != context);
        run_ledger(other, load(other, argv[1]), argv[2]);
        CHECK(novaclr_destroy(other) == 0);
        return 0;
    }
    if (argc == 3 && strcmp(argv[2], "invalid") == 0) {
        const int32_t args[] = {1, 0};
        int32_t actual = 1234567;
        memcpy(operation, "NarrowRatio", sizeof "NarrowRatio");
        CHECK(novaclr_resolve(context, assembly, "NumberCases", operation, "i32(i32,i32)", &method) == 0);
        CHECK(novaclr_invoke_i32(context, method, args, 2, &actual) == 3);
        CHECK(actual == 1234567);
        check_fault("NumberCases", 5, "unsigned conversion requires integer input", 0);
        CHECK(novaclr_destroy(context) == 0);
        return 0;
    }
    FILE* stream = open_input(argv[2]);
    unsigned methods = 0, faults = 0, batches = 0, rejected_batches = 0;
    int32_t good[2] = {0};
    int has_good = 0, checked_failure = 0;
    char line[256];
    while (fgets(line, sizeof line, stream)) {
        ++row;
        char name[64], reason[64];
        int32_t args[2], expected;
        int offset;
        const char* format = "%63s %" SCNd32 " %" SCNd32 " %" SCNd32 " %d %63s";
#ifdef _MSC_VER
        const int fields = sscanf_s(line, format, name, (unsigned)sizeof name, &args[0],
                                    &args[1], &expected, &offset, reason, (unsigned)sizeof reason);
#else
        const int fields = sscanf(line, format, name, &args[0], &args[1], &expected, &offset, reason);
#endif
        CHECK(fields == 6 && offset >= -1);
        if (strcmp(operation, name)) {
            memcpy(operation, name, strlen(name) + 1);
            CHECK(novaclr_resolve(context, assembly, "NumberCases", name, "i32(i32,i32)", &method) == 0);
            CHECK(method != 0);
            ++methods;
            has_good = checked_failure = 0;
        }
        const int32_t sentinel = expected == INT32_MIN ? INT32_MAX : INT32_MIN;
        int32_t actual = sentinel;
        const int32_t status = novaclr_invoke_i32(context, method, args, 2, &actual);
        if (offset < 0) {
            if (status || actual != expected) {
                fprintf(stderr, "x=%" PRId32 " y=%" PRId32 " expected=%" PRId32
                        " got=%" PRId32 " status=%" PRId32 "\n", args[0], args[1], expected, actual, status);
                report("scalar result", __LINE__);
            }
            if (!has_good) {
                memcpy(good, args, sizeof good);
                has_good = 1;
                int32_t repeat[] = {args[0], args[1], args[0], args[1]};
                int32_t outputs[] = {sentinel, sentinel};
                CHECK(novaclr_invoke_i32_batch(context, method, repeat, 2, 2, outputs) == 0);
                CHECK(outputs[0] == expected && outputs[1] == expected);
                ++batches;
            }
        } else {
            CHECK(status == 6 && actual == sentinel);
            check_fault("NumberCases", offset, reason, 0);
            ++faults;
            if (has_good && !checked_failure) {
                int32_t mixed[] = {good[0], good[1], args[0], args[1]};
                int32_t outputs[] = {12345, -12345};
                CHECK(novaclr_invoke_i32_batch(context, method, mixed, 2, 2, outputs) == 6);
                CHECK(outputs[0] == 12345 && outputs[1] == -12345);
                check_fault("NumberCases", offset, reason, 1);
                ++rejected_batches;
                checked_failure = 1;
            }
        }
    }
    CHECK(feof(stream) && !ferror(stream) && fclose(stream) == 0);
    CHECK(novaclr_destroy(context) == 0);
    printf("methods=%u rows=%u faults=%u batches=%u failed_batches=%u\n",
           methods, row, faults, batches, rejected_batches);
    if (finite_only) {
        return methods == 1 && row == 361 && batches == 1 && faults == 19 && rejected_batches == 1 ? 0 : 1;
    }
    return methods == 31 && row == 11191 && batches == methods && faults == 1201 &&
           rejected_batches == 13 ? 0 : 1;
}
