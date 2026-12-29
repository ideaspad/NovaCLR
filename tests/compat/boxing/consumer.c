/* TASK-028. Only the public scalar ABI crosses this boundary. */
#include "novaclr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "boxing ABI failure at line %d: %s\n", __LINE__, #expr); \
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

static uint64_t load_boxing(uint64_t context, const char *path) {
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

static void compare(uint64_t context, uint64_t method, const char *name,
                    int32_t x, int32_t expected, const char *outcome) {
    const int32_t sentinel = expected == INT32_MIN ? INT32_MAX : INT32_MIN;
    int32_t result = sentinel;
    const int32_t status = novaclr_invoke_i32(context, method, &x, 1, &result);
    if (strcmp(outcome, "ok") == 0 && status == 0 && result == expected) {
        return;
    }
    char message[2048] = "";
    if (status != 0) {
        uint32_t needed = 0;
        CHECK(novaclr_diagnostic(message, (uint32_t)sizeof message, &needed) == 0);
        CHECK(needed > 1 && needed <= sizeof message && message[needed - 1] == '\0');
    }
    if (status == 6 && result == sentinel &&
        (strcmp(outcome, "invalid") == 0 || strcmp(outcome, "null") == 0)) {
        const char *exception = strcmp(outcome, "null") == 0 ?
            "System.NullReferenceException" : "System.InvalidCastException";
        const char *helper = "Read";
        if (strcmp(name, "Cast") == 0) {
            helper = "AsMarker";
        } else if (strcmp(name, "UnboxDateTime") == 0) {
            helper = "ReadDateTime";
        } else if (strcmp(name, "OptionalLongCast") == 0) {
            helper = "ReadOptionalLong";
        } else if (strcmp(name, "OptionalULongCast") == 0) {
            helper = "ReadOptionalULong";
        } else if (strcmp(name, "OptionalUIntCast") == 0) {
            helper = "ReadOptionalUInt";
        } else if (strcmp(name, "CrossChar") == 0 || strcmp(name, "NullChar") == 0) {
            helper = "ReadChar";
        } else if (strcmp(name, "CrossBool") == 0 || strcmp(name, "NullBool") == 0) {
            helper = "ReadBool";
        }
        if (strstr(message, "IL_0001") && strstr(message, helper) && strstr(message, exception)) {
            return;
        }
    }
    fprintf(stderr, "%s(%" PRId32 ") expected=%" PRId32 " outcome=%s sentinel=%" PRId32
            " status=%" PRId32 " actual=%" PRId32 " %s\n",
            name, x, expected, outcome, sentinel, status, result, message);
    exit(EXIT_FAILURE);
}

int main(int argc, char **argv) {
    CHECK(argc == 3 && novaclr_abi_version() == NOVACLR_ABI_V1);
    uint64_t context = 0, method = 0;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0);
    const uint64_t assembly = load_boxing(context, argv[1]);
    FILE *cases = open_input(argv[2]);
    unsigned methods = 0, rows = 0, invalid = 0, nulls = 0;
    char line[192], previous[64] = "";
    while (fgets(line, sizeof line, cases)) {
        char name[64];
        int32_t x, expected;
        char outcome[16];
        const char *format = "%63s %" SCNd32 " %" SCNd32 " %15s";
#ifdef _MSC_VER
        const int fields = sscanf_s(line, format, name, (unsigned)sizeof name, &x, &expected,
                                    outcome, (unsigned)sizeof outcome);
#else
        const int fields = sscanf(line, format, name, &x, &expected, outcome);
#endif
        CHECK(fields == 4);
        if (strcmp(name, previous) != 0) {
            CHECK(novaclr_resolve(context, assembly, "BoxCases", name, "i32(i32)", &method) == 0);
            CHECK(method != 0);
            memcpy(previous, name, strlen(name) + 1);
            ++methods;
        }
        compare(context, method, name, x, expected, outcome);
        ++rows;
        invalid += strcmp(outcome, "invalid") == 0;
        nulls += strcmp(outcome, "null") == 0;
    }
    CHECK(feof(cases) && !ferror(cases));
    CHECK(fclose(cases) == 0 && novaclr_destroy(context) == 0);
    CHECK(methods == 51 && rows == 1173 && invalid == 90 && nulls == 8);
    printf("methods=%u rows=%u invalid=%u nulls=%u\n", methods, rows, invalid, nulls);
    return 0;
}
