/* Compare each invocation with a little-endian Int32 mask produced by PredicateBits.cs. */
#ifdef _MSC_VER
#define _CRT_SECURE_NO_WARNINGS
#endif
#include "novaclr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef NOVACLR_BCL_AUDIT
static uint32_t roots, entered, returned;
static uint32_t equality, raw_bits, inner_nan, population;
static int wrapper(const char *type, const char *name) {
    return !strncmp(name, "Is", 2) &&
           (!strcmp(type, "System.Half") || !strcmp(type, "System.Runtime.InteropServices.NFloat"));
}
void priority_trace(const char *type, const char *name, uint32_t method, uint32_t il,
                    uint32_t op, uint32_t token) {
    (void)method; (void)il; (void)token;
    if (op == 0x20000 && wrapper(type, name)) ++roots;
}
void priority_linked(const uint8_t *source, uint32_t caller, uint32_t il, uint32_t operand,
                     const uint8_t *target, uint32_t callee, const char *type, const char *name, const char *event) {
    (void)source; (void)caller; (void)il; (void)operand; (void)target; (void)callee;
    if (event && !strcmp(event, "enter") && !memcmp(source, target, 32)) {
        if (callee == 0x0600147Eu) ++equality;
        if (callee == 0x06000D53u) ++raw_bits;
        if (callee == 0x06001482u) ++inner_nan;
        if (callee == 0x06002778u) ++population;
    }
    if (event && memcmp(source, target, 32) && wrapper(type, name)) {
        if (!strcmp(event, "enter")) ++entered;
        if (!strcmp(event, "return")) ++returned;
    }
}
void priority_managed(const uint8_t *source, uint32_t caller, uint32_t il, uint32_t operand,
                      const uint8_t *target, uint32_t callee, const char *type, const char *name) {
    priority_linked(source, caller, il, operand, target, callee, type, name, NULL);
}
#endif

static uint64_t load(uint64_t ctx, const char *path) {
    FILE *input = fopen(path, "rb");
    if (!input) return 0;
    const long size = fseek(input, 0, SEEK_END) ? -1 : ftell(input);
    uint8_t *bytes = NULL;
    if (size > 0 && size <= 64L * 1024 * 1024 && !fseek(input, 0, SEEK_SET))
        bytes = malloc((size_t)size);
    const int read = bytes && fread(bytes, 1, (size_t)size, input) == (size_t)size;
    uint64_t assembly = UINT64_MAX;
    const int ok = !fclose(input) && read && !novaclr_load(ctx, bytes, (uint32_t)size, &assembly);
    free(bytes);
    return ok && assembly != UINT64_MAX ? assembly : 0;
}

static int run(FILE *oracle, uint64_t ctx, uint64_t assembly, const char *method,
               int32_t count, int sample, int grouped, unsigned expected_calls) {
    uint64_t id = UINT64_MAX;
    if (novaclr_resolve(ctx, assembly, "Entry", method, "i32(i32)", &id) || !id || id == UINT64_MAX) return 0;
    unsigned rows = 0;
#ifdef NOVACLR_BCL_AUDIT
    roots = entered = returned = 0;
    equality = raw_bits = inner_nan = population = 0;
#else
    (void)expected_calls;
#endif
    const int32_t inputs = grouped ? (count + 127) / 128 : count;
    for (int32_t i = 0; i < inputs; ++i) {
        int32_t expected;
        if (fread(&expected, sizeof(expected), 1, oracle) != 1) return 0;
        if (sample && i >= 4 && (i % 4096) > 1 && (i % 4096) < 4094 && i < count - 50) continue;
        int32_t result[] = {0x13572468, INT32_MIN, 0x24681357};
        const int32_t status = novaclr_invoke_i32(ctx, id, &i, 1, result + 1);
        if (status || result[0] != 0x13572468 || result[1] != expected || result[2] != 0x24681357) {
            fprintf(stderr, "%s input=%" PRId32 " expected=%" PRId32 " actual=%" PRId32 " status=%" PRId32 "\n",
                    method, i, expected, result[1], status);
            return 0;
        }
        rows += grouped ? (unsigned)(count - i * 128 < 128 ? count - i * 128 : 128) : 1u;
    }
#ifdef NOVACLR_BCL_AUDIT
    printf("AUDIT %s roots=%u enter=%u return=%u\n", method, roots, entered, returned);
    if (roots != rows * expected_calls || entered != roots || returned != roots) return 0;
    if (!sample && expected_calls && !strcmp(method, "HalfFlags")) {
        printf("AUDIT Half nested equality=%u bits=%u nan=%u population=%u\n", equality, raw_bits, inner_nan, population);
        /* IsRealNumber compares a value with itself. NaNs short-circuit after the first test. */
        if (equality != rows || raw_bits != rows || inner_nan != 2u * rows - 2046u || population != 1023u) return 0;
    }
#endif
    printf("PASS %s rows=%u\n", method, rows);
    fflush(stdout);
    return rows && (sample || rows == (unsigned)count);
}

int main(int argc, char **argv) {
    if ((argc != 7 && argc != 8) || novaclr_abi_version() != NOVACLR_ABI_V1) return 2;
    const int sample = !strcmp(argv[1], "sample");
    const int grouped = !strcmp(argv[1], "grouped");
    if ((!sample && !grouped && strcmp(argv[1], "full")) ||
        (strcmp(argv[2], "old") && strcmp(argv[2], "new"))) return 2;
    const int moved = !strcmp(argv[2], "new");
    uint64_t ctx = UINT64_MAX;
    if (novaclr_create(NOVACLR_ABI_V1, &ctx) || !ctx || ctx == UINT64_MAX) return 1;
    int ok = 1;
    for (int i = 5; ok && i < argc; ++i) ok = load(ctx, argv[i]) != 0;
    const uint64_t assembly = ok ? load(ctx, argv[3]) : 0;
    FILE *oracle = fopen(argv[4], "rb");
    ok = assembly && oracle &&
         run(oracle, ctx, assembly, "HalfFlags", 65536, sample, grouped, moved ? 11u : 0u) &&
         run(oracle, ctx, assembly, "NativeFlags", 196656, sample, grouped, moved && argc == 8 ? 11u : 0u) &&
         fgetc(oracle) == EOF && !ferror(oracle);
    if (!ok) {
        char detail[4096];
        uint32_t size = 0;
        if (!novaclr_diagnostic(detail, sizeof(detail), &size) && size > 1)
            fprintf(stderr, "%s\n", detail);
    }
    if (oracle && fclose(oracle)) ok = 0;
    return novaclr_destroy(ctx) || !ok;
}
