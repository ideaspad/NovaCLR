// Synchronous single-owner path. Never sleep on the embedding thread or
// consume a permit if completing the request requires another participant.
namespace sp = sync_primitive;
using Op = sp::Op;
const auto fail_sync = [&](const char* reason, const char16_t* parameter = nullptr,
                           std::u16string message = {}, Value actual = {}, uint32_t detail = 0) {
    const auto id = exception_id(reason, site);
    auto& record = exception_types_.at(id - 1);
    if (parameter) record.parameter = strings_.create(parameter);
    if (actual.bits) record.actual = actual;
    record.message = exception_text(strings_, reason, message.empty() ? 0 : strings_.create(message),
                                    record.parameter, detail);
    throw Raised{{6, site.token, site.il, reason}, id};
};
constexpr auto range = "System.ArgumentOutOfRangeException";
constexpr auto invalid = "System.InvalidOperationException";
constexpr auto synchronization = "System.Threading.SynchronizationLockException";
constexpr auto recursion = "System.Threading.LockRecursionException";
const auto invalid_count = [&](int64_t count, const char16_t* parameter, const char16_t* rule,
                               bool wide = false, bool custom = false) {
    const auto digits = std::to_string(count);
    const std::u16string text(digits.begin(), digits.end());
    const auto box = wide ? storage_.box_i64(static_cast<uint64_t>(count), Kind::I64)
                          : storage_.box(static_cast<int32_t>(count));
    const auto message = custom ? std::u16string(rule) : std::u16string(parameter) + u" ('" + text + u"') must be " + rule;
    fail_sync(range, parameter, message, {box, Kind::Object}, strings_.create(text));
};
const auto amount = args.empty() ? 1 : args[0].integer();
if (operation >= Op::EnsureObject && operation <= Op::EnsureFlagFactory) {
#include "vm/typed/sync_ensure.inc"
}
if (operation >= Op::LazyDefault && operation <= Op::LazyString) {
#include "vm/typed/sync_lazy.inc"
}
if (operation >= Op::EnterScope && operation <= Op::JoinSelf) {
#include "vm/typed/sync_scope.inc"
}
if (operation >= Op::AllocateSlot && operation <= Op::StoreSlot) {
#include "vm/typed/sync_thread.inc"
}
if (operation >= Op::SpinCtor && operation <= Op::SpinUntil) {
#include "vm/typed/sync_spin.inc"
}
if (operation >= Op::LegacyRead && operation <= Op::CookieUnequal) {
#include "vm/typed/sync_legacy.inc"
}
if (operation == Op::Construct) {
    if (sync_states_.size() >= 65536) site.error(7, "synchronization slot limit");
    sp::State created;
    created.family = owner;
    const bool implicit_owner = owner == sp::Mutex && args.size() == 2 && args[1].kind == Kind::WaitOptions;
    switch (owner) {
    case sp::Lock: case sp::LegacyReaderWriter: break;
    case sp::EventHandle: case sp::AutoEvent: case sp::ManualEvent:
        if (owner == sp::EventHandle && args[1].bits > 1)
            fail_sync("System.ArgumentException", u"mode", u"Value of flags is invalid.");
        created.current = (args[0].bits & 255u) != 0;
        created.auto_reset = owner == sp::AutoEvent || (owner == sp::EventHandle && !args[1].bits);
        break;
    case sp::Mutex:
        created.writes = !implicit_owner && !args.empty() && (args[0].bits & 255u) != 0;
        break;
    case sp::KernelSemaphore:
        created.maximum = args[1].integer();
        if (amount < 0) invalid_count(amount, u"initialCount", u"a non-negative value.");
        if (created.maximum < 1) invalid_count(created.maximum, u"maximumCount", u"a non-negative and non-zero value.");
        if (amount > created.maximum) fail_sync("System.ArgumentException", nullptr,
            u"The initial count for the semaphore must be greater than or equal to zero and less than the maximum count.");
        created.current = amount;
        break;
    case sp::ReaderWriter: created.recursive = !args.empty() && amount == 1; break;
    case sp::Countdown:
        if (amount < 0) invalid_count(amount, u"initialCount", u"a non-negative value.");
        created.initial = created.current = amount;
        break;
    case sp::Event: {
        const int32_t spins = args.size() == 2 ? args[1].integer() : 35;
        if (spins < 0) invalid_count(spins, u"spinCount", u"a non-negative value.");
        if (spins > 2047) invalid_count(spins, u"spinCount", u"less than or equal to '2047'.");
        created.spins = std::thread::hardware_concurrency() == 1 ? 1 : spins;
        created.current = !args.empty() && (args[0].bits & 255u) != 0;
        break;
    }
    case sp::Semaphore:
        created.maximum = args.size() == 2 ? args[1].integer() : INT32_MAX;
        if (amount < 0 || amount > created.maximum)
            invalid_count(amount, u"initialCount",
                u"The initialCount argument must be non-negative and less than or equal to the maximumCount.", false, true);
        if (created.maximum <= 0)
            invalid_count(created.maximum, u"maxCount", u"The maximumCount argument must be a positive number. "
                u"If a maximum is not required, use the constructor without a maxCount parameter.", false, true);
        created.current = amount;
        break;
    case sp::Barrier:
        if (amount < 0) invalid_count(amount, u"participantCount", u"a non-negative value.");
        if (amount > 32767) invalid_count(amount, u"participantCount", u"less than or equal to '32767'.");
        created.current = amount;
        if (args.size() == 2) created.callback = args[1].bits;
        break;
    default: site.error(3, "invalid synchronization family");
    }
    if (owner == sp::EventHandle || owner == sp::Mutex || owner == sp::KernelSemaphore) {
        const size_t index = implicit_owner ? 0 : owner == sp::Mutex ? 1 : 2;
        // Null and empty names create independent anonymous handles. Never
        // redirect a named request into a private object or host namespace.
        if (args.size() > index && args[index].bits && !strings_.text(args[index].bits).empty())
            site.error(5, "named synchronization requires host support");
        if (!args.empty() && args.back().kind == Kind::ByRef) write(args.back(), Value::number(1), site);
    }
    sync_states_.push_back(created);
    return {static_cast<uint32_t>(sync_states_.size()), Kind::SyncPrimitive};
}

if (operation == Op::WaitAll || operation == Op::WaitAny) {
#include "vm/typed/sync_multiple.inc"
}
if (operation == Op::SignalAndWait) {
    if (!args[0].bits) fail_sync("System.ArgumentNullException", u"toSignal");
    if (!args[1].bits) fail_sync("System.ArgumentNullException", u"toWaitOn");
    receiver = args[1];
    owner = sp::Handle;
}
site.nonnull(receiver);
if (receiver.kind != Kind::SyncPrimitive || receiver.bits > sync_states_.size())
    site.error(3, "invalid synchronization reference");
auto& state = sync_states_[receiver.bits - 1];
if (owner && !sp::accepts(owner, state.family)) site.error(3, "wrong synchronization owner");
const auto family = state.family;
const auto disposed = [&] {
    if (!state.disposed && !(state.source && sync_states_.at(state.source - 1).disposed)) return;
    if (family >= sp::Handle)
        fail_sync("System.ObjectDisposedException", u"Microsoft.Win32.SafeHandles.SafeWaitHandle");
    constexpr const char16_t* names[]{u"", u"System.Threading.Lock", u"System.Threading.ReaderWriterLockSlim",
        u"System.Threading.CountdownEvent", u"System.Threading.ManualResetEventSlim",
        u"System.Threading.SemaphoreSlim", u"System.Threading.Barrier"};
    fail_sync("System.ObjectDisposedException", names[family]);
};
const auto result = [](int32_t value) { return Value::number(value); };
const auto phase = [&] { return Value::from({Kind::I64, state.phase}); };
if (state.posting && (operation == Op::Register || operation == Op::Remove ||
                      operation == Op::Wait || operation == Op::Dispose))
    fail_sync(invalid, nullptr, u"This method may not be called from within the postPhaseAction.");
switch (operation) {
case Op::Project: {
    disposed();
    if (state.projection) return {state.projection, Kind::SyncPrimitive};
    if (sync_states_.size() >= 65536) site.error(7, "synchronization slot limit");
    sp::State view;
    view.family = sp::Handle;
    view.source = receiver.bits;
    // Append may move the vector, so resolve the owner again by its index.
    sync_states_.push_back(view);
    const auto projection = static_cast<uint32_t>(sync_states_.size());
    sync_states_[receiver.bits - 1].projection = projection;
    return {projection, Kind::SyncPrimitive};
}
case Op::SetEvent: case Op::ResetEvent:
    disposed();
    state.current = operation == Op::SetEvent;
    return result(1);
case Op::ReleaseMutex:
    disposed();
    if (!state.writes) fail_sync("System.ApplicationException", nullptr,
        u"Object synchronization method was called from an unsynchronized block of code.");
    --state.writes;
    return {};
case Op::Dispose:
    if (family == sp::Lock) site.error(3, "lock is not disposable");
    if (family == sp::ReaderWriter && (state.reads || state.writes || state.upgrades))
        fail_sync(synchronization, nullptr, u"The lock is being disposed while still being used. "
            u"It either is being held by a thread and/or has active waiters waiting to acquire the lock.");
    state.disposed = true;
    state.callback = 0;
    return {};
case Op::IsSet: return result(family == sp::Event ? state.current != 0 : state.current == 0);
case Op::Initial: return result(state.initial);
case Op::Current: case Op::Remaining: case Op::Participants: return result(state.current);
case Op::Phase: return phase();
case Op::SpinCount: return result(state.spins);
case Op::Held: case Op::HoldsWrite: return result(state.writes != 0);
case Op::Readers: case Op::HoldsRead: return result(state.reads != 0);
case Op::HoldsUpgrade: return result(state.upgrades != 0);
case Op::ReadDepth: return result(state.reads);
case Op::WriteDepth: return result(state.writes);
case Op::UpgradeDepth: return result(state.upgrades);
case Op::Policy: return result(state.recursive);
case Op::WaitingRead: case Op::WaitingWrite: case Op::WaitingUpgrade:
    // No operation enqueues waiters in the single-owner implementation.
    return result(0);
case Op::Exit: case Op::ExitWrite:
    if (!state.writes) fail_sync(synchronization, nullptr, operation == Op::Exit ?
        u"The calling thread does not hold the lock." : u"The write lock is being released without being held.");
    --state.writes;
    return {};
case Op::ExitRead:
    if (!state.reads) fail_sync(synchronization, nullptr, u"The read lock is being released without being held.");
    --state.reads;
    return {};
case Op::ExitUpgrade:
    if (!state.upgrades) fail_sync(synchronization, nullptr, u"The upgradeable lock is being released without being held.");
    --state.upgrades;
    return {};
case Op::Set:
    // Set remains legal after disposal of a ManualResetEventSlim.
    state.current = 1;
    return {};
case Op::Reset:
    if (!args.empty() && amount < 0) invalid_count(amount, u"count", u"a non-negative value.");
    disposed();
    if (!args.empty()) state.initial = amount;
    state.current = state.initial;
    return {};
case Op::Signal: case Op::Add: case Op::TryAdd:
    if (amount <= 0) invalid_count(amount, u"signalCount", u"a non-negative and non-zero value.");
    disposed();
    if (operation == Op::Signal) {
        if (amount > state.current)
            fail_sync(invalid, nullptr, u"Invalid attempt made to decrement the event's count below zero.");
        state.current -= amount;
        return result(state.current == 0);
    }
    if (!state.current) {
        if (operation == Op::TryAdd) return result(0);
        fail_sync(invalid, nullptr, u"The event is already signaled and cannot be incremented.");
    }
    if (amount > INT32_MAX - state.current)
        fail_sync(invalid, nullptr, u"The increment operation would cause the CurrentCount to overflow.");
    state.current += amount;
    return operation == Op::TryAdd ? result(1) : Value{};
case Op::Release: {
    disposed();
    if (family == sp::KernelSemaphore && amount <= 0)
        invalid_count(amount, u"releaseCount", u"a non-negative and non-zero value.");
    if (amount <= 0) invalid_count(amount, u"releaseCount",
        u"The releaseCount argument must be greater than zero.", false, true);
    if (amount > state.maximum - state.current) site.error(6, "System.Threading.SemaphoreFullException");
    const int32_t previous = state.current;
    state.current += amount;
    return result(previous);
}
case Op::Register: case Op::Remove: {
    disposed();
    if (amount <= 0) invalid_count(amount, u"participantCount", u"a non-negative and non-zero value.");
    if (operation == Op::Remove) {
        if (amount > state.current) fail_sync(range, u"participantCount",
            u"The participantCount argument must be less than or equal the number of participants.");
        state.current -= amount;
        return {};
    }
    if (amount > 32767) invalid_count(amount, u"participantCount", u"less than or equal to '32767'.");
    if (amount > 32767 - state.current) {
        constexpr auto message = u"Adding participantCount participants would result in the number of participants "
                                 u"exceeding the maximum number allowed.";
        if (args.empty()) fail_sync(invalid, nullptr, message);
        fail_sync(range, u"participantCount", message);
    }
    state.current += amount;
    return phase();
}
case Op::WaitAsync:
    site.error(5, "SemaphoreSlim.WaitAsync requires CoreLib");
default: break;
}

const bool has_token = !args.empty() && args.back().kind == Kind::CancelToken;
const auto check_token = [&] {
    if (!has_token || !cancellation_requested(args.back().bits)) return;
    constexpr auto reason = "System.OperationCanceledException";
    const auto id = exception_id(reason, site);
    exception_types_.at(id - 1).cancellation = args.back().bits;
    throw Raised{{6, site.token, site.il, reason}, id};
};
const size_t timeout_index = operation == Op::SignalAndWait ? 2u : 0u;
const bool timed = args.size() > timeout_index && args[timeout_index].kind != Kind::CancelToken;
const bool interval = timed && args[timeout_index].kind == Kind::TimeSpan;
int64_t timeout = timed ? args[timeout_index].integer() : -1;
if (interval) {
    const auto ticks = args[timeout_index].numeric().bits;
    timeout = ticks > INT64_MAX ? -static_cast<int64_t>((0ull - ticks) / 10000)
                                : static_cast<int64_t>(ticks / 10000);
    if ((family == sp::Semaphore && timeout < -1) ||
        (family == sp::Barrier && (timeout < -1 || timeout > INT32_MAX))) {
        const auto message = family == sp::Semaphore ?
            u"The value needs to translate in milliseconds to -1 (signifying an infinite timeout), or be non-negative." :
            u"The specified timeout must represent a value between -1 and Int32.MaxValue, inclusive.";
        fail_sync(range, u"timeout", message, {storage_.box_i64(ticks, Kind::TimeSpan), Kind::Object},
                  strings_.create(interval_output(args[timeout_index].numeric(), {})));
    }
    if (family != sp::Semaphore && (timeout < -1 || timeout > INT32_MAX))
        invalid_count(timeout, u"timeout", timeout < -1 ? u"greater than or equal to '-1'." :
                      u"less than or equal to '2147483647'.", true);
}
// In .NET 10 the one-argument Int32 overload consumes an available permit
// first and treats a negative finite timeout as expired on the slow path.
if (family == sp::Semaphore && !has_token && !interval && timeout < -1) timeout = 0;
if (family == sp::Event || family == sp::Barrier || family == sp::Semaphore) disposed();
if (family == sp::Event || family == sp::Barrier) check_token();
if (timeout < -1) {
    if (family == sp::Semaphore)
        invalid_count(timeout, u"millisecondsTimeout",
            u"The timeout must represent a value between -1 and Int32.MaxValue, inclusive.", false, true);
    if (family == sp::Barrier)
        invalid_count(timeout, u"millisecondsTimeout",
            u"The specified timeout must represent a value between -1 and Int32.MaxValue, inclusive.", false, true);
    invalid_count(timeout, u"millisecondsTimeout", u"greater than or equal to '-1'.");
}
disposed();
if (family != sp::Event && family != sp::Barrier) check_token();
if (operation == Op::WaitOne || operation == Op::SignalAndWait) {
#include "vm/typed/sync_handle.inc"
}
if (operation == Op::Wait) {
    bool success = false;
    switch (family) {
    case sp::Barrier:
        if (!state.current) fail_sync(invalid, nullptr, u"The barrier has no registered participants.");
        // With a sole participant this is the last signal. A zero-time
        // unsuccessful wait rolls back its signal and leaves no arrival.
        success = state.current == 1;
        if (success) {
            const auto index = receiver.bits - 1;
            if (state.callback) {
                // User code can grow the synchronization pool. Reacquire the
                // state after the call, including on exceptional completion.
                state.posting = true;
                try {
                    invoke_delegate({state.callback, Kind::Delegate}, {receiver}, site);
                } catch (const Raised& fault) {
                    sync_states_[index].posting = false;
                    ++sync_states_[index].phase;
                    const auto* reason = "System.Threading.BarrierPostPhaseException";
                    const auto id = exception_id(reason, site);
                    exception_types_.at(id - 1).inner = fault.id;
                    throw Raised{{6, site.token, site.il, reason}, id};
                }
                sync_states_[index].posting = false;
            }
            ++sync_states_[index].phase;
        }
        break;
    case sp::Countdown: success = !state.current; break;
    case sp::Event: success = state.current != 0; break;
    case sp::Semaphore:
        success = state.current > 0;
        if (success) --state.current;
        break;
    default: site.error(3, "invalid wait family");
    }
    if (!success && timeout != 0) site.error(5, "blocking wait requires a scheduler");
    return timed ? result(success) : Value{};
}
if (operation == Op::Read) {
    if (!state.recursive && state.writes)
        fail_sync(recursion, nullptr, u"A read lock may not be acquired with the write lock held in this mode.");
    if (!state.recursive && state.reads)
        fail_sync(recursion, nullptr, u"Recursive read lock acquisitions not allowed in this mode.");
    if (state.reads == INT32_MAX) site.error(7, "reader recursion limit");
    ++state.reads;
} else if (operation == Op::Upgrade) {
    if (!state.recursive && state.upgrades)
        fail_sync(recursion, nullptr, u"Recursive upgradeable lock acquisitions not allowed in this mode.");
    if (!state.recursive && state.writes)
        fail_sync(recursion, nullptr, u"Upgradeable lock may not be acquired with write lock held in this mode. "
            u"Acquiring Upgradeable lock gives the ability to read along with an option to upgrade to a writer.");
    if (state.reads && !state.upgrades && !state.writes)
        fail_sync(recursion, nullptr, u"Upgradeable lock may not be acquired with read lock held.");
    if (state.upgrades == INT32_MAX) site.error(7, "upgrade recursion limit");
    ++state.upgrades;
} else if (operation == Op::Write || operation == Op::Enter || operation == Op::TryEnter) {
    if (family == sp::ReaderWriter) {
        if (!state.recursive && state.writes)
            fail_sync(recursion, nullptr, u"Recursive write lock acquisitions not allowed in this mode.");
        if (state.reads && (!state.recursive || (!state.upgrades && !state.writes)))
            fail_sync(recursion, nullptr, u"Write lock may not be acquired with read lock held. "
                u"This pattern is prone to deadlocks. Please ensure that read locks are released before taking "
                u"a write lock. If an upgrade is necessary, use an upgrade lock in place of the read lock.");
    }
    if (state.writes == INT32_MAX) site.error(7, "writer recursion limit");
    ++state.writes;
} else {
    site.error(3, "unknown synchronization operation");
}
return timed || operation == Op::TryEnter ? result(1) : Value{};
