/* TASK-027/029/050. Only the public scalar ABI crosses this boundary. */
#include "novaclr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "instance ABI failure at line %d: %s\n", __LINE__, #expr); \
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

static uint64_t load_instances(uint64_t context, const char *path) {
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
                    int32_t x, int32_t expected, int offset) {
    const int32_t sentinel = expected == INT32_MIN ? INT32_MAX : INT32_MIN;
    int32_t result = sentinel;
    const int32_t status = novaclr_invoke_i32(context, method, &x, 1, &result);
    if (offset < 0 && status == 0 && result == expected) {
        return;
    }
    char message[2048] = "";
    if (status != 0) {
        uint32_t needed = 0;
        CHECK(novaclr_diagnostic(message, (uint32_t)sizeof message, &needed) == 0);
        CHECK(needed > 1 && needed <= sizeof message && message[needed - 1] == '\0');
    }
    if (offset >= 0 && status == 6 && result == sentinel) {
        char location[32];
        CHECK(snprintf(location, sizeof location, "IL_%04X", (unsigned)offset) > 0);
        if (strstr(message, location) && strstr(message, name) &&
            strstr(message, "System.NullReferenceException")) {
            return;
        }
    }
    fprintf(stderr, "%s(%" PRId32 ") expected=%" PRId32 " null_il=%d sentinel=%" PRId32
            " status=%" PRId32 " actual=%" PRId32 " %s\n",
            name, x, expected, offset, sentinel, status, result, message);
    exit(EXIT_FAILURE);
}

static void reject_address(const char *path, const char *reason) {
    uint64_t context = 0, method = 0;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0);
    const uint64_t assembly = load_instances(context, path);
    CHECK(novaclr_resolve(context, assembly, "InstanceCases", "NullAddress", "i32(i32)", &method) == 0);
    const int32_t x = 7;
    int32_t result = INT32_MIN;
    const int32_t status = novaclr_invoke_i32(context, method, &x, 1, &result);
    char message[2048] = "";
    uint32_t needed = 0;
    CHECK(novaclr_diagnostic(message, (uint32_t)sizeof message, &needed) == 0);
    if (status != 3 || result != INT32_MIN || !strstr(message, "IL_0019") || !strstr(message, reason)) {
        fprintf(stderr, "expected %s at IL_0019, status=%" PRId32 " %s\n", reason, status, message);
        exit(EXIT_FAILURE);
    }
    CHECK(novaclr_resolve(context, assembly, "InstanceCases", "Construct", "i32(i32)", &method) == 0);
    compare(context, method, "Construct", x, x, -1);
    CHECK(novaclr_destroy(context) == 0);
}

int main(int argc, char **argv) {
    CHECK(argc == 5 && novaclr_abi_version() == NOVACLR_ABI_V1);
    reject_address(argv[3], "readonly managed reference argument");
    reject_address(argv[4], "managed reference storage mismatch");
    uint64_t context = 0, method = 0;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0);
    const uint64_t assembly = load_instances(context, argv[1]);
    FILE *cases = open_input(argv[2]);
    unsigned methods = 0, rows = 0, nulls = 0;
    char line[192], previous[64] = "";
    while (fgets(line, sizeof line, cases)) {
        char name[64];
        int32_t x, expected;
        int offset;
        const char *format = "%63s %" SCNd32 " %" SCNd32 " %d";
#ifdef _MSC_VER
        const int fields = sscanf_s(line, format, name, (unsigned)sizeof name, &x, &expected, &offset);
#else
        const int fields = sscanf(line, format, name, &x, &expected, &offset);
#endif
        CHECK(fields == 4 && offset >= -1);
        if (strcmp(name, previous) != 0) {
            CHECK(novaclr_resolve(context, assembly, "InstanceCases", name, "i32(i32)", &method) == 0);
            CHECK(method != 0);
            memcpy(previous, name, strlen(name) + 1);
            ++methods;
        }
        compare(context, method, name, x, expected, offset);
        ++rows;
        if (offset >= 0) {
            ++nulls;
        }
    }
    CHECK(feof(cases) && !ferror(cases));
    CHECK(fclose(cases) == 0 && novaclr_destroy(context) == 0);
    CHECK(methods == 13 && rows == 156 && nulls == 8);
    printf("methods=%u rows=%u nulls=%u\n", methods, rows, nulls);
    return 0;
}
