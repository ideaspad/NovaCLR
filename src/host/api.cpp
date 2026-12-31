#include <novaclr/api.h>

#include "runtime/lifecycle.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <new>
#include <type_traits>

namespace {

using novaclr::Error;
using novaclr::Failure;
using novaclr::runtime::Action;
using novaclr::runtime::AsyncEvent;
using novaclr::runtime::Operation;
using novaclr::runtime::Phase;
using novaclr::runtime::SlotStatus;

constexpr NCR_FailureInfo empty_record() noexcept {
    NCR_FailureInfo record{};
    record.version = NCR_FAILURE_VERSION;
    record.size = sizeof(record);
    record.il_offset = record.file_offset = UINT32_MAX;
    return record;
}

// A failure never owns a VM reference or an allocation. Both views remain
// readable after retirement, even when the failing request ran out of memory.
thread_local NCR_FailureInfo last_record = empty_record();
thread_local const char* last_failure = "";
thread_local std::uint64_t sequence = 0;

void clear_record() noexcept {
    last_failure = "";
    last_record = empty_record();
}

NCR_Status fail(NCR_Status status, std::uint32_t stage, const char* reason,
                NCR_Handle context = 0) noexcept {
    if (++sequence == 0) {
        ++sequence;
    }
    last_failure = reason;
    last_record = empty_record();
    last_record.request_id = sequence;
    last_record.status = status;
    last_record.stage = stage;
    last_record.context = context;
    return status;
}

NCR_Status slot_failure(SlotStatus status, std::uint32_t stage, NCR_Handle handle = 0) noexcept {
    switch (status) {
        case SlotStatus::Invalid:
            return fail(NCR_BAD_ARGUMENT, stage, "Invalid context handle", handle);
        case SlotStatus::Stale:
            return fail(NCR_STALE_HANDLE, stage, "Context has been retired", handle);
        case SlotStatus::Busy:
            return fail(NCR_WRONG_STATE, stage, "Context already active", handle);
        case SlotStatus::NotOwner:
            return fail(NCR_WRONG_STATE, stage, "Only the creating thread may close", handle);
        case SlotStatus::Exhausted:
            return fail(NCR_LIMIT_EXCEEDED, stage, "Context generation exhausted", handle);
        default:
            return fail(NCR_INTERNAL_ERROR, stage, "Unexpected context state", handle);
    }
}

NCR_Status error_status(Error error) noexcept {
    switch (error) {
        case Error::BadArgument: return NCR_BAD_ARGUMENT;
        case Error::StaleHandle: return NCR_STALE_HANDLE;
        case Error::WrongState: return NCR_WRONG_STATE;
        case Error::BadImage: return NCR_BAD_IMAGE;
        case Error::ResolutionFailed: return NCR_RESOLUTION_FAILED;
        case Error::Unsupported: return NCR_UNSUPPORTED;
        case Error::LimitExceeded: return NCR_LIMIT_EXCEEDED;
        case Error::OutOfMemory: return NCR_OUT_OF_MEMORY;
        case Error::ManagedException: return NCR_MANAGED_EXCEPTION;
        case Error::CallbackFailed: return NCR_CALLBACK_FAILED;
        default: return NCR_INTERNAL_ERROR;
    }
}

NCR_Status record_failure(const Operation& op, std::uint32_t stage, const Failure& error) noexcept {
    if (op.phase == Phase::Prepare) {
        stage = NCR_STAGE_PREPARE;
    } else if (op.phase == Phase::Execute) {
        stage = NCR_STAGE_EXECUTE;
    }
    const auto status = fail(error_status(error.code), stage, error.reason, op.context);
    last_record.image = op.image;
    last_record.method = op.method;
    last_record.token = error.token ? error.token : op.token;
    last_record.il_offset = error.il_offset;
    last_record.file_offset = error.file_offset;
    last_record.steps = error.steps;
    if (error.steps) {
        last_record.effects |= NCR_EFFECT_ENTERED;
    }
    if (op.wrote) {
        last_record.effects |= NCR_EFFECT_MAY_HAVE_WRITTEN;
    }
    if (op.admitted) {
        last_record.health = op.faulted ? NCR_HEALTH_FAULTED : NCR_HEALTH_HEALTHY;
        last_record.disposition = op.faulted ? NCR_DISPOSITION_CLOSE_ONLY : NCR_DISPOSITION_CONTINUE;
    }
    return status;
}

NCR_Status perform_request(Operation& op, std::uint32_t stage) noexcept {
    try {
        novaclr::runtime::perform(op);
        if (op.action != Action::AdvanceTimer && op.action != Action::RequestClose) {
            clear_record();
        }
        return NCR_OK;
    } catch (const Failure& error) {
        return record_failure(op, stage, error);
    } catch (const std::bad_alloc&) {
        return record_failure(op, stage, {Error::OutOfMemory, "Native allocation failed"});
    } catch (...) {
        return record_failure(op, stage, {Error::InternalError, "Unexpected native failure"});
    }
}

bool overlaps(const void* buffer, uint32_t capacity, const void* other,
              uint32_t other_size = sizeof(uint32_t)) noexcept {
    const auto start = reinterpret_cast<std::uintptr_t>(buffer);
    const auto end = reinterpret_cast<std::uintptr_t>(other);
    return start <= end ? end - start < capacity : start - end < other_size;
}

NCR_Status copy_view(const void* data, uint32_t size, void* output, uint32_t capacity,
                     uint32_t* needed) noexcept {
    if (!needed || (capacity && (!output || overlaps(output, capacity, needed)))) {
        return NCR_BAD_ARGUMENT;
    }
    *needed = size;
    if (!capacity) {
        return NCR_OK;
    }
    if (capacity < size) {
        return NCR_BUFFER_TOO_SMALL;
    }
    std::memcpy(output, data, size);
    return NCR_OK;
}

NCR_Status load_image(Operation& op, NCR_Bytes pe, NCR_Handle* image) noexcept {
    if (!pe.ptr || !pe.size || !image) {
        return fail(NCR_BAD_ARGUMENT, NCR_STAGE_LOAD, "Missing image input or output", op.context);
    }
    op.input = {pe.ptr, pe.size};
    const auto status = perform_request(op, NCR_STAGE_LOAD);
    if (status == NCR_OK) {
        *image = op.image;
    }
    return status;
}

struct CallbackBridge {
    Operation* request;
    NCR_Callback target;

    static bool enter(void* opaque, int32_t input, int32_t* output) noexcept {
        const auto& self = *static_cast<const CallbackBridge*>(opaque);
        self.request->wrote = true;
        try {
            return self.target.invoke(self.target.user, input, output) == NCR_OK;
        } catch (...) {
            return false;
        }
    }
};

extern "C" {

static NCR_Status NCR_CALL gate_try_enter_callback(void* runtime_context,
                                                   uint64_t registration_id,
                                                   uint64_t* callback_lease) noexcept {
    if (!runtime_context || !callback_lease) {
        return NCR_BAD_ARGUMENT;
    }
    return static_cast<novaclr::runtime::TracingGateSink*>(runtime_context)
        ->try_enter_callback(registration_id, callback_lease);
}

static NCR_Status NCR_CALL gate_update_enable_state(void* runtime_context,
                                                    uint64_t registration_id,
                                                    uint64_t callback_lease,
                                                    uint32_t enabled, uint32_t level,
                                                    uint64_t match_any_keyword,
                                                    uint64_t match_all_keyword) noexcept {
    if (!runtime_context) {
        return NCR_BAD_ARGUMENT;
    }
    return static_cast<novaclr::runtime::TracingGateSink*>(runtime_context)
        ->update_enable_state(registration_id, callback_lease, enabled, level,
                              match_any_keyword, match_all_keyword);
}

static void NCR_CALL gate_exit_callback(void* runtime_context,
                                        uint64_t registration_id,
                                        uint64_t callback_lease) noexcept {
    if (runtime_context) {
        static_cast<novaclr::runtime::TracingGateSink*>(runtime_context)
            ->exit_callback(registration_id, callback_lease);
    }
}

static NCR_Status NCR_CALL gate_confirm_quiescent(void* runtime_context,
                                                  uint64_t registration_id) noexcept {
    if (!runtime_context) {
        return NCR_BAD_ARGUMENT;
    }
    return static_cast<novaclr::runtime::TracingGateSink*>(runtime_context)
        ->confirm_quiescent(registration_id);
}

}  // extern "C"

class ApiTracingBridge final : public novaclr::runtime::TracingHostBridge {
public:
    explicit ApiTracingBridge(const NCR_TracingProvider& provider) noexcept
        : provider_(provider) {
        gate_.version = NCR_TRACING_GATE_VERSION;
        gate_.size = sizeof(NCR_TracingHostGate);
        gate_.runtime_context = nullptr;
        gate_.try_enter_callback = gate_try_enter_callback;
        gate_.update_enable_state = gate_update_enable_state;
        gate_.exit_callback = gate_exit_callback;
        gate_.confirm_quiescent = gate_confirm_quiescent;
    }

    void bind_gate(novaclr::runtime::TracingGateSink* sink) noexcept override {
        gate_.runtime_context = sink;
    }

    std::int32_t register_source(std::uint32_t provider_kind, const std::uint8_t* guid,
                                 const std::uint8_t* name, std::uint32_t name_size,
                                 std::uint64_t registration_id,
                                 std::uint64_t* native_handle) noexcept override {
        try {
            return provider_.register_source(provider_.user, provider_kind, guid, name, name_size,
                                             &gate_, registration_id, native_handle);
        } catch (...) {
            return NCR_CALLBACK_FAILED;
        }
    }

    bool has_set_metadata() const noexcept override { return provider_.set_metadata != nullptr; }

    std::int32_t set_metadata(std::uint64_t native_handle, std::uint32_t info_class,
                              const std::uint8_t* data, std::uint32_t data_size) noexcept override {
        if (!provider_.set_metadata) {
            return NCR_OK;
        }
        try {
            return provider_.set_metadata(provider_.user, native_handle, info_class, data, data_size);
        } catch (...) {
            return NCR_CALLBACK_FAILED;
        }
    }

    void revoke_source(std::uint64_t native_handle, std::uint32_t release_reason) noexcept override {
        try {
            provider_.revoke_source(provider_.user, native_handle, release_reason);
        } catch (...) {
        }
    }

    bool has_poll_quiescent() const noexcept override { return provider_.poll_quiescent != nullptr; }

    std::int32_t poll_quiescent(std::uint64_t native_handle,
                                std::uint32_t* quiescent) noexcept override {
        if (!provider_.poll_quiescent) {
            return NCR_BAD_ARGUMENT;
        }
        try {
            return provider_.poll_quiescent(provider_.user, native_handle, quiescent);
        } catch (...) {
            return NCR_CALLBACK_FAILED;
        }
    }

    std::int32_t release_source(std::uint64_t native_handle, std::uint32_t release_reason,
                                std::uint32_t* outcome) noexcept override {
        try {
            return provider_.release_source(provider_.user, native_handle, release_reason, outcome);
        } catch (...) {
            return NCR_CALLBACK_FAILED;
        }
    }

    bool has_write_event() const noexcept override { return provider_.write_event != nullptr; }

    std::int32_t write_event(std::uint64_t native_handle,
                             const novaclr::runtime::TraceEventView& event,
                             const std::uint8_t* payload,
                             std::uint32_t payload_size) noexcept override {
        if (!provider_.write_event) {
            return NCR_OK;
        }
        NCR_TraceEvent abi_event{};
        abi_event.event_id = event.event_id;
        abi_event.level = event.level;
        abi_event.keywords = event.keywords;
        abi_event.arg_count = event.arg_count;
        abi_event.reserved = event.reserved;
        std::memcpy(abi_event.scalar_args, event.scalar_args, sizeof(abi_event.scalar_args));
        std::memcpy(abi_event.arg_kinds, event.arg_kinds, sizeof(abi_event.arg_kinds));
        try {
            return provider_.write_event(provider_.user, native_handle, &abi_event,
                                         payload, payload_size);
        } catch (...) {
            return NCR_CALLBACK_FAILED;
        }
    }

private:
    NCR_TracingProvider provider_{};
    NCR_TracingHostGate gate_{};
};

std::unique_ptr<novaclr::runtime::TracingHostBridge> make_tracing_bridge(const void* opaque) {
    return std::make_unique<ApiTracingBridge>(*static_cast<const NCR_TracingProvider*>(opaque));
}

extern "C" {

static NCR_Status NCR_CALL create_context(NCR_Handle* context) noexcept {
    if (!context) {
        return fail(NCR_BAD_ARGUMENT, NCR_STAGE_CREATE, "Missing context output");
    }
    try {
        std::uint64_t handle = 0;
        const auto status = novaclr::runtime::create_context(handle);
        if (status != SlotStatus::Ok) {
            return slot_failure(status, NCR_STAGE_CREATE);
        }
        clear_record();
        *context = handle;
        return NCR_OK;
    } catch (...) {
        return fail(NCR_INTERNAL_ERROR, NCR_STAGE_CREATE, "Context creation failed");
    }
}

static NCR_Status NCR_CALL diagnostic(uint8_t* buffer, uint32_t capacity, uint32_t* needed) noexcept {
    const auto length = static_cast<uint32_t>(std::strlen(last_failure) + 1);
    return copy_view(last_failure, length, buffer, capacity, needed);
}

static NCR_Status NCR_CALL close_context(NCR_Handle context) noexcept {
    try {
        const auto status = novaclr::runtime::close_context(context);
        return status == SlotStatus::Ok ? NCR_OK : slot_failure(status, NCR_STAGE_CLOSE, context);
    } catch (...) {
        return fail(NCR_INTERNAL_ERROR, NCR_STAGE_CLOSE, "Context close failed", context);
    }
}

static NCR_Status NCR_CALL load(NCR_Handle context, NCR_Bytes pe, NCR_Handle* image) noexcept {
    Operation op{Action::Load, context};
    return load_image(op, pe, image);
}

static NCR_Status NCR_CALL load_framework(NCR_Handle context, NCR_Bytes pe, NCR_Handle* image) noexcept {
    Operation op{Action::LoadFramework, context};
    return load_image(op, pe, image);
}

static NCR_Status NCR_CALL seal(NCR_Handle context) noexcept {
    Operation op{Action::Seal, context};
    return perform_request(op, NCR_STAGE_SEAL);
}

static NCR_Status NCR_CALL seal_static(NCR_Handle context, uint32_t package_id) noexcept {
    if (!package_id) {
        return fail(NCR_BAD_ARGUMENT, NCR_STAGE_SEAL, "Expected a nonzero package ID", context);
    }
    Operation op{Action::Seal, context};
    op.package_id = package_id;
    return perform_request(op, NCR_STAGE_SEAL);
}

static NCR_Status NCR_CALL seal_profile(NCR_Handle context, const NCR_Profile* profile,
                                        const NCR_TracingProvider* tracing) noexcept {
    if (!profile) {
        return fail(NCR_BAD_ARGUMENT, NCR_STAGE_SEAL, "Missing profile descriptor", context);
    }
    if (profile->version != NCR_PROFILE_VERSION) {
        return fail(NCR_VERSION_MISMATCH, NCR_STAGE_SEAL, "Unsupported profile version", context);
    }
    if (profile->size != sizeof(*profile) || profile->reserved != 0 || profile->capabilities == 0) {
        return fail(NCR_BAD_ARGUMENT, NCR_STAGE_SEAL, "Invalid profile descriptor", context);
    }
    Operation op{Action::SealProfile, context};
    op.profile.capabilities = profile->capabilities;
    constexpr uint32_t known_mask = NCR_CAP_RUNTIME_LIFETIME | NCR_CAP_PLATFORM_EVENT_TRACING;
    if ((profile->capabilities & ~known_mask) == 0) {
        const bool want_lifetime = (profile->capabilities & NCR_CAP_RUNTIME_LIFETIME) != 0;
        const bool want_tracing = (profile->capabilities & NCR_CAP_PLATFORM_EVENT_TRACING) != 0;
        if (want_tracing && !want_lifetime) {
            return fail(NCR_BAD_ARGUMENT, NCR_STAGE_SEAL,
                        "Platform event tracing requires runtime lifetime", context);
        }
        if (profile->max_tickets_per_wait > novaclr::runtime::limit_max_tickets_per_wait ||
            profile->max_worker_steps > novaclr::runtime::limit_max_worker_steps) {
            return fail(NCR_BAD_ARGUMENT, NCR_STAGE_SEAL, "Profile budget exceeds limit", context);
        }
        op.profile.max_tickets_per_wait = profile->max_tickets_per_wait
            ? profile->max_tickets_per_wait
            : novaclr::runtime::default_max_tickets_per_wait;
        op.profile.max_worker_steps = profile->max_worker_steps
            ? profile->max_worker_steps
            : novaclr::runtime::default_max_worker_steps;
        if (!want_tracing) {
            if (profile->max_resources != 0 || tracing != nullptr) {
                return fail(NCR_BAD_ARGUMENT, NCR_STAGE_SEAL,
                            "Tracing configuration requires platform event tracing capability", context);
            }
            op.profile.max_resources = 0;
        } else {
            if (profile->max_resources > novaclr::runtime::limit_max_resources || !tracing) {
                return fail(NCR_BAD_ARGUMENT, NCR_STAGE_SEAL,
                            "Missing tracing provider or resource limit exceeded", context);
            }
            if (tracing->version != NCR_TRACING_PROVIDER_VERSION) {
                return fail(NCR_VERSION_MISMATCH, NCR_STAGE_SEAL,
                            "Unsupported tracing provider version", context);
            }
            if (tracing->size != sizeof(*tracing) || tracing->reserved != 0 ||
                tracing->quiescence_mode > NCR_TRACE_QUIESCENCE_EXTERNAL ||
                tracing->max_transfer_bytes > novaclr::runtime::limit_max_transfer_bytes ||
                (tracing->provider_mask &
                 ~(NCR_TRACE_PROVIDER_ETW | NCR_TRACE_PROVIDER_EVENTPIPE)) != 0 ||
                !tracing->register_source || !tracing->revoke_source || !tracing->release_source ||
                (tracing->quiescence_mode == NCR_TRACE_QUIESCENCE_EXTERNAL &&
                 !tracing->poll_quiescent)) {
                return fail(NCR_BAD_ARGUMENT, NCR_STAGE_SEAL,
                            "Invalid tracing provider descriptor", context);
            }
            op.profile.max_resources = profile->max_resources
                ? profile->max_resources
                : novaclr::runtime::default_max_resources;
            op.tracing.present = true;
            op.tracing.quiescence_mode = tracing->quiescence_mode;
            op.tracing.max_transfer_bytes = tracing->max_transfer_bytes
                ? tracing->max_transfer_bytes
                : novaclr::runtime::default_max_transfer_bytes;
            op.tracing.provider_mask = tracing->provider_mask
                ? tracing->provider_mask
                : NCR_TRACE_PROVIDER_ETW;
            op.tracing.opaque_provider = tracing;
            op.tracing.create_bridge = &make_tracing_bridge;
        }
    }
    return perform_request(op, NCR_STAGE_SEAL);
}

static NCR_Status NCR_CALL resolve(NCR_Handle context, NCR_Handle image, NCR_Bytes type,
                                   NCR_Bytes name, NCR_Bytes signature, NCR_Handle* method) noexcept {
    if (!method || !type.ptr || !type.size || !name.ptr || !name.size ||
        !signature.ptr || !signature.size) {
        return fail(NCR_BAD_ARGUMENT, NCR_STAGE_RESOLVE, "Missing method identifier or output", context);
    }
    Operation op{Action::Resolve, context};
    op.image = image;
    op.input = {type.ptr, type.size};
    op.name = {name.ptr, name.size};
    op.signature = {signature.ptr, signature.size};
    const auto status = perform_request(op, NCR_STAGE_RESOLVE);
    if (status == NCR_OK) {
        *method = op.method;
    }
    return status;
}

static NCR_Status NCR_CALL resolve_values(NCR_Handle context, NCR_Handle image, NCR_Bytes type,
                                          NCR_Bytes name, NCR_Bytes signature, NCR_Handle* method) noexcept {
    if (!method || !type.ptr || !type.size || !name.ptr || !name.size ||
        !signature.ptr || !signature.size) {
        return fail(NCR_BAD_ARGUMENT, NCR_STAGE_RESOLVE, "Invalid value method identifier or output", context);
    }
    Operation op{Action::ResolveValues, context};
    op.image = image;
    op.input = {type.ptr, type.size};
    op.name = {name.ptr, name.size};
    op.signature = {signature.ptr, signature.size};
    const auto status = perform_request(op, NCR_STAGE_RESOLVE);
    if (status == NCR_OK) *method = op.method;
    return status;
}

static NCR_Status NCR_CALL invoke_values(NCR_Handle context, NCR_Handle method, const NCR_Value* args,
                                         uint32_t count, const NCR_Callback* callback, NCR_Value* result,
                                         NCR_Handle* exception) noexcept {
    if (!result || (count && !args) || count > 1023 ||
        (exception && overlaps(result, sizeof(*result), exception, sizeof(*exception))) ||
        (callback && (!callback->invoke || callback->reserved || !callback->image || !callback->token))) {
        return fail(NCR_BAD_ARGUMENT, NCR_STAGE_INVOKE, "Invalid value invocation", context);
    }
    Operation op{Action::InvokeValues, context};
    novaclr::runtime::ValueRequest request;
    op.method = method;
    op.input = {reinterpret_cast<const uint8_t*>(args), static_cast<uint32_t>(count * sizeof(*args))};
    op.count = count;
    op.values = &request;
    request.want_exception = exception != nullptr;
    CallbackBridge bridge{&op, {}};
    if (callback) {
        bridge.target = *callback;
        request.callback_image = callback->image;
        request.callback_token = callback->token;
        request.callback = CallbackBridge::enter;
        request.user = &bridge;
    }
    const auto status = perform_request(op, NCR_STAGE_INVOKE);
    if (status == NCR_OK) {
        *result = {request.result.kind, 0, request.result.bits};
    } else if (status == NCR_MANAGED_EXCEPTION && exception && request.exception) {
        *exception = request.exception;
    }
    return status;
}

static NCR_Status NCR_CALL release_ref(NCR_Handle context, NCR_Handle reference) noexcept {
    Operation op{Action::ReleaseRef, context};
    op.reference = reference;
    return perform_request(op, NCR_STAGE_RELEASE_REF);
}

static NCR_Status NCR_CALL invoke_i32(NCR_Handle context, NCR_Handle method, const int32_t* args,
                                      uint32_t count, int32_t* result) noexcept {
    if (!result || (count && !args) || count > 1023) {
        return fail(NCR_BAD_ARGUMENT, NCR_STAGE_INVOKE, "Invalid argument vector or result", context);
    }
    Operation op{Action::Invoke, context};
    op.method = method;
    op.args = args;
    op.count = count;
    const auto status = perform_request(op, NCR_STAGE_INVOKE);
    if (status == NCR_OK) {
        *result = op.result;
    }
    return status;
}

static NCR_Status NCR_CALL failure_info(uint32_t version, NCR_FailureInfo* info, uint32_t capacity,
                                        uint32_t* needed) noexcept {
    if (version != NCR_FAILURE_VERSION) {
        return NCR_VERSION_MISMATCH;
    }
    return copy_view(&last_record, sizeof(last_record), info, capacity, needed);
}

static NCR_Status NCR_CALL start_timer(NCR_Handle context, NCR_Handle method, uint32_t delay_ms,
                                       int32_t value, uint64_t* request) noexcept {
    if (!request) {
        return fail(NCR_BAD_ARGUMENT, NCR_STAGE_START_TIMER, "Missing timer request output", context);
    }
    Operation op{Action::StartTimer, context};
    op.method = method;
    op.delay_ms = delay_ms;
    op.value = value;
    const auto status = perform_request(op, NCR_STAGE_START_TIMER);
    if (status == NCR_OK) {
        *request = op.request;
    }
    return status;
}

static NCR_Status NCR_CALL cancel_timer(NCR_Handle context, uint64_t request) noexcept {
    if (!request) {
        return fail(NCR_BAD_ARGUMENT, NCR_STAGE_CANCEL_TIMER, "Missing timer request", context);
    }
    Operation op{Action::CancelTimer, context};
    op.request = request;
    return perform_request(op, NCR_STAGE_CANCEL_TIMER);
}

static NCR_Status NCR_CALL request_close(NCR_Handle context) noexcept {
    Operation op{Action::RequestClose, context};
    return perform_request(op, NCR_STAGE_CLOSE);
}

static NCR_Status NCR_CALL advance(NCR_Handle context, NCR_AsyncProgress* progress, NCR_CloseReport* report,
                                   uint32_t capacity, uint32_t* needed) noexcept {
    if (!progress || !needed || overlaps(progress, sizeof(*progress), needed) ||
        (capacity && (!report || overlaps(report, capacity, needed) ||
                      overlaps(report, capacity, progress, sizeof(*progress))))) {
        return fail(NCR_BAD_ARGUMENT, NCR_STAGE_ADVANCE, "Invalid or overlapping pump outputs", context);
    }
    Operation op{Action::AdvanceTimer, context};
    op.report_capacity = capacity;
    const auto status = perform_request(op, NCR_STAGE_ADVANCE);
    if (status != NCR_OK) {
        return status;
    }
    if (op.need_space) {
        *needed = sizeof(*report);
        return NCR_BUFFER_TOO_SMALL;
    }
    *needed = 0;
    if (op.event == AsyncEvent::Closed) {
        *report = {context, op.fault_request, op.has_fault ? error_status(op.fault_error) : NCR_OK,
                   op.fault_il, {}};
        *needed = sizeof(*report);
    }
    *progress = {op.request, op.steps, static_cast<uint32_t>(op.event), op.live, op.producers, op.ready,
                 op.result, op.event == AsyncEvent::Failed ? error_status(op.event_error) : NCR_OK};
    return NCR_OK;
}

}  // extern "C"

static_assert(std::is_standard_layout_v<NCR_ApiR1> && std::is_standard_layout_v<NCR_ApiR3>);
static_assert(offsetof(NCR_ApiR1, base) == 0 && offsetof(NCR_ApiR3, base) == 0);
static_assert(offsetof(NCR_ApiR3, load_framework) == sizeof(NCR_ApiR1));
static_assert(std::is_standard_layout_v<NCR_ApiR6> && offsetof(NCR_ApiR6, base) == 0);
static_assert(offsetof(NCR_ApiR6, seal_static) == sizeof(NCR_ApiR3));
static_assert(std::is_standard_layout_v<NCR_ApiR7> && offsetof(NCR_ApiR7, base) == 0);
static_assert(offsetof(NCR_ApiR7, start_timer) == sizeof(NCR_ApiR6));
static_assert(sizeof(NCR_CloseReport) == 32 && sizeof(NCR_AsyncProgress) == 40);
static_assert(static_cast<uint32_t>(AsyncEvent::Pending) == NCR_EVENT_PENDING &&
              static_cast<uint32_t>(AsyncEvent::Completed) == NCR_EVENT_COMPLETED &&
              static_cast<uint32_t>(AsyncEvent::Canceled) == NCR_EVENT_CANCELED &&
              static_cast<uint32_t>(AsyncEvent::Released) == NCR_EVENT_RELEASED &&
              static_cast<uint32_t>(AsyncEvent::Closed) == NCR_EVENT_CLOSED &&
              static_cast<uint32_t>(AsyncEvent::Failed) == NCR_EVENT_FAILED);
static_assert(std::is_standard_layout_v<NCR_ApiR8> && offsetof(NCR_ApiR8, base) == 0);
static_assert(offsetof(NCR_ApiR8, resolve_values) == sizeof(NCR_ApiR7));
static_assert(sizeof(NCR_Value) == 16 && offsetof(NCR_Value, bits) == 8);
static_assert(sizeof(novaclr::runtime::ValueBits) == 16 && offsetof(novaclr::runtime::ValueBits, bits) == 8);
static_assert(std::is_standard_layout_v<NCR_ApiR9> && offsetof(NCR_ApiR9, base) == 0);
static_assert(offsetof(NCR_ApiR9, seal_profile) == sizeof(NCR_ApiR8));
static_assert(sizeof(NCR_ApiR9) == (sizeof(void*) == 8 ? 152 : 80));
static_assert(std::is_standard_layout_v<NCR_Profile> && sizeof(NCR_Profile) == 32 &&
              offsetof(NCR_Profile, max_worker_steps) == 16 &&
              offsetof(NCR_Profile, reserved) == 28);
static_assert(std::is_standard_layout_v<NCR_TraceEvent> && sizeof(NCR_TraceEvent) == 96 &&
              offsetof(NCR_TraceEvent, scalar_args) == 24 &&
              offsetof(NCR_TraceEvent, arg_kinds) == 88);
static_assert(sizeof(novaclr::runtime::TraceEventView) == sizeof(NCR_TraceEvent) &&
              offsetof(novaclr::runtime::TraceEventView, scalar_args) == offsetof(NCR_TraceEvent, scalar_args) &&
              offsetof(novaclr::runtime::TraceEventView, arg_kinds) == offsetof(NCR_TraceEvent, arg_kinds));
static_assert(std::is_standard_layout_v<NCR_TracingHostGate> &&
              sizeof(NCR_TracingHostGate) == 8 + 5 * sizeof(void*));
static_assert(std::is_standard_layout_v<NCR_TracingProvider> &&
              sizeof(NCR_TracingProvider) == 24 + 7 * sizeof(void*));
static_assert(novaclr::runtime::profile_cap_runtime_lifetime == NCR_CAP_RUNTIME_LIFETIME &&
              novaclr::runtime::profile_cap_platform_event_tracing == NCR_CAP_PLATFORM_EVENT_TRACING &&
              novaclr::runtime::trace_provider_etw == NCR_TRACE_PROVIDER_ETW &&
              novaclr::runtime::trace_provider_eventpipe == NCR_TRACE_PROVIDER_EVENTPIPE &&
              novaclr::runtime::trace_quiescence_local == NCR_TRACE_QUIESCENCE_LOCAL &&
              novaclr::runtime::trace_quiescence_external == NCR_TRACE_QUIESCENCE_EXTERNAL &&
              novaclr::runtime::trace_release_explicit == NCR_TRACE_RELEASE_EXPLICIT &&
              novaclr::runtime::trace_release_early_init == NCR_TRACE_RELEASE_EARLY_INIT &&
              novaclr::runtime::trace_release_finalized == NCR_TRACE_RELEASE_FINALIZED &&
              novaclr::runtime::trace_release_domain_close == NCR_TRACE_RELEASE_DOMAIN_CLOSE &&
              novaclr::runtime::trace_release_domain_fault == NCR_TRACE_RELEASE_DOMAIN_FAULT &&
              novaclr::runtime::trace_outcome_completed == NCR_TRACE_OUTCOME_COMPLETED &&
              novaclr::runtime::trace_outcome_unknown == NCR_TRACE_OUTCOME_UNKNOWN &&
              novaclr::runtime::trace_outcome_failed == NCR_TRACE_OUTCOME_FAILED &&
              novaclr::runtime::trace_info_set_traits == NCR_TRACE_INFO_SET_TRAITS &&
              novaclr::runtime::trace_event_max_args == NCR_TRACE_EVENT_MAX_ARGS &&
              novaclr::runtime::trace_arg_none == NCR_TRACE_ARG_NONE &&
              novaclr::runtime::trace_arg_i32 == NCR_TRACE_ARG_I32 &&
              novaclr::runtime::trace_arg_i64 == NCR_TRACE_ARG_I64 &&
              novaclr::runtime::trace_arg_utf8 == NCR_TRACE_ARG_UTF8 &&
              novaclr::runtime::host_status_ok == NCR_OK &&
              novaclr::runtime::host_status_bad_argument == NCR_BAD_ARGUMENT &&
              novaclr::runtime::host_status_stale_handle == NCR_STALE_HANDLE &&
              novaclr::runtime::host_status_wrong_state == NCR_WRONG_STATE &&
              novaclr::runtime::host_status_callback_failed == NCR_CALLBACK_FAILED);
constexpr NCR_ApiR7 api_prefix = {
    {
        {
            {
                {sizeof(NCR_ApiR9), NCR_API_MAJOR, create_context, diagnostic, close_context},
                load, seal, resolve, invoke_i32, failure_info
            },
            load_framework
        },
        seal_static
    },
    start_timer, cancel_timer, request_close, advance
};
constexpr NCR_ApiR8 api_prefix_r8 = {api_prefix, resolve_values, invoke_values, release_ref};
constexpr NCR_ApiR9 api_table = {api_prefix_r8, seal_profile};

}  // namespace

extern "C" NCR_Status NCR_CALL ncr_query(uint32_t major, uint32_t minimum_size, const NCR_Api** api) {
    if (!api) {
        return fail(NCR_BAD_ARGUMENT, NCR_STAGE_QUERY, "Missing API table output");
    }
    if (major != NCR_API_MAJOR || minimum_size > sizeof(api_table)) {
        return fail(NCR_VERSION_MISMATCH, NCR_STAGE_QUERY, "Unsupported API version or table length");
    }
    *api = &api_table.base.base.base.base.base.base;
    return NCR_OK;
}
