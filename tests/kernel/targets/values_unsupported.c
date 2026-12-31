/* External C11 consumer verifying Wasm32 NCR_ApiR8 layout and value-API refusal. */
#include <novaclr/api.h>

#include <stddef.h>
#include <stdint.h>

_Static_assert(sizeof(void *) == 4 && _Alignof(uint64_t) == 8, "Wasm32 ILP32 target");
_Static_assert(sizeof(NCR_Api) == 20 && sizeof(NCR_ApiR1) == 40 && sizeof(NCR_ApiR3) == 44,
               "Wasm32 R0..R3 prefixes");
_Static_assert(sizeof(NCR_ApiR6) == 48 && sizeof(NCR_ApiR7) == 64 && sizeof(NCR_ApiR8) == 76,
               "Wasm32 R6..R8 prefixes");
_Static_assert(sizeof(NCR_Handle) == 8 && _Alignof(NCR_Handle) == 8, "Wasm32 handle layout");
_Static_assert(_Alignof(NCR_ApiR8) == 4 && offsetof(NCR_ApiR8, base) == 0 &&
               offsetof(NCR_ApiR8, resolve_values) == 64 &&
               offsetof(NCR_ApiR8, invoke_values) == 68 &&
               offsetof(NCR_ApiR8, release_ref) == 72, "Wasm32 R8 table offsets");
_Static_assert(sizeof(NCR_Value) == 16 && _Alignof(NCR_Value) == 8 &&
               offsetof(NCR_Value, kind) == 0 && offsetof(NCR_Value, reserved) == 4 &&
               offsetof(NCR_Value, bits) == 8, "R8 value wire layout");
_Static_assert(sizeof(NCR_Callback) == 24 && _Alignof(NCR_Callback) == 8 &&
               offsetof(NCR_Callback, image) == 0 && offsetof(NCR_Callback, token) == 8 &&
               offsetof(NCR_Callback, reserved) == 12 && offsetof(NCR_Callback, invoke) == 16 &&
               offsetof(NCR_Callback, user) == 20, "Wasm32 R8 callback layout");
_Static_assert(NCR_VALUE_I32 == 1 && NCR_VALUE_I64 == 2 && NCR_VALUE_F32 == 3 &&
               NCR_VALUE_F64 == 4 && NCR_VALUE_OBJECT == 5, "R8 value kinds");
_Static_assert(NCR_CALLBACK_FAILED == 13 && NCR_STAGE_RELEASE_REF == 13, "R8 codes");

#define REQUIRE(check) do { if (!(check)) return __LINE__; } while (0)
#define TEXT(s) ((NCR_Bytes){(const uint8_t *)(s), sizeof(s) - 1})

static NCR_Status NCR_CALL trap_callback(void *user, int32_t input, int32_t *output) {
    (void)input;
    (void)output;
    ++(*(uint32_t *)user);
    return NCR_INTERNAL_ERROR;
}

static int check_failure(const NCR_ApiR1 *sync, NCR_Status expected_status,
                         uint32_t expected_stage, NCR_Handle expected_context,
                         int expect_admitted) {
    NCR_FailureInfo info;
    uint32_t needed = 0;
    REQUIRE(sync->failure_info(NCR_FAILURE_VERSION, &info, sizeof(info), &needed) == NCR_OK);
    REQUIRE(needed == sizeof(info) && info.stage == expected_stage);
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

static int value_equal(NCR_Value a, NCR_Value b) {
    return a.kind == b.kind && a.reserved == b.reserved && a.bits == b.bits;
}

int check_values_unsupported(const uint8_t *image, uint32_t size) {
    const NCR_Api *api = NULL;
    REQUIRE(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR8), &api) == NCR_OK);
    REQUIRE(api && api->size >= sizeof(NCR_ApiR8) && api->major == NCR_API_MAJOR);
    const NCR_Api *oversized = api;
    REQUIRE(ncr_query(NCR_API_MAJOR, UINT32_MAX, &oversized) == NCR_VERSION_MISMATCH);
    REQUIRE(oversized == api);

    const NCR_ApiR8 *r8 = (const NCR_ApiR8 *)api;
    const NCR_ApiR1 *sync = &r8->base.base.base.base;
    REQUIRE(r8->resolve_values != NULL && r8->invoke_values != NULL && r8->release_ref != NULL);

    NCR_Handle context = 0, assembly = 0, r1_method = 0;
    REQUIRE(api->create(&context) == NCR_OK && context != 0);

    const NCR_Handle handle_sentinel = UINT64_C(0x55aacc3311223344);
    const NCR_Value value_sentinel = {UINT32_C(0xdeadbeef), UINT32_C(0x13579bdf),
                                      UINT64_C(0x0123456789abcdef)};
    const NCR_Value arg_i32 = {NCR_VALUE_I32, 0, 11};
    uint32_t callback_calls = 0;

    /* Pre-admission structural checks on R8 entry points. */
    NCR_Handle out_method = handle_sentinel;
    REQUIRE(r8->resolve_values(context, 0, TEXT("T"), TEXT("M"), TEXT("i32(i32)"), NULL) ==
            NCR_BAD_ARGUMENT);
    REQUIRE(check_failure(sync, NCR_BAD_ARGUMENT, NCR_STAGE_RESOLVE, context, 0) == 0);

    REQUIRE(r8->resolve_values(context, 0, (NCR_Bytes){NULL, 0}, TEXT("M"), TEXT("i32(i32)"),
                               &out_method) == NCR_BAD_ARGUMENT);
    REQUIRE(out_method == handle_sentinel);
    REQUIRE(check_failure(sync, NCR_BAD_ARGUMENT, NCR_STAGE_RESOLVE, context, 0) == 0);

    NCR_Value out_value = value_sentinel;
    NCR_Handle out_exc = handle_sentinel;
    REQUIRE(r8->invoke_values(context, 0, &arg_i32, 1, NULL, NULL, &out_exc) == NCR_BAD_ARGUMENT);
    REQUIRE(out_exc == handle_sentinel);
    REQUIRE(check_failure(sync, NCR_BAD_ARGUMENT, NCR_STAGE_INVOKE, context, 0) == 0);

    REQUIRE(r8->invoke_values(context, 0, NULL, 1, NULL, &out_value, &out_exc) ==
            NCR_BAD_ARGUMENT);
    REQUIRE(value_equal(out_value, value_sentinel) && out_exc == handle_sentinel);
    REQUIRE(check_failure(sync, NCR_BAD_ARGUMENT, NCR_STAGE_INVOKE, context, 0) == 0);

    REQUIRE(r8->invoke_values(context, 0, &arg_i32, 1024, NULL, &out_value, &out_exc) ==
            NCR_BAD_ARGUMENT);
    REQUIRE(value_equal(out_value, value_sentinel) && out_exc == handle_sentinel);

    /* Overlapping result and exception outputs must be rejected without writing either. */
    REQUIRE(r8->invoke_values(context, 0, &arg_i32, 1, NULL, &out_value,
                              (NCR_Handle *)(void *)&out_value) == NCR_BAD_ARGUMENT);
    REQUIRE(value_equal(out_value, value_sentinel));
    REQUIRE(check_failure(sync, NCR_BAD_ARGUMENT, NCR_STAGE_INVOKE, context, 0) == 0);

    /* Invalid callback descriptors must fail pre-admission without invoking callback. */
    NCR_Callback bad_cb = {1, 0x06000001u, 0, NULL, &callback_calls};
    REQUIRE(r8->invoke_values(context, 0, &arg_i32, 1, &bad_cb, &out_value, &out_exc) ==
            NCR_BAD_ARGUMENT);
    bad_cb.invoke = trap_callback;
    bad_cb.reserved = 1;
    REQUIRE(r8->invoke_values(context, 0, &arg_i32, 1, &bad_cb, &out_value, &out_exc) ==
            NCR_BAD_ARGUMENT);
    bad_cb.reserved = 0;
    bad_cb.image = 0;
    REQUIRE(r8->invoke_values(context, 0, &arg_i32, 1, &bad_cb, &out_value, &out_exc) ==
            NCR_BAD_ARGUMENT);
    bad_cb.image = 1;
    bad_cb.token = 0;
    REQUIRE(r8->invoke_values(context, 0, &arg_i32, 1, &bad_cb, &out_value, &out_exc) ==
            NCR_BAD_ARGUMENT);
    REQUIRE(value_equal(out_value, value_sentinel) && out_exc == handle_sentinel);
    REQUIRE(callback_calls == 0);

    /* Unsealed catalog state checks. */
    REQUIRE(r8->release_ref(context, 0) == NCR_WRONG_STATE);
    REQUIRE(check_failure(sync, NCR_WRONG_STATE, NCR_STAGE_RELEASE_REF, context, 1) == 0);

    const NCR_Bytes pe = {image, size};
    REQUIRE(sync->load(context, pe, &assembly) == NCR_OK && assembly != 0);

    out_method = handle_sentinel;
    REQUIRE(r8->resolve_values(context, assembly, TEXT("Nova.Tests.KernelCases"), TEXT("Clamp"),
                               TEXT("i32(i32)"), &out_method) == NCR_WRONG_STATE);
    REQUIRE(out_method == handle_sentinel);
    REQUIRE(check_failure(sync, NCR_WRONG_STATE, NCR_STAGE_RESOLVE, context, 1) == 0);

    REQUIRE(r8->release_ref(context, 0) == NCR_WRONG_STATE);
    REQUIRE(check_failure(sync, NCR_WRONG_STATE, NCR_STAGE_RELEASE_REF, context, 1) == 0);

    /* Sealed ordinary Wasm32 catalog has no managed framework domain:
     * resolve_values must refuse with NCR_UNSUPPORTED and release_ref with NCR_WRONG_STATE. */
    REQUIRE(sync->seal(context) == NCR_OK);

    const NCR_Bytes signatures[] = {
        TEXT("i32(i32)"),
        TEXT("i64(i64)"),
        TEXT("f32(f32)"),
        TEXT("f64(f64)"),
        TEXT("object(object)")
    };
    for (size_t i = 0; i < sizeof(signatures) / sizeof(signatures[0]); ++i) {
        out_method = handle_sentinel;
        REQUIRE(r8->resolve_values(context, assembly, TEXT("Nova.Tests.KernelCases"),
                                   TEXT("Clamp"), signatures[i], &out_method) == NCR_UNSUPPORTED);
        REQUIRE(out_method == handle_sentinel);
        REQUIRE(check_failure(sync, NCR_UNSUPPORTED, NCR_STAGE_RESOLVE, context, 1) == 0);
        NCR_FailureInfo info;
        uint32_t needed = 0;
        REQUIRE(sync->failure_info(NCR_FAILURE_VERSION, &info, sizeof(info), &needed) == NCR_OK);
        REQUIRE(info.image == assembly);
    }

    REQUIRE(r8->release_ref(context, 0) == NCR_WRONG_STATE);
    REQUIRE(check_failure(sync, NCR_WRONG_STATE, NCR_STAGE_RELEASE_REF, context, 1) == 0);
    REQUIRE(r8->release_ref(context, (UINT64_C(5) << 56) | 1u) == NCR_WRONG_STATE);
    REQUIRE(check_failure(sync, NCR_WRONG_STATE, NCR_STAGE_RELEASE_REF, context, 1) == 0);

    /* Resolve an ordinary R1 method handle and verify invoke_values rejects it and other
     * invalid/stale handles without mutating outputs or invoking host callbacks. */
    REQUIRE(sync->resolve(context, assembly, TEXT("Nova.Tests.KernelCases"), TEXT("Clamp"),
                          TEXT("i32(i32)"), &r1_method) == NCR_OK && r1_method != 0);

    const NCR_Callback trap_cb = {assembly, 0x06000001u, 0, trap_callback, &callback_calls};
    out_value = value_sentinel;
    out_exc = handle_sentinel;
    REQUIRE(r8->invoke_values(context, r1_method, &arg_i32, 1, NULL, &out_value, &out_exc) ==
            NCR_BAD_ARGUMENT);
    REQUIRE(value_equal(out_value, value_sentinel) && out_exc == handle_sentinel);
    REQUIRE(check_failure(sync, NCR_BAD_ARGUMENT, NCR_STAGE_INVOKE, context, 1) == 0);

    REQUIRE(r8->invoke_values(context, r1_method, &arg_i32, 1, &trap_cb, &out_value, &out_exc) ==
            NCR_BAD_ARGUMENT);
    REQUIRE(value_equal(out_value, value_sentinel) && out_exc == handle_sentinel);
    REQUIRE(callback_calls == 0);

    REQUIRE(r8->invoke_values(context, 0, &arg_i32, 1, NULL, &out_value, &out_exc) ==
            NCR_BAD_ARGUMENT);
    REQUIRE(value_equal(out_value, value_sentinel) && out_exc == handle_sentinel);
    REQUIRE(check_failure(sync, NCR_BAD_ARGUMENT, NCR_STAGE_INVOKE, context, 1) == 0);

    REQUIRE(r8->invoke_values(context, (UINT64_C(6) << 56) | 99u, &arg_i32, 1, NULL,
                              &out_value, &out_exc) == NCR_STALE_HANDLE);
    REQUIRE(value_equal(out_value, value_sentinel) && out_exc == handle_sentinel);
    REQUIRE(check_failure(sync, NCR_STALE_HANDLE, NCR_STAGE_INVOKE, context, 1) == 0);

    /* Post-refusal recovery: ordinary invoke_i32 and close succeed cleanly. */
    const int32_t input = 11;
    int32_t result = 0;
    REQUIRE(sync->invoke_i32(context, r1_method, &input, 1, &result) == NCR_OK && result == 10);
    REQUIRE(api->close(context) == NCR_OK);

    /* Retired context must report NCR_STALE_HANDLE across all three R8 entry points. */
    out_method = handle_sentinel;
    REQUIRE(r8->resolve_values(context, assembly, TEXT("Nova.Tests.KernelCases"), TEXT("Clamp"),
                               TEXT("i32(i32)"), &out_method) == NCR_STALE_HANDLE);
    REQUIRE(out_method == handle_sentinel);
    REQUIRE(check_failure(sync, NCR_STALE_HANDLE, NCR_STAGE_RESOLVE, context, 0) == 0);

    out_value = value_sentinel;
    out_exc = handle_sentinel;
    REQUIRE(r8->invoke_values(context, r1_method, &arg_i32, 1, &trap_cb, &out_value, &out_exc) ==
            NCR_STALE_HANDLE);
    REQUIRE(value_equal(out_value, value_sentinel) && out_exc == handle_sentinel);
    REQUIRE(check_failure(sync, NCR_STALE_HANDLE, NCR_STAGE_INVOKE, context, 0) == 0);

    REQUIRE(r8->release_ref(context, 1) == NCR_STALE_HANDLE);
    REQUIRE(check_failure(sync, NCR_STALE_HANDLE, NCR_STAGE_RELEASE_REF, context, 0) == 0);
    REQUIRE(callback_calls == 0);
    return 0;
}
