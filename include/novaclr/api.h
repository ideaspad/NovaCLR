#ifndef NOVACLR_API_H
#define NOVACLR_API_H

#include <stdint.h>

#if defined(_WIN32)
#define NCR_CALL __cdecl
#else
#define NCR_CALL
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define NCR_API_MAJOR UINT32_C(1)

typedef uint64_t NCR_Handle;
typedef int32_t NCR_Status;

enum {
    NCR_OK = 0,
    NCR_VERSION_MISMATCH = 1,
    NCR_BAD_ARGUMENT = 2,
    NCR_STALE_HANDLE = 3,
    NCR_WRONG_STATE = 4,
    NCR_LIMIT_EXCEEDED = 7,
    NCR_BUFFER_TOO_SMALL = 9,
    NCR_INTERNAL_ERROR = 10
};

/* Read only the negotiated prefix. Pointers and handles belong to this library
 * instance. Do not exchange them between independently linked copies. */
typedef struct NCR_Api {
    uint32_t size;
    uint32_t major;

    /* One live context. Only its creating thread may close it. */
    NCR_Status (NCR_CALL *create)(NCR_Handle *context);

    /* The calling thread's last failure, independent of the context. A zero
     * capacity queries the UTF-8 byte count including NUL. Output ranges must
     * be disjoint. A short buffer receives no text, only *needed is updated. */
    NCR_Status (NCR_CALL *diagnostic)(uint8_t *buffer, uint32_t capacity, uint32_t *needed);

    /* A failed close leaves the current context and its owner unchanged. */
    NCR_Status (NCR_CALL *close)(NCR_Handle context);
} NCR_Api;

/* R1 appends operations while retaining the original NCR_Api definition. */
#define NCR_BAD_IMAGE INT32_C(5)
#define NCR_RESOLUTION_FAILED INT32_C(6)
#define NCR_UNSUPPORTED INT32_C(8)
#define NCR_OUT_OF_MEMORY INT32_C(11)

typedef struct NCR_Bytes {
    const uint8_t *ptr;
    uint32_t size;
} NCR_Bytes;

#define NCR_FAILURE_VERSION UINT32_C(1)

#define NCR_STAGE_NONE UINT32_C(0)
#define NCR_STAGE_QUERY UINT32_C(1)
#define NCR_STAGE_CREATE UINT32_C(2)
#define NCR_STAGE_CLOSE UINT32_C(3)
#define NCR_STAGE_LOAD UINT32_C(4)
#define NCR_STAGE_SEAL UINT32_C(5)
#define NCR_STAGE_RESOLVE UINT32_C(6)
#define NCR_STAGE_INVOKE UINT32_C(7)
#define NCR_STAGE_PREPARE UINT32_C(8)
#define NCR_STAGE_EXECUTE UINT32_C(9)

#define NCR_EFFECT_ENTERED UINT32_C(1)
#define NCR_EFFECT_MAY_HAVE_WRITTEN UINT32_C(2)
#define NCR_EFFECT_RESULT_COMMITTED UINT32_C(4)

#define NCR_HEALTH_UNKNOWN UINT32_C(0)
#define NCR_HEALTH_HEALTHY UINT32_C(1)
#define NCR_HEALTH_FAULTED UINT32_C(2)

#define NCR_DISPOSITION_UNKNOWN UINT32_C(0)
#define NCR_DISPOSITION_CONTINUE UINT32_C(1)
#define NCR_DISPOSITION_CLOSE_ONLY UINT32_C(2)

/* A successful read with status NCR_OK denotes no recorded failure. Zero
 * denotes an unavailable handle or token. Offsets use UINT32_MAX for unknown.
 * effects is a bit mask. CONTINUE permits an independent request, never an
 * automatic replay. All values describe the failed request at return time. */
typedef struct NCR_FailureInfo {
    uint32_t version;
    uint32_t size;
    uint64_t request_id;
    NCR_Handle context;
    NCR_Handle image;
    NCR_Handle method;
    uint64_t steps;
    NCR_Status status;
    uint32_t stage;
    uint32_t effects;
    uint32_t health;
    uint32_t disposition;
    uint32_t token;
    uint32_t il_offset;
    uint32_t file_offset;
} NCR_FailureInfo;

/* Query through const NCR_Api ** with the required R1 byte length. Only
 * after successful negotiation may the returned base pointer be converted
 * to const NCR_ApiR1 *. Never cast a pointer-to-pointer output argument. */
typedef struct NCR_ApiR1 {
    NCR_Api base;

    /* The input span is borrowed until load returns. Seal fixes the catalog. */
    NCR_Status (NCR_CALL *load)(NCR_Handle context, NCR_Bytes pe, NCR_Handle *image);
    NCR_Status (NCR_CALL *seal)(NCR_Handle context);
    NCR_Status (NCR_CALL *resolve)(NCR_Handle context, NCR_Handle image,
                                  NCR_Bytes type_name, NCR_Bytes method_name,
                                  NCR_Bytes signature, NCR_Handle *method);
    NCR_Status (NCR_CALL *invoke_i32)(NCR_Handle context, NCR_Handle method,
                                     const int32_t *args, uint32_t count, int32_t *result);

    /* Thread-local snapshot. Both capacity and *needed count bytes. Zero
     * capacity permits NULL info. The outputs must be disjoint. A short
     * buffer receives no partial record. Reads never replace a failure. */
    NCR_Status (NCR_CALL *failure_info)(uint32_t version, NCR_FailureInfo *info,
                                       uint32_t capacity, uint32_t *needed);
} NCR_ApiR1;

#define NCR_MANAGED_EXCEPTION INT32_C(12)

/* Negotiate the full R3 prefix before converting the returned NCR_Api pointer.
 * load_framework explicitly authorizes a framework input. Its role is derived
 * from the verified bytes, not a caller-supplied name. As with load, the
 * input span is borrowed only for the duration of this call. */
typedef struct NCR_ApiR3 {
    NCR_ApiR1 base;
    NCR_Status (NCR_CALL *load_framework)(NCR_Handle context, NCR_Bytes pe, NCR_Handle *image);
} NCR_ApiR3;

/* Negotiate sizeof(NCR_ApiR6) before accessing seal_static. A nonzero ID
 * opts in to a statically linked package for this exact catalog. Unsupported
 * packages fail without sealing. Ordinary seal never selects a package. */
typedef struct NCR_ApiR6 {
    NCR_ApiR3 base;
    NCR_Status (NCR_CALL *seal_static)(NCR_Handle context, uint32_t package_id);
} NCR_ApiR6;

#define NCR_STAGE_START_TIMER UINT32_C(10)
#define NCR_STAGE_CANCEL_TIMER UINT32_C(11)
#define NCR_STAGE_ADVANCE UINT32_C(12)

#define NCR_EVENT_PENDING UINT32_C(0)
#define NCR_EVENT_COMPLETED UINT32_C(1)
#define NCR_EVENT_CANCELED UINT32_C(2)
#define NCR_EVENT_RELEASED UINT32_C(3)
#define NCR_EVENT_CLOSED UINT32_C(4)
#define NCR_EVENT_FAILED UINT32_C(5)

/* A completed event owns result. A failed continuation owns status. Release
 * is independent of completion and is required before another start. */
typedef struct NCR_AsyncProgress {
    uint64_t request;
    uint64_t steps;
    uint32_t event;
    uint32_t live;
    uint32_t producers;
    uint32_t ready;
    int32_t result;
    NCR_Status status;
} NCR_AsyncProgress;

/* A by-value copy of the first terminal context failure, independent of the
 * advancing thread's diagnostic. NCR_OK denotes no terminal failure. */
typedef struct NCR_CloseReport {
    NCR_Handle context;
    uint64_t request;
    NCR_Status status;
    uint32_t il_offset;
    uint32_t reserved[2];
} NCR_CloseReport;

/* Owner only. Negotiate sizeof(NCR_ApiR7) before starting a one-shot timer.
 * Resolve i32(i32) methods in advance. After the first successful start,
 * request_close and advance through CLOSED are required for retirement. */
typedef struct NCR_ApiR7 {
    NCR_ApiR6 base;
    NCR_Status (NCR_CALL *start_timer)(NCR_Handle context, NCR_Handle method, uint32_t delay_ms,
                                      int32_t value, uint64_t *request);
    NCR_Status (NCR_CALL *cancel_timer)(NCR_Handle context, uint64_t request);
    NCR_Status (NCR_CALL *request_close)(NCR_Handle context);

    /* One owner step. Output regions must be disjoint. Only CLOSED writes
     * report. A short final buffer writes only *needed, keeps the context
     * closing and preserves the diagnostic. Capacity and *needed are bytes. */
    NCR_Status (NCR_CALL *advance)(NCR_Handle context, NCR_AsyncProgress *progress,
                                  NCR_CloseReport *report, uint32_t capacity, uint32_t *needed);
} NCR_ApiR7;

#define NCR_CALLBACK_FAILED INT32_C(13)
#define NCR_STAGE_RELEASE_REF UINT32_C(13)

#define NCR_VALUE_I32 UINT32_C(1)
#define NCR_VALUE_I64 UINT32_C(2)
#define NCR_VALUE_F32 UINT32_C(3)
#define NCR_VALUE_F64 UINT32_C(4)
#define NCR_VALUE_OBJECT UINT32_C(5)

/* Integer and IEEE floating-point bits, or a local strong handle (zero for
 * null). For 32-bit values the high 32 bits and all reserved words are zero. */
typedef struct NCR_Value {
    uint32_t kind;
    uint32_t reserved;
    uint64_t bits;
} NCR_Value;

/* Synchronous and owner-only. Return NCR_OK after writing *output. A failure
 * is terminal for the context. Never reenter or retain the output pointer. */
typedef NCR_Status (NCR_CALL *NCR_HostCallback)(void *user, int32_t input, int32_t *output);

typedef struct NCR_Callback {
    NCR_Handle image;
    uint32_t token;
    uint32_t reserved;
    NCR_HostCallback invoke;
    void *user;
} NCR_Callback;

/* Negotiate sizeof(NCR_ApiR8) first. Explicit framework, ordinary seal.
 * A method has a complete signature such as i64(i64,i32) or object(object).
 * Types: i32, i64, f32, f64, object. Handles are distinct from R1 methods. */
typedef struct NCR_ApiR8 {
    NCR_ApiR7 base;
    NCR_Status (NCR_CALL *resolve_values)(NCR_Handle context, NCR_Handle image,
                                         NCR_Bytes type_name, NCR_Bytes method_name,
                                         NCR_Bytes signature, NCR_Handle *method);

    /* callback is optional and borrowed for this request only. Its token
     * names the exact Cdecl NCR_HOST!invoke_i32 MethodDef in callback.image.
     * Only success writes result. Only NCR_MANAGED_EXCEPTION writes a
     * requested exception handle. Those outputs must not overlap. */
    NCR_Status (NCR_CALL *invoke_values)(NCR_Handle context, NCR_Handle method,
                                        const NCR_Value *args, uint32_t count,
                                        const NCR_Callback *callback, NCR_Value *result,
                                        NCR_Handle *exception);

    /* A non-null result or exception always carries one independent lease. */
    NCR_Status (NCR_CALL *release_ref)(NCR_Handle context, NCR_Handle reference);
} NCR_ApiR8;

#define NCR_PROFILE_VERSION UINT32_C(1)
#define NCR_TRACING_PROVIDER_VERSION UINT32_C(1)
#define NCR_TRACING_GATE_VERSION UINT32_C(1)

#define NCR_CAP_RUNTIME_LIFETIME UINT32_C(1)
#define NCR_CAP_PLATFORM_EVENT_TRACING UINT32_C(2)

#define NCR_TRACE_PROVIDER_ETW UINT32_C(1)
#define NCR_TRACE_PROVIDER_EVENTPIPE UINT32_C(2)

#define NCR_TRACE_QUIESCENCE_LOCAL UINT32_C(0)
#define NCR_TRACE_QUIESCENCE_EXTERNAL UINT32_C(1)

#define NCR_TRACE_RELEASE_EXPLICIT UINT32_C(0)
#define NCR_TRACE_RELEASE_EARLY_INIT UINT32_C(1)
#define NCR_TRACE_RELEASE_FINALIZED UINT32_C(2)
#define NCR_TRACE_RELEASE_DOMAIN_CLOSE UINT32_C(3)
#define NCR_TRACE_RELEASE_DOMAIN_FAULT UINT32_C(4)

#define NCR_TRACE_OUTCOME_COMPLETED UINT32_C(0)
#define NCR_TRACE_OUTCOME_UNKNOWN UINT32_C(1)
#define NCR_TRACE_OUTCOME_FAILED UINT32_C(2)

#define NCR_TRACE_INFO_SET_TRAITS UINT32_C(2)
#define NCR_TRACE_EVENT_MAX_ARGS UINT32_C(8)

#define NCR_TRACE_ARG_NONE UINT32_C(0)
#define NCR_TRACE_ARG_I32 UINT32_C(1)
#define NCR_TRACE_ARG_I64 UINT32_C(2)
#define NCR_TRACE_ARG_UTF8 UINT32_C(3)

/* Immutable seal-time capability and budget profile (32 B on Win-x64 and Wasm32).
 * Zero limits select runtime defaults. Reserved fields must be zero. */
typedef struct NCR_Profile {
    uint32_t version;
    uint32_t size;
    uint32_t capabilities;
    uint32_t max_tickets_per_wait;
    uint64_t max_worker_steps;
    uint32_t max_resources;
    uint32_t reserved;
} NCR_Profile;

/* Borrowed pure-value trace event payload (96 B on Win-x64 and Wasm32).
 * Never carries GC heap pointers; UTF-8 strings travel in the separate payload span. */
typedef struct NCR_TraceEvent {
    uint32_t event_id;
    uint32_t level;
    uint64_t keywords;
    uint32_t arg_count;
    uint32_t reserved;
    uint64_t scalar_args[8];
    uint8_t arg_kinds[8];
} NCR_TraceEvent;

/* Runtime-owned pure-native callback gate passed to NCR_TraceRegister.
 * Safe to call from asynchronous OS tracing threads; never enters managed IL
 * or acquires the VM ExecutionGate. The gate struct and runtime_context live
 * in the domain's TracingSession and remain valid through NCR_EVENT_CLOSED. */
typedef NCR_Status (NCR_CALL *NCR_TraceEnterCallback)(void *runtime_context,
                                                      uint64_t registration_id,
                                                      uint64_t *callback_lease);
typedef NCR_Status (NCR_CALL *NCR_TraceUpdateEnable)(void *runtime_context,
                                                     uint64_t registration_id,
                                                     uint64_t callback_lease,
                                                     uint32_t enabled, uint32_t level,
                                                     uint64_t match_any_keyword,
                                                     uint64_t match_all_keyword);
typedef void (NCR_CALL *NCR_TraceExitCallback)(void *runtime_context,
                                               uint64_t registration_id,
                                               uint64_t callback_lease);
typedef NCR_Status (NCR_CALL *NCR_TraceConfirmQuiescent)(void *runtime_context,
                                                         uint64_t registration_id);

typedef struct NCR_TracingHostGate {
    uint32_t version;
    uint32_t size;
    void *runtime_context;
    NCR_TraceEnterCallback try_enter_callback;
    NCR_TraceUpdateEnable update_enable_state;
    NCR_TraceExitCallback exit_callback;
    NCR_TraceConfirmQuiescent confirm_quiescent;
} NCR_TracingHostGate;

/* Host-supplied pure-native tracing provider hooks for controlled PlatformEventTracing.
 * Never reenter the NovaCLR context, throw C++ exceptions, longjmp, or retain
 * borrowed spans past the hook call. Provider user state and callbacks must remain
 * valid until NCR_EVENT_CLOSED retires the context. */
typedef NCR_Status (NCR_CALL *NCR_TraceRegister)(void *user, uint32_t provider_kind,
                                                 const uint8_t *guid,
                                                 const uint8_t *name, uint32_t name_size,
                                                 const NCR_TracingHostGate *gate,
                                                 uint64_t registration_id,
                                                 uint64_t *native_handle);
typedef NCR_Status (NCR_CALL *NCR_TraceSetMetadata)(void *user, uint64_t native_handle,
                                                    uint32_t info_class, const uint8_t *data,
                                                    uint32_t data_size);
typedef void (NCR_CALL *NCR_TraceRevoke)(void *user, uint64_t native_handle,
                                         uint32_t release_reason);
typedef NCR_Status (NCR_CALL *NCR_TracePollQuiescent)(void *user, uint64_t native_handle,
                                                      uint32_t *quiescent);
typedef NCR_Status (NCR_CALL *NCR_TraceRelease)(void *user, uint64_t native_handle,
                                                uint32_t release_reason, uint32_t *outcome);
typedef NCR_Status (NCR_CALL *NCR_TraceWriteEvent)(void *user, uint64_t native_handle,
                                                   const NCR_TraceEvent *event,
                                                   const uint8_t *payload,
                                                   uint32_t payload_size);

typedef struct NCR_TracingProvider {
    uint32_t version;
    uint32_t size;
    uint32_t quiescence_mode;
    uint32_t max_transfer_bytes;
    uint32_t provider_mask;
    uint32_t reserved;
    void *user;
    NCR_TraceRegister register_source;
    NCR_TraceSetMetadata set_metadata;
    NCR_TraceRevoke revoke_source;
    NCR_TracePollQuiescent poll_quiescent;
    NCR_TraceRelease release_source;
    NCR_TraceWriteEvent write_event;
} NCR_TracingProvider;

/* Negotiate sizeof(NCR_ApiR9) first. Replaces ordinary seal for an explicitly
 * profiled domain. tracing is required iff NCR_CAP_PLATFORM_EVENT_TRACING is set
 * and must be NULL otherwise. Profiled contexts retire via request_close + advance. */
typedef struct NCR_ApiR9 {
    NCR_ApiR8 base;
    NCR_Status (NCR_CALL *seal_profile)(NCR_Handle context, const NCR_Profile *profile,
                                        const NCR_TracingProvider *tracing);
} NCR_ApiR9;

/* minimum_size is in bytes. On success *api lives until library unload.
 * All ordinary output parameters retain their values on failure. */
NCR_Status NCR_CALL ncr_query(uint32_t major, uint32_t minimum_size, const NCR_Api **api);

#ifdef __cplusplus
}
#endif

#endif
