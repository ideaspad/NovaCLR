/* Compile using only the installed public header and archive (C11 and C++17). */
#include <novaclr/api.h>

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __cplusplus
#define CHECK_LAYOUT static_assert
#else
#define CHECK_LAYOUT _Static_assert
#endif

CHECK_LAYOUT(NCR_API_MAJOR == 1, "major");
CHECK_LAYOUT(offsetof(NCR_ApiR9, base) == 0, "R8 prefix");
CHECK_LAYOUT(offsetof(NCR_ApiR9, seal_profile) == sizeof(NCR_ApiR8), "R9 tail");
CHECK_LAYOUT(sizeof(NCR_ApiR9) == (sizeof(void *) == 8 ? 152 : 80), "R9 table size");
CHECK_LAYOUT(sizeof(NCR_Profile) == 32 && offsetof(NCR_Profile, max_worker_steps) == 16 &&
             offsetof(NCR_Profile, reserved) == 28, "NCR_Profile layout");
CHECK_LAYOUT(sizeof(NCR_TraceEvent) == 96 && offsetof(NCR_TraceEvent, scalar_args) == 24 &&
             offsetof(NCR_TraceEvent, arg_kinds) == 88, "NCR_TraceEvent layout");
CHECK_LAYOUT(sizeof(NCR_TracingHostGate) == 8 + 5 * sizeof(void *), "NCR_TracingHostGate layout");
CHECK_LAYOUT(sizeof(NCR_TracingProvider) == 24 + 7 * sizeof(void *), "NCR_TracingProvider layout");

static const NCR_ApiR1 *g_r1;

static void fail_at(int line, const char *expr) {
    fprintf(stderr, "profile/consumer.c:%d %s\n", line, expr);
    if (g_r1) {
        uint8_t text[512];
        uint32_t needed = 0;
        NCR_FailureInfo info;
        if (g_r1->failure_info(NCR_FAILURE_VERSION, &info, sizeof(info), &needed) == NCR_OK &&
            g_r1->base.diagnostic(text, sizeof(text), &needed) == NCR_OK) {
            fprintf(stderr, "status=%d stage=%u token=%08x il=%08x %s\n",
                    info.status, info.stage, info.token, info.il_offset, (const char *)text);
        }
    }
    exit(EXIT_FAILURE);
}

#define CHECK(expr) do { if (!(expr)) fail_at(__LINE__, #expr); } while (0)

static NCR_Bytes to_bytes(const char *text) {
    NCR_Bytes span = {(const uint8_t *)text, (uint32_t)strlen(text)};
    return span;
}

static FILE *open_binary(const char *path) {
    FILE *file = NULL;
#if defined(_MSC_VER)
    if (fopen_s(&file, path, "rb") != 0) {
        return NULL;
    }
#else
    file = fopen(path, "rb");
#endif
    return file;
}

static NCR_Handle load_module(const NCR_ApiR3 *r3, NCR_Handle context, const char *path, int framework) {
    FILE *file = open_binary(path);
    CHECK(file != NULL);
    CHECK(fseek(file, 0, SEEK_END) == 0);
    const long length = ftell(file);
    CHECK(length > 0 && fseek(file, 0, SEEK_SET) == 0);
    uint8_t *data = (uint8_t *)malloc((size_t)length);
    CHECK(data != NULL && fread(data, 1, (size_t)length, file) == (size_t)length);
    CHECK(fclose(file) == 0);
    NCR_Handle image = 0;
    const NCR_Bytes view = {data, (uint32_t)length};
    const NCR_Status status = framework ? r3->load_framework(context, view, &image)
                                        : r3->base.load(context, view, &image);
    memset(data, 0, (size_t)length);
    free(data);
    CHECK(status == NCR_OK && image != 0);
    return image;
}

static NCR_Handle load_framework_dll(const NCR_ApiR3 *r3, NCR_Handle context,
                                     const char *dir, const char *name) {
    char path[1024];
    const int written = snprintf(path, sizeof(path), "%s/%s", dir, name);
    CHECK(written > 0 && (size_t)written < sizeof(path));
    return load_module(r3, context, path, 1);
}

struct TraceSink {
    uint64_t next_handle;
    uint32_t registered;
    uint32_t revoked;
    uint32_t released;
};

static NCR_Status NCR_CALL sink_register(void *user, uint32_t provider_kind, const uint8_t *guid,
                                         const uint8_t *name, uint32_t name_size,
                                         const NCR_TracingHostGate *gate, uint64_t registration_id,
                                         uint64_t *native_handle) {
    struct TraceSink *sink = (struct TraceSink *)user;
    (void)provider_kind;
    (void)guid;
    (void)name;
    (void)name_size;
    (void)gate;
    (void)registration_id;
    if (!sink || !native_handle) {
        return NCR_BAD_ARGUMENT;
    }
    ++sink->registered;
    *native_handle = ++sink->next_handle;
    return NCR_OK;
}

static NCR_Status NCR_CALL sink_set_metadata(void *user, uint64_t native_handle,
                                             uint32_t info_class, const uint8_t *data,
                                             uint32_t data_size) {
    (void)user;
    (void)native_handle;
    (void)info_class;
    (void)data;
    (void)data_size;
    return NCR_OK;
}

static void NCR_CALL sink_revoke(void *user, uint64_t native_handle, uint32_t release_reason) {
    struct TraceSink *sink = (struct TraceSink *)user;
    (void)native_handle;
    (void)release_reason;
    if (sink) {
        ++sink->revoked;
    }
}

static NCR_Status NCR_CALL sink_poll_quiescent(void *user, uint64_t native_handle,
                                               uint32_t *quiescent) {
    (void)user;
    (void)native_handle;
    if (!quiescent) {
        return NCR_BAD_ARGUMENT;
    }
    *quiescent = 1;
    return NCR_OK;
}

static NCR_Status NCR_CALL sink_release(void *user, uint64_t native_handle,
                                        uint32_t release_reason, uint32_t *outcome) {
    struct TraceSink *sink = (struct TraceSink *)user;
    (void)native_handle;
    (void)release_reason;
    if (!outcome) {
        return NCR_BAD_ARGUMENT;
    }
    if (sink) {
        ++sink->released;
    }
    *outcome = NCR_TRACE_OUTCOME_COMPLETED;
    return NCR_OK;
}

static NCR_Status NCR_CALL sink_write_event(void *user, uint64_t native_handle,
                                            const NCR_TraceEvent *event,
                                            const uint8_t *payload, uint32_t payload_size) {
    (void)user;
    (void)native_handle;
    (void)event;
    (void)payload;
    (void)payload_size;
    return NCR_OK;
}

static void drain_profile_context(const NCR_ApiR7 *r7, NCR_Handle context) {
    CHECK(r7->request_close(context) == NCR_OK);
    for (unsigned int i = 0; i < 64; ++i) {
        NCR_AsyncProgress progress;
        NCR_CloseReport report;
        uint32_t needed = 0;
        memset(&progress, 0, sizeof(progress));
        memset(&report, 0, sizeof(report));
        CHECK(r7->advance(context, &progress, &report, sizeof(report), &needed) == NCR_OK);
        if (progress.event == NCR_EVENT_CLOSED) {
            CHECK(needed == sizeof(report));
            CHECK(report.context == context && report.status == NCR_OK);
            CHECK(report.reserved[0] == 0 && report.reserved[1] == 0);
            return;
        }
        CHECK(progress.event == NCR_EVENT_PENDING || progress.event == NCR_EVENT_RELEASED);
    }
    CHECK(0);
}

int main(int argc, char **argv) {
    CHECK(argc == 3);
    const NCR_Api *base = NULL;
    CHECK(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR9), &base) == NCR_OK &&
          base != NULL && base->major == NCR_API_MAJOR && base->size >= sizeof(NCR_ApiR9));
    const NCR_ApiR9 *api9 = (const NCR_ApiR9 *)base;
    const NCR_ApiR8 *api8 = &api9->base;
    const NCR_ApiR7 *api7 = &api8->base;
    const NCR_ApiR6 *api6 = &api7->base;
    const NCR_ApiR3 *api3 = &api6->base;
    const NCR_ApiR1 *api1 = &api3->base;
    g_r1 = api1;

    const uint32_t prefixes[] = {sizeof(NCR_Api), sizeof(NCR_ApiR1), sizeof(NCR_ApiR3),
                                 sizeof(NCR_ApiR6), sizeof(NCR_ApiR7), sizeof(NCR_ApiR8)};
    for (size_t i = 0; i < sizeof(prefixes) / sizeof(prefixes[0]); ++i) {
        const NCR_Api *old = NULL;
        CHECK(ncr_query(NCR_API_MAJOR, prefixes[i], &old) == NCR_OK && old == base);
    }

    /* 1. Negotiating R9 never activates lifetime capabilities on ordinary seal. */
    NCR_Handle context = 0;
    CHECK(base->create(&context) == NCR_OK && context != 0);
    NCR_Handle cases = load_module(api3, context, argv[1], 0);
    CHECK(api1->seal(context) == NCR_OK);
    NCR_Handle clamp = 0;
    CHECK(api1->resolve(context, cases, to_bytes("Nova.Tests.KernelCases"), to_bytes("Clamp"),
                        to_bytes("i32(i32)"), &clamp) == NCR_OK && clamp != 0);
    int32_t arg = 11;
    int32_t result = 0;
    CHECK(api1->invoke_i32(context, clamp, &arg, 1, &result) == NCR_OK && result == 10);
    CHECK(base->close(context) == NCR_OK);

    /* 2. Phase C1 RuntimeLifetime profile: seal_profile + R6 mutual exclusion + drain close. */
    context = 0;
    CHECK(base->create(&context) == NCR_OK && context != 0);
    cases = load_module(api3, context, argv[1], 0);
    load_framework_dll(api3, context, argv[2], "System.Private.CoreLib.dll");
    load_framework_dll(api3, context, argv[2], "System.Runtime.dll");
    load_framework_dll(api3, context, argv[2], "System.Collections.dll");

    NCR_Profile c1_profile = {NCR_PROFILE_VERSION, sizeof(NCR_Profile),
                              NCR_CAP_RUNTIME_LIFETIME, 64, 1000000, 0, 0};
    CHECK(api9->seal_profile(context, &c1_profile, NULL) == NCR_OK);
    CHECK(api6->seal_static(context, 1) == NCR_WRONG_STATE);
    CHECK(base->close(context) == NCR_WRONG_STATE);

    NCR_Handle vclamp = 0;
    CHECK(api8->resolve_values(context, cases, to_bytes("Nova.Tests.KernelCases"),
                               to_bytes("Clamp"), to_bytes("i32(i32)"), &vclamp) == NCR_OK);
    const NCR_Value varg = {NCR_VALUE_I32, 0, 11};
    NCR_Value vout = {0, 0, 0};
    CHECK(api8->invoke_values(context, vclamp, &varg, 1, NULL, &vout, NULL) == NCR_OK &&
          vout.kind == NCR_VALUE_I32 && vout.bits == 10);
    CHECK(api8->release_ref(context, 0) == NCR_BAD_ARGUMENT);
    drain_profile_context(api7, context);

    /* 3. Phase C2 controlled PlatformEventTracing profile with pure-native host sink. */
    struct TraceSink sink = {0, 0, 0, 0};
    NCR_Profile c2_profile = {NCR_PROFILE_VERSION, sizeof(NCR_Profile),
                              NCR_CAP_RUNTIME_LIFETIME | NCR_CAP_PLATFORM_EVENT_TRACING,
                              64, 1000000, 32, 0};
    NCR_TracingProvider provider = {
        NCR_TRACING_PROVIDER_VERSION,
        sizeof(NCR_TracingProvider),
        NCR_TRACE_QUIESCENCE_EXTERNAL,
        4096,
        NCR_TRACE_PROVIDER_ETW,
        0,
        &sink,
        sink_register,
        sink_set_metadata,
        sink_revoke,
        sink_poll_quiescent,
        sink_release,
        sink_write_event
    };
    context = 0;
    CHECK(base->create(&context) == NCR_OK && context != 0);
    cases = load_module(api3, context, argv[1], 0);
    load_framework_dll(api3, context, argv[2], "System.Private.CoreLib.dll");
    load_framework_dll(api3, context, argv[2], "System.Runtime.dll");
    load_framework_dll(api3, context, argv[2], "System.Collections.dll");
    CHECK(api9->seal_profile(context, &c2_profile, &provider) == NCR_OK);
    drain_profile_context(api7, context);
    puts("R9 profile consumer OK");
    return 0;
}
