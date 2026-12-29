/* Run the same five inputs as the managed reference writer, in file order. */
#ifdef _MSC_VER
#define _CRT_SECURE_NO_WARNINGS
#endif
#include "novaclr.h"

#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static FILE *raw;
static const char *entry_type, *entry_name;
static int trace_failed;

#ifdef NOVACLR_PRIORITY_IMAGE_TRACE
static int trace_images;
#endif

#if defined(NOVACLR_BCL_AUDIT) || defined(NOVACLR_PRIORITY_IMAGE_TRACE)
static void digest(char out[65], const uint8_t *bytes) {
    static const char hex[] = "0123456789abcdef";
    for (unsigned i = 0; i < 32; ++i) {
        out[2 * i] = hex[bytes[i] >> 4];
        out[2 * i + 1] = hex[bytes[i] & 15u];
    }
    out[64] = 0;
}

#endif

#ifdef NOVACLR_BCL_AUDIT
static FILE *managed;
static int managed_failed;

/* Typed frames append their event to the original module-relative columns. */
void priority_linked(const uint8_t *source, uint32_t caller, uint32_t il, uint32_t operand,
                     const uint8_t *target, uint32_t callee, const char *type, const char *name,
                     const char *event) {
    if (!managed || !entry_type || managed_failed) return;
    char from[65], to[65];
    digest(from, source);
    digest(to, target);
    if (fprintf(managed, "%s::%s\t%s\t%08X\tIL_%04X\t%08X\t%s\t%08X\t%s::%s%s%s\n",
                entry_type, entry_name, from, (unsigned)caller, (unsigned)il, (unsigned)operand,
                to, (unsigned)callee, type, name, event ? "\t" : "", event ? event : "") < 0) {
        managed_failed = 1;
    }
}

/* Preserve the eight-column record for successful scalar returns. */
void priority_managed(const uint8_t *source, uint32_t caller, uint32_t il, uint32_t operand,
                      const uint8_t *target, uint32_t callee, const char *type, const char *name) {
    priority_linked(source, caller, il, operand, target, callee, type, name, NULL);
}
#endif

/* Preserve the original six columns unless image attribution was requested. */
void priority_trace_from(const uint8_t *source, const char *type, const char *name,
                         uint32_t method, uint32_t il, uint32_t op, uint32_t token) {
    if (!raw || !entry_type || trace_failed) return;
    char suffix[66] = {0};
#ifdef NOVACLR_PRIORITY_IMAGE_TRACE
    if (trace_images) {
        if (!source) {
            trace_failed = 1;
            return;
        }
        suffix[0] = '\t';
        digest(suffix + 1, source);
    }
#else
    (void)source;
#endif
    if (fprintf(raw, "%s::%s\tIL_%04X\t%02X\t%08X\t%s::%s\t%08X%s\n",
                type, name, (unsigned)il, (unsigned)op, (unsigned)token,
                entry_type, entry_name, (unsigned)method, suffix) < 0) {
        trace_failed = 1;
    }
}

void priority_trace(const char *type, const char *name, uint32_t method,
                    uint32_t il, uint32_t op, uint32_t token) {
    priority_trace_from(NULL, type, name, method, il, op, token);
}

static void diagnostic(void) {
    uint32_t size = 0;
    if (novaclr_diagnostic(NULL, 0, &size) != 0 || size < 2) return;
    char *text = malloc(size);
    if (text && novaclr_diagnostic(text, size, &size) == 0) fprintf(stderr, "  %s\n", text);
    free(text);
}

static int handle_ok(const char *operation, int32_t status, uint64_t handle) {
    if (!status && handle && handle != UINT64_MAX) return 1;
    fprintf(stderr, "%s failed status=%" PRId32 " handle=%" PRIx64 "%s\n",
            operation, status, handle, status && handle != UINT64_MAX ? " sentinel overwritten" : "");
    diagnostic();
    return 0;
}

static int load_image(const char *path, uint64_t context, uint64_t *assembly) {
    FILE *file = fopen(path, "rb");
    if (!file) {
        perror(path);
        return 0;
    }
    const long length = fseek(file, 0, SEEK_END) ? -1L : ftell(file);
    uint8_t *bytes = NULL;
    if (length > 0 && length <= 64L * 1024 * 1024 && !fseek(file, 0, SEEK_SET)) {
        bytes = malloc((size_t)length);
    }
    const int complete = bytes && fread(bytes, 1, (size_t)length, file) == (size_t)length;
    if (fclose(file) || !complete) {
        fprintf(stderr, "cannot read managed image %s (length=%ld)\n", path, length);
        free(bytes);
        return 0;
    }
    const int32_t status = novaclr_load(context, bytes, (uint32_t)length, assembly);
    free(bytes);
    return handle_ok("load", status, *assembly);
}

enum { InputCount = 5, LineSize = 4096 };
static const int32_t inputs[InputCount] = {0, 1, -1, INT32_MIN, INT32_MAX};

/* Drain a malformed line before reporting it so the next entry still runs. */
static int read_line(FILE *file, char *line) {
    size_t n = 0;
    int ch, bad = 0;
    while ((ch = fgetc(file)) != EOF && ch != '\n') {
        if (!ch || n == LineSize - 1) bad = 1;
        else line[n++] = (char)ch;
    }
    if (bad) return -1;
    if (!n && ch == EOF) return 0;
    if (n && line[n - 1] == '\r') --n;
    line[n] = 0;
    return 1;
}

static int parse_line(char *line, int32_t *expected) {
    char *name = strchr(line, '\t');
    if (!name || name == line) return 0;
    *name++ = 0;
    char *field = strchr(name, '\t');
    if (!field || field == name) return 0;
    *field++ = 0;
    for (int i = 0; i < InputCount; ++i) {
        char *end;
        const char first = *field == '-' || *field == '+' ? field[1] : field[0];
        if (first < '0' || first > '9') return 0;
        errno = 0;
        const intmax_t value = strtoimax(field, &end, 10);
        if (errno || value < INT32_MIN || value > INT32_MAX ||
            *end != (i + 1 == InputCount ? '\0' : '\t')) return 0;
        expected[i] = (int32_t)value;
        field = end + 1;
    }
    entry_type = line;
    entry_name = name;
    return 1;
}

static int run_method(uint64_t context, uint64_t assembly, const int32_t *expected,
                      unsigned *rows, unsigned *exceptions) {
    uint64_t method = UINT64_MAX;
    const int32_t status = novaclr_resolve(context, assembly, entry_type, entry_name,
                                           "i32(i32)", &method);
    if (status || !method || method == UINT64_MAX) {
        fprintf(stderr, "%s::%s ", entry_type, entry_name);
        return handle_ok("resolve", status, method);
    }
    int passed = 1;
#ifdef NOVACLR_PRIORITY_WEB_STATUS
    unsigned refused = 0;
#endif
    for (int i = 0; i < InputCount; ++i) {
        const int32_t sentinel = expected[i] == INT32_MIN ? INT32_MAX : INT32_MIN;
        int32_t result[3] = {0x13572468, sentinel, 0x24681357};
        const int32_t code = novaclr_invoke_i32(context, method, &inputs[i], 1, &result[1]);
        ++*rows;
        if (code == 6) ++*exceptions;
#ifdef NOVACLR_PRIORITY_WEB_STATUS
        if (code == 5) refused |= 1u << i;
#endif
        const int corrupt = result[0] != 0x13572468 || result[2] != 0x24681357 ||
                            (code && result[1] != sentinel);
        if (code || result[1] != expected[i] || corrupt) {
            fprintf(stderr, "%s::%s input=%" PRId32 " expected=%" PRId32 " actual=%" PRId32
                    " status=%" PRId32 "%s\n", entry_type, entry_name, inputs[i], expected[i],
                    result[1], code, corrupt ? " sentinel overwritten" : "");
            diagnostic();
            passed = 0;
        }
    }
#ifdef NOVACLR_PRIORITY_WEB_STATUS
    /* Preserve the per-input refusal mask independently of the diagnostic stream. */
    if (refused) printf("UNSUPPORTED %s::%s %u\n", entry_type, entry_name, refused);
#endif
    if (passed) printf("PASS %s::%s 5\n", entry_type, entry_name);
    return passed;
}

static int replay(FILE *cases, uint64_t context, uint64_t assembly) {
    unsigned methods = 0, rows = 0, exceptions = 0, number = 0;
    char line[LineSize];
    int failed = 0, read;
    while ((read = read_line(cases, line)) != 0) {
        ++number;
        int32_t expected[InputCount];
        char *start = line;
        if (read > 0 && number == 1 && !strncmp(line, "\xef\xbb\xbf", 3)) start += 3;
        if (read < 0 || !parse_line(start, expected)) {
            fprintf(stderr, "invalid priority TSV line %u (expected type, method, five Int32s)\n", number);
            failed = 1;
            continue;
        }
        ++methods;
        if (!run_method(context, assembly, expected, &rows, &exceptions)) failed = 1;
        entry_type = entry_name = NULL;
    }
    if (ferror(cases) || !methods) {
        fprintf(stderr, "priority TSV empty or unreadable after line %u\n", number);
        failed = 1;
    }
    printf("NovaCLR priority methods=%u rows=%u exceptions=%u\n", methods, rows, exceptions);
    return failed;
}

int main(int argc, char **argv) {
#ifdef NOVACLR_PRIORITY_IMAGE_TRACE
    if (argc > 1 && !strcmp(argv[1], "--trace-images")) {
        trace_images = 1;
        ++argv;
        --argc;
    }
#endif
    int first = 1;
    while (first + 1 < argc && !strcmp(argv[first], "--load")) first += 2;
    const int dependencies = first - 1;
    char **original = argv;
    argc -= dependencies;
    argv += dependencies;
#ifdef NOVACLR_PRIORITY_IMAGE_TRACE
    if (trace_images && argc != 4) return 1;
#endif
#ifdef NOVACLR_BCL_AUDIT
    const char *returns = argc == 5 ? argv[--argc] : NULL;
    if (returns && (!strcmp(returns, argv[1]) || !strcmp(returns, argv[2]) || !strcmp(returns, argv[3])))
        return 1;
#endif
    if ((argc != 3 && argc != 4) ||
        (argc == 4 && (!strcmp(argv[3], argv[1]) || !strcmp(argv[3], argv[2])))) {
        fprintf(stderr, "usage: client [--load dependency.dll]... Priority.dll cases.tsv [raw.tsv]\n");
        return 1;
    }
    if (novaclr_abi_version() != NOVACLR_ABI_V1) {
        fprintf(stderr, "incompatible NovaCLR ABI\n");
        return 1;
    }
    uint64_t context = UINT64_MAX, assembly = UINT64_MAX;
    const int32_t status = novaclr_create(NOVACLR_ABI_V1, &context);
    if (!handle_ok("create", status, context)) return 1;
    int failed = 1;
    int ready = 1;
    for (int i = 2; i <= dependencies && ready; i += 2) {
        uint64_t dependency = UINT64_MAX;
        ready = load_image(original[i], context, &dependency);
    }
    if (ready && load_image(argv[1], context, &assembly)) {
        FILE *cases = fopen(argv[2], "rb");
        if (!cases) {
            perror(argv[2]);
        } else {
            if (argc == 4) raw = fopen(argv[3], "wb");
#ifdef NOVACLR_BCL_AUDIT
            if (returns) managed = fopen(returns, "wb");
            if (returns && !managed) perror(returns);
            else
#endif
            if (argc == 4 && !raw) perror(argv[3]);
            else failed = replay(cases, context, assembly);
            if (fclose(cases)) {
                perror(argv[2]);
                failed = 1;
            }
        }
    }
    if (raw && (fclose(raw) || trace_failed)) {
        fprintf(stderr, "failed writing %s\n", argv[3]);
        failed = 1;
    }
#ifdef NOVACLR_BCL_AUDIT
    if (managed && (fclose(managed) || managed_failed)) {
        fprintf(stderr, "failed writing %s\n", returns);
        failed = 1;
    }
    managed = NULL;
#endif
    raw = NULL;
    const int32_t close_status = novaclr_destroy(context);
    if (close_status) {
        fprintf(stderr, "destroy failed status=%" PRId32 "\n", close_status);
        diagnostic();
        failed = 1;
    }
    return failed;
}
