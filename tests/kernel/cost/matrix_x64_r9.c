/* Pure-C11 Win-x64 Release R9 seal_profile overhead driver for tests/kernel/cost/matrix.py.
 * Compiles strictly against the installed <novaclr/api.h> with zero private headers. */
#include <novaclr/api.h>

#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>

#define CHECK(expr)                                                               \
    do {                                                                          \
        if (!(expr)) {                                                            \
            fprintf(stderr, "matrix_x64_r9.c:%d: %s\n", __LINE__, #expr);         \
            exit(1);                                                              \
        }                                                                         \
    } while (0)

static NCR_Bytes to_bytes(const char *value) {
    NCR_Bytes view = {(const uint8_t *)value, (uint32_t)strlen(value)};
    return view;
}

static int64_t now_ticks(void) {
    LARGE_INTEGER t;
    CHECK(QueryPerformanceCounter(&t));
    return t.QuadPart;
}

static uint8_t *read_all(const char *path, uint32_t *out_size) {
    FILE *file = NULL;
    CHECK(fopen_s(&file, path, "rb") == 0 && file != NULL);
    CHECK(fseek(file, 0, SEEK_END) == 0);
    const long length = ftell(file);
    CHECK(length > 0 && fseek(file, 0, SEEK_SET) == 0);
    uint8_t *buf = (uint8_t *)malloc((size_t)length);
    CHECK(buf != NULL && fread(buf, 1, (size_t)length, file) == (size_t)length);
    CHECK(fclose(file) == 0);
    *out_size = (uint32_t)length;
    return buf;
}

static NCR_Handle load_pe(const NCR_ApiR3 *r3, NCR_Handle ctx, const char *path, int framework) {
    uint32_t length = 0;
    uint8_t *buf = read_all(path, &length);
    const NCR_Bytes view = {buf, length};
    NCR_Handle image = 0;
    const NCR_Status status = framework ? r3->load_framework(ctx, view, &image)
                                        : r3->base.load(ctx, view, &image);
    memset(buf, 0, length);
    free(buf);
    CHECK(status == NCR_OK && image != 0);
    return image;
}

static NCR_Status NCR_CALL null_register(void *user, uint32_t provider_kind, const uint8_t *guid,
                                         const uint8_t *name, uint32_t name_size,
                                         const NCR_TracingHostGate *gate, uint64_t registration_id,
                                         uint64_t *native_handle) {
    (void)user;
    (void)provider_kind;
    (void)guid;
    (void)name;
    (void)name_size;
    (void)gate;
    (void)registration_id;
    if (!native_handle) {
        return NCR_BAD_ARGUMENT;
    }
    *native_handle = 1;
    return NCR_OK;
}

static void NCR_CALL null_revoke(void *user, uint64_t native_handle, uint32_t release_reason) {
    (void)user;
    (void)native_handle;
    (void)release_reason;
}

static NCR_Status NCR_CALL null_poll(void *user, uint64_t native_handle, uint32_t *quiescent) {
    (void)user;
    (void)native_handle;
    if (!quiescent) {
        return NCR_BAD_ARGUMENT;
    }
    *quiescent = 1;
    return NCR_OK;
}

static NCR_Status NCR_CALL null_release(void *user, uint64_t native_handle,
                                        uint32_t release_reason, uint32_t *outcome) {
    (void)user;
    (void)native_handle;
    (void)release_reason;
    if (!outcome) {
        return NCR_BAD_ARGUMENT;
    }
    *outcome = NCR_TRACE_OUTCOME_COMPLETED;
    return NCR_OK;
}

enum { BatchCount = 65536 };
static int32_t g_results[BatchCount];

static void run_batch(const char *label, const NCR_ApiR1 *r1, NCR_Handle ctx, NCR_Handle method) {
    static const int32_t inputs[8] = {INT32_MIN, -1, 0, 1, 4, 10, 11, INT32_MAX};
    static const int32_t expected[8] = {0, 0, 0, 1, 4, 10, 10, 10};
    int64_t sum = 0;
    const int64_t t0 = now_ticks();
    for (int i = 0; i < BatchCount; ++i) {
        int32_t arg = inputs[i & 7];
        CHECK(r1->invoke_i32(ctx, method, &arg, 1, &g_results[i]) == NCR_OK);
        sum += g_results[i];
    }
    const int64_t dt = now_ticks() - t0;
    for (int i = 0; i < BatchCount; ++i) {
        CHECK(g_results[i] == expected[i & 7]);
    }
    printf("\"%s\":{\"calls\":%d,\"ticks\":%" PRId64 ",\"sum\":%" PRId64 "}", label, BatchCount, dt, sum);
}

static void drain_context(const NCR_ApiR7 *r7, NCR_Handle ctx) {
    CHECK(r7->request_close(ctx) == NCR_OK);
    for (unsigned i = 0; i < 64; ++i) {
        NCR_AsyncProgress progress;
        NCR_CloseReport report;
        uint32_t needed = 0;
        memset(&progress, 0, sizeof(progress));
        memset(&report, 0, sizeof(report));
        CHECK(r7->advance(ctx, &progress, &report, sizeof(report), &needed) == NCR_OK);
        if (progress.event == NCR_EVENT_CLOSED) {
            CHECK(needed == sizeof(report) && report.context == ctx && report.status == NCR_OK);
            return;
        }
        CHECK(progress.event == NCR_EVENT_PENDING || progress.event == NCR_EVENT_RELEASED);
    }
    CHECK(0);
}

int main(int argc, char **argv) {
    /* argv: mode KernelCases.dll CoreLib.dll System.Runtime.dll System.Collections.dll */
    CHECK(argc == 6);
    const char *mode = argv[1];
    const int is_baseline = strcmp(mode, "baseline") == 0;
    const int is_c1 = strcmp(mode, "c1") == 0;
    const int is_c2 = strcmp(mode, "c2") == 0;
    CHECK(is_baseline || is_c1 || is_c2);

    LARGE_INTEGER frequency;
    CHECK(QueryPerformanceFrequency(&frequency));
    const NCR_Api *base = NULL;
    CHECK(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR9), &base) == NCR_OK && base != NULL);
    CHECK(base->size >= sizeof(NCR_ApiR9));
    const NCR_ApiR9 *r9 = (const NCR_ApiR9 *)base;
    const NCR_ApiR7 *r7 = &r9->base.base;
    const NCR_ApiR3 *r3 = &r7->base.base;
    const NCR_ApiR1 *r1 = &r3->base;

    NCR_Handle ctx = 0;
    const int64_t t0 = now_ticks();
    CHECK(base->create(&ctx) == NCR_OK && ctx != 0);
    const int64_t t1 = now_ticks();

    NCR_Handle cases = load_pe(r3, ctx, argv[2], 0);
    load_pe(r3, ctx, argv[3], 1);
    load_pe(r3, ctx, argv[4], 1);
    load_pe(r3, ctx, argv[5], 1);
    const int64_t t2 = now_ticks();

    if (is_baseline) {
        CHECK(r1->seal(ctx) == NCR_OK);
    } else if (is_c1) {
        NCR_Profile profile = {NCR_PROFILE_VERSION, sizeof(NCR_Profile),
                               NCR_CAP_RUNTIME_LIFETIME, 64, 1000000, 0, 0};
        CHECK(r9->seal_profile(ctx, &profile, NULL) == NCR_OK);
    } else {
        NCR_Profile profile = {NCR_PROFILE_VERSION, sizeof(NCR_Profile),
                               NCR_CAP_RUNTIME_LIFETIME | NCR_CAP_PLATFORM_EVENT_TRACING,
                               64, 1000000, 32, 0};
        NCR_TracingProvider provider = {
            NCR_TRACING_PROVIDER_VERSION,
            sizeof(NCR_TracingProvider),
            NCR_TRACE_QUIESCENCE_EXTERNAL,
            4096,
            NCR_TRACE_PROVIDER_ETW,
            0,
            NULL,
            null_register,
            NULL,
            null_revoke,
            null_poll,
            null_release,
            NULL
        };
        CHECK(r9->seal_profile(ctx, &profile, &provider) == NCR_OK);
    }
    const int64_t t3 = now_ticks();

    NCR_Handle clamp = 0;
    CHECK(r1->resolve(ctx, cases, to_bytes("Nova.Tests.KernelCases"), to_bytes("Clamp"),
                      to_bytes("i32(i32)"), &clamp) == NCR_OK && clamp != 0);
    const int64_t t4 = now_ticks();

    int32_t first_in = 4, second_in = 11, first_out = 0, second_out = 0;
    CHECK(r1->invoke_i32(ctx, clamp, &first_in, 1, &first_out) == NCR_OK && first_out == 4);
    const int64_t t5 = now_ticks();
    CHECK(r1->invoke_i32(ctx, clamp, &second_in, 1, &second_out) == NCR_OK && second_out == 10);
    const int64_t t6 = now_ticks();

    printf("{\"hz\":%" PRId64 ",\"mode\":\"%s\",", frequency.QuadPart, mode);
    run_batch("warmup", r1, ctx, clamp);
    printf(",");
    run_batch("sample", r1, ctx, clamp);

    PROCESS_MEMORY_COUNTERS counters;
    CHECK(GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)));

    const int64_t t7 = now_ticks();
    if (is_baseline) {
        CHECK(base->close(ctx) == NCR_OK);
    } else {
        drain_context(r7, ctx);
    }
    const int64_t t8 = now_ticks();

    printf(",\"peak_working_set_bytes\":%zu,"
           "\"lifecycle_ticks\":{\"create\":%" PRId64 ",\"load\":%" PRId64
           ",\"seal\":%" PRId64 ",\"resolve\":%" PRId64 ",\"first\":%" PRId64
           ",\"second\":%" PRId64 ",\"close\":%" PRId64 "}}\n",
           (size_t)counters.PeakWorkingSetSize,
           t1 - t0, t2 - t1, t3 - t2, t4 - t3, t5 - t4, t6 - t5, t8 - t7);
    return 0;
}
