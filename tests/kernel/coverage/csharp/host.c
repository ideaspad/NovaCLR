#include <novaclr/api.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define REQUIRE(test) do { if (!(test)) { fprintf(stderr, "host.c:%d\n", __LINE__); exit(2); } } while (0)

static const NCR_ApiR1 *api;

static NCR_Bytes span(const char *s) {
    NCR_Bytes bytes = {(const uint8_t *)s, (uint32_t)strlen(s)};
    return bytes;
}

static NCR_Status load(NCR_Handle context, const char *path, int framework, NCR_Handle *image) {
    FILE *file = NULL;
    REQUIRE(fopen_s(&file, path, "rb") == 0 && file);
    REQUIRE(fseek(file, 0, SEEK_END) == 0);
    long length = ftell(file);
    REQUIRE(length > 0 && fseek(file, 0, SEEK_SET) == 0);
    uint8_t *data = malloc((size_t)length);
    REQUIRE(data && fread(data, 1, (size_t)length, file) == (size_t)length);
    REQUIRE(fclose(file) == 0);
    NCR_Bytes pe = {data, (uint32_t)length};
    *image = UINT64_MAX;
    NCR_Status status;
#if defined(FRAMEWORK)
    if (framework) {
        status = ((const NCR_ApiR3 *)api)->load_framework(context, pe, image);
    } else
#else
    REQUIRE(!framework);
#endif
    {
        status = api->load(context, pe, image);
    }
    free(data);
    REQUIRE(status == NCR_OK ? (*image && *image != UINT64_MAX) : *image == UINT64_MAX);
    return status;
}

/* No expectation or reference value ever crosses this protocol. */
static int record(const char *operation, NCR_Status status, int32_t result,
                  int argc, char **argv, const NCR_Handle *loaded) {
    if (status == NCR_OK) {
        printf("invoke\t0\t%" PRId32 "\t0\t0\t0\t0\t0\t0\t0\t0\t\t\n", result);
        return 1;
    }
    NCR_FailureInfo info;
    uint32_t needed = 0;
    REQUIRE(api->failure_info(NCR_FAILURE_VERSION, &info, sizeof(info), &needed) == NCR_OK);
    REQUIRE(needed == sizeof(info) && info.status == status && info.stage != NCR_STAGE_NONE);
    REQUIRE(api->base.diagnostic(NULL, 0, &needed) == NCR_OK && needed > 1);
    uint32_t size = needed;
    uint8_t *message = malloc(size);
    REQUIRE(message && api->base.diagnostic(message, size, &needed) == NCR_OK);
    REQUIRE(needed == size && message[size - 1] == 0);
    for (uint32_t i = 0; i + 1 < size; ++i) {
        if (message[i] < 32) message[i] = ' ';
    }
    const char *origin = "";
    if (info.image) {
        for (int i = 1; i < argc; ++i) {
            if (loaded[i] == info.image) origin = argv[i];
        }
        REQUIRE(*origin);
    }
    printf("%s\t%" PRId32 "\t-\t%" PRIu32 "\t%" PRIu32 "\t%" PRIu32 "\t%" PRIu32
           "\t%" PRIu64 "\t%" PRIu32 "\t%" PRIu32 "\t%" PRIu32 "\t%s\t%s\n",
           operation, status, info.stage, info.token, info.il_offset, info.file_offset,
           info.steps, info.effects, info.health, info.disposition, (const char *)message, origin);
    free(message);
    return info.disposition == NCR_DISPOSITION_CONTINUE;
}

#if defined(NOVA_PROFILE_R9_C2)
#if !defined(FRAMEWORK)
#error "NOVA_PROFILE_R9_C2 requires FRAMEWORK"
#endif

static const NCR_ApiR9 *api_r9;
static uint64_t r9_next_handle;

static NCR_Status NCR_CALL r9_trace_register(void *user, uint32_t provider_kind,
                                             const uint8_t *guid, const uint8_t *name,
                                             uint32_t name_size, const NCR_TracingHostGate *gate,
                                             uint64_t registration_id, uint64_t *native_handle) {
    (void)provider_kind; (void)guid; (void)name; (void)name_size; (void)gate; (void)registration_id;
    uint64_t *counter = (uint64_t *)user;
    *native_handle = ++(*counter);
    return NCR_OK;
}

static NCR_Status NCR_CALL r9_trace_set_metadata(void *user, uint64_t native_handle,
                                                 uint32_t info_class, const uint8_t *data,
                                                 uint32_t data_size) {
    (void)user; (void)native_handle; (void)info_class; (void)data; (void)data_size;
    return NCR_OK;
}

static void NCR_CALL r9_trace_revoke(void *user, uint64_t native_handle, uint32_t release_reason) {
    (void)user; (void)native_handle; (void)release_reason;
}

static NCR_Status NCR_CALL r9_trace_poll_quiescent(void *user, uint64_t native_handle,
                                                   uint32_t *quiescent) {
    (void)user; (void)native_handle;
    *quiescent = 1;
    return NCR_OK;
}

static NCR_Status NCR_CALL r9_trace_release(void *user, uint64_t native_handle,
                                            uint32_t release_reason, uint32_t *outcome) {
    (void)user; (void)native_handle; (void)release_reason;
    *outcome = NCR_TRACE_OUTCOME_COMPLETED;
    return NCR_OK;
}

static NCR_Status NCR_CALL r9_trace_write_event(void *user, uint64_t native_handle,
                                                const NCR_TraceEvent *event, const uint8_t *payload,
                                                uint32_t payload_size) {
    (void)user; (void)native_handle; (void)event; (void)payload; (void)payload_size;
    return NCR_OK;
}

static NCR_Status r9_seal_c2(NCR_Handle context) {
    NCR_Profile profile = {0};
    profile.version = NCR_PROFILE_VERSION;
    profile.size = (uint32_t)sizeof(profile);
    profile.capabilities = NCR_CAP_RUNTIME_LIFETIME | NCR_CAP_PLATFORM_EVENT_TRACING;
    profile.max_tickets_per_wait = 64;
    profile.max_worker_steps = 1000000;
    profile.max_resources = 64;

    NCR_TracingProvider tracing = {0};
    tracing.version = NCR_TRACING_PROVIDER_VERSION;
    tracing.size = (uint32_t)sizeof(tracing);
    tracing.quiescence_mode = NCR_TRACE_QUIESCENCE_LOCAL;
    tracing.max_transfer_bytes = 65536;
    tracing.provider_mask = NCR_TRACE_PROVIDER_ETW | NCR_TRACE_PROVIDER_EVENTPIPE;
    tracing.user = &r9_next_handle;
    tracing.register_source = r9_trace_register;
    tracing.set_metadata = r9_trace_set_metadata;
    tracing.revoke_source = r9_trace_revoke;
    tracing.poll_quiescent = r9_trace_poll_quiescent;
    tracing.release_source = r9_trace_release;
    tracing.write_event = r9_trace_write_event;
    return api_r9->seal_profile(context, &profile, &tracing);
}

static void r9_close_context(NCR_Handle context, int faulted) {
    const NCR_ApiR7 *r7 = &api_r9->base.base;
    REQUIRE(r7->request_close(context) == NCR_OK);
    int closed = 0;
    for (int i = 0; i < 1024; ++i) {
        NCR_AsyncProgress progress = {0};
        NCR_CloseReport report = {0};
        uint32_t needed = 0;
        REQUIRE(r7->advance(context, &progress, &report, (uint32_t)sizeof(report), &needed) == NCR_OK);
        if (progress.event == NCR_EVENT_CLOSED) {
            REQUIRE(needed == (uint32_t)sizeof(report) && report.context == context &&
                    report.reserved[0] == 0 && report.reserved[1] == 0);
            if (!faulted) REQUIRE(report.status == NCR_OK);
            closed = 1;
            break;
        }
        REQUIRE(progress.event == NCR_EVENT_PENDING || progress.event == NCR_EVENT_RELEASED);
    }
    REQUIRE(closed);
}
#endif

int main(int argc, char **argv) {
    const NCR_Api *base = NULL;
#if defined(NOVA_PROFILE_R9_C2)
    REQUIRE(argc > 2 && ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR9), &base) == NCR_OK);
    api_r9 = (const NCR_ApiR9 *)base;
#elif defined(FRAMEWORK)
    REQUIRE(argc > 2 && ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR3), &base) == NCR_OK);
#else
    REQUIRE(argc == 2 && ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR1), &base) == NCR_OK);
#endif
    api = (const NCR_ApiR1 *)base;
    NCR_Handle context = 0, loaded[256] = {0};
    REQUIRE(argc <= 256);
    int sealed_profile = 0;
    char line[512], owner[128], method[128], input[32];
    while (fgets(line, sizeof(line), stdin)) {
        REQUIRE(sscanf_s(line, "%127s %127s %31s", owner, (unsigned)sizeof(owner),
                         method, (unsigned)sizeof(method), input, (unsigned)sizeof(input)) == 3);
        NCR_Status status = NCR_OK;
        const char *operation = "create";
        if (!context) {
            memset(loaded, 0, sizeof(loaded));
            status = base->create(&context);
            if (status == NCR_OK) {
                operation = "load";
                status = load(context, argv[1], 0, &loaded[1]);
            }
            for (int i = 2; i < argc && status == NCR_OK; ++i) {

                operation = argv[i];
                status = load(context, argv[i], 1, &loaded[i]);
            }
            if (status == NCR_OK) {
                operation = "seal";
#if defined(NOVA_PROFILE_R9_C2)
                status = r9_seal_c2(context);
                if (status == NCR_OK) sealed_profile = 1;
#else
                status = api->seal(context);
#endif
            }
        }
        int ready = status == NCR_OK;
        int32_t result = INT32_C(0x67543210);
        if (ready) {
            uint32_t count = strcmp(input, "-") != 0;
            NCR_Handle target = UINT64_MAX;
            operation = "resolve";
            status = api->resolve(context, loaded[1], span(owner), span(method),
                                  span(count ? "i32(i32)" : "i32()"), &target);
            if (status == NCR_OK) {
                REQUIRE(target && target != UINT64_MAX);
                int32_t arg = count ? (int32_t)strtol(input, NULL, 10) : 0;
                operation = "invoke";
                status = api->invoke_i32(context, target, count ? &arg : NULL, count, &result);
                REQUIRE(status == NCR_OK || result == INT32_C(0x67543210));
            } else {
                REQUIRE(target == UINT64_MAX);
            }
        }
        printf("%s::%s\t%s\t", owner, method, input);
        int reusable = record(operation, status, result, argc, argv, loaded);
        REQUIRE(fflush(stdout) == 0);
        if (context && (!ready || !reusable)) {
#if defined(NOVA_PROFILE_R9_C2)
            if (sealed_profile) r9_close_context(context, 1);
            else REQUIRE(base->close(context) == NCR_OK);
#else
            REQUIRE(base->close(context) == NCR_OK);
#endif
            context = 0;
            sealed_profile = 0;
        }
    }
    REQUIRE(feof(stdin) && !ferror(stdin));
    if (context) {
#if defined(NOVA_PROFILE_R9_C2)
        if (sealed_profile) r9_close_context(context, 0);
        else REQUIRE(base->close(context) == NCR_OK);
#else
        REQUIRE(base->close(context) == NCR_OK);
#endif
    }
    return 0;
}
