#include "vm/typed/finalization.h"
#include "vm/typed/array_statics.h"
#include "vm/typed/array_handle.h"
#include "interp/arithmetic.h"
#include "vm/typed/numbers.h"
#include "vm/typed/root_bind.h"
#include "vm/typed/delegate_bind.h"
#include "vm/typed/storage.h"
#include "vm/typed/delegates.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <utility>

namespace novaclr::vm::typed {

#include "vm/typed/array_handle_bind.inc"

Call bind_gc_operation(uint32_t token, std::string_view name, Shape shape) {
    const Type i32{Kind::I32}, i64{Kind::I64};
    auto bind = [token](GCOperation op, Type result, std::vector<Type> args) -> Call {
        return {{result, std::move(args), false}, {}, token, Builtin::GCCollect, static_cast<uint32_t>(op)};
    };
    if (name == "Collect") {
        for (uint8_t count = 2; count <= 4; ++count) {
            auto sig = shape;
            if (!sig.take({0, count, 1, 8, 0x11}) || !sig.runtime("GCCollectionMode")) continue;
            if ((count == 2 && sig.end()) || (count == 3 && sig.end({2})) ||
                (count == 4 && sig.end({2, 2}))) {
                return bind(GCOperation::Collect, {}, std::vector<Type>(count, i32));
            }
        }
    }
    if (name == "GetTotalAllocatedBytes" && shape.end({0, 1, 0x0a, 2}))
        return bind(GCOperation::TotalAllocated, i64, {i32});
    if (name == "GetTotalMemory" && shape.end({0, 1, 0x0a, 2}))
        return bind(GCOperation::TotalMemory, i64, {i32});
    if (name == "GetAllocatedBytesForCurrentThread" && shape.end({0, 0, 0x0a}))
        return bind(GCOperation::ThreadAllocated, i64, {});
    if (name == "AddMemoryPressure" && shape.end({0, 1, 1, 0x0a}))
        return bind(GCOperation::AddPressure, {}, {i64});
    if (name == "RemoveMemoryPressure" && shape.end({0, 1, 1, 0x0a}))
        return bind(GCOperation::RemovePressure, {}, {i64});
    if (name == "TryStartNoGCRegion") {
        if (shape.end({0, 1, 2, 0x0a})) return bind(GCOperation::StartRegion, i32, {i64});
        if (shape.end({0, 2, 2, 0x0a, 2})) return bind(GCOperation::StartRegion, i32, {i64, i32});
        if (shape.end({0, 2, 2, 0x0a, 0x0a})) return bind(GCOperation::StartRegionWithLoh, i32, {i64, i64});
        if (shape.end({0, 3, 2, 0x0a, 0x0a, 2}))
            return bind(GCOperation::StartRegionWithLoh, i32, {i64, i64, i32});
    }
    if (name == "EndNoGCRegion" && shape.end({0, 0, 1})) return bind(GCOperation::EndRegion, {}, {});
    if (name == "GetTotalPauseDuration" && shape.take({0, 0, 0x11}) &&
        shape.runtime("TimeSpan") && shape.end())
        return bind(GCOperation::TotalPauseDuration, {Kind::TimeSpan}, {});
    if (name == "RegisterForFullGCNotification" && shape.end({0, 2, 1, 8, 8}))
        return bind(GCOperation::RegisterNotification, {}, {i32, i32});
    if (name == "CancelFullGCNotification" && shape.end({0, 0, 1}))
        return bind(GCOperation::CancelNotification, {}, {});
    if (name == "WaitForFullGCApproach" || name == "WaitForFullGCComplete") {
        const auto op = name == "WaitForFullGCApproach" ? GCOperation::WaitApproach : GCOperation::WaitComplete;
        if (shape.take({0, 0, 0x11}) && shape.runtime("GCNotificationStatus") && shape.end())
            return bind(op, i32, {});
        if (!shape.take({0, 1, 0x11}) || !shape.runtime("GCNotificationStatus")) return {};
        if (shape.end({8})) return bind(op, i32, {i32});
        if (shape.take({0x11}) && shape.runtime("TimeSpan") && shape.end())
            return bind(op, i32, {{Kind::TimeSpan}});
    }
    return {};
}

Number Storage::gc_monitor(GCOperation operation, Number first, int32_t second) {
    const auto arg = interp::signed_bits(static_cast<uint32_t>(first.bits));
    switch (operation) {
    case GCOperation::ServerGC:
        return {Kind::I32, 0}; // A single synchronous heap per image.
    case GCOperation::LatencyMode:
        return {Kind::I32, region_end_ ? 4u : 1u}; // NoGCRegion or Interactive
    case GCOperation::CompactionMode:
        return {Kind::I32, 1}; // Default; no separately compacted LOH.
    case GCOperation::TotalPauseDuration:
        return {Kind::TimeSpan, pause_ticks_};
    case GCOperation::RegisterNotification:
        if (arg < 1 || arg > 99 || second < 1 || second > 99)
            throw StorageError{6, "System.ArgumentOutOfRangeException"};
        notifications_ = GCNotifications{arg, second};
        return {};
    case GCOperation::CancelNotification:
        notifications_.reset();
        return {};
    case GCOperation::WaitApproach:
    case GCOperation::WaitComplete: {
        int64_t timeout = first.kind == Kind::I32 ? arg : -1;
        if (first.kind == Kind::TimeSpan) {
            int64_t ticks;
            std::memcpy(&ticks, &first.bits, sizeof(ticks));
            timeout = ticks / 10000;
        }
        if (timeout < -1 || timeout > INT32_MAX)
            throw StorageError{6, "System.ArgumentOutOfRangeException"};
        if (!notifications_) return {Kind::I32, 4}; // NotApplicable
        // This heap only performs explicit collections. No automatic full
        // collection can signal a waiter while the image thread is polling.
        if (!timeout) return {Kind::I32, 3}; // Timeout
        throw StorageError{5, "blocking waits for full GC notifications are unsupported"};
    }
    default: throw StorageError{3, "invalid GC monitor operation"};
    }
}

// Use opaque cookies rather than addresses or reusable slot indices. A stale
// cookie from another invocation cannot select a newly allocated target.
#include "vm/typed/root_bind.inc"

uint32_t new_gc_handle_id() {
    static std::atomic<uint32_t> next{1};
    auto id = next.load(std::memory_order_relaxed);
    while (id && !next.compare_exchange_weak(id, id + 1u, std::memory_order_relaxed)) {}
    return id;
}

Call bind_gc_handle(uint32_t token, std::string_view name, Shape shape) {
    using Op = GCOperation;
    constexpr Type handle{Kind::GCHandle}, object{Kind::Object}, integer{Kind::I32};
    constexpr Type pointer{sizeof(void*) == 8 ? Kind::I64 : Kind::I32};
    constexpr auto interop = "System.Runtime.InteropServices";
    const auto bind = [&](Op op, Type result, std::vector<Type> parameters, bool instance = false) -> Call {
        return {{result, std::move(parameters), instance}, instance ? handle : Type{},
                token, Builtin::GCCollect, static_cast<uint32_t>(op)};
    };
    const auto value = [&]() { return shape.take({0x11}) && shape.runtime("GCHandle", interop); };
    if (name == "Alloc") {
        if (shape.take({0, 1}) && value() && shape.end({0x1c}))
            return bind(Op::HandleAlloc, handle, {object});
        if (shape.take({0, 2}) && value() && shape.take({0x1c, 0x11}) &&
            shape.runtime("GCHandleType", interop) && shape.end())
            return bind(Op::HandleAlloc, handle, {object, integer});
        return {};
    }
    if (name == "Free" && shape.end({0x20, 0, 1})) return bind(Op::HandleFree, {}, {}, true);
    if (name == "get_IsAllocated" && shape.end({0x20, 0, 2})) return bind(Op::HandleAllocated, integer, {}, true);
    if (name == "get_Target" && shape.end({0x20, 0, 0x1c})) return bind(Op::HandleGet, object, {}, true);
    if (name == "set_Target" && shape.end({0x20, 1, 1, 0x1c})) return bind(Op::HandleSet, {}, {object}, true);
    if (name == "AddrOfPinnedObject" && shape.end({0x20, 0, 0x18}))
        return bind(Op::HandlePinnedAddress, pointer, {}, true);
    if (name == "GetHashCode" && shape.end({0x20, 0, 8})) return bind(Op::HandleHash, integer, {}, true);
    if (name == "Equals" && shape.take({0x20, 1, 2}) && value() && shape.end())
        return bind(Op::HandleEquals, integer, {handle}, true);
    if ((name == "op_Equality" || name == "op_Inequality") && shape.take({0, 2, 2}) &&
        value() && value() && shape.end())
        return bind(name == "op_Equality" ? Op::HandleEqual : Op::HandleNotEqual, integer, {handle, handle});
    if ((name == "ToIntPtr" || name == "op_Explicit") && shape.take({0, 1, 0x18}) && value() && shape.end())
        return bind(Op::HandleToIntPtr, pointer, {handle});
    if ((name == "FromIntPtr" || name == "op_Explicit") && shape.take({0, 1}) && value() && shape.end({0x18}))
        return bind(Op::HandleFromIntPtr, handle, {pointer});
    return {};
}

static uint64_t allocation_thread() {
    static std::atomic<uint64_t> next{1};
    static thread_local const uint64_t id = next.fetch_add(1, std::memory_order_relaxed);
    return id;
}

void Storage::count_publication() {
    const auto bytes = memory_stats().allocated_bytes;
    if (bytes != last_publication_) {
        thread_bytes_[allocation_thread()] += bytes - last_publication_;
        last_publication_ = bytes;
    }
}

uint64_t Storage::thread_allocated() const {
    const auto found = thread_bytes_.find(allocation_thread());
    return found == thread_bytes_.end() ? 0 : found->second;
}

uint64_t Storage::live_bytes() const {
    // Payload surviving the last sweep plus all subsequent allocations.
    return memory_stats().survived_bytes + (memory_stats().allocated_bytes - last_collection_);
}

void Storage::pressure(uint64_t bytes, bool add) {
    if (!bytes || bytes > static_cast<uint64_t>(sizeof(void*) == 4 ? INT32_MAX : INT64_MAX))
        throw StorageError{6, "System.ArgumentOutOfRangeException"};
    if (add) pressure_ = bytes > UINT64_MAX - pressure_ ? UINT64_MAX : pressure_ + bytes;
    else pressure_ = bytes > pressure_ ? 0 : pressure_ - bytes;
}

bool Storage::should_collect(int32_t generation, int32_t mode, bool blocking, bool compacting) const {
    if (generation < 0 || mode < 0 || mode > 3)
        throw StorageError{6, "System.ArgumentOutOfRangeException"};
    if (mode == 3 && (generation != gc::Heap::max_generation || !blocking || !compacting))
        throw StorageError{6, "System.ArgumentException"};
    // Nonmoving heap. Forced collections are synchronous even if the caller
    // permits background work. Optimized can skip a clean heap.
    return mode != 2 || pressure_ || memory_stats().allocated_bytes != last_collection_;
}

bool Storage::start_region(uint64_t total, std::optional<uint64_t> large) {
    if (!total || total > static_cast<uint64_t>(INT64_MAX) || (large && (!*large || *large > total)))
        throw StorageError{6, "System.ArgumentOutOfRangeException"};
    if (region_end_) {
        // A nested start terminates the previous region before throwing.
        region_end_.reset();
        throw StorageError{6, "System.InvalidOperationException"};
    }
    // No implicit collections or separate LOH. Do not override the storage
    // bound or attempt a collection on entry, even when one is permitted.
    if (total > remaining_) return false;
    region_end_ = memory_stats().allocated_bytes + total;
    return true;
}

void Storage::end_region() {
    if (!region_end_) throw StorageError{6, "System.InvalidOperationException"};
    const auto end = *region_end_;
    region_end_.reset();
    if (memory_stats().allocated_bytes > end)
        throw StorageError{6, "System.InvalidOperationException"};
}

int32_t Storage::generation(uint32_t ref) const {
    if (!ref) throw StorageError{6, "System.ArgumentNullException"};
    int32_t age = 0;
    if (linked_arrays_) {
        if (const auto* value = linked_arrays_->gc_array(ref))
            return value->objects->generation(ref);
    }
    if (!heap_.get_generation(ref, age)) {
        throw StorageError{3, "invalid object generation target"};
    }
    return age;
}

uint32_t Storage::collection_count(int32_t generation) const {
    uint64_t count = 0;
    if (!heap_.collection_count(generation, count)) {
        throw StorageError{6, "System.ArgumentOutOfRangeException"};
    }
    return static_cast<uint32_t>(count);
}

void Storage::collect(std::vector<gc::Ref> roots, int32_t generation, const Delegates* delegates,
                      const std::vector<DelegateDependency>& subscriptions) {
    if (generation < 0) throw StorageError{6, "System.ArgumentOutOfRangeException"};
    // A delegate field holds a list ID, not a heap reference. Expand it as
    // conditional edges from the publisher for this collection only. In
    // particular a publisher/listener cycle must not root itself. Rebuild
    // after mutation or cloning, and unlink in reverse insertion order.
    struct Edges {
        gc::Heap& heap;
        std::vector<gc::DependentHandle> handles;
        ~Edges() {
            for (auto it = handles.rbegin(); it != handles.rend(); ++it) {
                if (it->id) heap.release_dependent(*it);
            }
        }
    } edges{heap_, {}};
    constexpr size_t listener_limit = 262144;
    size_t remaining = listener_limit;
    const auto trace = [&](uint32_t publisher, uint32_t list) {
        if (!list) return;
        if (!delegates) throw StorageError{5, "missing delegate field table"};
        const auto count = delegates->invocation_count(list);
        if (count > remaining) throw StorageError{7, "delegate field trace limit"};
        remaining -= count;
        // Observed delegate objects and their receivers are all conditional
        // on this publisher. Bound the extra identities as well as list work.
        delegates->trace(list, [&](uint32_t target) {
            if (edges.handles.size() >= listener_limit) throw StorageError{7, "delegate field edge limit"};
            edges.handles.emplace_back();
            edges.handles.back() = heap_.retain_dependent(publisher, target);
            if (!edges.handles.back().id) throw StorageError{3, "invalid delegate field target"};
        });
    };
    for (const auto& object : objects_) {
        const auto descriptor = layouts_.find(object.second);
        if (descriptor == layouts_.end()) continue;
        for (const auto& field : descriptor->second.slots) {
            if (field.second.type.kind == Kind::Delegate)
                trace(object.first, read(object.first, field.first));
        }
    }
    for (const auto& edge : subscriptions) trace(edge.publisher, edge.list);
    if (empty_array_) roots.push_back(empty_array_);
    if (db_null_) roots.push_back(db_null_);
    roots.insert(roots.end(), callback_roots_.begin(), callback_roots_.end());
    const auto start = std::chrono::steady_clock::now();
    // Linked empty vectors are rooted in their defining context and cannot
    // point into this heap. Never narrow or omit any other managed root.
    if (linked_arrays_) {
        roots.erase(std::remove_if(roots.begin(), roots.end(), [&](gc::Ref ref) {
            return ref <= UINT32_MAX && linked_arrays_->gc_array(static_cast<uint32_t>(ref));
        }), roots.end());
    }
    if (!heap_.collect_generation(generation, roots)) {
        throw StorageError{3, "invalid managed collection snapshot"};
    }
    if (linked_arrays_) linked_arrays_->collect(generation);
    using Ticks = std::chrono::duration<int64_t, std::ratio<1, 10000000>>;
    const auto pause = std::chrono::duration_cast<Ticks>(std::chrono::steady_clock::now() - start).count();
    if (pause > 0) pause_ticks_ += static_cast<uint64_t>(pause);
    last_collection_ = memory_stats().allocated_bytes;
    MemoryReport report{};
    report.sweep = memory_stats().last;
    report.index = memory_stats().generation_collections[0];
    report.pending = heap_.pending_finalizers();
    report.heap_size = memory_stats().survived_bytes;
    report.available = allocation_limit;
    report.generation = static_cast<uint32_t>(generation > gc::Heap::max_generation
        ? gc::Heap::max_generation : generation);
    if (pause > 0) report.pause_ticks = static_cast<uint64_t>(pause);
    const auto elapsed = std::chrono::duration_cast<Ticks>(
        std::chrono::steady_clock::now() - observation_start_).count();
    if (elapsed > 0) report.pause_percent = static_cast<double>(pause_ticks_) * 100.0 /
                                             static_cast<double>(elapsed);
    // NovaCLR collects synchronously. A background collection has no history.
    reports_[0] = report;
    reports_[report.generation == gc::Heap::max_generation ? 2 : 1] = report;
    region_end_.reset();
    for (auto it = objects_.begin(); it != objects_.end();) {
        if (!heap_.alive(it->first)) {
            array_strings_.erase(it->first);
            it = objects_.erase(it);
        } else {
            ++it;
        }
    }
    // Keep cumulative allocation charges. A loop that repeatedly collects
    // must still respect the same bounded storage policy as other code.
}

void Storage::control_finalizer(uint32_t ref, bool suppress) {
    if (!ref) throw StorageError{6, "System.ArgumentNullException"};
    if (!(suppress ? heap_.suppress_finalize(ref) : heap_.reregister_finalize(ref))) {
        throw StorageError{3, "invalid finalizer registration target"};
    }
}

}  // namespace novaclr::vm::typed
