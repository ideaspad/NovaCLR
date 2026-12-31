/* External C11 consumer verifying Wasm32 NCR_ApiR9 layout and seal_profile refusal. */
#include <novaclr/api.h>

#include <stddef.h>
#include <stdint.h>

_Static_assert(sizeof(void *) == 4 && _Alignof(uint64_t) == 8, "Wasm32 ILP32 target");
_Static_assert(sizeof(NCR_Api) == 20 && sizeof(NCR_ApiR1) == 40 && sizeof(NCR_ApiR3) == 44,
               "Wasm32 R0..R3 prefixes");
_Static_assert(sizeof(NCR_ApiR6) == 48 && sizeof(NCR_ApiR7) == 64 && sizeof(NCR_ApiR8) == 76,
               "Wasm32 R6..R8 prefixes");
_Static_assert(sizeof(NCR_Bytes) == 8 && sizeof(NCR_FailureInfo) == 80 &&
               sizeof(NCR_Callback) == 24, "Wasm32 R1..R8 auxiliary layouts");

_Static_assert(sizeof(NCR_ApiR9) == 80 && _Alignof(NCR_ApiR9) == 4, "Wasm32 R9 table size");
_Static_assert(offsetof(NCR_ApiR9, base) == 0 && offsetof(NCR_ApiR9, seal_profile) == 76,
               "Wasm32 R9 tail offset");
_Static_assert(sizeof(NCR_Profile) == 32 && _Alignof(NCR_Profile) == 8, "R9 profile layout");
_Static_assert(offsetof(NCR_Profile, version) == 0 && offsetof(NCR_Profile, size) == 4 &&
               offsetof(NCR_Profile, capabilities) == 8 &&
               offsetof(NCR_Profile, max_tickets_per_wait) == 12 &&
               offsetof(NCR_Profile, max_worker_steps) == 16 &&
               offsetof(NCR_Profile, max_resources) == 24 &&
               offsetof(NCR_Profile, reserved) == 28, "R9 profile offsets");
_Static_assert(sizeof(NCR_TraceEvent) == 96 && _Alignof(NCR_TraceEvent) == 8, "R9 event layout");
_Static_assert(offsetof(NCR_TraceEvent, scalar_args) == 24 &&
               offsetof(NCR_TraceEvent, arg_kinds) == 88, "R9 event offsets");
_Static_assert(sizeof(NCR_TracingHostGate) == 28 && _Alignof(NCR_TracingHostGate) == 4,
               "Wasm32 R9 host gate layout");
_Static_assert(offsetof(NCR_TracingHostGate, runtime_context) == 8 &&
               offsetof(NCR_TracingHostGate, confirm_quiescent) == 24,
               "Wasm32 R9 host gate offsets");
_Static_assert(sizeof(NCR_TracingProvider) == 52 && _Alignof(NCR_TracingProvider) == 4,
               "Wasm32 R9 tracing provider layout");
_Static_assert(offsetof(NCR_TracingProvider, user) == 24 &&
               offsetof(NCR_TracingProvider, write_event) == 48,
               "Wasm32 R9 tracing provider offsets");

#define REQUIRE(check) do { if (!(check)) return __LINE__; } while (0)
#define TEXT(s) ((NCR_Bytes){(const uint8_t *)(s), sizeof(s) - 1})

static NCR_Status NCR_CALL trap_register(void *user, uint32_t provider_kind,
                                         const uint8_t *guid, const uint8_t *name,
                                         uint32_t name_size, const NCR_TracingHostGate *gate,
                                         uint64_t registration_id, uint64_t *native_handle) {
    (void)provider_kind;
    (void)guid;
    (void)name;
    (void)name_size;
    (void)gate;
    (void)registration_id;
    (void)native_handle;
    ++(*(uint32_t *)user);
    return NCR_INTERNAL_ERROR;
}

static NCR_Status NCR_CALL trap_set_metadata(void *user, uint64_t native_handle,
                                             uint32_t info_class, const uint8_t *data,
                                             uint32_t data_size) {
    (void)native_handle;
    (void)info_class;
    (void)data;
    (void)data_size;
    ++(*(uint32_t *)user);
    return NCR_INTERNAL_ERROR;
}

static void NCR_CALL trap_revoke(void *user, uint64_t native_handle, uint32_t release_reason) {
    (void)native_handle;
    (void)release_reason;
    ++(*(uint32_t *)user);
}

static NCR_Status NCR_CALL trap_poll_quiescent(void *user, uint64_t native_handle,
                                               uint32_t *quiescent) {
    (void)native_handle;
    (void)quiescent;
    ++(*(uint32_t *)user);
    return NCR_INTERNAL_ERROR;
}

static NCR_Status NCR_CALL trap_release(void *user, uint64_t native_handle,
                                        uint32_t release_reason, uint32_t *outcome) {
    (void)native_handle;
    (void)release_reason;
    (void)outcome;
    ++(*(uint32_t *)user);
    return NCR_INTERNAL_ERROR;
}

static NCR_Status NCR_CALL trap_write_event(void *user, uint64_t native_handle,
                                            const NCR_TraceEvent *event, const uint8_t *payload,
                                            uint32_t payload_size) {
    (void)native_handle;
    (void)event;
    (void)payload;
    (void)payload_size;
    ++(*(uint32_t *)user);
    return NCR_INTERNAL_ERROR;
}

static int check_seal_failure(const NCR_ApiR1 *sync, NCR_Status expected_status,
                              NCR_Handle expected_context, int expect_admitted) {
    NCR_FailureInfo info;
    uint32_t needed = 0;
    REQUIRE(sync->failure_info(NCR_FAILURE_VERSION, &info, sizeof(info), &needed) == NCR_OK);
    REQUIRE(needed == sizeof(info) && info.stage == NCR_STAGE_SEAL);
    REQUIRE(info.status == expected_status && info.context == expected_context);
    REQUIRE(info.steps == 0 && info.effects == 0);
    if (expect_admitted) {
        REQUIRE(info.health == NCR_HEALTH_HEALTHY &&
                info.disposition == NCR_DISPOSITION_CONTINUE);
    } else {
        REQUIRE(info.health == NCR_HEALTH_UNKNOWN &&
                info.disposition == NCR_DISPOSITION_UNKNOWN);
    }
    return 0;
}

static NCR_Profile make_profile(uint32_t capabilities) {
    NCR_Profile profile = {0};
    profile.version = NCR_PROFILE_VERSION;
    profile.size = sizeof(NCR_Profile);
    profile.capabilities = capabilities;
    return profile;
}

static NCR_TracingProvider make_provider(uint32_t *hook_calls, uint32_t quiescence_mode) {
    NCR_TracingProvider provider = {0};
    provider.version = NCR_TRACING_PROVIDER_VERSION;
    provider.size = sizeof(NCR_TracingProvider);
    provider.quiescence_mode = quiescence_mode;
    provider.provider_mask = NCR_TRACE_PROVIDER_ETW;
    provider.user = hook_calls;
    provider.register_source = trap_register;
    provider.set_metadata = trap_set_metadata;
    provider.revoke_source = trap_revoke;
    provider.poll_quiescent = quiescence_mode == NCR_TRACE_QUIESCENCE_EXTERNAL
                                  ? trap_poll_quiescent
                                  : NULL;
    provider.release_source = trap_release;
    provider.write_event = trap_write_event;
    return provider;
}

int check_profile_unsupported(const uint8_t *image, uint32_t size) {
    const NCR_Api *api = NULL;
    REQUIRE(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR9), &api) == NCR_OK);
    REQUIRE(api && api->size == sizeof(NCR_ApiR9) && api->major == NCR_API_MAJOR);
    const NCR_Api *oversized = api;
    REQUIRE(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR9) + 1, &oversized) == NCR_VERSION_MISMATCH);
    REQUIRE(oversized == api);

    const NCR_ApiR9 *r9 = (const NCR_ApiR9 *)api;
    const NCR_ApiR1 *sync = &r9->base.base.base.base.base;
    REQUIRE(r9->seal_profile != NULL);

    uint32_t hook_calls = 0;
    const NCR_Profile lifetime = make_profile(NCR_CAP_RUNTIME_LIFETIME);
    const NCR_Profile tracing_caps =
        make_profile(NCR_CAP_RUNTIME_LIFETIME | NCR_CAP_PLATFORM_EVENT_TRACING);
    const NCR_Profile unknown_caps = make_profile(UINT32_C(1) << 31);
    const NCR_TracingProvider local_provider =
        make_provider(&hook_calls, NCR_TRACE_QUIESCENCE_LOCAL);
    const NCR_TracingProvider external_provider =
        make_provider(&hook_calls, NCR_TRACE_QUIESCENCE_EXTERNAL);

    NCR_Handle context = 0, assembly = 0, method = 0;
    REQUIRE(api->create(&context) == NCR_OK && context != 0);

    /* Step 1 pre-admission structural checks. */
    REQUIRE(r9->seal_profile(context, NULL, NULL) == NCR_BAD_ARGUMENT);
    REQUIRE(check_seal_failure(sync, NCR_BAD_ARGUMENT, context, 0) == 0);

    NCR_Profile bad = lifetime;
    bad.version = NCR_PROFILE_VERSION + 1;
    REQUIRE(r9->seal_profile(context, &bad, NULL) == NCR_VERSION_MISMATCH);
    REQUIRE(check_seal_failure(sync, NCR_VERSION_MISMATCH, context, 0) == 0);

    bad = lifetime;
    bad.size = sizeof(NCR_Profile) - 4;
    REQUIRE(r9->seal_profile(context, &bad, NULL) == NCR_BAD_ARGUMENT);
    REQUIRE(check_seal_failure(sync, NCR_BAD_ARGUMENT, context, 0) == 0);

    bad = lifetime;
    bad.reserved = 1;
    REQUIRE(r9->seal_profile(context, &bad, NULL) == NCR_BAD_ARGUMENT);
    REQUIRE(check_seal_failure(sync, NCR_BAD_ARGUMENT, context, 0) == 0);

    bad = make_profile(0);
    REQUIRE(r9->seal_profile(context, &bad, NULL) == NCR_BAD_ARGUMENT);
    REQUIRE(check_seal_failure(sync, NCR_BAD_ARGUMENT, context, 0) == 0);

    bad = make_profile(NCR_CAP_PLATFORM_EVENT_TRACING);
    REQUIRE(r9->seal_profile(context, &bad, &local_provider) == NCR_BAD_ARGUMENT);
    REQUIRE(check_seal_failure(sync, NCR_BAD_ARGUMENT, context, 0) == 0);

    bad = lifetime;
    bad.max_resources = 1;
    REQUIRE(r9->seal_profile(context, &bad, NULL) == NCR_BAD_ARGUMENT);
    REQUIRE(r9->seal_profile(context, &lifetime, &local_provider) == NCR_BAD_ARGUMENT);
    REQUIRE(r9->seal_profile(context, &tracing_caps, NULL) == NCR_BAD_ARGUMENT);

    NCR_TracingProvider bad_provider = external_provider;
    bad_provider.version = NCR_TRACING_PROVIDER_VERSION + 1;
    REQUIRE(r9->seal_profile(context, &tracing_caps, &bad_provider) == NCR_VERSION_MISMATCH);
    bad_provider = external_provider;
    bad_provider.poll_quiescent = NULL;
    REQUIRE(r9->seal_profile(context, &tracing_caps, &bad_provider) == NCR_BAD_ARGUMENT);

    bad = lifetime;
    bad.max_tickets_per_wait = 65537;
    REQUIRE(r9->seal_profile(context, &bad, NULL) == NCR_BAD_ARGUMENT);
    bad = lifetime;
    bad.max_worker_steps = UINT64_C(100000001);
    REQUIRE(r9->seal_profile(context, &bad, NULL) == NCR_BAD_ARGUMENT);
    bad = tracing_caps;
    bad.max_resources = 1025;
    REQUIRE(r9->seal_profile(context, &bad, &local_provider) == NCR_BAD_ARGUMENT);

    /* Step 2 handle check & Step 3 empty catalog checks (incl. deferred unknown cap). */
    REQUIRE(r9->seal_profile(0, &lifetime, NULL) == NCR_BAD_ARGUMENT);
    REQUIRE(check_seal_failure(sync, NCR_BAD_ARGUMENT, 0, 0) == 0);
    REQUIRE(r9->seal_profile(context, &lifetime, NULL) == NCR_WRONG_STATE);
    REQUIRE(check_seal_failure(sync, NCR_WRONG_STATE, context, 1) == 0);
    REQUIRE(r9->seal_profile(context, &unknown_caps, NULL) == NCR_WRONG_STATE);
    REQUIRE(check_seal_failure(sync, NCR_WRONG_STATE, context, 1) == 0);

    /* Step 4 Wasm32 target refusal on populated open catalog: must stay open & healthy. */
    const NCR_Bytes pe = {image, size};
    REQUIRE(sync->load(context, pe, &assembly) == NCR_OK && assembly != 0);

    REQUIRE(r9->seal_profile(context, &lifetime, NULL) == NCR_UNSUPPORTED);
    REQUIRE(check_seal_failure(sync, NCR_UNSUPPORTED, context, 1) == 0);

    REQUIRE(r9->seal_profile(context, &tracing_caps, &local_provider) == NCR_UNSUPPORTED);
    REQUIRE(check_seal_failure(sync, NCR_UNSUPPORTED, context, 1) == 0);

    REQUIRE(r9->seal_profile(context, &tracing_caps, &external_provider) == NCR_UNSUPPORTED);
    REQUIRE(check_seal_failure(sync, NCR_UNSUPPORTED, context, 1) == 0);

    REQUIRE(r9->seal_profile(context, &unknown_caps, NULL) == NCR_UNSUPPORTED);
    REQUIRE(check_seal_failure(sync, NCR_UNSUPPORTED, context, 1) == 0);
    REQUIRE(hook_calls == 0);

    /* Post-refusal recovery: ordinary seal, resolve, invoke_i32 and close succeed cleanly. */
    REQUIRE(sync->seal(context) == NCR_OK);
    REQUIRE(r9->seal_profile(context, &lifetime, NULL) == NCR_WRONG_STATE);
    REQUIRE(check_seal_failure(sync, NCR_WRONG_STATE, context, 1) == 0);
    REQUIRE(r9->seal_profile(context, &unknown_caps, NULL) == NCR_WRONG_STATE);
    REQUIRE(check_seal_failure(sync, NCR_WRONG_STATE, context, 1) == 0);

    REQUIRE(sync->resolve(context, assembly, TEXT("Nova.Tests.KernelCases"), TEXT("Clamp"),
                          TEXT("i32(i32)"), &method) == NCR_OK);
    const int32_t input = 11;
    int32_t result = 0;
    REQUIRE(sync->invoke_i32(context, method, &input, 1, &result) == NCR_OK && result == 10);
    REQUIRE(api->close(context) == NCR_OK);

    /* Retired context must still report NCR_STALE_HANDLE. */
    REQUIRE(r9->seal_profile(context, &lifetime, NULL) == NCR_STALE_HANDLE);
    REQUIRE(check_seal_failure(sync, NCR_STALE_HANDLE, context, 0) == 0);
    REQUIRE(hook_calls == 0);
    return 0;
}
