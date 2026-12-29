#ifndef NOVACLR_VM_TYPED_SYNC_PRIMITIVE_H
#define NOVACLR_VM_TYPED_SYNC_PRIMITIVE_H

#include "vm/typed/bind_extension.h"
#include <chrono>
#include <thread>

namespace novaclr::vm::typed::sync_primitive {

// Invocation-local synchronization slots use small positive indices.
// Thread references can outlive both the invocation and their owner.
inline constexpr uint32_t thread_tag = 0x80000000u;

enum Family : uint32_t {
    Lock = 1, ReaderWriter, Countdown, Event, Semaphore, Barrier,
    Handle, EventHandle, AutoEvent, ManualEvent, Mutex, KernelSemaphore, LegacyReaderWriter, ThreadData, ActiveThread,
    LazyInt, LazyMetadata
};
enum class Op : uint32_t {
    Construct, Dispose, Enter, TryEnter, Exit, Held,
    Read, Write, Upgrade, ExitRead, ExitWrite, ExitUpgrade,
    Readers, ReadDepth, WriteDepth, UpgradeDepth, HoldsRead, HoldsWrite, HoldsUpgrade,
    WaitingRead, WaitingWrite, WaitingUpgrade, Policy,
    Current, Initial, IsSet, SpinCount, Set, Reset, Signal, Add, TryAdd,
    Wait, Release, Phase, Participants, Remaining, Register, Remove,
    Project, WaitOne, SetEvent, ResetEvent, ReleaseMutex, SignalAndWait, WaitAny, WaitAll,
    SpinCtor, SpinEnter, SpinTry, SpinExit, SpinHeld, SpinOwner, Tracking, Count, NextYield, SpinOnce,
    SpinReset, SpinUntil,
    LegacyRead, LegacyWrite, LegacyExitRead, LegacyExitWrite, LegacyUpgrade, LegacyDowngrade,
    LegacySave, LegacyRestore, LegacyReader, LegacyWriter, LegacySequence, LegacyWritersSince,
    CookieEquals, CookieEqual, CookieUnequal,
    AllocateSlot, NameSlot, FindSlot, FreeSlot, ReadSlot, StoreSlot,
    EnterScope, ReleaseScope, UserOnly, SessionOnly, SetUserOnly, SetSessionOnly,
    CurrentThread, ManagedId, Alive, ResetAbort, Abort, Suspend, Restart, JoinSelf,
    LazyDefault, LazyImmediate, LazyBoolean, LazyMode, LazyCreated, LazyValue, LazyTag, LazyString,
    EnsureObject, EnsureFactory, EnsureLocked, EnsureFlag, EnsureFlagFactory,
    WaitAsync
};

inline bool constructor(uint32_t id) {
    return id == static_cast<uint32_t>(Op::Construct) ||
           (id >= static_cast<uint32_t>(Op::LazyDefault) && id <= static_cast<uint32_t>(Op::LazyMode));
}

struct LazyState {
    int32_t metadata = 0;
    int32_t value = 0;
    uint32_t fault = 0;
    uint32_t mode = 2;
    bool created = false;
    bool active = false;
};

// Each slot belongs to one invocation. Handles do not escape to fields,
// cross contexts or store references to managed objects or frame slots.
struct State {
    uint32_t family = 0;
    bool disposed = false;
    bool recursive = false;
    int32_t current = 0;
    int32_t initial = 0;
    int32_t maximum = 0;
    int32_t spins = 0;
    int32_t reads = 0;
    int32_t writes = 0;
    int32_t upgrades = 0;
    uint64_t phase = 0;
    uint32_t writer_sequence = 1;
    uint32_t callback = 0;
    bool posting = false;
    uint32_t projection = 0;
    uint32_t source = 0;
    bool auto_reset = false;
    LazyState lazy;
};

inline constexpr auto threading =
    "System.Threading, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";

inline bool valid(uint32_t id) { return id >= Lock && id <= LazyMetadata; }
inline bool lazy(uint32_t id) { return id == LazyInt || id == LazyMetadata; }

inline uint32_t spin_type(const Module& module, uint32_t row) {
    if (assembly_type_ref(module, row, "SpinLock", "System.Threading", threading)) return 1;
    if (assembly_type_ref(module, row, "SpinWait", "System.Threading", threading)) return 2;
    return 0;
}

inline bool spin_binding(const BindingRequest& request, uint32_t tag, Call& result) {
    const auto name = request.name;
    const auto sig = request.shape;
    constexpr Type integer{Kind::I32}, flag{Kind::ByRef, 2}, span{Kind::TimeSpan};
    const auto method = [&](Op op, Type output, std::initializer_list<Type> args = {}) {
        result = {{output, args, true}, {Kind::SpinValue, tag}, request.token,
                  Builtin::SyncPrimitive, static_cast<uint32_t>(op)};
        return true;
    };
    if (tag == 1) {
        if (name == ".ctor" && sig.end({0x20, 1, 1, 2})) return method(Op::SpinCtor, {}, {integer});
        if (name == "get_IsHeld" && sig.end({0x20, 0, 2})) return method(Op::SpinHeld, integer);
        if (name == "get_IsHeldByCurrentThread" && sig.end({0x20, 0, 2})) return method(Op::SpinOwner, integer);
        if (name == "get_IsThreadOwnerTrackingEnabled" && sig.end({0x20, 0, 2})) return method(Op::Tracking, integer);
        if (name == "Enter" && sig.end({0x20, 1, 1, 0x10, 2})) return method(Op::SpinEnter, {}, {flag});
        if (name == "TryEnter") {
            if (sig.end({0x20, 1, 1, 0x10, 2})) return method(Op::SpinTry, {}, {flag});
            if (sig.end({0x20, 2, 1, 8, 0x10, 2})) return method(Op::SpinTry, {}, {integer, flag});
            auto shape = sig;
            return shape.take({0x20, 2, 1, 0x11}) && shape.runtime("TimeSpan") && shape.end({0x10, 2}) &&
                   method(Op::SpinTry, {}, {span, flag});
        }
        if (name == "Exit" && sig.end({0x20, 0, 1})) return method(Op::SpinExit, {});
        if (name == "Exit" && sig.end({0x20, 1, 1, 2})) return method(Op::SpinExit, {}, {integer});
    } else {
        if (name == "get_Count" && sig.end({0x20, 0, 8})) return method(Op::Count, integer);
        if (name == "get_NextSpinWillYield" && sig.end({0x20, 0, 2})) return method(Op::NextYield, integer);
        if (name == "Reset" && sig.end({0x20, 0, 1})) return method(Op::SpinReset, {});
        if (name == "SpinOnce" && sig.end({0x20, 0, 1})) return method(Op::SpinOnce, {});
        if (name == "SpinOnce" && sig.end({0x20, 1, 1, 8})) return method(Op::SpinOnce, {}, {integer});
        if (name == "SpinUntil") {
            auto shape = sig;
            const bool no_timeout = shape.take({0, 1, 1});
            if ((!no_timeout && !shape.take({0, 2, 2})) || !shape.take({0x15, 0x12}) ||
                !shape.runtime("Func`1") || !shape.take({1, 2})) return false;
            const auto& tables = request.module.tables;
            for (uint32_t rid = 1; rid <= tables.count(27); ++rid) {
                Shape spec(request.module, tables.blob(tables.get(27, rid, 0)));
                if (!spec.take({0x15, 0x12}) || !spec.runtime("Func`1") || !spec.end({1, 2})) continue;
                Signature invocation{no_timeout ? Type{} : integer, {{Kind::Delegate, 0x1b000000u | rid}}, false};
                if (!no_timeout) {
                    const bool ms = shape.take({8});
                    if (!ms && !(shape.take({0x11}) && shape.runtime("TimeSpan"))) return false;
                    invocation.parameters.push_back(ms ? integer : span);
                }
                if (!shape.end()) return false;
                result = {invocation, {}, request.token, Builtin::SyncPrimitive, static_cast<uint32_t>(Op::SpinUntil)};
                return true;
            }
        }
    }
    return false;
}

inline bool accepts(uint32_t expected, uint32_t actual) {
    return valid(actual) && (expected == actual ||
           (expected == LazyInt && actual == LazyMetadata) ||
           (expected == Handle && actual >= Handle && actual <= KernelSemaphore) ||
           (expected == EventHandle && (actual == AutoEvent || actual == ManualEvent)));
}

inline bool disposable(Type type) {
    return type.kind == Kind::SyncPrimitive && valid(type.token) && !lazy(type.token) && type.token != Lock &&
           type.token != LegacyReaderWriter && type.token != ThreadData && type.token != ActiveThread;
}

#include "vm/typed/sync_thread_bind.inc"

inline uint32_t identity(const Module& module, uint32_t row) {
    constexpr std::string_view names[]{"", "Lock", "ReaderWriterLockSlim", "CountdownEvent",
                                       "ManualResetEventSlim", "SemaphoreSlim", "Barrier", "WaitHandle", "EventWaitHandle",
                                       "AutoResetEvent", "ManualResetEvent", "Mutex", "Semaphore", "ReaderWriterLock"};
    if (!row || row > module.tables.count(1)) return 0;
    const auto& tables = module.tables;
    const auto name = tables.string(tables.get(1, row, 1));
    if (name == "LocalDataStoreSlot" && data_slot_type(module, row)) return ThreadData;
    if (tables.string(tables.get(1, row, 2)) != "System.Threading") return 0;
    if (name == "Thread" && assembly_type_ref(module, row, "Thread", "System.Threading", thread_assembly))
        return ActiveThread;
    if (name == names[Lock] && runtime_type(module, row, name, "System.Threading")) return Lock;
    if (name == names[Handle] && runtime_type(module, row, name, "System.Threading")) return Handle;
    for (uint32_t id = ReaderWriter; id <= LegacyReaderWriter; ++id) {
        if (id == Handle) continue;
        if (name == names[id] && assembly_type_ref(module, row, name, "System.Threading", threading)) return id;
    }
    return 0;
}

enum Tag : uint8_t { Nothing, Void, Boolean, Integer = 8, Long = 10, Interval = 17, Token, Policy, Mode, WaitRef };

inline bool consume(Shape& shape, Tag tag) {
    if (tag == WaitRef) return shape.take({0x12}) && shape.runtime("WaitHandle", "System.Threading");
    if (tag < Interval) return shape.take({static_cast<uint8_t>(tag)});
    if (!shape.take({0x11})) return false;
    if (tag == Interval) return shape.runtime("TimeSpan");
    if (tag == Token) return shape.runtime("CancellationToken", "System.Threading");
    uint32_t type = 0;
    return shape.type_ref(type) && assembly_type_ref(shape.module(), type & 0xffffff,
        tag == Mode ? "EventResetMode" : "LockRecursionPolicy", "System.Threading", threading);
}

inline Type stack(Tag tag) {
    if (tag == Void) return {};
    if (tag == Long) return {Kind::I64};
    if (tag == Interval) return {Kind::TimeSpan};
    if (tag == Token) return {Kind::CancelToken};
    if (tag == WaitRef) return {Kind::SyncPrimitive, Handle};
    return {Kind::I32};
}

inline bool barrier_action(const Module& module, Shape shape) {
    uint32_t token = 0;
    return shape.take({0x15, 0x12}) && shape.runtime("Action`1") && shape.take({1, 0x12}) &&
           shape.type_ref(token) && identity(module, token & 0xffffffu) == Barrier && shape.end();
}

#include "vm/typed/sync_legacy_bind.inc"
#include "vm/typed/sync_scope_bind.inc"

#include "vm/typed/sync_lazy_bind.inc"
#include "vm/typed/sync_ensure_bind.inc"

inline bool bind(const BindingRequest& request, Call& result) {
    if ((request.parent & 7) == 4) return lazy_binding(request, result);
    if (request.instantiated) return ensure_binding(request, result);
    if ((request.parent & 7) != 1 || request.instantiated || request.method_arity ||
        request.forwarding_exception || request.int_comparer) return false;
    const auto family = identity(request.module, request.parent >> 3);
    if (family == ActiveThread && thread_binding(request, result)) return true;
    if (scope_binding(request, family, result)) return true;
    if (family == LegacyReaderWriter || (!family && cookie_type(request.module, request.parent >> 3)))
        return legacy_binding(request, family, result);
    if (!family) {
        const auto tag = spin_type(request.module, request.parent >> 3);
        return tag && spin_binding(request, tag, result);
    }
    const Type owner{Kind::SyncPrimitive, family};
    const auto match = [&](Op op, Tag output, Tag first = Nothing, Tag second = Nothing) {
        auto sig = request.shape;
        const auto n = static_cast<uint8_t>(second ? 2 : first ? 1 : 0);
        if (!sig.take({0x20, n}) || !consume(sig, output) || (first && !consume(sig, first)) ||
            (second && !consume(sig, second)) || !sig.end()) return false;
        result = {{stack(output), {}, true}, owner, request.token, Builtin::SyncPrimitive, static_cast<uint32_t>(op)};
        if (first) result.signature.parameters.push_back(stack(first));
        if (second) result.signature.parameters.push_back(stack(second));
        return true;
    };
    const auto name = request.name;
    if (name == ".ctor") {
        if (family == Barrier) {
            auto shape = request.shape;
            if (shape.take({0x20, 2, 1, 8}) && barrier_action(request.module, shape)) {
                const auto& tables = request.module.tables;
                for (uint32_t rid = 1; rid <= tables.count(27); ++rid) {
                    Shape spec(request.module, tables.blob(tables.get(27, rid, 0)));
                    if (!barrier_action(request.module, spec)) continue;
                    result = {{{}, {{Kind::I32}, {Kind::Delegate, 0x1b000000u | rid}}, true}, owner,
                              request.token, Builtin::SyncPrimitive, static_cast<uint32_t>(Op::Construct)};
                    return true;
                }
            }
        }
        if (family == EventHandle || family == Mutex || family == KernelSemaphore) {
            if (options_constructor(request, family, result)) return true;
            const auto prefix = family == Mutex ? 1u : 2u;
            auto sig = request.shape;
            const bool out = sig.take({0x20, static_cast<uint8_t>(prefix + 2), 1});
            if (out || sig.take({0x20, static_cast<uint8_t>(prefix + 1), 1})) {
                if (!consume(sig, family == KernelSemaphore ? Integer : Boolean) ||
                    (prefix == 2 && !consume(sig, family == EventHandle ? Mode : Integer)) ||
                    !sig.take({0x0e}) || (out && !sig.take({0x10, 2})) || !sig.end()) return false;
                Signature ctor{{}, {}, true};
                ctor.parameters.assign(prefix, Type{Kind::I32});
                ctor.parameters.push_back({Kind::String});
                if (out) ctor.parameters.push_back({Kind::ByRef, 2});
                result = {ctor, owner, request.token, Builtin::SyncPrimitive, 0};
                return true;
            }
        }
        switch (family) {
        case Lock: return match(Op::Construct, Void);
        case ReaderWriter: return match(Op::Construct, Void) || match(Op::Construct, Void, Policy);
        case Countdown: case Barrier: return match(Op::Construct, Void, Integer);
        case Event: return match(Op::Construct, Void) || match(Op::Construct, Void, Boolean) ||
                           match(Op::Construct, Void, Boolean, Integer);
        case Semaphore: return match(Op::Construct, Void, Integer) || match(Op::Construct, Void, Integer, Integer);
        case EventHandle: return match(Op::Construct, Void, Boolean, Mode);
        case AutoEvent: case ManualEvent: return match(Op::Construct, Void, Boolean);
        case Mutex: return match(Op::Construct, Void) || match(Op::Construct, Void, Boolean);
        case KernelSemaphore: return match(Op::Construct, Void, Integer, Integer);
        default: return false;
        }
    }
    if (name == "Dispose" && family <= Handle && disposable(owner)) return match(Op::Dispose, Void);
    if ((name == "get_AvailableWaitHandle" && family == Semaphore) ||
        (name == "get_WaitHandle" && (family == Event || family == Countdown)))
        return match(Op::Project, WaitRef);
    if ((family == Barrier && name == "SignalAndWait") ||
        ((family == Semaphore || family == Countdown || family == Event) && name == "Wait")) {
        return match(Op::Wait, Void) || match(Op::Wait, Void, Token) ||
               match(Op::Wait, Boolean, Integer) || match(Op::Wait, Boolean, Interval) ||
               match(Op::Wait, Boolean, Integer, Token) || match(Op::Wait, Boolean, Interval, Token);
    }
    const auto timed = [&](Op op) { return match(op, Boolean, Integer) || match(op, Boolean, Interval); };
    switch (family) {
    case EventHandle:
        if (name == "Set") return match(Op::SetEvent, Boolean);
        if (name == "Reset") return match(Op::ResetEvent, Boolean);
        break;
    case Mutex:
        if (name == "ReleaseMutex") return match(Op::ReleaseMutex, Void);
        break;
    case KernelSemaphore:
        if (name == "Release") return match(Op::Release, Integer) || match(Op::Release, Integer, Integer);
        break;
    case Handle:
        if (name == "WaitAny" || name == "WaitAll") {
            const bool all = name == "WaitAll";
            const uint8_t output = all ? 2 : 8;
            for (uint8_t arity = 1; arity <= 3; ++arity) {
                auto sig = request.shape;
                if (!sig.take({0, arity, output, 0x1d}) || !consume(sig, WaitRef)) continue;
                Signature shape{stack(Integer), {{Kind::SyncArray}}, false};
                if (arity >= 2) {
                    const bool ms = sig.take({8});
                    if (!ms && !consume(sig, Interval)) return false;
                    shape.parameters.push_back(stack(ms ? Integer : Interval));
                }
                if (arity == 3) {
                    if (!sig.take({2})) return false;
                    shape.parameters.push_back(stack(Boolean));
                }
                if (!sig.end()) return false;
                result = {shape, {}, request.token, Builtin::SyncPrimitive,
                          static_cast<uint32_t>(all ? Op::WaitAll : Op::WaitAny)};
                return true;
            }
        }
        if (name == "Close") return match(Op::Dispose, Void);
        if (name == "WaitOne")
            return match(Op::WaitOne, Boolean) || timed(Op::WaitOne) ||
                   match(Op::WaitOne, Boolean, Integer, Boolean) || match(Op::WaitOne, Boolean, Interval, Boolean);
        if (name == "SignalAndWait") {
            auto sig = request.shape;
            const bool pair = sig.take({0, 2, 2});
            if ((!pair && !sig.take({0, 4, 2})) || !consume(sig, WaitRef) || !consume(sig, WaitRef)) return false;
            Signature shape{stack(Boolean), {owner, owner}, false};
            if (!pair) {
                const bool ms = sig.take({8});
                if (!ms && !consume(sig, Interval)) return false;
                if (!sig.take({2})) return false;
                shape.parameters.push_back(stack(ms ? Integer : Interval));
                shape.parameters.push_back(stack(Boolean));
            }
            if (!sig.end()) return false;
            result = {shape, {}, request.token, Builtin::SyncPrimitive, static_cast<uint32_t>(Op::SignalAndWait)};
            return true;
        }
        break;
    case Lock:
        if (name == "Enter") return match(Op::Enter, Void);
        if (name == "TryEnter") return match(Op::TryEnter, Boolean) || timed(Op::TryEnter);
        if (name == "Exit") return match(Op::Exit, Void);
        if (name == "get_IsHeldByCurrentThread") return match(Op::Held, Boolean);
        break;
    case ReaderWriter:
        if (name == "EnterReadLock") return match(Op::Read, Void);
        if (name == "EnterWriteLock") return match(Op::Write, Void);
        if (name == "EnterUpgradeableReadLock") return match(Op::Upgrade, Void);
        if (name == "TryEnterReadLock") return timed(Op::Read);
        if (name == "TryEnterWriteLock") return timed(Op::Write);
        if (name == "TryEnterUpgradeableReadLock") return timed(Op::Upgrade);
        if (name == "ExitReadLock") return match(Op::ExitRead, Void);
        if (name == "ExitWriteLock") return match(Op::ExitWrite, Void);
        if (name == "ExitUpgradeableReadLock") return match(Op::ExitUpgrade, Void);
        if (name == "get_CurrentReadCount") return match(Op::Readers, Integer);
        if (name == "get_RecursiveReadCount") return match(Op::ReadDepth, Integer);
        if (name == "get_RecursiveWriteCount") return match(Op::WriteDepth, Integer);
        if (name == "get_RecursiveUpgradeCount") return match(Op::UpgradeDepth, Integer);
        if (name == "get_IsReadLockHeld") return match(Op::HoldsRead, Boolean);
        if (name == "get_IsWriteLockHeld") return match(Op::HoldsWrite, Boolean);
        if (name == "get_IsUpgradeableReadLockHeld") return match(Op::HoldsUpgrade, Boolean);
        if (name == "get_WaitingReadCount") return match(Op::WaitingRead, Integer);
        if (name == "get_WaitingWriteCount") return match(Op::WaitingWrite, Integer);
        if (name == "get_WaitingUpgradeCount") return match(Op::WaitingUpgrade, Integer);
        if (name == "get_RecursionPolicy") return match(Op::Policy, Policy);
        break;
    case Countdown:
        if (name == "get_CurrentCount") return match(Op::Current, Integer);
        if (name == "get_InitialCount") return match(Op::Initial, Integer);
        if (name == "get_IsSet") return match(Op::IsSet, Boolean);
        if (name == "Reset") return match(Op::Reset, Void) || match(Op::Reset, Void, Integer);
        if (name == "Signal") return match(Op::Signal, Boolean) || match(Op::Signal, Boolean, Integer);
        if (name == "AddCount") return match(Op::Add, Void) || match(Op::Add, Void, Integer);
        if (name == "TryAddCount") return match(Op::TryAdd, Boolean) || match(Op::TryAdd, Boolean, Integer);
        break;
    case Event:
        if (name == "Set") return match(Op::Set, Void);
        if (name == "Reset") return match(Op::Reset, Void);
        if (name == "get_IsSet") return match(Op::IsSet, Boolean);
        if (name == "get_SpinCount") return match(Op::SpinCount, Integer);
        break;
    case Semaphore:
        if (name == "get_CurrentCount") return match(Op::Current, Integer);
        if (name == "Release") return match(Op::Release, Integer) || match(Op::Release, Integer, Integer);
        if (name == "WaitAsync") {
            auto sig = request.shape;
            if (sig.take({0x20, 0, 0x12}) && sig.runtime("Task", "System.Threading.Tasks") && sig.end()) {
                result = {{{Kind::TaskValue}, {}, true}, owner, request.token,
                          Builtin::SyncPrimitive, static_cast<uint32_t>(Op::WaitAsync)};
                return true;
            }
            auto sig2 = request.shape;
            if (sig2.take({0x20, 1, 0x12}) && sig2.runtime("Task", "System.Threading.Tasks") &&
                consume(sig2, Token) && sig2.end()) {
                result = {{{Kind::TaskValue}, {{Kind::CancelToken}}, true}, owner, request.token,
                          Builtin::SyncPrimitive, static_cast<uint32_t>(Op::WaitAsync)};
                return true;
            }
            constexpr Type bool_task{Kind::TaskValue, 5};
            const auto match_bool_async = [&](Tag first, Tag second = Nothing) {
                auto probe = request.shape;
                const auto n = static_cast<uint8_t>(second ? 2 : 1);
                if (!probe.take({0x20, n, 0x15, 0x12}) || !probe.runtime("Task`1", "System.Threading.Tasks") ||
                    !probe.take({1, 2}) || !consume(probe, first) ||
                    (second && !consume(probe, second)) || !probe.end()) return false;
                result = {{bool_task, {stack(first)}, true}, owner, request.token,
                          Builtin::SyncPrimitive, static_cast<uint32_t>(Op::WaitAsync)};
                if (second) result.signature.parameters.push_back(stack(second));
                return true;
            };
            return match_bool_async(Integer) || match_bool_async(Interval) ||
                   match_bool_async(Integer, Token) || match_bool_async(Interval, Token);
        }
        break;
    case Barrier:
        if (name == "get_CurrentPhaseNumber") return match(Op::Phase, Long);
        if (name == "get_ParticipantCount") return match(Op::Participants, Integer);
        if (name == "get_ParticipantsRemaining") return match(Op::Remaining, Integer);
        if (name == "AddParticipant") return match(Op::Register, Long);
        if (name == "AddParticipants") return match(Op::Register, Long, Integer);
        if (name == "RemoveParticipant") return match(Op::Remove, Void);
        if (name == "RemoveParticipants") return match(Op::Remove, Void, Integer);
        break;
    default: break;
    }
    return false;
}

}  // namespace novaclr::vm::typed::sync_primitive

#endif
