/* TASK-015. Inputs come from the separately executed Microsoft .NET oracle. */
#include "novaclr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "integer ABI check failed at line %d: %s\n", __LINE__, #expr); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

static FILE *open_input(const char *path) {
    FILE *file = NULL;
#ifdef _MSC_VER
    CHECK(fopen_s(&file, path, "rb") == 0);
#else
    file = fopen(path, "rb");
#endif
    CHECK(file != NULL);
    return file;
}

static uint64_t load(uint64_t context, const char *path) {
    FILE *file = open_input(path);
    CHECK(fseek(file, 0, SEEK_END) == 0);
    const long length = ftell(file);
    CHECK(length > 0 && (uint64_t)length <= UINT32_MAX);
    CHECK(fseek(file, 0, SEEK_SET) == 0);
    const uint32_t size = (uint32_t)length;
    uint8_t *bytes = malloc(size);
    CHECK(bytes != NULL && fread(bytes, 1, size, file) == size);
    CHECK(fclose(file) == 0);
    uint64_t assembly = 0;
    CHECK(novaclr_load(context, bytes, size, &assembly) == 0 && assembly != 0);
    free(bytes);
    return assembly;
}

static void diagnostic(char *message, uint32_t capacity) {
    uint32_t needed = 0;
    CHECK(novaclr_diagnostic(message, capacity, &needed) == 0);
    CHECK(needed > 0 && needed <= capacity && message[needed - 1] == '\0');
}

static void compare(uint64_t context, uint64_t method, const char *name, uint32_t arity,
                    const int32_t *args, int32_t expected, int failure_offset) {
    const int32_t sentinel = expected == INT32_MIN ? INT32_MAX : INT32_MIN;
    int32_t result = sentinel;
    const int32_t status = novaclr_invoke_i32(context, method, args, arity, &result);
    if (failure_offset < 0 && status == 0 && result == expected) {
        return;
    }
    char message[2048] = "";
    if (status != 0) {
        diagnostic(message, (uint32_t)sizeof message);
    }
    if (failure_offset >= 0) {
        char location[32], symbol[96];
        CHECK(snprintf(location, sizeof location, "IL_%04X", (unsigned)failure_offset) > 0);
        CHECK(snprintf(symbol, sizeof symbol, "IntegerCases.%s]", name) > 0);
        if (status == 6 && result == sentinel && strstr(message, location) &&
            strstr(message, symbol) && strstr(message, "System.OverflowException")) {
            return;
        }
    }
    fprintf(stderr, "%s x=%" PRId32 " y=%" PRId32 " expected=%" PRId32
            " overflow_il=%d sentinel=%" PRId32 " actual=%" PRId32 " status=%" PRId32 " %s\n",
            name, args[0], args[1], expected, failure_offset, sentinel, result, status, message);
    exit(EXIT_FAILURE);
}

int main(int argc, char **argv) {
    CHECK(argc == 3 && novaclr_abi_version() == NOVACLR_ABI_V1);
    uint64_t context = 0, method = 0;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0);
    const uint64_t assembly = load(context, argv[1]);
    FILE *cases = open_input(argv[2]);
    unsigned rows = 0, methods = 0, overflows = 0;
    char line[256], previous[64] = "";
    while (fgets(line, sizeof line, cases)) {
        char name[64];
        unsigned arity;
        int32_t args[2], expected;
        int offset;
        const char *format = "%63s %u %" SCNd32 " %" SCNd32 " %" SCNd32 " %d";
#ifdef _MSC_VER
        const int fields = sscanf_s(line, format, name, (unsigned)sizeof name, &arity,
                                    &args[0], &args[1], &expected, &offset);
#else
        const int fields = sscanf(line, format, name, &arity, &args[0], &args[1], &expected, &offset);
#endif
        CHECK(fields == 6 && (arity == 1 || arity == 2) && offset >= -1);
        if (strcmp(name, previous) != 0) {
            const char *signature = arity == 1 ? "i32(i32)" : "i32(i32,i32)";
            CHECK(novaclr_resolve(context, assembly, "IntegerCases", name, signature, &method) == 0);
            CHECK(method != 0);
            memcpy(previous, name, strlen(name) + 1);
            ++methods;
        }
        compare(context, method, name, arity, args, expected, offset);
        ++rows;
        if (offset >= 0) {
            ++overflows;
        }
    }
    CHECK(feof(cases) && !ferror(cases) && rows > 0);
    CHECK(fclose(cases) == 0 && novaclr_destroy(context) == 0);
    printf("methods=%u rows=%u overflows=%u\n", methods, rows, overflows);
    return 0;
}
