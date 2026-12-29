/* TASK-003 external consumer. Only the installed C ABI is visible here. */
#include "novaclr.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "loader test failed at line %d: %s\n", __LINE__, #expr); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

static uint64_t load_probe(uint64_t context, const char *path) {
    FILE *file = NULL;
#ifdef _MSC_VER
    CHECK(fopen_s(&file, path, "rb") == 0);
#else
    file = fopen(path, "rb");
#endif
    CHECK(file != NULL);
    CHECK(fseek(file, 0, SEEK_END) == 0);
    long length = ftell(file);
    CHECK(length > 0 && (uint64_t)length <= UINT32_MAX);
    CHECK(fseek(file, 0, SEEK_SET) == 0);
    uint32_t size = (uint32_t)length;
    uint8_t *bytes = malloc(size);
    CHECK(bytes != NULL);
    CHECK(fread(bytes, 1, size, file) == size);
    CHECK(fclose(file) == 0);

    uint64_t assembly = 0;
    CHECK(novaclr_load(context, bytes, size, &assembly) == 0 && assembly != 0);
    /* Keep the ownership check observable even in optimized builds. */
    volatile uint8_t *borrowed = bytes;
    for (uint32_t i = 0; i < size; ++i) {
        borrowed[i] = 0;
    }
    free(bytes);
    return assembly;
}

static uint64_t resolve_clamp(uint64_t context, uint64_t assembly) {
    uint64_t method = 0;
    CHECK(novaclr_resolve(context, assembly, "Probe", "Clamp", "i32(i32,i32)", &method) == 0);
    CHECK(method != 0);
    return method;
}

static char *read_failure(void) {
    uint32_t needed = 0, again = 0;
    char short_buffer = 'x';
    CHECK(novaclr_diagnostic(NULL, 0, &needed) == 0 && needed > 1);
    CHECK(novaclr_diagnostic(&short_buffer, 1, &again) == 9);
    CHECK(again == needed && short_buffer == 'x');
    char *message = malloc(needed);
    CHECK(message != NULL);
    CHECK(novaclr_diagnostic(message, needed, &again) == 0 && again == needed);
    CHECK(message[needed - 1] == '\0' && strlen(message) == needed - 1);
    return message;
}

static void check_same_failure(const char *original) {
    char *again = read_failure();
    CHECK(strcmp(original, again) == 0);
    free(again);
}

/* L02/L03. A one-byte prefix is structurally invalid only after all ABI checks pass. */
static void check_load_failures(uint64_t context, uint64_t assembly) {
    const uint8_t prefix = 'M';
    uint64_t out = UINT64_MAX;
    CHECK(novaclr_load(context, NULL, 1, &out) == 2 && out == UINT64_MAX);
    char *bad_argument = read_failure();
    CHECK(novaclr_load(0, NULL, 1, &out) == 2 && out == UINT64_MAX);
    check_same_failure(bad_argument);
    CHECK(novaclr_load(0, &prefix, 1, &out) == 2 && out == UINT64_MAX);
    char *bad_context = read_failure();
    CHECK(strcmp(bad_argument, bad_context) != 0);
    free(bad_argument);
    free(bad_context);

    CHECK(novaclr_load(context, &prefix, 0, &out) == 2 && out == UINT64_MAX);
    CHECK(novaclr_load(context, &prefix, 1, NULL) == 2);
    CHECK(novaclr_load(context, &prefix, 1, &out) == 3 && out == UINT64_MAX);
    char *truncated = read_failure();
    CHECK(strstr(truncated, "file_offset=") != NULL);
    resolve_clamp(context, assembly);
    check_same_failure(truncated);
    CHECK(novaclr_load(context, &prefix, 1, &out) == 3 && out == UINT64_MAX);
    check_same_failure(truncated);
    free(truncated);
    resolve_clamp(context, assembly);
}

static void check_lookup_failures(uint64_t context, uint64_t assembly) {
    const char *signature = "i32(i32,i32)";
    uint64_t out = UINT64_MAX;
    CHECK(novaclr_resolve(context, assembly, "Probe", "Clamp", signature, NULL) == 2);
    CHECK(novaclr_resolve(context, assembly, NULL, "Clamp", signature, &out) == 2);
    CHECK(out == UINT64_MAX);
    char *bad_argument = read_failure();
    CHECK(novaclr_resolve(0, assembly, NULL, "Clamp", signature, &out) == 2);
    CHECK(out == UINT64_MAX);
    check_same_failure(bad_argument);
    CHECK(novaclr_resolve(0, assembly, "Probe", "Clamp", signature, &out) == 2);
    CHECK(out == UINT64_MAX);
    char *bad_context = read_failure();
    CHECK(strcmp(bad_argument, bad_context) != 0);
    free(bad_argument);
    free(bad_context);

    /* L02. Count UTF-8 bytes, including a two-byte letter at the boundary. */
    char name[1025], longer[1026];
    memset(name, 'a', 1022);
    memcpy(name + 1022, "\xc3\xa9", 3);
    memcpy(longer, name, 1024);
    memcpy(longer + 1024, "a", 2);
    char long_signature[4097], longer_signature[4098];
    memcpy(long_signature, "i32(", 4);
    for (size_t i = 4; i < 4096; i += 4) {
        memcpy(long_signature + i, "i32,", 4);
    }
    memcpy(long_signature + 4095, ")", 2);
    memcpy(longer_signature, long_signature, 4096);
    memcpy(longer_signature + 4096, "x", 2);

    const struct {
        const char *type;
        const char *name;
        const char *signature;
        int32_t expected;
    } cases[] = {
        {"Probe", NULL, signature, 2},
        {"Probe", "Clamp", NULL, 2},
        {"", "Clamp", signature, 2},
        {"Probe", "", signature, 2},
        {"Probe", "Clamp", "", 2},
        {"Probe", "Clamp", "i32(i32, i32)", 2},
        {"\xc0\x80", "Clamp", signature, 2},
        {"Probe", "\xed\xa0\x80", signature, 2},
        {"Probe", "Clamp", "\xf4\x90\x80\x80", 2},
        {name, "Clamp", signature, 4},
        {longer, "Clamp", signature, 2},
        {"Probe", name, signature, 4},
        {"Probe", longer, signature, 2},
        {"Probe", "Clamp", long_signature, 4},
        {"Probe", "Clamp", longer_signature, 2},
        /* L04. Match type, case and complete signature before returning a handle. */
        {"probe", "Clamp", signature, 4},
        {"Probe", "clamp", signature, 4},
        {"Probe", "Clamp", "i32(i32)", 4},
        {"Probe", "ViaSpan", "i32(i32[])", 5},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        out = UINT64_MAX;
        int32_t status = novaclr_resolve(context, assembly, cases[i].type, cases[i].name,
                                         cases[i].signature, &out);
        if (status != cases[i].expected || out != UINT64_MAX) {
            fprintf(stderr, "lookup case %zu expected %d, got %d, output preserved=%d\n",
                    i, (int)cases[i].expected, (int)status, out == UINT64_MAX);
            exit(EXIT_FAILURE);
        }
        char *failure = read_failure();
        resolve_clamp(context, assembly);
        check_same_failure(failure);
        free(failure);
    }
}

int main(int argc, char **argv) {
    CHECK(argc == 2);
    CHECK(novaclr_abi_version() == NOVACLR_ABI_V1);
    uint64_t context = 0;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context != 0);
    uint64_t assembly = load_probe(context, argv[1]);
    uint64_t method = resolve_clamp(context, assembly);
    check_load_failures(context, assembly);
    check_lookup_failures(context, assembly);

    /* L06. A method cannot stand in for an assembly, even in the same context. */
    uint64_t out = UINT64_MAX;
    CHECK(novaclr_resolve(context, method, "Probe", "Clamp", "i32(i32,i32)", &out) == 2);
    CHECK(out == UINT64_MAX);
    resolve_clamp(context, assembly);
    CHECK(novaclr_destroy(context) == 0);
    CHECK(novaclr_resolve(context, assembly, "Probe", "Clamp", "i32(i32,i32)", &out) == 2);
    CHECK(out == UINT64_MAX);

    uint64_t next = 0;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &next) == 0 && next != context && next != 0);
    uint64_t fresh = load_probe(next, argv[1]);
    CHECK(novaclr_resolve(next, assembly, "Probe", "Clamp", "i32(i32,i32)", &out) == 2);
    CHECK(out == UINT64_MAX);
    resolve_clamp(next, fresh);
    CHECK(novaclr_destroy(next) == 0);
    puts("TASK-003 loader consumer OK");
    return 0;
}
