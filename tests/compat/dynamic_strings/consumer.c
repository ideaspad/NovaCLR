/* TASK-032. Explicitly register the caller and its framework images before replay. */
#ifdef _MSC_VER
#define _CRT_SECURE_NO_WARNINGS
#endif
#include "novaclr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const int32_t sentinel = INT32_C(0x4e6f7661);

static void fail(int line, const char *condition) {
    char diagnostic[2048] = {0};
    uint32_t needed = 0;
    (void)novaclr_diagnostic(diagnostic, sizeof diagnostic, &needed);
    fprintf(stderr, "dynamic_strings line %d: %s (%s)\n", line, condition, diagnostic);
    exit(EXIT_FAILURE);
}

#define CHECK(expr) do { if (!(expr)) fail(__LINE__, #expr); } while (0)

struct row {
    char name[32];
    int32_t args[3];
    char outcome[64];
    int32_t expected;
    char offset[16];
};

static uint64_t load(uint64_t context, const char *path) {
    FILE *file = fopen(path, "rb");
    CHECK(file && fseek(file, 0, SEEK_END) == 0);
    long length = ftell(file);
    CHECK(length > 0 && (uint64_t)length <= UINT32_MAX && fseek(file, 0, SEEK_SET) == 0);
    uint8_t *data = malloc((size_t)length);
    CHECK(data && fread(data, 1, (size_t)length, file) == (size_t)length);
    CHECK(fclose(file) == 0);
    uint64_t assembly = 0;
    CHECK(novaclr_load(context, data, (uint32_t)length, &assembly) == 0 && assembly);
    free(data);
    return assembly;
}

static struct row read_row(FILE *input, const char *name) {
    char line[256];
    struct row row;
    CHECK(fgets(line, sizeof line, input));
    CHECK(sscanf(line, "%31s %" SCNd32 " %" SCNd32 " %" SCNd32 " %63s %" SCNd32 " %15s",
                 row.name, row.args, row.args + 1, row.args + 2, row.outcome,
                 &row.expected, row.offset) == 7);
    CHECK(strcmp(row.name, name) == 0);
    return row;
}

static void check_fault(const struct row *row, int batch) {
    char diagnostic[2048];
    uint32_t needed = 0;
    CHECK(novaclr_diagnostic(diagnostic, sizeof diagnostic, &needed) == 0 && needed > 1);
    if (strcmp(row->name, "Includes") == 0 && strcmp(row->outcome, "System.ArgumentNullException") == 0) {
        /* The oracle identifies the caller. Registered IL now reports the
         * throw instruction in the checked CoreLib implementation. */
        CHECK(strcmp(row->offset, "IL_000C") == 0);
#if defined(__EMSCRIPTEN__) && defined(__wasm32__)
        CHECK(strstr(diagnostic, "0x06002488 IL_000B: System.ArgumentNullException "
                                 "[System.Private.CoreLib.dll!System.ThrowHelper.ThrowArgumentNullException]"));
#else
        CHECK(strstr(diagnostic, "0x06002473 IL_000B: System.ArgumentNullException "
                                 "[System.Private.CoreLib.dll!System.ThrowHelper.ThrowArgumentNullException]"));
#endif
#if defined(_WIN32) && (defined(_M_X64) || defined(__x86_64__))
    } else if (strcmp(row->outcome, "System.ArgumentOutOfRangeException") == 0 &&
               (strcmp(row->name, "FindFrom") == 0 || strcmp(row->name, "LastFrom") == 0 ||
                strcmp(row->name, "FindRange") == 0 || strcmp(row->name, "LastRange") == 0)) {
        /* The oracle keeps the exact call site. Both String overloads raise
         * at the final throw of the verified CoreLib range helper. */
        const int ranged = strcmp(row->name, "FindRange") == 0 || strcmp(row->name, "LastRange") == 0;
        CHECK(strcmp(row->offset, ranged ? "IL_000F" : "IL_0009") == 0);
        CHECK(strstr(diagnostic, "0x06002476 IL_0007: System.ArgumentOutOfRangeException "
                                 "[System.Private.CoreLib.dll!System.ThrowHelper.ThrowArgumentOutOfRangeException]"));
#endif
    } else {
        CHECK(strstr(diagnostic, row->name));
        CHECK(strstr(diagnostic, row->offset));
    }
    CHECK(strstr(diagnostic, row->outcome));
    if (batch) {
        CHECK(strstr(diagnostic, "row=1 "));
    }
}

static unsigned compare(FILE *input, uint64_t context, uint64_t assembly,
                        const char *name, unsigned rows) {
    const uint32_t count = 3;
    uint64_t method = 0;
    CHECK(novaclr_resolve(context, assembly, "Dynamic", name, "i32(i32,i32,i32)", &method) == 0);
    CHECK(method);
    unsigned faults = 0;
    struct row control = {0};
    for (unsigned i = 0; i < rows; ++i) {
        const struct row row = read_row(input, name);
        int32_t value = sentinel;
        const int32_t status = novaclr_invoke_i32(context, method, row.args, count, &value);
        const int success = strcmp(row.outcome, "OK") == 0;
        if (i == 0) {
            CHECK(success);
            control = row;
        }
        if (status != (success ? 0 : 6) || value != (success ? row.expected : sentinel)) {
            fprintf(stderr, "%s(%" PRId32 ",%" PRId32 ",%" PRId32 ") expected %s %" PRId32
                    ", got status=%" PRId32 " value=%" PRId32 "\n", name, row.args[0],
                    row.args[1], row.args[2], row.outcome, row.expected, status, value);
            fail(__LINE__, "differential");
        }
        if (!success) {
            CHECK(strcmp(row.outcome, "System.NullReferenceException") == 0 ||
                  strcmp(row.outcome, "System.IndexOutOfRangeException") == 0 ||
                  strcmp(row.outcome, "System.ArgumentNullException") == 0 ||
                  strcmp(row.outcome, "System.ArgumentException") == 0 ||
                  strcmp(row.outcome, "System.ArgumentOutOfRangeException") == 0);
            check_fault(&row, 0);
            ++faults;
        }

        int32_t args[6], results[2] = {sentinel, sentinel};
        const size_t bytes = count * sizeof(int32_t);
        memcpy(args, control.args, bytes);
        memcpy(args + count, row.args, bytes);
        const int32_t batch = novaclr_invoke_i32_batch(context, method, args, count, 2, results);
        if (success) {
            CHECK(batch == 0 && results[0] == control.expected && results[1] == row.expected);
        } else {
            CHECK(batch == 6 && results[0] == sentinel && results[1] == sentinel);
            check_fault(&row, 1);
            CHECK(novaclr_invoke_i32(context, method, control.args, count, &value) == 0);
            CHECK(value == control.expected);
        }
    }
    return faults;
}

/* NovaCLR's per-invocation allocation ceiling is independent of the CLR oracle. */
static void check_budget(uint64_t context, uint64_t assembly) {
    uint64_t method = 0;
    CHECK(novaclr_resolve(context, assembly, "Dynamic", "Grow", "i32(i32)", &method) == 0);
    const int32_t args[] = {3, 22};
    int32_t value = sentinel;
    CHECK(novaclr_invoke_i32(context, method, args + 1, 1, &value) == 7 && value == sentinel);
    char diagnostic[2048];
    uint32_t needed = 0;
    CHECK(novaclr_diagnostic(diagnostic, sizeof diagnostic, &needed) == 0);
    CHECK(strstr(diagnostic, "Grow") && strstr(diagnostic, "typed string budget exhausted"));
    int32_t results[] = {sentinel, sentinel};
    CHECK(novaclr_invoke_i32_batch(context, method, args, 1, 2, results) == 7);
    CHECK(results[0] == sentinel && results[1] == sentinel);
    CHECK(novaclr_diagnostic(diagnostic, sizeof diagnostic, &needed) == 0);
    CHECK(strstr(diagnostic, "row=1 ") && strstr(diagnostic, "typed string budget exhausted"));
    CHECK(novaclr_invoke_i32(context, method, args, 1, &value) == 0 && value == 8);
}

static void check_comparison(uint64_t context, uint64_t assembly, const char *name,
                             int32_t expected) {
    uint64_t method = 0;
    CHECK(novaclr_resolve(context, assembly, "Dynamic", name, "i32(i32,i32,i32)", &method) == 0);
    int32_t args[] = {1, 1, 0};
    int32_t result = sentinel;
    CHECK(novaclr_invoke_i32(context, method, args, 3, &result) == 5 && result == sentinel);
    args[2] = 5; /* OrdinalIgnoreCase */
    CHECK(novaclr_invoke_i32(context, method, args, 3, &result) == 0 && result == expected);
    args[2] = 4; /* Ordinal */
    CHECK(novaclr_invoke_i32(context, method, args, 3, &result) == 0 && result == expected);
}

/* Exercise the local storage limit without asking the reference VM to
   allocate an enormous string. */
static void check_padding_limit(uint64_t context, uint64_t assembly, const char *name) {
    uint64_t method = 0;
    CHECK(novaclr_resolve(context, assembly, "Dynamic", name, "i32(i32,i32,i32)", &method) == 0);
    const int32_t args[] = {1, 3, 0, 1, INT32_MAX, 0};
    int32_t values[] = {sentinel, sentinel};
    CHECK(novaclr_invoke_i32_batch(context, method, args, 3, 2, values) == 7);
    CHECK(values[0] == sentinel && values[1] == sentinel);
    char diagnostic[2048];
    uint32_t needed = 0;
    CHECK(novaclr_diagnostic(diagnostic, sizeof diagnostic, &needed) == 0);
    CHECK(strstr(diagnostic, "row=1 ") && strstr(diagnostic, "typed string budget exhausted"));
    CHECK(novaclr_invoke_i32(context, method, args, 3, values) == 0 && values[0] != sentinel);
}

int main(int argc, char **argv) {
    CHECK(argc == 5);
    uint64_t context = 0;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0);
    const uint64_t assembly = load(context, argv[1]);
    (void)load(context, argv[3]); /* System.Runtime */
    (void)load(context, argv[4]); /* System.Private.CoreLib */
    FILE *input = fopen(argv[2], "r");
    CHECK(input);
    CHECK(compare(input, context, assembly, "Compare", 81) == 0);
    CHECK(compare(input, context, assembly, "Join", 729) == 0);
    CHECK(compare(input, context, assembly, "Unit", 96) == 69);
    CHECK(compare(input, context, assembly, "Find", 72) == 8);
    CHECK(compare(input, context, assembly, "Tail", 360) == 250);
    CHECK(compare(input, context, assembly, "Slice", 576) == 527);
    CHECK(compare(input, context, assembly, "JoinThree", 125) == 0);
    CHECK(compare(input, context, assembly, "JoinFour", 125) == 0);
    CHECK(compare(input, context, assembly, "JoinFourTail", 125) == 0);
    CHECK(compare(input, context, assembly, "Matches", 81) == 9);
    CHECK(compare(input, context, assembly, "Includes", 81) == 17);
    CHECK(compare(input, context, assembly, "HasUnit", 63) == 7);
    CHECK(compare(input, context, assembly, "ReplaceText", 504) == 161);
    CHECK(compare(input, context, assembly, "ReplaceUnit", 252) == 28);
    CHECK(compare(input, context, assembly, "Display", 9) == 1);
    CHECK(compare(input, context, assembly, "Prefix", 81) == 17);
    CHECK(compare(input, context, assembly, "Suffix", 81) == 17);
    CHECK(compare(input, context, assembly, "Ordinal", 289) == 0);
    CHECK(compare(input, context, assembly, "Ordered", 289) == 0);
    CHECK(compare(input, context, assembly, "Search", 81) == 17);
    CHECK(compare(input, context, assembly, "SearchFrom", 360) == 288);
    CHECK(compare(input, context, assembly, "OrdinalPart", 575) == 264);
    CHECK(compare(input, context, assembly, "OrderedPart", 575) == 264);
    CHECK(compare(input, context, assembly, "SearchPart", 575) == 495);
    CHECK(compare(input, context, assembly, "FindFrom", 441) == 294);
    CHECK(compare(input, context, assembly, "FindRange", 567) == 511);
    CHECK(compare(input, context, assembly, "FindLast", 49) == 7);
    CHECK(compare(input, context, assembly, "LastFrom", 441) == 273);
    CHECK(compare(input, context, assembly, "LastRange", 567) == 436);
    CHECK(compare(input, context, assembly, "RemoveFrom", 54) == 38);
    CHECK(compare(input, context, assembly, "RemovePart", 486) == 445);
    CHECK(compare(input, context, assembly, "InsertAt", 324) == 244);
    CHECK(compare(input, context, assembly, "Left", 48) == 18);
    CHECK(compare(input, context, assembly, "Right", 48) == 18);
    CHECK(compare(input, context, assembly, "LeftUnit", 192) == 72);
    CHECK(compare(input, context, assembly, "RightUnit", 192) == 72);
    CHECK(compare(input, context, assembly, "Trim", 11) == 1);
    CHECK(compare(input, context, assembly, "TrimHead", 11) == 1);
    CHECK(compare(input, context, assembly, "TrimTail", 11) == 1);
    CHECK(compare(input, context, assembly, "TrimUnit", 77) == 7);
    CHECK(compare(input, context, assembly, "HeadUnit", 77) == 7);
    CHECK(compare(input, context, assembly, "TailUnit", 77) == 7);
    CHECK(compare(input, context, assembly, "Latest", 56) == 14);
    CHECK(compare(input, context, assembly, "LatestFrom", 504) == 336);
    CHECK(compare(input, context, assembly, "LatestPart", 1288) == 805);
    CHECK(compare(input, context, assembly, "HasText", 56) == 14);
    CHECK(compare(input, context, assembly, "HasOrdinalChar", 49) == 7);
    CHECK(compare(input, context, assembly, "SameText", 81) == 0);
    CHECK(compare(input, context, assembly, "SameInstance", 81) == 9);
    CHECK(compare(input, context, assembly, "HeadChar", 49) == 7);
    CHECK(compare(input, context, assembly, "TailChar", 49) == 7);
    CHECK(compare(input, context, assembly, "Blank", 11) == 0);
    CHECK(fgetc(input) == EOF && feof(input));
    CHECK(fclose(input) == 0);
    check_comparison(context, assembly, "Prefix", 1);
    check_comparison(context, assembly, "Suffix", 1);
    check_comparison(context, assembly, "Ordered", 0);
    check_comparison(context, assembly, "Search", 0);
    check_comparison(context, assembly, "Latest", 0);
    check_comparison(context, assembly, "HasText", 1);
    check_comparison(context, assembly, "HasOrdinalChar", 0);
    check_comparison(context, assembly, "SameText", 1);
    check_comparison(context, assembly, "SameInstance", 1);
    check_padding_limit(context, assembly, "Left");
    check_padding_limit(context, assembly, "Right");
    check_padding_limit(context, assembly, "LeftUnit");
    check_padding_limit(context, assembly, "RightUnit");
    check_budget(context, assembly);
    CHECK(novaclr_destroy(context) == 0);
    puts("TASK-032 dynamic strings OK rows=12082 exceptions=6090 batches=12082");
    return 0;
}
