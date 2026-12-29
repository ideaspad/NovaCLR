/* Print kiosk, C11. ABI v1 admits one active context per process.
 * The application discards the source bytes after loading and retains only
 * opaque handles. The reference program and its observations are absent. */
#define _CRT_SECURE_NO_WARNINGS
#include "novaclr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { shifts = 3, jobs = 6, arity = 2, untouched = -17234991 };
struct component { uint64_t context, image, charge, read; };
static int shift;
static int32_t input[jobs][arity];

static void fail(const char *check, int line) {
    char msg[1024] = {0};
    uint32_t needed = 0;
    (void)novaclr_diagnostic(msg, sizeof msg, &needed);
    fprintf(stderr, "shift %d line %d: %s\n%s\n", shift, line, check, msg);
    exit(EXIT_FAILURE);
}

#define CHECK(expr) do { if (!(expr)) fail(#expr, __LINE__); } while (0)

static void rejected(const char *op, int32_t status, int32_t expected) {
    char msg[1024] = {0};
    uint32_t needed = 0;
    CHECK(status == expected);
    CHECK(novaclr_diagnostic(msg, sizeof msg, &needed) == 0);
    CHECK(needed == strlen(msg) + 1 && needed > 1);
    fprintf(stderr, "%d\t%s\t%" PRId32 "\t%s\n", shift, op, status, msg);
    if (status == 6) {
        CHECK(strstr(msg, "System.OverflowException") && strstr(msg, "IL_"));
        CHECK(strstr(msg, "PrintMeter.dll!Kiosk.Quota.Charge"));
    }
    if (strcmp(op, "batch") == 0) {
        CHECK(strstr(msg, "row=1 "));
    } else {
        CHECK(!strstr(msg, "row="));
    }
}

static uint64_t resolve(const struct component *c, const char *name, const char *signature) {
    uint64_t method = 0;
    CHECK(novaclr_resolve(c->context, c->image, "Kiosk.Quota", name, signature, &method) == 0 && method);
    return method;
}

static void start(struct component *c, const char *path) {
    CHECK(novaclr_create(NOVACLR_ABI_V1, &c->context) == 0 && c->context);
    FILE *stream = fopen(path, "rb");
    CHECK(stream && fseek(stream, 0, SEEK_END) == 0);
    const long size = ftell(stream);
    CHECK(size > 64 && size <= 64 * 1024 * 1024 && fseek(stream, 0, SEEK_SET) == 0);
    uint8_t *bytes = malloc((size_t)size);
    CHECK(bytes && fread(bytes, 1, (size_t)size, stream) == (size_t)size);
    CHECK(fclose(stream) == 0);
    CHECK(novaclr_load(c->context, bytes, (uint32_t)size, &c->image) == 0 && c->image);
    memset(bytes, 0, (size_t)size);
    free(bytes);
    c->charge = resolve(c, "Charge", "i32(i32,i32)");
    c->read = resolve(c, "Read", "i32()");
    CHECK(c->charge != c->read);
}

static int32_t invoke(const struct component *c, int job) {
    int32_t value = untouched;
    if (job == -1) {
        CHECK(novaclr_invoke_i32(c->context, c->read, NULL, 0, &value) == 0);
    } else {
        CHECK(novaclr_invoke_i32(c->context, c->charge, input[job], arity, &value) == 0);
    }
    return value;
}

static void stale(const struct component *active, const struct component *old) {
    CHECK(active->context != old->context && active->image != old->image);
    CHECK(active->charge != old->charge && active->read != old->read);
    uint64_t output = UINT64_MAX;
    rejected("old-image", novaclr_resolve(active->context, old->image, "Kiosk.Quota", "Read",
                                           "i32()", &output), 2);
    CHECK(output == UINT64_MAX);
    int32_t value = untouched;
    rejected("old-method", novaclr_invoke_i32(active->context, old->charge, input[0], arity, &value), 2);
    CHECK(value == untouched);
    rejected("old-batch", novaclr_invoke_i32_batch(active->context, old->read, NULL, 0, 1, &value), 2);
    CHECK(value == untouched);
    rejected("old-context", novaclr_invoke_i32(old->context, active->charge, input[0], arity, &value), 2);
    CHECK(value == untouched);
    rejected("old-destroy", novaclr_destroy(old->context), 2);
}

static void process(struct component *prior, const char *profile) {
    struct component *c = prior + shift;
    start(c, profile);
    for (int index = 0; index < shift; ++index) {
        stale(c, prior + index);
    }
    const int32_t opening = invoke(c, -1);
    const int32_t first = invoke(c, 0);

    /* A refused replacement must leave the current shift usable. */
    uint64_t output = UINT64_MAX;
    rejected("busy", novaclr_create(NOVACLR_ABI_V1, &output), 8);
    CHECK(output == UINT64_MAX);
    const uint8_t broken[] = {'M', 'Z', 0, 0};
    rejected("bad-image", novaclr_load(c->context, broken, sizeof broken, &output), 3);
    CHECK(output == UINT64_MAX);
    rejected("bad-signature", novaclr_resolve(c->context, c->image, "Kiosk.Quota", "Charge",
                                              "i32(i32)", &output), 4);
    CHECK(output == UINT64_MAX);
    CHECK(resolve(c, "Charge", "i32(i32,i32)") == c->charge);
    CHECK(invoke(c, -1) == first);

    /* Row zero charged the meter. Row one faults. The overlapping result
     * buffer must stay untouched, but replaying row zero would double bill. */
    int32_t work[3 * arity];
    memcpy(work, &input[1], sizeof work);
    rejected("batch", novaclr_invoke_i32_batch(c->context, c->charge, work, arity, 3, work + 1), 6);
    CHECK(memcmp(work, &input[1], sizeof work) == 0);
    const int32_t posted = invoke(c, -1);
    memcpy(work + arity, input[4], sizeof input[4]);
    CHECK(novaclr_invoke_i32_batch(c->context, c->charge, work + arity, arity, 2, work + arity) == 0);
    const int32_t corrected = work[arity], pending = work[arity + 1];
    CHECK(invoke(c, -1) == pending);
    int32_t value = untouched;
    rejected("scalar", novaclr_invoke_i32(c->context, c->charge, input[2], arity, &value), 6);
    CHECK(value == untouched);
    const int32_t retained = invoke(c, -1);
    const int32_t last = invoke(c, 5);
    CHECK(invoke(c, -1) == last);
    CHECK(novaclr_destroy(c->context) == 0);
    rejected("closed", novaclr_invoke_i32(c->context, c->read, NULL, 0, &value), 2);
    CHECK(value == untouched);
    rejected("duplicate-close", novaclr_destroy(c->context), 2);
    printf("%d\t%s\t%" PRId32 "\t%" PRId32 "\t%" PRId32 "\t%" PRId32 "\t%" PRId32
           "\t%" PRId32 "\t%" PRId32 "\n", shift, profile, opening, first, posted,
           corrected, pending, retained, last);
    CHECK(fflush(stdout) == 0);
}

int main(void) {
    CHECK(novaclr_abi_version() == NOVACLR_ABI_V1);
    FILE *stream = fopen("jobs.txt", "r");
    CHECK(stream != NULL);
    for (int i = 0; i < jobs; ++i) {
        CHECK(fscanf(stream, "%" SCNd32 " %" SCNd32, &input[i][0], &input[i][1]) == 2);
    }
    int extra = 0;
    CHECK(fscanf(stream, "%d", &extra) == EOF && fclose(stream) == 0);
    const char *profiles[shifts] = {"basic.dll", "color.dll", "basic.dll"};
    struct component prior[shifts] = {{0}};
    for (shift = 0; shift < shifts; ++shift) {
        process(prior, profiles[shift]);
    }
    return 0;
}
