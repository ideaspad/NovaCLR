/* Installed SDK only. Each process tests a single method with repeated inputs. */
#include <novaclr/api.h>

#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef NOVA_FIXTURE_DLL
#define NOVA_FIXTURE_DLL "Novel.dll"
#endif
#ifndef NOVA_FIXTURE_TYPE
#define NOVA_FIXTURE_TYPE "Unrelated.Exercises"
#endif

static const NCR_Api *base;
static const NCR_ApiR3 *api;
#if defined(NOVA_PROFILE_R9_C2)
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
#endif

static void failed(int line, const char *expression) {
    fprintf(stderr, "novel.c:%d: %s\n", line, expression);
    if (api) {
        NCR_FailureInfo info;
        uint8_t reason[512];
        uint32_t needed = 0;
        if (api->base.failure_info(NCR_FAILURE_VERSION, &info, sizeof(info), &needed) == NCR_OK) {
            fprintf(stderr, "status=%" PRId32 " stage=%" PRIu32 " effects=%" PRIu32
                    " token=%08" PRIx32 " il=%08" PRIx32 " file=%08" PRIx32 " steps=%" PRIu64 "\n",
                    info.status, info.stage, info.effects, info.token, info.il_offset, info.file_offset, info.steps);
        }
        if (base->diagnostic(reason, sizeof(reason), &needed) == NCR_OK)
            fprintf(stderr, "%s\n", (const char *)reason);
    }
    exit(EXIT_FAILURE);
}

#define CHECK(expr) do { if (!(expr)) failed(__LINE__, #expr); } while (0)

static NCR_Bytes text(const char *s) {
    NCR_Bytes view = {(const uint8_t *)s, (uint32_t)strlen(s)};
    return view;
}

static NCR_Handle load(NCR_Handle context, const char *file, int framework) {
    FILE *stream = NULL;
    CHECK(fopen_s(&stream, file, "rb") == 0 && stream);
    CHECK(fseek(stream, 0, SEEK_END) == 0);
    long size = ftell(stream);
    CHECK(size > 0 && fseek(stream, 0, SEEK_SET) == 0);
    uint8_t *data = (uint8_t *)malloc((size_t)size);
    CHECK(data && fread(data, 1, (size_t)size, stream) == (size_t)size);
    CHECK(fclose(stream) == 0);
    const NCR_Bytes pe = {data, (uint32_t)size};
    NCR_Handle image = 0;
    NCR_Status status = framework ? api->load_framework(context, pe, &image)
                                  : api->base.load(context, pe, &image);
    free(data);
    fprintf(stderr, "load %s framework=%d status=%" PRId32 "\n", file, framework, status);
    CHECK(status == NCR_OK && image != 0);
    return image;
}

int main(int argc, char **argv) {
    CHECK(argc >= 3);
#if defined(NOVA_PROFILE_R9_C2)
    CHECK(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR9), &base) == NCR_OK);
    CHECK(base && base->major == NCR_API_MAJOR && base->size >= sizeof(NCR_ApiR9));
    api_r9 = (const NCR_ApiR9 *)base;
    api = &api_r9->base.base.base.base;
#else
    CHECK(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR3), &base) == NCR_OK);
    CHECK(base && base->major == NCR_API_MAJOR && base->size >= sizeof(NCR_ApiR3));
    api = (const NCR_ApiR3 *)base;
#endif
    NCR_Handle context = 0;
    CHECK(base->create(&context) == NCR_OK && context);
    NCR_Handle image = load(context, NOVA_FIXTURE_DLL, 0);
    load(context, "System.Private.CoreLib.dll", 1);
    load(context, "System.Runtime.dll", 1);
    load(context, "System.Collections.dll", 1);
#if defined(NOVA_PROFILE_R9_C2)
    {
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
        CHECK(api_r9->seal_profile(context, &profile, &tracing) == NCR_OK);
    }
#else
    CHECK(api->base.seal(context) == NCR_OK);
#endif
    NCR_Handle method = 0;
    CHECK(api->base.resolve(context, image, text(NOVA_FIXTURE_TYPE), text(argv[1]),
                            text("i32(i32)"), &method) == NCR_OK && method);
    puts("method,input,result");
    for (int i = 2; i < argc; ++i) {
        char *end = NULL;
        errno = 0;
        long long parsed = strtoll(argv[i], &end, 10);
        CHECK(!errno && end != argv[i] && !*end && parsed >= INT32_MIN && parsed <= INT32_MAX);
        int32_t input = (int32_t)parsed;
        int32_t result = INT32_C(0x5781F514);
        fprintf(stderr, "invoke %s(%" PRId32 ")\n", argv[1], input);
        CHECK(api->base.invoke_i32(context, method, &input, 1, &result) == NCR_OK);
        printf("%s,%" PRId32 ",%" PRId32 "\n", argv[1], input, result);
    }
#if defined(NOVA_PROFILE_R9_C2)
    {
        const NCR_ApiR7 *r7 = &api_r9->base.base;
        CHECK(r7->request_close(context) == NCR_OK);
        int closed = 0;
        for (int i = 0; i < 1024; ++i) {
            NCR_AsyncProgress progress = {0};
            NCR_CloseReport report = {0};
            uint32_t needed = 0;
            CHECK(r7->advance(context, &progress, &report, (uint32_t)sizeof(report), &needed) == NCR_OK);
            if (progress.event == NCR_EVENT_CLOSED) {
                CHECK(needed == (uint32_t)sizeof(report) && report.context == context &&
                      report.reserved[0] == 0 && report.reserved[1] == 0);
                CHECK(report.status == NCR_OK);
                closed = 1;
                break;
            }
            CHECK(progress.event == NCR_EVENT_PENDING || progress.event == NCR_EVENT_RELEASED);
        }
        CHECK(closed);
    }
#else
    CHECK(base->close(context) == NCR_OK);
#endif
    return EXIT_SUCCESS;
}
