if (operation == Op::EnterScope || operation == Op::ReleaseScope) {
    const bool enter_scope = operation == Op::EnterScope;
    uint32_t id = 0;
    if (enter_scope) {
        site.nonnull(receiver);
        id = receiver.bits;
    } else {
        if (receiver.kind != Kind::LockScopeAddress || receiver.read_only)
            site.error(3, "invalid lock scope receiver");
        auto& scope = slot(receiver, site);
        id = scope.bits;
        if (!id) return {};
        // Consume this copy before Exit, even when another copy has released.
        scope.bits = 0;
    }
    if (!id || id > sync_states_.size() || sync_states_[id - 1].family != sp::Lock)
        site.error(3, "invalid lock scope owner");
    auto& depth = sync_states_[id - 1].writes;
    if (enter_scope) {
        if (depth == INT32_MAX) site.error(7, "lock recursion limit");
        ++depth;
        return {id, Kind::LockScope};
    }
    if (!depth) fail_sync(synchronization, nullptr, u"The calling thread does not hold the lock.");
    --depth;
    return {};
}
if (operation >= Op::UserOnly && operation <= Op::SetSessionOnly) {
    if (receiver.kind != Kind::WaitOptionsAddress) site.error(3, "invalid wait options receiver");
    auto& flags = slot(receiver, site).bits;
    // Both restrictions are enabled for default(NamedWaitHandleOptions).
    const uint32_t mask = operation == Op::UserOnly || operation == Op::SetUserOnly ? 1u : 2u;
    if (args.empty()) return Value::number(!(flags & mask));
    if (receiver.read_only) site.error(3, "readonly wait options");
    if (amount & 255) flags &= ~mask;
    else flags |= mask;
    return {};
}
constexpr auto thread_tag = sp::thread_tag;
if (operation == Op::CurrentThread) {
    auto current = current_thread_slot();
    if (!current.bits) {
        current = acquire_thread(site);
        check_current_thread(current, site, true);
    }
    return current;
}
constexpr auto unsupported_thread = "System.PlatformNotSupportedException";
if (operation == Op::ResetAbort)
    fail_sync(unsupported_thread, nullptr, u"Thread abort is not supported on this platform.");
site.nonnull(receiver);
if (receiver.kind != Kind::SyncPrimitive || receiver.bits <= thread_tag)
    site.error(3, "invalid managed thread reference");
const auto thread_id = receiver.bits & ~thread_tag;
if (operation == Op::Abort)
    fail_sync(unsupported_thread, nullptr, u"Thread abort is not supported on this platform.");
if (operation == Op::Suspend)
    fail_sync(unsupported_thread, nullptr, u"Thread suspend is not supported on this platform.");
// Only already-started threads can reach this path. Never start host work.
if (operation == Op::Restart)
    fail_sync("System.Threading.ThreadStateException", nullptr, u"Thread is running or terminated; it cannot restart.");
if (operation == Op::ManagedId) return {thread_id};
if (operation == Op::Alive) return Value::number(heap_.thread_slots.alive(thread_id));
if (operation != Op::JoinSelf) site.error(3, "invalid current thread operation");
int64_t timeout = amount;
if (args[0].kind == Kind::TimeSpan) {
    const auto ticks = args[0].numeric().bits;
    timeout = ticks > INT64_MAX ? -static_cast<int64_t>((0ull - ticks) / 10000)
                                : static_cast<int64_t>(ticks / 10000);
    if (timeout < -1 || timeout > INT32_MAX)
        invalid_count(timeout, u"timeout", timeout < -1 ? u"greater than or equal to '-1'." :
                      u"less than or equal to '2147483647'.", true);
} else if (timeout < -1) {
    fail_sync(range, u"millisecondsTimeout",
              u"Number must be either non-negative and less than or equal to Int32.MaxValue or -1.");
}
// Validate the timeout before observing termination. Retired threads never
// need to block. Live threads still require a scheduler for nonzero waits.
if (!heap_.thread_slots.alive(thread_id)) return Value::number(1);
if (timeout != 0) site.error(5, "blocking thread join requires a scheduler");
return Value::number(0);
