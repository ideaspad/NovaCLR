// Only these monitor keys are identities in Storage. Weak-reference
// clearing is too early to retire a lock, since a pending finalizer can
// resurrect its object. Retain ownership until the object is swept.
static bool storage_monitor(Kind kind) {
    return kind == Kind::Object || kind == Kind::Array;
}

void reclaim_monitors() {
    auto& locks = heap_.monitors;
    for (auto it = locks.begin(); it != locks.end();) {
        const auto& key = it->first;
        if (storage_monitor(key.first) && !storage_.alive(key.second)) it = locks.erase(it);
        else ++it;
    }
}

// Only image-stable identities can share a monitor across entry plans.
// Thread is the only synchronization family permitted here by the verifier.
// Temporary descriptors must not recover a previous lock by slot number.
ImageHeap::Monitors& monitor_table(Value value) {
    if (storage_monitor(value.kind) || value.kind == Kind::String || value.kind == Kind::Delegate ||
        value.kind == Kind::SyncPrimitive) return heap_.monitors;
    return monitors_;
}

bool owns_monitor(Value value) {
    const auto& locks = monitor_table(value);
    const auto held = locks.find({value.kind, value.bits});
    return held != locks.end() && held->second.thread == AppDomainState::managed_thread_id();
}

bool acquire_monitor(Value value, bool immediate, Location site) {
    auto& locks = monitor_table(value);
    const auto key = std::make_pair(value.kind, value.bits);
    const auto owner = AppDomainState::managed_thread_id();
    auto held = locks.find(key);
    if (held == locks.end()) {
        if (heap_.monitors.size() + monitors_.size() >= 65536) site.error(7, "monitor storage limit");
        held = locks.emplace(key, ImageHeap::MonitorOwner{owner, 0}).first;
    } else if (held->second.thread != owner) {
        if (immediate) return false;
        site.error(5, "contended monitor requires a scheduler");
    }
    if (held->second.depth == UINT32_MAX) site.error(7, "monitor recursion limit");
    ++held->second.depth;
    std::atomic_thread_fence(std::memory_order_acquire);
    return true;
}

void release_monitor(Value value, Location site) {
    auto& locks = monitor_table(value);
    const auto held = locks.find({value.kind, value.bits});
    if (held == locks.end() || held->second.thread != AppDomainState::managed_thread_id()) {
        site.error(6, "System.Threading.SynchronizationLockException");
    }
    std::atomic_thread_fence(std::memory_order_release);
    if (--held->second.depth == 0) locks.erase(held);
}

// Exactly one executor can access this heap. No waiter can be parked while
// another managed thread runs here, so a pulse cannot be remembered. At
// zero timeout the release and reacquisition form one indivisible step.
// Keep the table entry (and its full recursion depth) across that step.
Value monitor_condition(Value gate, AtomicOp op, int64_t timeout, Location site) {
    if (!owns_monitor(gate)) site.error(6, "System.Threading.SynchronizationLockException");
    if (op == AtomicOp::Pulse || op == AtomicOp::PulseAll) return {};
    if (op != AtomicOp::Wait || timeout < -1) site.error(3, "invalid monitor condition");
    if (timeout != 0) site.error(5, "blocking monitor wait requires a scheduler");
    std::atomic_thread_fence(std::memory_order_acq_rel);
    return Value::number(0);
}
