/* Each shard runs in its own process. Every catalog belongs to this thread.
 * Only public installed declarations are visible to this consumer. */
#include <novaclr/api.h>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_IMAGES 12
#if defined(NOVA_PROFILE_R9_C2)
static const NCR_ApiR9* api9;
static const NCR_ApiR7* api7;
#endif
static const NCR_ApiR3* api;
static NCR_Handle context, app;
static const char* image_paths[MAX_IMAGES] = {
    "Surface.dll", "System.Private.CoreLib.dll", "System.Runtime.dll", "System.Collections.dll"
};
static unsigned image_count = 4;

static void check(int ok, const char* detail) {
    if (!ok) {
        fprintf(stderr, "%s\n", detail);
        exit(1);
    }
}

static uint64_t now(void) {
    LARGE_INTEGER value;
    check(QueryPerformanceCounter(&value), "missing counter");
    return (uint64_t)value.QuadPart;
}

static NCR_Bytes text(const char* value) {
    const NCR_Bytes span = {(const uint8_t*)value, (uint32_t)strlen(value)};
    return span;
}

#if defined(NOVA_PROFILE_R9_C2)
struct TraceSink {
    uint64_t next_handle;
};

static struct TraceSink trace_sink;

static NCR_Status NCR_CALL sink_register(void* user, uint32_t provider_kind, const uint8_t* guid,
                                         const uint8_t* name, uint32_t name_size,
                                         const NCR_TracingHostGate* gate, uint64_t registration_id,
                                         uint64_t* native_handle) {
    struct TraceSink* sink = (struct TraceSink*)user;
    (void)provider_kind;
    (void)guid;
    (void)name;
    (void)name_size;
    (void)gate;
    (void)registration_id;
    if (!sink || !native_handle) return NCR_BAD_ARGUMENT;
    *native_handle = ++sink->next_handle;
    return NCR_OK;
}

static NCR_Status NCR_CALL sink_set_metadata(void* user, uint64_t native_handle,
                                             uint32_t info_class, const uint8_t* data,
                                             uint32_t data_size) {
    (void)user;
    (void)native_handle;
    (void)info_class;
    (void)data;
    (void)data_size;
    return NCR_OK;
}

static void NCR_CALL sink_revoke(void* user, uint64_t native_handle, uint32_t release_reason) {
    (void)user;
    (void)native_handle;
    (void)release_reason;
}

static NCR_Status NCR_CALL sink_poll_quiescent(void* user, uint64_t native_handle,
                                               uint32_t* quiescent) {
    (void)user;
    (void)native_handle;
    if (!quiescent) return NCR_BAD_ARGUMENT;
    *quiescent = 1;
    return NCR_OK;
}

static NCR_Status NCR_CALL sink_release(void* user, uint64_t native_handle,
                                        uint32_t release_reason, uint32_t* outcome) {
    (void)user;
    (void)native_handle;
    (void)release_reason;
    if (!outcome) return NCR_BAD_ARGUMENT;
    *outcome = NCR_TRACE_OUTCOME_COMPLETED;
    return NCR_OK;
}

static NCR_Status NCR_CALL sink_write_event(void* user, uint64_t native_handle,
                                            const NCR_TraceEvent* event,
                                            const uint8_t* payload, uint32_t payload_size) {
    (void)user;
    (void)native_handle;
    (void)event;
    (void)payload;
    (void)payload_size;
    return NCR_OK;
}
#endif

static void open_catalog(void) {
    const uint64_t start = now();
    check(api->base.base.create(&context) == NCR_OK, "create");
    const uint64_t created = now();
    NCR_Handle images[MAX_IMAGES] = {0};
    for (unsigned i = 0; i < image_count; ++i) {
        FILE* file = NULL;
        check(fopen_s(&file, image_paths[i], "rb") == 0, "open");
        check(fseek(file, 0, SEEK_END) == 0, "seek");
        const long length = ftell(file);
        check(length > 0 && length <= 64 * 1024 * 1024, "image size");
        rewind(file);
        uint8_t* bytes = malloc((size_t)length);
        check(bytes && fread(bytes, 1, (size_t)length, file) == (size_t)length, "read");
        check(fclose(file) == 0, "file close");
        const NCR_Bytes image = {bytes, (uint32_t)length};
        const NCR_Status status = i ? api->load_framework(context, image, &images[i])
                                    : api->base.load(context, image, &images[i]);
        free(bytes);
        check(status == NCR_OK && images[i], image_paths[i]);
    }
    app = images[0];
    const uint64_t loaded = now();
#if defined(NOVA_PROFILE_R9_C2)
    trace_sink.next_handle = 0;
    const NCR_Profile profile = {
        NCR_PROFILE_VERSION,
        sizeof(NCR_Profile),
        NCR_CAP_RUNTIME_LIFETIME | NCR_CAP_PLATFORM_EVENT_TRACING,
        64,
        1000000,
        64,
        0
    };
    const NCR_TracingProvider provider = {
        NCR_TRACING_PROVIDER_VERSION,
        sizeof(NCR_TracingProvider),
        NCR_TRACE_QUIESCENCE_LOCAL,
        4096,
        NCR_TRACE_PROVIDER_ETW | NCR_TRACE_PROVIDER_EVENTPIPE,
        0,
        &trace_sink,
        sink_register,
        sink_set_metadata,
        sink_revoke,
        sink_poll_quiescent,
        sink_release,
        sink_write_event
    };
    check(api9->seal_profile(context, &profile, &provider) == NCR_OK, "seal_profile");
#else
    check(api->base.seal(context) == NCR_OK, "seal");
#endif
    printf("open\t%" PRIu64, context);
    for (unsigned i = 0; i < image_count; ++i) printf("\t%" PRIu64, images[i]);
    printf("\t%" PRIu64 "\t%" PRIu64 "\t%" PRIu64 "\n",
           created - start, loaded - created, now() - loaded);
}

static void retire(int faulted) {
    const uint64_t start = now();
#if defined(NOVA_PROFILE_R9_C2)
    check(api7->request_close(context) == NCR_OK, "request_close");
    int closed = 0;
    for (unsigned i = 0; i < 128; ++i) {
        NCR_AsyncProgress progress;
        NCR_CloseReport report;
        uint32_t needed = 0;
        memset(&progress, 0, sizeof(progress));
        memset(&report, 0, sizeof(report));
        check(api7->advance(context, &progress, &report, sizeof(report), &needed) == NCR_OK, "advance");
        if (progress.event == NCR_EVENT_CLOSED) {
            check(needed == sizeof(report) && report.context == context &&
                  report.reserved[0] == 0 && report.reserved[1] == 0, "close report");
            if (!faulted) check(report.status == NCR_OK, "close status");
            closed = 1;
            break;
        }
        check(progress.event == NCR_EVENT_PENDING || progress.event == NCR_EVENT_RELEASED, "drain event");
    }
    check(closed, "drain close");
#else
    (void)faulted;
    check(api->base.base.close(context) == NCR_OK, "close");
#endif
    printf("close\t%" PRIu64 "\t%" PRIu64 "\n", context, now() - start);
    context = 0;
}

static void exercise(const char* name, int32_t argument) {
    if (!context) open_catalog();
    NCR_Handle method = 0;
    int32_t result = INT32_MIN;
    const uint64_t start = now();
    NCR_Status status = api->base.resolve(context, app, text("Surface.Batch"), text(name),
                                          text("i32(i32)"), &method);
    const uint64_t resolved = now();
    if (status == NCR_OK) {
        status = api->base.invoke_i32(context, method, &argument, 1, &result);
    }
    const uint64_t ended = now();
    NCR_FailureInfo info = {0};
    uint8_t message[1024] = {0};
    if (status != NCR_OK) {
        uint32_t needed = 0;
        check(result == INT32_MIN, "rejected call changed result");
        check(api->base.failure_info(NCR_FAILURE_VERSION, &info, sizeof(info), &needed) == NCR_OK &&
              needed == sizeof(info) && info.status == status && info.context == context, "failure snapshot");
        check(api->base.base.diagnostic(message, sizeof(message), &needed) == NCR_OK, "diagnostic");
        for (uint8_t* c = message; *c; ++c) {
            if (*c == '\t' || *c == '\r' || *c == '\n') *c = ' ';
        }
    }
    printf("row\t%s\t%" PRId32 "\t%" PRIu64 "\t%" PRIu64 "\t%" PRIu64 "\t%" PRIu64
           "\t%" PRId32 "\t%" PRId32 "\t%u\t%u\t%" PRIu64 "\t%" PRIu64 "\t%" PRIu64
           "\t%" PRIu64 "\t%" PRIu64 "\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%s\n",
           name, argument, context, method, resolved - start, ended - resolved, status, result,
           info.version, info.size, info.request_id, info.context, info.image, info.method, info.steps,
           info.stage, info.effects, info.health, info.disposition, info.token, info.il_offset,
           info.file_offset, (const char*)message);
    if (status && info.disposition != NCR_DISPOSITION_CONTINUE) retire(1);
    check(fflush(stdout) == 0, "write log");
}

int main(int argc, char** argv) {
    const uint64_t start = now();
    const NCR_Api* table = NULL;
    LARGE_INTEGER freq = {0};
    check(argc >= 2 && (unsigned)(argc - 2) <= MAX_IMAGES - 4 && QueryPerformanceFrequency(&freq),
          "supply request file");
    for (int i = 2; i < argc; ++i) image_paths[image_count++] = argv[i];
#if defined(NOVA_PROFILE_R9_C2)
    check(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR9), &table) == NCR_OK && table &&
          table->size >= sizeof(NCR_ApiR9), "R9 query");
    api9 = (const NCR_ApiR9*)table;
    api7 = &api9->base.base;
    api = &api7->base.base;
#else
    check(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR3), &table) == NCR_OK && table &&
          table->size >= sizeof(NCR_ApiR3), "R3 query");
    api = (const NCR_ApiR3*)table;
#endif
    printf("query\t%" PRIu64 "\t%" PRIu64 "\n", (uint64_t)freq.QuadPart, now() - start);
    FILE* requests = NULL;
    check(fopen_s(&requests, argv[1], "r") == 0, "request file");
    char line[256], name[96], extra;
    int32_t argument;
    while (fgets(line, sizeof(line), requests)) {
        check(sscanf_s(line, "%95s\t%" SCNd32 " %c", name, (unsigned)sizeof(name),
                       &argument, &extra, 1u) == 2, "malformed request");
        exercise(name, argument);
    }
    check(!ferror(requests) && fclose(requests) == 0, "request close");
    if (context) retire(0);
    return 0;
}
