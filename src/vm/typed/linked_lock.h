#ifndef NOVACLR_VM_TYPED_LINKED_LOCK_H
#define NOVACLR_VM_TYPED_LINKED_LOCK_H

#include "vm/typed/plan.h"
#include "vm/typed/linked_environment.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>

namespace novaclr::vm::typed {

// Verified .NET 10 System.Private.CoreLib IL graph for System.Threading.Lock
// and System.Threading.Lock+Scope. Only physical operands resolved in the
// pinned CoreLib image can denote these operations.
class LinkedLock final {
public:
    enum class Op : uint32_t {
        None = 0,
        LockCtor,
        Enter,
        EnterScope,
        ScopeDispose,
        TryEnter,
        TryEnterMs,
        TryEnterTimeSpan,
        Exit,
        IsHeldByCurrentThread,
    };

    enum class Routine : uint16_t {
        Unsupported = 0,
        // Public Lock / Lock.Scope entry points (all real CoreLib IL)
        LockCtor,
        Enter,
        EnterScope,
        ScopeDispose,
        TryEnter,
        TryEnterMs,
        TryEnterTimeSpan,
        Exit,
        IsHeldByCurrentThread,
        // Internal CoreLib IL callees
        LockCctor,
        DetermineMaxSpinCount,
        DetermineMinSpinCount,
        IsSingleProcessor,
        EnvIsSingleProcessor,
        EnterAndGetThreadId,
        TryEnterOutlined,
        TryEnterInlined,
        TryEnterSlow,
        ExitThreadId,
        ExitImpl,
        ScopeCtor,
        StateCtorLock,
        StateCtorU32,
        StateTryLock,
        StateUnlock,
        StateCompareExchange,
        StateSetIsLocked,
        StateShouldNonWaiter,
        StateHasAnyWaiters,
        StateOpEquality,
        ThreadIdCtor,
        ThreadIdGetId,
        ThreadIdIsInit,
        ThreadIdCurrentNoInit,
        ThreadIdInitCurrent,
        WaitHandleToTimeoutMs,
        TimeSpanTotalMs,
        ThrowSyncLockExit,
        SrLockExitMsg,
        SrLockRecursionMsg,
        ObjectCtor,
        // Audited VM/OS service boundaries (exact CoreLib methods, no IL emulation)
        Kernel32GetCurrentThreadId,
        EnvProcessorCount,
        AppContextGetInt16,
        InterlockedCompareExchangeU32,
        InterlockedDecrementU32,
        SrGetResourceString,
        SyncLockExCtor,
        LockRecursionExCtor,
        ThrowIfLessThanI32,
        ThrowIfLessThanI64,
        ThrowIfGreaterThanI64,
    };

    enum class Field : uint16_t {
        Unsupported = 0,
        LockOwningThreadId,
        LockState,
        LockRecursionCount,
        LockSpinCount,
        LockMaxSpinCount,
        LockMinSpinCount,
        ScopeLockObj,
        ScopeThreadId,
        StateValue,
        ThreadIdSlot,
        ThreadIdValue,
        TimeSpanTicks,
    };

    static bool candidate(const Module& source, uint32_t token, Call& result, Op& op);

    LinkedLock(const Module& core, uint32_t definition, Op op, const Call& call);

    const Module& module() const noexcept { return core_; }
    const Image& image() const noexcept { return core_.image; }
    const Function& body(Routine id) const { return functions_.at(id); }
    const Method& entry() const { return *body(entry_).method; }
    Routine root() const noexcept { return entry_; }
    Op operation() const noexcept { return op_; }
    const Call& call_shape() const noexcept { return call_; }
    size_t bytes() const noexcept { return bytes_; }
    const LinkedEnvironment& environment() const { return environment_.value(); }

    Routine call(uint32_t token) const noexcept {
        const auto at = calls_.find(token);
        return at == calls_.end() ? Routine::Unsupported : at->second;
    }

    Field field(uint32_t token) const noexcept {
        const auto at = fields_.find(token);
        return at == fields_.end() ? Field::Unsupported : at->second;
    }

    const std::u16string& text(uint32_t token) const { return literals_.at(token); }

private:
    const Module& core_;
    std::optional<LinkedEnvironment> environment_;
    Op op_ = Op::None;
    Routine entry_ = Routine::Unsupported;
    Call call_{};
    size_t bytes_ = 0;
    std::map<Routine, Function> functions_;
    std::map<uint32_t, Routine> calls_;
    std::map<uint32_t, Field> fields_;
    std::map<uint32_t, std::u16string> literals_;
};

}  // namespace novaclr::vm::typed

#endif
