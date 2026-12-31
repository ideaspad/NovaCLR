/* Windows x64 C11 consumer. Only ncr_query crosses the link boundary. */
#include <novaclr/api.h>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <process.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const NCR_ApiR7* api;
static const NCR_ApiR1* sync;

typedef struct Catalog {
    NCR_Handle context;
    NCR_Handle image;
    NCR_Handle interior;
    NCR_Handle wrap;
    NCR_Handle statics;
} Catalog;

static void fail(const char* expression, int line) {
    uint8_t message[512] = {0};
    uint32_t needed = 0;
    if (sync) {
        sync->base.diagnostic(message, sizeof(message), &needed);
    }
    fprintf(stderr, "drain.c line %d failed %s (%s)\n", line, expression, (const char*)message);
    exit(1);
}

#define CHECK(condition) do { if (!(condition)) fail(#condition, __LINE__); } while (0)

static NCR_Bytes text(const char* name) {
    const NCR_Bytes bytes = {(const uint8_t*)name, (uint32_t)strlen(name)};
    return bytes;
}

static NCR_Handle load(NCR_Handle context, const char* path, int framework) {
    FILE* file = NULL;
    CHECK(fopen_s(&file, path, "rb") == 0);
    CHECK(fseek(file, 0, SEEK_END) == 0);
    const long length = ftell(file);
    CHECK(length > 0 && length <= 64 * 1024 * 1024);
    rewind(file);
    uint8_t* bytes = (uint8_t*)malloc((size_t)length);
    CHECK(bytes && fread(bytes, 1, (size_t)length, file) == (size_t)length);
    CHECK(fclose(file) == 0);
    const NCR_Bytes input = {bytes, (uint32_t)length};
    NCR_Handle result = 0;
    const NCR_Status status = framework ? api->base.base.load_framework(context, input, &result)
                                        : sync->load(context, input, &result);
    free(bytes);
    CHECK(status == NCR_OK && result);
    return result;
}

static NCR_Handle method(Catalog catalog, const char* name) {
    NCR_Handle result = 0;
    CHECK(sync->resolve(catalog.context, catalog.image, text("Nova.Tests.KernelCases"), text(name),
                        text("i32(i32)"), &result) == NCR_OK && result);
    return result;
}

static Catalog open_catalog(void) {
    Catalog c = {0};
    CHECK(sync->base.create(&c.context) == NCR_OK);
    c.image = load(c.context, "KernelCases.dll", 0);
    load(c.context, "System.Private.CoreLib.dll", 1);
    load(c.context, "System.Runtime.dll", 1);
    load(c.context, "System.Collections.dll", 1);
    CHECK(sync->seal(c.context) == NCR_OK);
    c.interior = method(c, "Interior");
    c.wrap = method(c, "Wrap");
    c.statics = method(c, "Statics");
    return c;
}

static NCR_FailureInfo failure(void) {
    NCR_FailureInfo info;
    uint32_t needed = 0;
    CHECK(sync->failure_info(NCR_FAILURE_VERSION, &info, sizeof(info), &needed) == NCR_OK);
    CHECK(needed == sizeof(info));
    return info;
}

static uint64_t start(NCR_Handle context, NCR_Handle target, uint32_t delay, int32_t value) {
    uint64_t request = 0;
    CHECK(api->start_timer(context, target, delay, value, &request) == NCR_OK && request);
    return request;
}

static void reject_start(NCR_Handle context, NCR_Handle target, NCR_Status status) {
    uint64_t request = UINT64_MAX;
    CHECK(api->start_timer(context, target, 1, 0, &request) == status && request == UINT64_MAX);
}

static void reject_advance(NCR_Handle context, NCR_Status status) {
    NCR_AsyncProgress progress;
    NCR_CloseReport report;
    memset(&progress, 0x51, sizeof(progress));
    memset(&report, 0x61, sizeof(report));
    const NCR_AsyncProgress original = progress;
    const NCR_CloseReport untouched = report;
    uint32_t needed = UINT32_MAX;
    CHECK(api->advance(context, &progress, &report, sizeof(report), &needed) == status);
    CHECK(needed == UINT32_MAX && !memcmp(&progress, &original, sizeof(progress)) &&
          !memcmp(&report, &untouched, sizeof(report)));
}

typedef struct Attempt {
    Catalog catalog;
    uint64_t request;
} Attempt;

static unsigned __stdcall wrong_owner(void* data) {
    const Attempt* attempt = (const Attempt*)data;
    const NCR_Handle context = attempt->catalog.context;
    reject_start(context, attempt->catalog.wrap, NCR_WRONG_STATE);
    CHECK(api->cancel_timer(context, attempt->request) == NCR_WRONG_STATE);
    CHECK(api->request_close(context) == NCR_WRONG_STATE);
    reject_advance(context, NCR_WRONG_STATE);
    CHECK(sync->base.close(context) == NCR_WRONG_STATE);
    CHECK(failure().status == NCR_WRONG_STATE);
    return 0;
}

static void test_owner(Catalog c, uint64_t request) {
    Attempt attempt = {c, request};
    const NCR_FailureInfo before = failure();
    HANDLE thread = (HANDLE)_beginthreadex(NULL, 0, wrong_owner, &attempt, 0, NULL);
    CHECK(thread && WaitForSingleObject(thread, 30000) == WAIT_OBJECT_0);
    CHECK(CloseHandle(thread));
    const NCR_FailureInfo after = failure();
    CHECK(before.request_id == after.request_id && before.status == after.status);
    int32_t result = INT32_MAX;
    const int32_t arg = 37;
    CHECK(sync->invoke_i32(c.context, c.interior, &arg, 1, &result) == NCR_WRONG_STATE);
    CHECK(result == INT32_MAX);
    NCR_Handle token = UINT64_MAX;
    CHECK(sync->resolve(c.context, c.image, text("Nova.Tests.KernelCases"), text("Wrap"),
                        text("i32(i32)"), &token) == NCR_WRONG_STATE && token == UINT64_MAX);
    CHECK(sync->base.close(c.context) == NCR_WRONG_STATE);
    reject_start(c.context, c.wrap, NCR_WRONG_STATE);
}

/* The watchdog only fails a stuck test. No scheduling winner is inferred
 * from a sleep or a wall clock interval. Always observe the actual event. */
static void wait_for_work(ULONGLONG deadline) {
    CHECK(GetTickCount64() < deadline);
    Sleep(1);
}

static NCR_AsyncProgress step(NCR_Handle context) {
    NCR_CloseReport report;
    NCR_AsyncProgress progress;
    uint32_t needed = UINT32_MAX;
    memset(&report, 0x6c, sizeof(report));
    const NCR_CloseReport original = report;
    CHECK(api->advance(context, &progress, &report, sizeof(report), &needed) == NCR_OK);
    CHECK(!needed && !memcmp(&report, &original, sizeof(report)));
    CHECK(progress.live <= 1 && progress.producers <= 1 && progress.ready <= 1);
    return progress;
}

static void drain(NCR_Handle context, uint64_t request, int canceled, int32_t result) {
    const ULONGLONG deadline = GetTickCount64() + 30000;
    int delivered = 0;
    for (;;) {
        const NCR_AsyncProgress progress = step(context);
        if (progress.event == NCR_EVENT_PENDING) {
            wait_for_work(deadline);
            continue;
        }
        CHECK(progress.request == request);
        if (progress.event == NCR_EVENT_RELEASED) {
            CHECK(delivered && !progress.live && !progress.producers && !progress.ready);
            return;
        }
        CHECK(!delivered);
        delivered = 1;
        if (canceled) {
            CHECK(progress.event == NCR_EVENT_CANCELED && progress.steps == 0);
        } else {
            CHECK(progress.event == NCR_EVENT_COMPLETED && progress.steps > 0 &&
                  progress.status == NCR_OK && progress.result == result);
        }
    }
}

/* The canceled event is already queued. No invalid call may consume it. */
static void reject_outputs(NCR_Handle context) {
    union {
        NCR_AsyncProgress progress;
        NCR_CloseReport report;
    } region;
    NCR_CloseReport report;
    uint32_t needed = UINT32_MAX;
    memset(&region, 0x35, sizeof(region));
    memset(&report, 0x29, sizeof(report));
    const NCR_AsyncProgress original = region.progress;
    const NCR_CloseReport untouched = report;
    CHECK(api->advance(context, NULL, &report, sizeof(report), &needed) == NCR_BAD_ARGUMENT);
    CHECK(api->advance(context, &region.progress, &report, sizeof(report), NULL) == NCR_BAD_ARGUMENT);
    CHECK(api->advance(context, &region.progress, NULL, 1, &needed) == NCR_BAD_ARGUMENT);
    CHECK(api->advance(context, &region.progress, &report, sizeof(report),
                       &region.progress.live) == NCR_BAD_ARGUMENT);
    CHECK(api->advance(context, &region.progress, &report, sizeof(report),
                       &report.reserved[1]) == NCR_BAD_ARGUMENT);
    CHECK(api->advance(context, &region.progress, &region.report, sizeof(report), &needed)
          == NCR_BAD_ARGUMENT);
    CHECK(needed == UINT32_MAX && !memcmp(&original, &region.progress, sizeof(original)) &&
          !memcmp(&report, &untouched, sizeof(report)));
}

static void finish(Catalog c, uint64_t fault_request) {
    const ULONGLONG deadline = GetTickCount64() + 30000;
    CHECK(api->request_close(c.context) == NCR_OK);
    reject_start(c.context, c.wrap, NCR_WRONG_STATE);
    const NCR_FailureInfo before = failure();
    int probed = 0;
    for (;;) {
        NCR_CloseReport report;
        NCR_AsyncProgress progress;
        memset(&report, 0x59, sizeof(report));
        memset(&progress, 0x83, sizeof(progress));
        const NCR_CloseReport original = report;
        const NCR_AsyncProgress untouched = progress;
        uint32_t needed = UINT32_MAX;
        const NCR_Status status = api->advance(c.context, &progress, probed ? &report : NULL,
                                               probed ? sizeof(report) - 1 : 0, &needed);
        CHECK(!memcmp(&report, &original, sizeof(report)));
        if (status == NCR_BUFFER_TOO_SMALL) {
            CHECK(needed == sizeof(report) && !memcmp(&progress, &untouched, sizeof(progress)));
            if (!probed) {
                probed = 1;
                continue;
            }
            break;
        }
        CHECK(status == NCR_OK && progress.event == NCR_EVENT_PENDING && !needed);
        wait_for_work(deadline);
    }
    const NCR_FailureInfo short_buffer = failure();
    CHECK(before.request_id == short_buffer.request_id && before.status == short_buffer.status);
    NCR_CloseReport report;
    NCR_AsyncProgress progress;
    uint32_t needed = 0;
    CHECK(api->advance(c.context, &progress, &report, sizeof(report), &needed) == NCR_OK);
    CHECK(progress.event == NCR_EVENT_CLOSED && needed == sizeof(report));
    CHECK(!progress.live && !progress.producers && !progress.ready);
    CHECK(report.context == c.context && report.request == fault_request);
    CHECK(!report.reserved[0] && !report.reserved[1]);
    if (fault_request) {
        CHECK(report.status == NCR_LIMIT_EXCEEDED && report.il_offset != UINT32_MAX);
    } else {
        CHECK(report.status == NCR_OK);
    }
    const NCR_FailureInfo after = failure();
    CHECK(before.request_id == after.request_id && before.status == after.status);
    reject_advance(c.context, NCR_STALE_HANDLE);
    CHECK(sync->base.close(c.context) == NCR_STALE_HANDLE);
}

static void scenario(void) {
    Catalog c = open_catalog();
    reject_advance(c.context, NCR_WRONG_STATE);
    CHECK(api->request_close(c.context) == NCR_WRONG_STATE);
    CHECK(api->start_timer(c.context, c.wrap, 1, 0, NULL) == NCR_BAD_ARGUMENT);
    const uint64_t pending = start(c.context, c.statics, 60000, 0);
    test_owner(c, pending);
    const NCR_AsyncProgress first = step(c.context);
    CHECK(first.event == NCR_EVENT_PENDING && first.live == 1 && first.producers == 1);
    CHECK(api->cancel_timer(c.context, pending) == NCR_OK);
    CHECK(api->cancel_timer(c.context, pending) == NCR_WRONG_STATE);
    reject_outputs(c.context);
    drain(c.context, pending, 1, 0);
    const uint64_t statics = start(c.context, c.statics, 0, 0);
    CHECK(statics != pending && api->cancel_timer(c.context, pending) == NCR_STALE_HANDLE);
    drain(c.context, statics, 0, 112);
    drain(c.context, start(c.context, c.statics, 0, 0), 0, 324);
    for (int32_t i = -8; i < 8; ++i) {
        drain(c.context, start(c.context, c.interior, 0, i), 0, i);
    }
    drain(c.context, start(c.context, c.interior, 0, 37), 0, 37);
    drain(c.context, start(c.context, c.wrap, 0, INT32_MAX), 0, INT32_MIN);
    int canceled = 0;
    for (int i = 0; i < 32; ++i) {
        const uint64_t request = start(c.context, c.wrap, 0, i);
        if (i % 2) {
            Sleep(20);
        }
        const NCR_Status status = api->cancel_timer(c.context, request);
        CHECK(status == NCR_OK || status == NCR_WRONG_STATE);
        canceled += status == NCR_OK;
        drain(c.context, request, status == NCR_OK, i + 1);
    }
    const uint64_t closing = start(c.context, c.statics, 60000, 0);
    CHECK(api->request_close(c.context) == NCR_OK);
    CHECK(api->request_close(c.context) == NCR_OK);
    reject_start(c.context, c.wrap, NCR_WRONG_STATE);
    drain(c.context, closing, 1, 0);
    finish(c, 0);
    const Catalog fresh = open_catalog();
    CHECK(fresh.context != c.context);
    reject_start(fresh.context, c.wrap, NCR_STALE_HANDLE);
    const uint64_t latest = start(fresh.context, fresh.statics, 0, 0);
    CHECK(latest != closing && api->cancel_timer(fresh.context, closing) == NCR_STALE_HANDLE);
    CHECK(api->cancel_timer(c.context, latest) == NCR_STALE_HANDLE);
    drain(fresh.context, latest, 0, 112);
    CHECK(api->request_close(fresh.context) == NCR_OK);
    finish(fresh, 0);
    printf("R7 C11 Interior=17, timer races canceled=%d completed=%d, retired contexts=2\n",
           canceled, 32 - canceled);
}

static NCR_Handle fault_method(Catalog c, const char* name) {
    NCR_Handle handle = 0;
    CHECK(sync->resolve(c.context, c.image, text("Drain.Fault"), text(name),
                        text("i32(i32)"), &handle) == NCR_OK && handle);
    return handle;
}

static uint64_t exhaust(Catalog c, NCR_Handle target) {
    const uint64_t request = start(c.context, target, 0, 57);
    const ULONGLONG deadline = GetTickCount64() + 30000;
    int failed = 0;
    for (;;) {
        const NCR_AsyncProgress progress = step(c.context);
        if (progress.event == NCR_EVENT_PENDING) {
            wait_for_work(deadline);
            continue;
        }
        CHECK(progress.request == request);
        if (progress.event == NCR_EVENT_RELEASED) {
            CHECK(failed && !progress.live && !progress.producers && !progress.ready);
            return request;
        }
        CHECK(!failed && progress.event == NCR_EVENT_FAILED);
        CHECK(progress.status == NCR_LIMIT_EXCEEDED && progress.steps == 1000000);
        failed = 1;
    }
}

static void fault_scenario(void) {
    Catalog c = {0};
    CHECK(sync->base.create(&c.context) == NCR_OK);
    c.image = load(c.context, "Fault.dll", 0);
    CHECK(sync->seal(c.context) == NCR_OK);
    const NCR_Handle read_only = fault_method(c, "ReadOnly");
    const NCR_Handle after_write = fault_method(c, "AfterWrite");
    c.wrap = fault_method(c, "Read");
    const uint64_t recoverable = exhaust(c, read_only);
    drain(c.context, start(c.context, c.wrap, 0, 0), 0, 0);
    const uint64_t terminal = exhaust(c, after_write);
    CHECK(recoverable != terminal);
    reject_start(c.context, c.wrap, NCR_WRONG_STATE);
    CHECK(api->request_close(c.context) == NCR_OK);
    finish(c, terminal);
    puts("R7 C11 limit before write recovered, post-write failure copied once on close");
}

int main(int argc, char** argv) {
    const NCR_Api* table = NULL;
    CHECK(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR6), &table) == NCR_OK && table);
    CHECK(argc == 2);
    const NCR_Api* prefix = table;
    if (strcmp(argv[1], "legacy") == 0) {
        CHECK(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR7), &table) == NCR_VERSION_MISMATCH);
        CHECK(prefix == table);
        puts("R7 C11 consumer rejected R6 library without reading its tail");
        return 0;
    }
    CHECK(strcmp(argv[1], "current") == 0);
    CHECK(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR7), &table) == NCR_OK && table);
    CHECK(table->size >= sizeof(NCR_ApiR7));
    api = (const NCR_ApiR7*)table;
    sync = &api->base.base.base;
    scenario();
    fault_scenario();
    return 0;
}
