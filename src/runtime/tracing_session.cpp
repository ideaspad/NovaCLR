#include "runtime/tracing_session.h"

#include "bcl/net10/lifetime_services.h"
#include "bcl/net10/tracing_services.h"
#include "ir/checked.h"
#include "runtime/call_driver.h"
#include "threading/completion_queue.h"
#include "threading/execution_gate.h"
#include "types/layout_table.h"
#include "vm/managed_access.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"
#include "vm/object_ops.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <string>

namespace novaclr::runtime {
namespace {

using bcl::net10::TracingService;

std::uint32_t to_host_release_reason(vm::ReleaseReason reason) noexcept {
    switch (reason) {
    case vm::ReleaseReason::ExplicitClose: return trace_release_explicit;
    case vm::ReleaseReason::EarlyInitRollback: return trace_release_early_init;
    case vm::ReleaseReason::OwnerFinalized: return trace_release_finalized;
    case vm::ReleaseReason::DomainClose: return trace_release_domain_close;
    case vm::ReleaseReason::DomainFault: return trace_release_domain_fault;
    }
    return trace_release_domain_fault;
}

vm::ReleaseOutcome from_host_outcome(std::int32_t status, std::uint32_t raw_outcome) noexcept {
    if (status != host_status_ok) {
        return vm::ReleaseOutcome::Unknown;
    }
    switch (raw_outcome) {
    case trace_outcome_completed: return vm::ReleaseOutcome::Completed;
    case trace_outcome_failed: return vm::ReleaseOutcome::Failed;
    case trace_outcome_unknown:
    default:
        return vm::ReleaseOutcome::Unknown;
    }
}

bool read_managed_utf16(vm::ManagedHeap& heap, gc::ObjectRef str_obj,
                        std::vector<char16_t>& out, std::uint32_t max_units) {
    out.clear();
    if (!str_obj.address) {
        return false;
    }
    const auto units = vm::ManagedAccess::string_units(heap.heap(), str_obj);
    const std::uint32_t count = units.size_bytes() / 2u;
    if (count > max_units) {
        throw Failure{Error::LimitExceeded, "Managed tracing string exceeds transfer limit"};
    }
    out.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        out.push_back(static_cast<char16_t>(units.slice(i * 2u, 2u).load_bits()));
    }
    return true;
}

bool encode_utf16_to_utf8(const char16_t* units, std::size_t count,
                          std::vector<std::uint8_t>& out, std::uint32_t max_bytes) {
    out.clear();
    auto push_byte = [&](std::uint8_t b) {
        if (out.size() >= max_bytes) {
            return false;
        }
        out.push_back(b);
        return true;
    };
    for (std::size_t i = 0; i < count; ++i) {
        std::uint32_t cp = static_cast<std::uint32_t>(units[i]);
        if (cp >= 0xd800u && cp <= 0xdbffu) {
            if (i + 1 < count) {
                const std::uint32_t lo = static_cast<std::uint32_t>(units[i + 1]);
                if (lo >= 0xdc00u && lo <= 0xdfffu) {
                    cp = 0x10000u + (((cp - 0xd800u) << 10) | (lo - 0xdc00u));
                    ++i;
                } else {
                    cp = 0xfffdu;
                }
            } else {
                cp = 0xfffdu;
            }
        } else if (cp >= 0xdc00u && cp <= 0xdfffu) {
            cp = 0xfffdu;
        }
        if (cp < 0x80u) {
            if (!push_byte(static_cast<std::uint8_t>(cp))) return false;
        } else if (cp < 0x800u) {
            if (!push_byte(static_cast<std::uint8_t>(0xc0u | (cp >> 6))) ||
                !push_byte(static_cast<std::uint8_t>(0x80u | (cp & 0x3fu)))) return false;
        } else if (cp < 0x10000u) {
            if (!push_byte(static_cast<std::uint8_t>(0xe0u | (cp >> 12))) ||
                !push_byte(static_cast<std::uint8_t>(0x80u | ((cp >> 6) & 0x3fu))) ||
                !push_byte(static_cast<std::uint8_t>(0x80u | (cp & 0x3fu)))) return false;
        } else {
            if (!push_byte(static_cast<std::uint8_t>(0xf0u | (cp >> 18))) ||
                !push_byte(static_cast<std::uint8_t>(0x80u | ((cp >> 12) & 0x3fu))) ||
                !push_byte(static_cast<std::uint8_t>(0x80u | ((cp >> 6) & 0x3fu))) ||
                !push_byte(static_cast<std::uint8_t>(0x80u | (cp & 0x3fu)))) return false;
        }
    }
    return true;
}

gc::ObjectRef allocate_ascii_string(vm::ManagedHeap& heap, std::string_view ascii) {
    std::vector<std::uint8_t> utf16;
    utf16.reserve(ascii.size() * 2u);
    for (char c : ascii) {
        utf16.push_back(static_cast<std::uint8_t>(c));
        utf16.push_back(0u);
    }
    return heap.allocate_string(
        heap.instances().primitive(0x0eu),
        {utf16.data(), static_cast<std::uint32_t>(utf16.size())});
}

types::FieldId find_instance_field(types::InstantiationTable& table, types::TypeId type,
                                   std::string_view field_name) {
    const auto& scope = table.scope();
    for (const auto fid : table.instance_fields(type)) {
        const auto& f = table.field(fid);
        const auto& rows = scope.image(f.definition.image).tables();
        if (rows.string(rows.column(f.definition.token, 1)) == field_name) {
            return fid;
        }
    }
    throw Failure{Error::Unsupported, "Missing expected CoreLib tracing field"};
}

bool guid_is_empty(const std::uint8_t guid[16]) noexcept {
    for (int i = 0; i < 16; ++i) {
        if (guid[i] != 0u) {
            return false;
        }
    }
    return true;
}

void read_guid_slot(vm::ManagedValues& values, std::uint32_t slot, std::uint8_t out[16]) {
    const auto addr = values.borrow(slot, 0, 16);
    for (std::uint32_t i = 0; i < 16u; ++i) {
        out[i] = static_cast<std::uint8_t>(addr.slice(i, 1u).load_bits() & 0xffu);
    }
}

}  // namespace

TracingSession::TracingSession(std::uint64_t domain_id, std::uint32_t max_resources,
                               const TracingProviderConfig& config,
                               std::unique_ptr<TracingHostBridge> bridge,
                               vm::ManagedHeap& heap, types::LayoutTable& layouts,
                               threading::CompletionQueue* completions,
                               threading::ExecutionGate* gate)
    : domain_id_(domain_id),
      max_resources_(max_resources ? max_resources : default_max_resources),
      quiescence_mode_(config.quiescence_mode),
      max_transfer_bytes_(config.max_transfer_bytes ? config.max_transfer_bytes
                                                    : default_max_transfer_bytes),
      provider_mask_(config.provider_mask ? config.provider_mask : trace_provider_etw),
      max_active_callbacks_(max_resources_ * 64u),
      bridge_(std::move(bridge)),
      heap_(heap),
      layouts_(layouts),
      completions_(completions),
      gate_(gate),
      table_(vm::OwnershipConfig{domain_id_, max_resources_, /*allow_finalizer_cleanup=*/true}) {
    if (domain_id_ == 0 || max_resources_ == 0 || max_resources_ > limit_max_resources ||
        !bridge_ || quiescence_mode_ > trace_quiescence_external ||
        max_transfer_bytes_ == 0 || max_transfer_bytes_ > limit_max_transfer_bytes ||
        provider_mask_ == 0 || (provider_mask_ & ~trace_provider_mask_all) != 0) {
        throw Failure{Error::BadArgument, "Invalid TracingSession configuration"};
    }
    if (quiescence_mode_ == trace_quiescence_external && !bridge_->has_poll_quiescent()) {
        throw Failure{Error::BadArgument, "External tracing quiescence requires poll_quiescent"};
    }
    bridge_->bind_gate(this);

    // Pre-allocate the domain-scoped EventListenersLock object rooted via a
    // GcNormal handle so GetEventListenersLock() inside EventProvider::Finalize()
    // is 100% GC-free and OOM-free (#700 #5).
    if (heap_.instances().scope().core_library().has_value()) {
        const auto obj = heap_.allocate(heap_.instances().primitive(0x1cu));
        listeners_lock_handle_ = heap_.alloc_gc_handle(obj, vm::GcHandleKind::Normal);
    }
}

TracingSession::~TracingSession() noexcept {
    try {
        request_domain_close();
        poll_pending();
    } catch (...) {
    }
    if (bridge_) {
        bridge_->bind_gate(nullptr);
    }
    try {
        for (const auto& entry : provider_bindings_) {
            if (entry.second.owner_weak.serial) {
                heap_.release_weak(entry.second.owner_weak);
            }
        }
        provider_bindings_.clear();
        for (const auto weak : event_source_weaks_) {
            if (weak.serial) {
                heap_.release_weak(weak);
            }
        }
        event_source_weaks_.clear();
        if (listeners_lock_handle_) {
            heap_.free_gc_handle(listeners_lock_handle_);
            listeners_lock_handle_ = 0;
        }
    } catch (...) {
    }
}

void TracingSession::on_table_revoke(void* resource, void* /*context*/,
                                     vm::ReleaseReason reason) noexcept {
    auto* hook = static_cast<HookResource*>(resource);
    if (!hook || !hook->session || !hook->session->bridge_) {
        return;
    }
    hook->session->bridge_->revoke_source(hook->native_handle, to_host_release_reason(reason));
}

vm::ReleaseOutcome TracingSession::on_table_release(void* resource, void* /*context*/,
                                                    vm::ReleaseReason reason) noexcept {
    auto* hook = static_cast<HookResource*>(resource);
    if (!hook || !hook->session || !hook->session->bridge_) {
        return vm::ReleaseOutcome::Unknown;
    }
    std::uint32_t outcome = trace_outcome_unknown;
    const std::int32_t st = hook->session->bridge_->release_source(
        hook->native_handle, to_host_release_reason(reason), &outcome);
    return from_host_outcome(st, outcome);
}

void TracingSession::ensure_offsets() {
    if (offsets_.resolved) {
        return;
    }
    auto& table = heap_.instances();
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core) {
        throw Failure{Error::Unsupported, "PlatformEventTracing requires authenticated CoreLib"};
    }
    const auto tl = bcl::net10::verify_tracing_layouts(table, layouts_);
    const auto ll = bcl::net10::verify_lifetime_layouts(table, layouts_);
    const auto module = table.module_type(*core);

    offsets_.ref_bytes = layouts_.storage(table.primitive(0x1cu)).size_bytes();

    auto fin_off = [&](types::TypeId t, std::string_view name) {
        return layouts_.finalizable_field_offset(find_instance_field(table, t, name));
    };
    auto ord_off = [&](types::TypeId t, std::string_view name) {
        return layouts_.field_offset(find_instance_field(table, t, name));
    };

    offsets_.es_name = fin_off(tl.event_source, "m_name");
    offsets_.es_id = fin_off(tl.event_source, "m_id");
    offsets_.es_guid = fin_off(tl.event_source, "m_guid");
    offsets_.es_disposed = fin_off(tl.event_source, "m_eventSourceDisposed");
    offsets_.es_enabled = fin_off(tl.event_source, "m_eventSourceEnabled");
    offsets_.es_level = fin_off(tl.event_source, "m_level");
    offsets_.es_match_any = fin_off(tl.event_source, "m_matchAnyKeyword");
    offsets_.es_etw_provider = fin_off(tl.event_source, "m_etwProvider");
    offsets_.es_eventpipe_provider = fin_off(tl.event_source, "m_eventPipeProvider");
    offsets_.es_construction_ex = fin_off(tl.event_source, "m_constructionException");
    offsets_.es_oob_count = fin_off(tl.event_source, "m_outOfBandMessageCount");
    offsets_.es_traits = fin_off(tl.event_source, "m_traits");
    offsets_.es_provider_metadata = fin_off(tl.event_source, "m_providerMetadata");

    offsets_.ep_impl = fin_off(tl.event_provider, "_eventProvider");
    offsets_.ep_disposed = fin_off(tl.event_provider, "_disposed");

    offsets_.impl_any_kw = ord_off(tl.event_provider_impl, "_anyKeywordMask");
    offsets_.impl_all_kw = ord_off(tl.event_provider_impl, "_allKeywordMask");
    offsets_.impl_level = ord_off(tl.event_provider_impl, "_level");
    offsets_.impl_enabled = ord_off(tl.event_provider_impl, "_enabled");

    offsets_.etw_weak_provider = ord_off(tl.etw_event_provider, "_eventProvider");
    offsets_.etw_reg_handle = ord_off(tl.etw_event_provider, "_registrationHandle");
    offsets_.etw_gc_handle = ord_off(tl.etw_event_provider, "_gcHandle");

    offsets_.pipe_weak_provider = ord_off(tl.eventpipe_event_provider, "_eventProvider");
    offsets_.pipe_prov_handle = ord_off(tl.eventpipe_event_provider, "_provHandle");
    offsets_.pipe_gc_handle = ord_off(tl.eventpipe_event_provider, "_gcHandle");

    offsets_.wr_tagged_handle = ll.weak_reference_generic_offset;

    const auto ros_def = scope.find_type(*core, "System", "ReadOnlySpan`1");
    if (!ros_def.token) {
        throw Failure{Error::ResolutionFailed, "Missing System.ReadOnlySpan`1"};
    }
    const auto ros_open = table.bind_type_token(tl.event_source_finalizer, ros_def.token);
    const auto ros_byte = table.construct_unary(ros_open, table.primitive(0x05u));
    offsets_.span_ref_offset = layouts_.field_offset(find_instance_field(table, ros_byte, "_reference"));
    offsets_.span_len_offset = layouts_.field_offset(find_instance_field(table, ros_byte, "_length"));

    const auto ex_def = scope.find_type(*core, "System", "Exception");
    const auto arg_def = scope.find_type(*core, "System", "ArgumentException");
    const auto arg_null_def = scope.find_type(*core, "System", "ArgumentNullException");
    if (!ex_def.token || !arg_def.token || !arg_null_def.token) {
        throw Failure{Error::ResolutionFailed, "Missing CoreLib exception declarations"};
    }
    const auto ex_type = table.bind_type_in(module, ex_def.token);
    offsets_.arg_ex_type = table.bind_type_in(module, arg_def.token);
    offsets_.arg_null_ex_type = table.bind_type_in(module, arg_null_def.token);
    offsets_.ex_hresult = ord_off(ex_type, "_HResult");
    offsets_.ex_xcode = ord_off(ex_type, "_xcode");
    offsets_.ex_message = ord_off(ex_type, "_message");

    offsets_.byte_array_type = table.szarray(table.primitive(0x05u));
    offsets_.resolved = true;
}

void TracingSession::latch_fault(Error code, const char* message, std::uint32_t il_offset) {
    faulted_ = true;
    if (!fault_) {
        fault_ = Failure{code, message, unknown_offset, il_offset};
    }
    table_.fault_domain();
    if (completions_) {
        completions_->owner_fault(0, code, il_offset);
    }
    if (gate_) {
        gate_->fault();
    }
}

gc::ObjectRef TracingSession::make_managed_exception(std::uint32_t type_id, std::uint32_t hresult,
                                                     const char* message) {
    ensure_offsets();
    gc::ObjectRef msg_obj{};
    if (message && *message) {
        msg_obj = allocate_ascii_string(heap_, message);
    }
    const auto obj = heap_.allocate(type_id);
    const auto data = vm::ManagedAccess::payload(heap_.heap(), obj);
    data.slice(offsets_.ex_hresult, 4u).store_bits(hresult);
    data.slice(offsets_.ex_xcode, 4u).store_bits(0xe0434352u);
    if (msg_obj.address) {
        data.slice(offsets_.ex_message, offsets_.ref_bytes).store_reference(msg_obj);
    }
    return obj;
}

void TracingSession::reclaim_swept_owners() {
    std::vector<gc::ObjectRef> dead;
    for (const auto& kv : provider_bindings_) {
        const auto targets = heap_.weak_targets(kv.second.owner_weak);
        if (!targets.primary.address) {
            dead.push_back(kv.first);
        }
    }
    for (const auto key : dead) {
        const auto it = provider_bindings_.find(key);
        if (it == provider_bindings_.end()) {
            continue;
        }
        const auto binding = it->second;
        if (binding.owner_weak.serial) {
            heap_.release_weak(binding.owner_weak);
        }
        reg_to_provider_.erase(binding.reg_id);
        provider_bindings_.erase(it);
        (void)table_.request_revoke(binding.token, vm::ReleaseReason::OwnerFinalized);
        queue_pending_revocation(binding.reg_id, binding.token, binding.native_handle);
    }
    // Compact dead short-weak handles from event_source_weaks_ (#738 #2).
    std::size_t keep = 0;
    for (std::size_t i = 0; i < event_source_weaks_.size(); ++i) {
        const auto weak = event_source_weaks_[i];
        if (!weak.serial) {
            continue;
        }
        if (!heap_.weak_targets(weak).primary.address) {
            heap_.release_weak(weak);
            continue;
        }
        event_source_weaks_[keep++] = weak;
    }
    event_source_weaks_.resize(keep);
}

void TracingSession::retire_native_record(std::uint64_t reg_id) noexcept {
    std::lock_guard<std::mutex> lock(gate_mutex_);
    regs_.erase(reg_id);
}

void TracingSession::queue_pending_revocation(std::uint64_t reg_id, vm::ResourceToken token,
                                              std::uint64_t native_handle) {
    for (const auto& existing : pending_revocations_) {
        if (existing.reg_id == reg_id) {
            return;
        }
    }
    pending_revocations_.push_back({reg_id, token, native_handle});
}

TracingSession::InitScope* TracingSession::find_current_thread_init_scope() noexcept {
    const auto tid = std::this_thread::get_id();
    for (auto it = init_scopes_.rbegin(); it != init_scopes_.rend(); ++it) {
        if (it->owner_thread == tid) {
            return &(*it);
        }
    }
    return nullptr;
}

void TracingSession::rollback_init_scope(InitScope& scope, FinalizerRuntime* finalizers) noexcept {
    // Must perform ZERO heap allocations or GC collections (#711 #4).
    // Mirrors Dispose(true) non-blocking drain under QuiescenceMode::EXTERNAL (#705 #2).
    for (auto it = scope.registrations.rbegin(); it != scope.registrations.rend(); ++it) {
        const auto& reg = *it;
        // 1. Detach managed provider tracking & zero managed handles independently
        //    so any already-swept object during domain close can NEVER skip native
        //    revocation/drain below.
        try {
            if (reg.provider_obj.address) {
                const auto pit = provider_bindings_.find(reg.provider_obj);
                if (pit != provider_bindings_.end()) {
                    if (pit->second.owner_weak.serial) {
                        heap_.release_weak(pit->second.owner_weak);
                    }
                    provider_bindings_.erase(pit);
                }
            }
            reg_to_provider_.erase(reg.reg_id);

            // Zero BOTH _registrationHandle/_provHandle AND _gcHandle on inner impl (#700 #4)
            if (reg.impl_obj.address && offsets_.resolved && heap_.heap().alive(reg.impl_obj)) {
                const auto impl_data = vm::ManagedAccess::payload(heap_.heap(), reg.impl_obj);
                if (reg.provider_kind == trace_provider_etw) {
                    impl_data.slice(offsets_.etw_reg_handle, 8u).store_bits(0u);
                    const auto gch = impl_data.slice(offsets_.etw_gc_handle, offsets_.ref_bytes).load_bits();
                    if (gch) {
                        impl_data.slice(offsets_.etw_gc_handle, offsets_.ref_bytes).store_bits(0u);
                        heap_.free_gc_handle(gch);
                    }
                } else if (reg.provider_kind == trace_provider_eventpipe) {
                    impl_data.slice(offsets_.pipe_prov_handle, offsets_.ref_bytes).store_bits(0u);
                    const auto gch = impl_data.slice(offsets_.pipe_gc_handle, offsets_.ref_bytes).load_bits();
                    if (gch) {
                        impl_data.slice(offsets_.pipe_gc_handle, offsets_.ref_bytes).store_bits(0u);
                        heap_.free_gc_handle(gch);
                    }
                }
            }
            if (reg.provider_obj.address && offsets_.resolved && heap_.heap().alive(reg.provider_obj)) {
                const auto prov_data = vm::ManagedAccess::payload(heap_.heap(), reg.provider_obj);
                prov_data.slice(offsets_.ep_disposed, 1u).store_bits(1u);
                if (finalizers) {
                    finalizers->suppress_finalize(reg.provider_obj);
                }
            }
        } catch (...) {
        }

        // 2. Always execute native EarlyInitRollback revocation & non-blocking drain.
        try {
            (void)table_.request_revoke(reg.token, vm::ReleaseReason::EarlyInitRollback);
            const auto snap = table_.inspect(reg.token);
            if (snap && snap->state == vm::ResourceState::Revoking && !snap->quiescent &&
                bridge_->has_poll_quiescent()) {
                std::uint32_t q = 0;
                const std::int32_t st = bridge_->poll_quiescent(reg.native_handle, &q);
                if (st != host_status_ok) {
                    latch_fault(Error::CallbackFailed, "Tracing poll_quiescent failed during rollback");
                    queue_pending_revocation(reg.reg_id, reg.token, reg.native_handle);
                    continue;
                }
                if (q != 0) {
                    (void)table_.confirm_quiescent(reg.token);
                }
            }
            const auto dr = table_.drain_resource(reg.token, std::chrono::milliseconds{0});
            if (dr == vm::DrainStatus::Released || dr == vm::DrainStatus::StaleToken) {
                hook_resources_.erase(reg.reg_id);
                retire_native_record(reg.reg_id);
            } else if (dr == vm::DrainStatus::ReleaseUnknown) {
                latch_fault(Error::CallbackFailed, "Tracing EarlyInitRollback release failed");
            } else {
                // QuiescenceMode::EXTERNAL or in-flight callback: stay Revoking for advance()
                queue_pending_revocation(reg.reg_id, reg.token, reg.native_handle);
            }
        } catch (...) {
        }
    }
    scope.registrations.clear();
}

void TracingSession::unwind_init_scopes(std::uint32_t frame_depth) noexcept {
    // Only unwind scopes owned by the current thread so a concurrent finalizer
    // invocation running on the worker thread can never roll back a paused parent
    // thread's uncommitted EventSource::Initialize scope (#726/#727).
    const auto tid = std::this_thread::get_id();
    for (std::size_t i = init_scopes_.size(); i > 0; --i) {
        const std::size_t idx = i - 1u;
        if (init_scopes_[idx].owner_thread != tid) {
            continue;
        }
        if (init_scopes_[idx].frame_depth < frame_depth) {
            break;
        }
        auto scope = std::move(init_scopes_[idx]);
        init_scopes_.erase(init_scopes_.begin() + static_cast<std::ptrdiff_t>(idx));
        rollback_init_scope(scope, nullptr);
    }
}

void TracingSession::unwind_all_init_scopes() noexcept {
    while (!init_scopes_.empty()) {
        auto scope = std::move(init_scopes_.back());
        init_scopes_.pop_back();
        rollback_init_scope(scope, nullptr);
    }
}

bool TracingSession::has_tracing_state() const noexcept {
    return has_state_;
}

std::int32_t TracingSession::try_enter_callback(std::uint64_t registration_id,
                                                std::uint64_t* callback_lease) noexcept {
    if (!callback_lease || registration_id == 0) {
        return host_status_bad_argument;
    }
    vm::ResourceToken token{};
    {
        std::lock_guard<std::mutex> lock(gate_mutex_);
        const auto it = regs_.find(registration_id);
        if (it == regs_.end()) {
            return host_status_stale_handle;
        }
        token = it->second.token;
    }

    // Declare CallbackGuard OUTSIDE gate_mutex_ so any cap/OOM unwind releases
    // table_'s mutex AFTER gate_mutex_ unlocks (strict disjoint leaf DAG, #708 Note 1).
    vm::CallbackGuard guard = table_.try_enter_callback(token);
    if (!guard) {
        const auto snap = table_.inspect(token);
        return snap.has_value() ? host_status_wrong_state : host_status_stale_handle;
    }

    std::uint64_t lease = 0;
    bool stored = false;
    try {
        std::lock_guard<std::mutex> lock(gate_mutex_);
        if (active_callbacks_.size() < max_active_callbacks_) {
            lease = next_lease_id_++;
            if (lease == 0) {
                lease = next_lease_id_++;
            }
            auto [it, inserted] = active_callbacks_.emplace(lease, ActiveCallbackRecord{});
            if (inserted) {
                it->second.reg_id = registration_id;
                it->second.tid = std::this_thread::get_id();
                it->second.guard = std::move(guard);
                stored = true;
            }
        }
    } catch (...) {
        return host_status_callback_failed;
    }
    if (!stored) {
        return host_status_wrong_state;
    }
    *callback_lease = lease;
    return host_status_ok;
}

std::int32_t TracingSession::update_enable_state(std::uint64_t registration_id,
                                                 std::uint64_t callback_lease,
                                                 std::uint32_t enabled, std::uint32_t level,
                                                 std::uint64_t match_any_keyword,
                                                 std::uint64_t match_all_keyword) noexcept {
    if (registration_id == 0 || enabled > 1u || level > 255u) {
        return host_status_bad_argument;
    }
    const auto tid = std::this_thread::get_id();
    std::lock_guard<std::mutex> lock(gate_mutex_);
    const auto reg_it = regs_.find(registration_id);
    if (reg_it == regs_.end()) {
        return host_status_stale_handle;
    }
    if (callback_lease == 0) {
        if (!reg_it->second.in_register_source || reg_it->second.register_thread != tid) {
            return host_status_wrong_state;
        }
    } else {
        const auto cb_it = active_callbacks_.find(callback_lease);
        if (cb_it == active_callbacks_.end() || cb_it->second.reg_id != registration_id ||
            cb_it->second.tid != tid) {
            return host_status_wrong_state;
        }
    }
    reg_it->second.enable.enabled = static_cast<std::uint8_t>(enabled);
    reg_it->second.enable.level = static_cast<std::uint8_t>(level);
    reg_it->second.enable.match_any = match_any_keyword;
    reg_it->second.enable.match_all = match_all_keyword;
    ++reg_it->second.enable.epoch;
    return host_status_ok;
}

void TracingSession::exit_callback(std::uint64_t registration_id,
                                   std::uint64_t callback_lease) noexcept {
    if (registration_id == 0 || callback_lease == 0) {
        return;
    }
    const auto tid = std::this_thread::get_id();
    vm::CallbackGuard guard;
    {
        std::lock_guard<std::mutex> lock(gate_mutex_);
        const auto cb_it = active_callbacks_.find(callback_lease);
        if (cb_it == active_callbacks_.end() || cb_it->second.reg_id != registration_id ||
            cb_it->second.tid != tid) {
            return;
        }
        guard = std::move(cb_it->second.guard);
        active_callbacks_.erase(cb_it);
    }
    // Release CallbackGuard OUTSIDE gate_mutex_ (strict disjoint leaf DAG).
    guard.release();
}

std::int32_t TracingSession::confirm_quiescent(std::uint64_t registration_id) noexcept {
    if (registration_id == 0) {
        return host_status_bad_argument;
    }
    vm::ResourceToken token{};
    {
        std::lock_guard<std::mutex> lock(gate_mutex_);
        const auto it = regs_.find(registration_id);
        if (it == regs_.end()) {
            return host_status_stale_handle;
        }
        token = it->second.token;
    }
    const auto snap = table_.inspect(token);
    if (!snap) {
        return host_status_stale_handle;
    }
    if (snap->state == vm::ResourceState::Reserved || snap->state == vm::ResourceState::Active) {
        return host_status_wrong_state;
    }
    if (snap->quiescent) {
        return host_status_ok;
    }
    // ONLY marks Revoking -> Drained; NEVER invokes release_source on a foreign
    // OS thread (#700 #5). release_source runs strictly on NovaCLR owner/worker.
    return table_.confirm_quiescent(token) ? host_status_ok : host_status_wrong_state;
}

void TracingSession::request_domain_close() {
    unwind_all_init_scopes();
    if (!closing_) {
        closing_ = true;
        for (const auto& kv : provider_bindings_) {
            const auto& binding = kv.second;
            if (binding.owner_weak.serial) {
                heap_.release_weak(binding.owner_weak);
            }
            queue_pending_revocation(binding.reg_id, binding.token, binding.native_handle);
        }
        provider_bindings_.clear();
        reg_to_provider_.clear();

        if (faulted_) {
            table_.fault_domain();
        } else {
            table_.request_close_domain();
        }
    }
    // Explicitly revoke every tracked entry because request_close_domain() seals
    // admission without transitioning Active -> Revoking (#711 #1).
    const auto close_reason =
        faulted_ ? vm::ReleaseReason::DomainFault : vm::ReleaseReason::DomainClose;
    for (const auto& entry : pending_revocations_) {
        (void)table_.request_revoke(entry.token, close_reason);
    }
}

void TracingSession::poll_one_pending(std::size_t index) {
    const auto entry = pending_revocations_[index];
    const auto snap = table_.inspect(entry.token);
    if (!snap) {
        hook_resources_.erase(entry.reg_id);
        retire_native_record(entry.reg_id);
        pending_revocations_.erase(pending_revocations_.begin() + static_cast<std::ptrdiff_t>(index));
        return;
    }
    if (snap->state == vm::ResourceState::Releasing &&
        snap->release_outcome != vm::ReleaseOutcome::Completed) {
        // Terminal Unknown/Failed release already executed once: never re-release.
        pending_revocations_.erase(pending_revocations_.begin() + static_cast<std::ptrdiff_t>(index));
        return;
    }
    if (snap->state == vm::ResourceState::Revoking && !snap->quiescent &&
        bridge_->has_poll_quiescent()) {
        std::uint32_t q = 0;
        const std::int32_t st = bridge_->poll_quiescent(entry.native_handle, &q);
        if (st != host_status_ok) {
            // Treat as NOT quiescent and NEVER call release_source (#695 #2b).
            latch_fault(Error::CallbackFailed, "Tracing provider poll_quiescent failed");
            return;
        }
        if (q != 0) {
            (void)table_.confirm_quiescent(entry.token);
        }
    }
    const auto dr = table_.drain_resource(entry.token, std::chrono::milliseconds{0});
    if (dr == vm::DrainStatus::Released || dr == vm::DrainStatus::StaleToken) {
        hook_resources_.erase(entry.reg_id);
        retire_native_record(entry.reg_id);
        pending_revocations_.erase(pending_revocations_.begin() + static_cast<std::ptrdiff_t>(index));
    } else if (dr == vm::DrainStatus::ReleaseUnknown) {
        latch_fault(Error::CallbackFailed, "Tracing provider release failed or indeterminate");
        pending_revocations_.erase(pending_revocations_.begin() + static_cast<std::ptrdiff_t>(index));
    }
}

void TracingSession::poll_pending() {
    if (!closing_) {
        reclaim_swept_owners();
    }
    std::size_t i = 0;
    while (i < pending_revocations_.size()) {
        const std::size_t before = pending_revocations_.size();
        poll_one_pending(i);
        if (pending_revocations_.size() == before) {
            ++i;
        }
    }
}

std::uint32_t TracingSession::pending_external() const {
    // Exact #711 #2 formula: counts all non-retired slots EXCEPT terminal
    // ReleaseUnknown/Failed slots (where release_source already ran once and
    // latched CallbackFailed into CompletionQueue::owner_fault).
    const auto p = table_.progress();
    const std::uint32_t active_releasing =
        p.releasing >= p.release_unknown ? (p.releasing - p.release_unknown) : 0u;
    const std::uint32_t in_flight =
        (p.in_flight_borrows > 0 || p.in_flight_callbacks > 0) ? 1u : 0u;
    return p.reserved + p.active + p.revoking + p.drained + active_releasing + in_flight;
}

vm::DomainProgress TracingSession::table_progress() const {
    return table_.progress();
}

bool TracingSession::sync_event_source_enabled(gc::ObjectRef event_source, bool& wrote_heap) {
    ensure_offsets();
    if (!event_source.address) {
        return false;
    }
    const auto es_data = vm::ManagedAccess::payload(heap_.heap(), event_source);
    if (es_data.slice(offsets_.es_disposed, 1u).load_bits() != 0u) {
        es_data.slice(offsets_.es_enabled, 1u).store_bits(0u);
        wrote_heap = true;
        return false;
    }

    bool any_enabled = false;
    std::uint8_t max_level = 0;
    std::uint64_t combined_any = 0;

    const std::uint32_t provider_offsets[2] = {offsets_.es_etw_provider, offsets_.es_eventpipe_provider};
    for (const auto prov_off : provider_offsets) {
        const auto prov_obj = es_data.slice(prov_off, offsets_.ref_bytes).load_reference();
        if (!prov_obj.address) {
            continue;
        }
        const auto it = provider_bindings_.find(prov_obj);
        if (it == provider_bindings_.end()) {
            continue;
        }
        const auto& binding = it->second;
        const auto snap = table_.inspect(binding.token);
        EnableSnapshot en{};
        if (snap && snap->state == vm::ResourceState::Active) {
            std::lock_guard<std::mutex> lock(gate_mutex_);
            const auto rit = regs_.find(binding.reg_id);
            if (rit != regs_.end()) {
                en = rit->second.enable;
            }
        }
        // Mirror enable state onto EventProviderImpl on owner thread
        const auto prov_data = vm::ManagedAccess::payload(heap_.heap(), prov_obj);
        const auto impl_obj = prov_data.slice(offsets_.ep_impl, offsets_.ref_bytes).load_reference();
        if (impl_obj.address) {
            const auto impl_data = vm::ManagedAccess::payload(heap_.heap(), impl_obj);
            impl_data.slice(offsets_.impl_any_kw, 8u).store_bits(en.match_any);
            impl_data.slice(offsets_.impl_all_kw, 8u).store_bits(en.match_all);
            impl_data.slice(offsets_.impl_level, 1u).store_bits(en.level);
            impl_data.slice(offsets_.impl_enabled, 1u).store_bits(en.enabled ? 1u : 0u);
            wrote_heap = true;
        }
        if (en.enabled) {
            any_enabled = true;
            if (en.level > max_level) {
                max_level = en.level;
            }
            combined_any |= en.match_any;
        }
    }

    es_data.slice(offsets_.es_enabled, 1u).store_bits(any_enabled ? 1u : 0u);
    es_data.slice(offsets_.es_level, 4u).store_bits(any_enabled ? max_level : 0u);
    es_data.slice(offsets_.es_match_any, 8u).store_bits(any_enabled ? combined_any : 0u);
    wrote_heap = true;
    return any_enabled;
}

void TracingSession::emit_to_active_providers(gc::ObjectRef event_source,
                                              const TraceEventView& event,
                                              const std::uint8_t* payload,
                                              std::uint32_t payload_size,
                                              std::uint32_t il_offset) {
    if (!bridge_->has_write_event()) {
        return;
    }
    const auto es_data = vm::ManagedAccess::payload(heap_.heap(), event_source);
    const std::uint32_t provider_offsets[2] = {offsets_.es_etw_provider, offsets_.es_eventpipe_provider};
    for (const auto prov_off : provider_offsets) {
        const auto prov_obj = es_data.slice(prov_off, offsets_.ref_bytes).load_reference();
        if (!prov_obj.address) {
            continue;
        }
        const auto it = provider_bindings_.find(prov_obj);
        if (it == provider_bindings_.end()) {
            continue;
        }
        const auto& binding = it->second;
        const auto borrow = table_.try_borrow(binding.token, binding.owner);
        if (!borrow) {
            continue;
        }
        bool enabled = false;
        {
            std::lock_guard<std::mutex> lock(gate_mutex_);
            const auto rit = regs_.find(binding.reg_id);
            enabled = (rit != regs_.end() && rit->second.enable.enabled != 0u);
        }
        if (!enabled) {
            continue;
        }
        const std::int32_t st = bridge_->write_event(
            binding.native_handle, event, payload, payload_size);
        if (st != host_status_ok) {
            latch_fault(Error::CallbackFailed, "Tracing provider write_event failed", il_offset);
            throw Failure{Error::CallbackFailed, "Tracing provider write_event failed",
                          unknown_offset, il_offset};
        }
    }
}

std::uint64_t TracingSession::register_provider_common(TracingCallContext& call,
                                                       std::uint32_t provider_kind,
                                                       gc::ObjectRef impl_obj,
                                                       const std::uint8_t guid[16],
                                                       gc::ObjectRef name_obj,
                                                       std::uint32_t& win32_err_out) {
    win32_err_out = 0;
    ensure_offsets();
    reclaim_swept_owners();

    InitScope* active_scope = find_current_thread_init_scope();
    if (!active_scope || active_scope->frame_depth >= call.frame_depth) {
        throw Failure{Error::WrongState, "Provider registration requires active EventSource::Initialize scope"};
    }
    if (!impl_obj.address) {
        throw vm::ObjectFault{vm::FaultKind::NullReference};
    }

    // Resolve owning finalizable EventProvider (OverrideEventProvider) from
    // inner impl's WeakReference<EventProvider> (#700 #3).
    const auto impl_data = vm::ManagedAccess::payload(heap_.heap(), impl_obj);
    const std::uint32_t weak_off =
        (provider_kind == trace_provider_etw) ? offsets_.etw_weak_provider : offsets_.pipe_weak_provider;
    const auto wr_obj = impl_data.slice(weak_off, offsets_.ref_bytes).load_reference();
    if (!wr_obj.address) {
        throw Failure{Error::WrongState, "Missing WeakReference<EventProvider> on tracing provider"};
    }
    const auto wr_data = vm::ManagedAccess::payload(heap_.heap(), wr_obj);
    const auto tagged_handle = wr_data.slice(offsets_.wr_tagged_handle, offsets_.ref_bytes).load_bits();
    const auto owner_provider = heap_.gc_handle_target(tagged_handle & ~static_cast<std::uint64_t>(3u));
    if (!owner_provider.address) {
        throw Failure{Error::WrongState, "Owning EventProvider is null during registration"};
    }
    if (provider_bindings_.count(owner_provider) != 0) {
        // Reject duplicate registration on an already-bound EventProvider before
        // reserving a ResourceOwnershipTable slot (#738 #1).
        win32_err_out = 87u;  // ERROR_INVALID_PARAMETER
        return 0;
    }

    // Copy managed UTF-16 name to bounded native UTF-8
    std::vector<char16_t> utf16_name;
    std::vector<std::uint8_t> utf8_name;
    if (name_obj.address) {
        read_managed_utf16(heap_, name_obj, utf16_name, max_transfer_bytes_);
        if (!encode_utf16_to_utf8(utf16_name.data(), utf16_name.size(), utf8_name, max_transfer_bytes_)) {
            throw Failure{Error::LimitExceeded, "EventSource provider name exceeds max_transfer_bytes"};
        }
    }

    const vm::ResourceOwner owner{next_owner_id_++, domain_id_};
    vm::ResourceSpec spec{};
    spec.owner = owner;
    spec.ownership = vm::OwnershipKind::Owned;
    spec.quiescence = (quiescence_mode_ == trace_quiescence_external)
        ? vm::QuiescenceMode::RequiresExternalConfirmation
        : vm::QuiescenceMode::LocalOnly;
    spec.supports_quiescence_proof = true;
    spec.allows_finalizer_cleanup = true;
    spec.kind_tag = provider_kind;
    spec.callbacks.on_revoke = &TracingSession::on_table_revoke;
    spec.callbacks.on_release = &TracingSession::on_table_release;
    spec.callbacks.context = this;

    vm::RegistrationGuard guard;
    try {
        guard = table_.begin_registration(spec);
    } catch (const Failure&) {
        // Capacity exhausted or closing -> signal registration failure cleanly
        win32_err_out = 8u;  // ERROR_NOT_ENOUGH_MEMORY
        return 0;
    }

    std::uint64_t reg_id = 0;
    {
        std::lock_guard<std::mutex> lock(gate_mutex_);
        reg_id = next_reg_id_++;
        if (reg_id == 0) {
            reg_id = next_reg_id_++;
        }
        NativeRegRecord rec{};
        rec.token = guard.token();
        rec.provider_kind = provider_kind;
        rec.in_register_source = true;
        rec.register_thread = std::this_thread::get_id();
        regs_.emplace(reg_id, rec);
    }

    std::uint64_t native_handle = 0;
    const std::int32_t st = bridge_->register_source(
        provider_kind, guid, utf8_name.empty() ? nullptr : utf8_name.data(),
        static_cast<std::uint32_t>(utf8_name.size()), reg_id, &native_handle);

    {
        std::lock_guard<std::mutex> lock(gate_mutex_);
        const auto it = regs_.find(reg_id);
        if (it != regs_.end()) {
            it->second.in_register_source = false;
            it->second.native_handle = native_handle;
        }
    }

    if (st != host_status_ok || native_handle == 0) {
        // Unattached rollback: ZERO calls to revoke_source or release_source (#695 #3).
        (void)guard.rollback(std::chrono::milliseconds{0});
        {
            std::lock_guard<std::mutex> lock(gate_mutex_);
            regs_.erase(reg_id);
        }
        if (st == host_status_ok && native_handle == 0) {
            // Violated NCR_TraceRegister nonzero-handle contract -> terminal callback fault
            latch_fault(Error::CallbackFailed, "Tracing register_source returned NCR_OK with zero handle",
                        call.site.il_offset);
            throw Failure{Error::CallbackFailed, "Tracing register_source returned NCR_OK with zero handle",
                          unknown_offset, call.site.il_offset};
        }
        win32_err_out = 87u;  // ERROR_INVALID_PARAMETER
        return 0;
    }

    auto hook = std::make_unique<HookResource>();
    hook->session = this;
    hook->reg_id = reg_id;
    hook->native_handle = native_handle;
    auto* hook_ptr = hook.get();
    hook_resources_.emplace(reg_id, std::move(hook));

    const auto token = guard.token();
    const auto commit_status = guard.commit(hook_ptr);
    if (commit_status != vm::CommitStatus::Committed) {
        if (commit_status == vm::CommitStatus::RevokedReleaseUnknown) {
            latch_fault(Error::CallbackFailed, "Tracing registration rollback release unknown",
                        call.site.il_offset);
            throw Failure{Error::CallbackFailed, "Tracing registration rollback release unknown",
                          unknown_offset, call.site.il_offset};
        }
        if (commit_status == vm::CommitStatus::RevokedPendingDrain) {
            queue_pending_revocation(reg_id, token, native_handle);
        } else {
            hook_resources_.erase(reg_id);
            retire_native_record(reg_id);
        }
        win32_err_out = 87u;
        return 0;
    }

    has_state_ = true;
    ProviderBinding binding{};
    binding.owner = owner;
    binding.owner_weak = heap_.make_weak(gc::WeakKind::TrackResurrection, owner_provider);
    binding.reg_id = reg_id;
    binding.token = token;
    binding.native_handle = native_handle;
    binding.provider_kind = provider_kind;
    provider_bindings_.emplace(owner_provider, binding);
    reg_to_provider_.emplace(reg_id, owner_provider);
    if (InitScope* commit_scope = find_current_thread_init_scope()) {
        commit_scope->registrations.push_back(
            {reg_id, token, native_handle, provider_kind, owner_provider, impl_obj});
    }
    return reg_id;
}

void TracingSession::unregister_provider_common(TracingCallContext& call, std::uint64_t reg_id) {
    if (reg_id == 0) {
        return;
    }
    const auto rpit = reg_to_provider_.find(reg_id);
    if (rpit == reg_to_provider_.end()) {
        return;  // Already unregistered (idempotent)
    }
    const auto owner_provider = rpit->second;
    const auto pit = provider_bindings_.find(owner_provider);
    if (pit == provider_bindings_.end()) {
        reg_to_provider_.erase(rpit);
        return;
    }
    const auto binding = pit->second;

    // Detect authentic EventProvider::Finalize() vs foreign-object finalizer calling
    // source.Dispose() (#700 #3 + #711 #3): ONLY call drain_owner_for_finalizer on
    // exact active finalizer owner match!
    bool use_finalizer_seam = false;
    if (call.is_finalizer_program && call.active_finalizer != nullptr && call.finalizers != nullptr) {
        call.finalizers->check_active_finalizer(*call.active_finalizer);
        const auto live_owner = heap_.weak_targets(binding.owner_weak).primary;
        if (live_owner == call.active_finalizer->object) {
            use_finalizer_seam = true;
        }
    }

    if (binding.owner_weak.serial) {
        heap_.release_weak(binding.owner_weak);
    }
    provider_bindings_.erase(pit);
    reg_to_provider_.erase(rpit);

    vm::DrainStatus dr = vm::DrainStatus::TimedOut;
    if (use_finalizer_seam) {
        const vm::FinalizerCleanupTicket ticket{domain_id_, next_ticket_id_++, binding.owner};
        const auto res = table_.drain_owner_for_finalizer(ticket, std::chrono::milliseconds{0});
        dr = res.status;
        if (dr == vm::DrainStatus::TimedOut) {
            const auto snap = table_.inspect(binding.token);
            if (snap && snap->state == vm::ResourceState::Revoking && !snap->quiescent &&
                bridge_->has_poll_quiescent()) {
                std::uint32_t q = 0;
                const std::int32_t st = bridge_->poll_quiescent(binding.native_handle, &q);
                if (st != host_status_ok) {
                    latch_fault(Error::CallbackFailed, "Tracing poll_quiescent failed in Finalize",
                                call.site.il_offset);
                    queue_pending_revocation(binding.reg_id, binding.token, binding.native_handle);
                    throw Failure{Error::CallbackFailed, "Tracing poll_quiescent failed in Finalize",
                                  unknown_offset, call.site.il_offset};
                }
                if (q != 0) {
                    (void)table_.confirm_quiescent(binding.token);
                    dr = table_.drain_resource(binding.token, std::chrono::milliseconds{0});
                }
            }
        }
    } else {
        (void)table_.request_revoke(binding.token, vm::ReleaseReason::ExplicitClose);
        const auto snap = table_.inspect(binding.token);
        if (snap && snap->state == vm::ResourceState::Revoking && !snap->quiescent &&
            bridge_->has_poll_quiescent()) {
            std::uint32_t q = 0;
            const std::int32_t st = bridge_->poll_quiescent(binding.native_handle, &q);
            if (st != host_status_ok) {
                latch_fault(Error::CallbackFailed, "Tracing poll_quiescent failed in Dispose",
                            call.site.il_offset);
                queue_pending_revocation(binding.reg_id, binding.token, binding.native_handle);
                throw Failure{Error::CallbackFailed, "Tracing poll_quiescent failed in Dispose",
                              unknown_offset, call.site.il_offset};
            }
            if (q != 0) {
                (void)table_.confirm_quiescent(binding.token);
            }
        }
        dr = table_.drain_resource(binding.token, std::chrono::milliseconds{0});
    }

    if (dr == vm::DrainStatus::Released || dr == vm::DrainStatus::StaleToken) {
        hook_resources_.erase(binding.reg_id);
        retire_native_record(binding.reg_id);
    } else if (dr == vm::DrainStatus::ReleaseUnknown) {
        // Latch terminal fault AND throw immediately so CoreLib 0x06009adb@0x13: pop
        // can NEVER swallow an indeterminate/failed release (#711 #3)!
        latch_fault(Error::CallbackFailed, "Tracing provider release failed or indeterminate",
                    call.site.il_offset);
        throw Failure{Error::CallbackFailed, "Tracing provider release failed or indeterminate",
                      unknown_offset, call.site.il_offset};
    } else {
        queue_pending_revocation(binding.reg_id, binding.token, binding.native_handle);
    }
}

void TracingSession::execute_service(TracingCallContext& call) {
    if (faulted_ && fault_) {
        throw *fault_;
    }
    const auto service = bcl::net10::tracing_service_from_tag(call.site.binding.service);
    if (service == TracingService::None) {
        throw Failure{Error::Unsupported, "Unknown tracing service tag",
                      unknown_offset, call.site.il_offset};
    }
    has_state_ = true;
    const auto first = call.site.source;
    const auto dst = call.site.destination;
    auto& values = call.values;

    switch (service) {
    case TracingService::TryGetTracingSwitch: {
        const auto name_obj = values.reference(first);
        if (!name_obj.address || vm::ManagedAccess::string_units(heap_.heap(), name_obj).size_bytes() == 0) {
            ensure_offsets();
            call.thrown_exception = make_managed_exception(
                offsets_.arg_ex_type, 0x80070057u, "Switch name cannot be null or empty");
            call.wrote_heap = true;
            return;
        }
        const auto out = values.address(first + 1u);
        if (out.is_null() || !out.writable_storage() || out.size_bytes() != 1u) {
            throw Failure{Error::InternalError, "Invalid TryGetTracingSwitch output borrow"};
        }
        out.store_bits(0u);
        if (out.owner().address) {
            call.wrote_heap = true;
        }
        values.set_bits(dst, 0u);
        return;
    }

    case TracingService::ValidateEventSourceSettings: {
        const auto s = static_cast<std::uint32_t>(values.load_bits(first));
        if ((s & 0x0cu) == 0x0cu) {
            ensure_offsets();
            call.thrown_exception = make_managed_exception(
                offsets_.arg_ex_type, 0x80070057u, "Invalid EventSourceSettings format flags");
            call.wrote_heap = true;
            return;
        }
        const auto normalized = ((s & 0x0cu) == 0u) ? (s | 0x08u) : s;
        values.set_bits(dst, normalized);
        return;
    }

    case TracingService::EventSourceGuidFromName: {
        const auto name_obj = values.reference(first);
        if (!name_obj.address) {
            ensure_offsets();
            call.thrown_exception = make_managed_exception(
                offsets_.arg_null_ex_type, 0x80004003u, "eventSourceName");
            call.wrote_heap = true;
            return;
        }
        std::vector<char16_t> chars;
        read_managed_utf16(heap_, name_obj, chars, max_transfer_bytes_);
        const auto guid = bcl::net10::event_source_guid_from_name(chars.data(), chars.size());
        values.set_value(dst, layouts_.storage(call.site.result.type));
        const auto out = values.borrow(dst, 0, 16u);
        for (std::uint32_t i = 0; i < 16u; ++i) {
            out.slice(i, 1u).store_bits(guid[i]);
        }
        return;
    }

    case TracingService::ValidateEventSourceInitArgs: {
        ensure_offsets();
        const auto self = values.reference(first);
        if (!self.address) {
            throw vm::ObjectFault{vm::FaultKind::NullReference};
        }
        std::uint8_t guid[16]{};
        read_guid_slot(values, first + 1u, guid);
        const auto name_obj = values.reference(first + 2u);
        const auto traits_obj = values.reference(first + 3u);
        if (traits_obj.address) {
            const auto len = heap_.heap().length(traits_obj);
            if ((len & 1u) != 0u) {
                call.thrown_exception = make_managed_exception(
                    offsets_.arg_ex_type, 0x80070057u, "EventSource traits must have even length");
                call.wrote_heap = true;
                return;
            }
        }
        if (guid_is_empty(guid)) {
            call.thrown_exception = make_managed_exception(
                offsets_.arg_ex_type, 0x80070057u, "EventSource GUID cannot be empty");
            call.wrote_heap = true;
            return;
        }
        if (!name_obj.address) {
            call.thrown_exception = make_managed_exception(
                offsets_.arg_ex_type, 0x80070057u, "EventSource name cannot be null");
            call.wrote_heap = true;
            return;
        }
        reclaim_swept_owners();
        init_scopes_.push_back({self, call.frame_depth, std::this_thread::get_id(), {}});
        return;
    }

    case TracingService::InitializeProviderMetadata: {
        ensure_offsets();
        const auto self = values.reference(first);
        if (!self.address) {
            throw vm::ObjectFault{vm::FaultKind::NullReference};
        }
        const auto es_data = vm::ManagedAccess::payload(heap_.heap(), self);
        const auto name_obj = es_data.slice(offsets_.es_name, offsets_.ref_bytes).load_reference();
        std::vector<char16_t> chars;
        if (name_obj.address) {
            read_managed_utf16(heap_, name_obj, chars, max_transfer_bytes_);
        }
        std::vector<std::uint8_t> meta;
        if (!bcl::net10::build_provider_metadata(chars.data(), chars.size(), meta, max_transfer_bytes_)) {
            call.thrown_exception = make_managed_exception(
                offsets_.arg_ex_type, 0x80070057u, "EventSource provider metadata exceeds limit");
            call.wrote_heap = true;
            return;
        }
        const auto arr = heap_.allocate(offsets_.byte_array_type, static_cast<std::uint32_t>(meta.size()));
        if (!meta.empty()) {
            const auto elems = vm::ManagedAccess::elements(heap_.heap(), arr, 0,
                                                           static_cast<std::uint32_t>(meta.size()));
            for (std::size_t i = 0; i < meta.size(); ++i) {
                elems.slice(static_cast<std::uint32_t>(i), 1u).store_bits(meta[i]);
            }
        }
        es_data.slice(offsets_.es_provider_metadata, offsets_.ref_bytes).store_reference(arr);
        call.wrote_heap = true;
        return;
    }

    case TracingService::IsProviderKindEnabled: {
        const auto kind = static_cast<std::uint32_t>(values.load_bits(first));
        values.set_bits(dst, (provider_mask_ & kind) != 0u ? 1u : 0u);
        return;
    }

    case TracingService::IsWindows8OrAbove: {
        values.set_bits(dst, 1u);
        return;
    }

    case TracingService::NewProviderWeakRef: {
        ensure_offsets();
        const auto provider = values.reference(first);
        if (!call.finalizers) {
            throw Failure{Error::Unsupported, "NewProviderWeakRef requires FinalizerRuntime"};
        }
        const auto wr_type = call.site.result.type;
        const auto approved = call.finalizers->approved_finalizer(wr_type);
        if (!approved) {
            throw Failure{Error::WrongState, "WeakReference<EventProvider> finalizer is not registered"};
        }
        const auto wr_obj = heap_.allocate_finalizable(wr_type, approved, /*allow_framework=*/true);
        const auto handle = heap_.alloc_gc_handle(provider, vm::GcHandleKind::Weak);
        const auto wr_data = vm::ManagedAccess::payload(heap_.heap(), wr_obj);
        wr_data.slice(offsets_.wr_tagged_handle, offsets_.ref_bytes).store_bits(handle);
        values.set_reference(dst, wr_obj);
        call.wrote_heap = true;
        return;
    }

    case TracingService::EtwRegister: {
        const auto impl_obj = values.reference(first);
        std::uint8_t guid[16]{};
        read_guid_slot(values, first + 1u, guid);
        const auto name_obj = values.reference(first + 2u);
        const auto out_reg = values.address(first + 3u);
        if (out_reg.is_null() || !out_reg.writable_storage() || out_reg.size_bytes() != 8u) {
            throw Failure{Error::InternalError, "Invalid EtwRegister output handle borrow"};
        }
        std::uint32_t win32_err = 0;
        const auto reg_id = register_provider_common(
            call, trace_provider_etw, impl_obj, guid, name_obj, win32_err);
        out_reg.store_bits(reg_id);
        if (out_reg.owner().address) {
            call.wrote_heap = true;
        }
        values.set_bits(dst, reg_id ? 0u : (win32_err ? win32_err : 87u));
        return;
    }

    case TracingService::FormatTracingError: {
        const auto code = static_cast<std::uint32_t>(values.load_bits(first));
        static constexpr char hex[] = "0123456789abcdef";
        char buf[] = "Platform event tracing error (0x00000000)";
        for (std::uint32_t i = 0; i < 8u; ++i) {
            buf[32u + i] = hex[(code >> (28u - i * 4u)) & 0xfu];
        }
        values.set_reference(dst, allocate_ascii_string(heap_, buf));
        call.wrote_heap = true;
        return;
    }

    case TracingService::EtwUnregister: {
        const auto reg_id = values.load_bits(first);
        unregister_provider_common(call, reg_id);
        values.set_bits(dst, 0u);
        return;
    }

    case TracingService::EventProviderSetInformationSpan: {
        ensure_offsets();
        const auto prov_obj = values.reference(first);
        if (!prov_obj.address) {
            throw vm::ObjectFault{vm::FaultKind::NullReference};
        }
        const auto info_class = static_cast<std::uint32_t>(values.load_bits(first + 1u));
        const auto span_ref =
            values.borrow(first + 2u, offsets_.span_ref_offset, offsets_.ref_bytes).load_address_or_null();
        const auto span_len = static_cast<std::int32_t>(
            values.borrow(first + 2u, offsets_.span_len_offset, 4u).load_bits());
        if (span_len < 0 || static_cast<std::uint32_t>(span_len) > max_transfer_bytes_) {
            call.thrown_exception = make_managed_exception(
                offsets_.arg_ex_type, 0x80070057u, "Provider metadata span exceeds max_transfer_bytes");
            call.wrote_heap = true;
            return;
        }
        const auto byte_count = static_cast<std::uint32_t>(span_len);
        std::vector<std::uint8_t> bytes(byte_count);
        if (byte_count > 0) {
            if (span_ref.is_null() || span_ref.size_bytes() < byte_count) {
                throw Failure{Error::BadArgument, "Invalid ReadOnlySpan<byte> in SetInformation"};
            }
            for (std::uint32_t i = 0; i < byte_count; ++i) {
                bytes[i] = static_cast<std::uint8_t>(span_ref.slice(i, 1u).load_bits() & 0xffu);
            }
        }
        const auto pit = provider_bindings_.find(prov_obj);
        if (pit == provider_bindings_.end()) {
            values.set_bits(dst, 0u);
            return;
        }
        const auto& binding = pit->second;
        if (bridge_->has_set_metadata()) {
            const auto borrow = table_.try_borrow(binding.token, binding.owner);
            if (!borrow) {
                values.set_bits(dst, 0u);
                return;
            }
            const std::int32_t st = bridge_->set_metadata(
                binding.native_handle, info_class, bytes.empty() ? nullptr : bytes.data(), byte_count);
            if (st != host_status_ok) {
                // Throw managed ArgumentException caught by EventSource::Initialize IL_0122
                // so ReportOutOfBandMessage triggers deterministic EarlyInitRollback!
                call.thrown_exception = make_managed_exception(
                    offsets_.arg_ex_type, 0x80070057u, "Tracing provider set_metadata failed");
                call.wrote_heap = true;
                return;
            }
        }
        values.set_bits(dst, 0u);
        return;
    }

    case TracingService::EventPipeCreateProvider: {
        // Exact CoreLib 0x06009aab projected arg order: (string name, EventPipeEventProvider self, Guid id)
        const auto name_obj = values.reference(first);
        const auto impl_obj = values.reference(first + 1u);
        std::uint8_t guid[16]{};
        read_guid_slot(values, first + 2u, guid);
        std::uint32_t win32_err = 0;
        const auto reg_id = register_provider_common(
            call, trace_provider_eventpipe, impl_obj, guid, name_obj, win32_err);
        values.set_bits(dst, reg_id);
        return;
    }

    case TracingService::EventPipeDeleteProvider: {
        const auto reg_id = values.load_bits(first);
        unregister_provider_common(call, reg_id);
        return;
    }

    case TracingService::RegisterEventSource: {
        ensure_offsets();
        const auto self = values.reference(first);
        if (!self.address) {
            throw vm::ObjectFault{vm::FaultKind::NullReference};
        }
        const auto es_data = vm::ManagedAccess::payload(heap_.heap(), self);
        es_data.slice(offsets_.es_id, 4u).store_bits(next_event_source_id_++);
        event_source_weaks_.push_back(heap_.make_weak(gc::WeakKind::Short, self));
        call.wrote_heap = true;
        return;
    }

    case TracingService::ReportOutOfBandMessage: {
        // Projected 0x06009b32@0x151 passes (EventSource, Exception) (#723 #2)
        // to avoid Exception::get_Message/String::Concat pulling SR under SR=false.
        ensure_offsets();
        const auto self = values.reference(first);
        if (!self.address) {
            throw vm::ObjectFault{vm::FaultKind::NullReference};
        }
        const auto es_data = vm::ManagedAccess::payload(heap_.heap(), self);
        const auto count = static_cast<std::uint8_t>(es_data.slice(offsets_.es_oob_count, 1u).load_bits());
        if (count < 16u) {
            es_data.slice(offsets_.es_oob_count, 1u).store_bits(static_cast<std::uint32_t>(count + 1u));
            call.wrote_heap = true;
        }
        // If this EventSource has an uncommitted InitScope on this thread
        // (Initialize catch path), immediately execute non-blocking
        // EarlyInitRollback on every partially registered provider!
        const auto tid = std::this_thread::get_id();
        for (std::size_t i = init_scopes_.size(); i > 0; --i) {
            const std::size_t idx = i - 1u;
            if (init_scopes_[idx].owner_thread == tid &&
                init_scopes_[idx].event_source == self) {
                auto scope = std::move(init_scopes_[idx]);
                init_scopes_.erase(init_scopes_.begin() + static_cast<std::ptrdiff_t>(idx));
                rollback_init_scope(scope, call.finalizers);
                call.wrote_heap = true;
                if (faulted_ && fault_) {
                    throw *fault_;
                }
                break;
            }
        }
        return;
    }

    case TracingService::GetEventListenersLock: {
        if (!listeners_lock_handle_) {
            throw Failure{Error::WrongState, "Pre-allocated tracing listeners lock is missing"};
        }
        // When called at EventSource::Initialize IL_0158 (after providers published),
        // commit the active InitScope for this thread if m_constructionException == null.
        if (call.caller_token == 0x06009b32u && call.site.il_offset == 0x158u) {
            const auto tid = std::this_thread::get_id();
            for (std::size_t i = init_scopes_.size(); i > 0; --i) {
                const std::size_t idx = i - 1u;
                if (init_scopes_[idx].owner_thread == tid &&
                    init_scopes_[idx].frame_depth == call.frame_depth) {
                    ensure_offsets();
                    auto scope = std::move(init_scopes_[idx]);
                    init_scopes_.erase(init_scopes_.begin() + static_cast<std::ptrdiff_t>(idx));
                    const auto es_data = vm::ManagedAccess::payload(heap_.heap(), scope.event_source);
                    const auto cex =
                        es_data.slice(offsets_.es_construction_ex, offsets_.ref_bytes).load_reference();
                    if (cex.address) {
                        rollback_init_scope(scope, call.finalizers);
                        call.wrote_heap = true;
                        if (faulted_ && fault_) {
                            throw *fault_;
                        }
                    }
                    break;
                }
            }
        }
        values.set_reference(dst, heap_.gc_handle_target(listeners_lock_handle_));
        return;
    }

    case TracingService::DoEventCommand: {
        // Safe no-reflection handler; m_deferredCommands is null in standard construction.
        const auto self = values.reference(first);
        if (!self.address) {
            throw vm::ObjectFault{vm::FaultKind::NullReference};
        }
        return;
    }

    case TracingService::EventSourceSendManifest: {
        ensure_offsets();
        const auto self = values.reference(first);
        if (!self.address) {
            throw vm::ObjectFault{vm::FaultKind::NullReference};
        }
        const auto manifest = values.reference(first + 1u);
        if (!manifest.address) {
            return;
        }
        const auto len = heap_.heap().length(manifest);
        if (len == 0) {
            return;
        }
        if (len > max_transfer_bytes_) {
            throw Failure{Error::LimitExceeded, "EventSource manifest exceeds max_transfer_bytes",
                          unknown_offset, call.site.il_offset};
        }
        std::vector<std::uint8_t> bytes(len);
        const auto elems = vm::ManagedAccess::elements(heap_.heap(), manifest, 0, len);
        for (std::uint32_t i = 0; i < len; ++i) {
            bytes[i] = static_cast<std::uint8_t>(elems.slice(i, 1u).load_bits() & 0xffu);
        }
        TraceEventView evt{};
        evt.event_id = 0xfffeu;  // CoreLib manifest chunk event ID
        evt.level = 0u;
        evt.keywords = 0xffffffffffffffffull;
        evt.arg_count = 1u;
        evt.arg_kinds[0] = static_cast<std::uint8_t>(trace_arg_utf8);
        evt.scalar_args[0] = static_cast<std::uint64_t>(len);
        emit_to_active_providers(self, evt, bytes.data(), len, call.site.il_offset);
        return;
    }

    case TracingService::EventSourceIsEnabled: {
        const auto self = values.reference(first);
        if (!self.address) {
            throw vm::ObjectFault{vm::FaultKind::NullReference};
        }
        const bool enabled = sync_event_source_enabled(self, call.wrote_heap);
        values.set_bits(dst, enabled ? 1u : 0u);
        return;
    }

    case TracingService::WriteEventScalars: {
        const auto self = values.reference(first);
        if (!self.address) {
            throw vm::ObjectFault{vm::FaultKind::NullReference};
        }
        if (!sync_event_source_enabled(self, call.wrote_heap)) {
            return;
        }
        const auto& target_method = heap_.instances().method(call.site.binding.symbol);
        const auto target_tok = target_method.definition.token;
        const auto implicit_id = bcl::net10::array_pool_implicit_event_id(target_tok);

        TraceEventView evt{};
        std::uint32_t arg_start_idx = 0;
        if (implicit_id != 0u) {
            evt.event_id = implicit_id;
            evt.level = bcl::net10::array_pool_implicit_level(target_tok);
            arg_start_idx = 1u;  // slot first+1 .. first+count-1 are payload args
        } else {
            evt.event_id = static_cast<std::uint32_t>(values.load_bits(first + 1u));
            const auto es_data = vm::ManagedAccess::payload(heap_.heap(), self);
            evt.level = static_cast<std::uint32_t>(es_data.slice(offsets_.es_level, 4u).load_bits());
            evt.keywords = es_data.slice(offsets_.es_match_any, 8u).load_bits();
            arg_start_idx = 2u;  // slot first+1 is eventId; first+2.. are scalar args
        }

        const std::uint32_t total_slots = call.site.count;
        if (total_slots < arg_start_idx) {
            throw Failure{Error::InternalError, "Invalid WriteEventScalars slot count"};
        }
        const std::uint32_t payload_args = total_slots - arg_start_idx;
        if (payload_args > trace_event_max_args) {
            throw Failure{Error::LimitExceeded, "WriteEventScalars exceeds NCR_TRACE_EVENT_MAX_ARGS"};
        }
        evt.arg_count = payload_args;
        for (std::uint32_t i = 0; i < payload_args; ++i) {
            const std::uint32_t param_index = (arg_start_idx - 1u) + i;
            const auto kind = (param_index < call.site.binding.parameters.size())
                ? call.site.binding.parameters[param_index].kind
                : ir::Kind::I32;
            const auto raw = values.load_bits(first + arg_start_idx + i);
            if (kind == ir::Kind::I64) {
                evt.arg_kinds[i] = static_cast<std::uint8_t>(trace_arg_i64);
                evt.scalar_args[i] = raw;
            } else {
                evt.arg_kinds[i] = static_cast<std::uint8_t>(trace_arg_i32);
                evt.scalar_args[i] = raw & 0xffffffffull;
            }
        }
        emit_to_active_providers(self, evt, nullptr, 0u, call.site.il_offset);
        return;
    }

    case TracingService::WriteEventString: {
        const auto self = values.reference(first);
        if (!self.address) {
            throw vm::ObjectFault{vm::FaultKind::NullReference};
        }
        if (!sync_event_source_enabled(self, call.wrote_heap)) {
            return;
        }
        const auto event_id = static_cast<std::uint32_t>(values.load_bits(first + 1u));
        const auto msg_obj = values.reference(first + 2u);
        std::vector<char16_t> chars;
        std::vector<std::uint8_t> utf8;
        if (msg_obj.address) {
            read_managed_utf16(heap_, msg_obj, chars, max_transfer_bytes_);
            if (!encode_utf16_to_utf8(chars.data(), chars.size(), utf8, max_transfer_bytes_)) {
                throw Failure{Error::LimitExceeded, "WriteEvent string payload exceeds max_transfer_bytes",
                              unknown_offset, call.site.il_offset};
            }
        }
        const auto es_data = vm::ManagedAccess::payload(heap_.heap(), self);
        TraceEventView evt{};
        evt.event_id = event_id;
        evt.level = static_cast<std::uint32_t>(es_data.slice(offsets_.es_level, 4u).load_bits());
        evt.keywords = es_data.slice(offsets_.es_match_any, 8u).load_bits();
        evt.arg_count = 1u;
        evt.arg_kinds[0] = static_cast<std::uint8_t>(trace_arg_utf8);
        evt.scalar_args[0] = static_cast<std::uint64_t>(utf8.size());  // offset=0, length=utf8.size()
        emit_to_active_providers(self, evt, utf8.empty() ? nullptr : utf8.data(),
                                 static_cast<std::uint32_t>(utf8.size()), call.site.il_offset);
        return;
    }

    case TracingService::EnterEventListenersLock: {
        const auto lock_obj = values.reference(first);
        const auto lock_taken = values.address(first + 1u);
        if (lock_taken.is_null() || !lock_taken.writable_storage() || lock_taken.size_bytes() != 1u) {
            throw Failure{Error::InternalError, "Invalid EnterEventListenersLock output borrow"};
        }
        // Preserve exact CoreLib 0x06003e36 check order: check *lockTaken != 0
        // BEFORE null-checking lock_obj (#748 #2).
        if ((lock_taken.load_bits() & 0xffu) != 0u) {
            ensure_offsets();
            call.thrown_exception = make_managed_exception(
                offsets_.arg_ex_type, 0x80070057u, "lockTaken must be false");
            call.wrote_heap = true;
            return;
        }
        if (!lock_obj.address) {
            ensure_offsets();
            call.thrown_exception = make_managed_exception(
                offsets_.arg_null_ex_type, 0x80004003u, "obj");
            call.wrote_heap = true;
            return;
        }
        heap_.monitors().enter(lock_obj);
        lock_taken.store_bits(1u);
        call.wrote_heap = true;
        return;
    }

    case TracingService::ExitEventListenersLock: {
        const auto lock_obj = values.reference(first);
        if (!lock_obj.address) {
            ensure_offsets();
            call.thrown_exception = make_managed_exception(
                offsets_.arg_null_ex_type, 0x80004003u, "obj");
            call.wrote_heap = true;
            return;
        }
        heap_.monitors().exit(lock_obj);
        call.wrote_heap = true;
        return;
    }

    case TracingService::None:
        break;
    }
    throw Failure{Error::Unsupported, "Unhandled tracing service",
                  unknown_offset, call.site.il_offset};
}

}  // namespace novaclr::runtime
