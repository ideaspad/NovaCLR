#ifndef NOVACLR_VM_TYPED_LINKED_SEMAPHORE_SLIM_H
#define NOVACLR_VM_TYPED_LINKED_SEMAPHORE_SLIM_H

#include "vm/typed/async_bind.h"
#include "vm/typed/plan.h"
#include "vm/typed/sync_primitive.h"

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace novaclr::vm::typed {

// Verified CoreLib IL closure for System.Threading.SemaphoreSlim, its nested
// TaskNode waiter queue, and its direct CoreLib helper/exception dependencies.
// Bare-load plans without framework assemblies never instantiate this graph.
struct LinkedSemaphoreSlim {
    enum Target : uint8_t {
        Ctor1, Ctor2, CurrentCount, AvailableWaitHandle,
        Wait0, WaitToken, WaitSpan, WaitSpanToken, WaitInt, WaitIntToken,
        WaitAsync0, WaitAsyncToken, WaitAsyncInt, WaitAsyncSpan, WaitAsyncSpanToken, WaitAsyncIntToken,
        Release0, Release1, Dispose0,
        Cctor, WaitCore, WaitUntilCountOrTimeout, CreateAndAddAsyncWaiter, RemoveAsyncWaiter,
        WaitAsyncCore, DisposeBool, CheckDispose, TaskNodeCtor, StrongBoxCtor, ObjectCtor,
        FullExCtor, ObjDisposedThrowIf, ThrowHelperDisposed, ObjDisposedCtor1, ObjDisposedCtor2,
        ArgOutOfRangeCtor3, OpCanceledCtor2, ArgNullThrowIfNull,
        MonitorEnter, MonitorExit, MonitorThrowLockTaken,
        MathMin, TimeSpanTotalMs, TimeoutUpdate, EnvTickCount64, EnvIsSingleProc,
        SpinWaitCctor, SpinWaitGetCount, SpinWaitSpinOnce, SpinWaitSpinOnceCore,
        CtGetNone, CtIsCanceled, CtCanBeCanceled, CtThrowIfCanceled, CtThrowOpCanceled,
        CtUnsafeRegister, CtRegister4, CtrDispose,
        SrInitialCountWrong, SrMaxCountWrong, SrReleaseCountWrong, SrTimeoutWrong,
        SrSpanTimeoutWrong, SrFullException, SrObjectDisposedGeneric, SrOperationCanceled,
        SrArgMustBeFalse, SrArgOutOfRange,
        FirstService,
        SvcResource = FirstService,
        SvcMonitorTryEnterFast, SvcMonitorExitFast, SvcMonitorEnterSlow, SvcMonitorExitSlow,
        SvcMonitorPulse, SvcMonitorWait, SvcActionObjectCtor, SvcTaskNodeBaseCtor,
        SvcTaskFromResult, SvcTaskFromCanceled, SvcTaskTrySetResult, SvcTaskGetAwaiter,
        SvcTaskAwaiterGetResult, SvcWaitUntilCountOrTimeoutAsync,
        SvcCtsIsCanceled, SvcCtsRegister, SvcCtrUnregister, SvcCtrWaitCallback,
        SvcSyncContextCurrent, SvcExecContextCapture, SvcGcSuppressFinalize,
        SvcManualResetEventCtor, SvcEventWaitHandleReset, SvcEventWaitHandleSet, SvcWaitHandleDispose,
        SvcObjectGetType, SvcTypeFullName, SvcExceptionSetHResult, SvcSystemExCtor,
        SvcInvalidOpExCtor, SvcArgExCtor2, SvcOpCanceledExCtor1, SvcOpCanceledSetToken,
        SvcArgNullThrow, SvcArgOutOfRangeThrowIfLessThan,
        SvcKernel32TickCount64, SvcEnvProcessorCount,
        SvcThreadSpinWait, SvcThreadYield, SvcThreadSleep, SvcThreadOptimalSpin,
        Size
    };

    enum Field : uint8_t {
        None,
        SemCurrentCount, SemMaxCount, SemWaitCount, SemPulsedCount,
        SemLockObj, SemWaitHandle, SemAsyncHead, SemAsyncTail, SemCancelHandler,
        BoxValue, NodePrev, NodeNext, TimeSpanTicks,
        SpinCountStatic, SpinCountField,
        CtSource, CtrId, CtrNode, CbRegistrations,
        ObjDisposedName, ArgOutOfRangeActual
    };

    enum class TypeTag : uint8_t {
        None, Int32, TimeSpan, CancelToken, CancelReg, SpinWait, OperationCanceled
    };

    struct Body {
        Function fn;
        std::vector<Field> fields;
        std::vector<Target> calls;
        std::vector<TypeTag> types;
        std::map<size_t, std::u16string> literals;
        bool has_return = false;
        uint32_t cancel_handler_fn = 0; // verified ldftn target in SemaphoreSlim..cctor
    };

    std::array<Body, Size> bodies;
    const Module* module = nullptr;
    uint32_t sem_type = 0;
    uint32_t task_node_type = 0;
    uint32_t op_canceled_type = 0;
    size_t bytes = 0;
    size_t literal_units = 0;

    static Target entry(const Call& call) {
        if (call.builtin != Builtin::SyncPrimitive ||
            call.owner != Type{Kind::SyncPrimitive, sync_primitive::Semaphore} ||
            !call.signature.instance || call.specialization)
            return Size;
        const auto op = static_cast<sync_primitive::Op>(call.id);
        const auto& p = call.signature.parameters;
        const auto& r = call.signature.result;
        if (op == sync_primitive::Op::Construct) {
            if (p.size() == 1 && p[0] == Type{Kind::I32}) return Ctor1;
            if (p.size() == 2 && p[0] == Type{Kind::I32} && p[1] == Type{Kind::I32}) return Ctor2;
            return Size;
        }
        if (op == sync_primitive::Op::Current && p.empty()) return CurrentCount;
        if (op == sync_primitive::Op::Project && p.empty()) return AvailableWaitHandle;
        if (op == sync_primitive::Op::Dispose && p.empty()) return Dispose0;
        if (op == sync_primitive::Op::Release) {
            if (p.empty()) return Release0;
            if (p.size() == 1 && p[0] == Type{Kind::I32}) return Release1;
            return Size;
        }
        if (op == sync_primitive::Op::Wait) {
            if (p.empty() && r.kind == Kind::Void) return Wait0;
            if (p.size() == 1 && p[0] == Type{Kind::CancelToken} && r.kind == Kind::Void) return WaitToken;
            if (p.size() == 1 && p[0] == Type{Kind::TimeSpan} && r == Type{Kind::I32}) return WaitSpan;
            if (p.size() == 2 && p[0] == Type{Kind::TimeSpan} && p[1] == Type{Kind::CancelToken} &&
                r == Type{Kind::I32})
                return WaitSpanToken;
            if (p.size() == 1 && p[0] == Type{Kind::I32} && r == Type{Kind::I32}) return WaitInt;
            if (p.size() == 2 && p[0] == Type{Kind::I32} && p[1] == Type{Kind::CancelToken} &&
                r == Type{Kind::I32})
                return WaitIntToken;
            return Size;
        }
        if (op == sync_primitive::Op::WaitAsync) {
            if (p.empty() && r == Type{Kind::TaskValue}) return WaitAsync0;
            if (p.size() == 1 && p[0] == Type{Kind::CancelToken} && r == Type{Kind::TaskValue})
                return WaitAsyncToken;
            if (p.size() == 1 && p[0] == Type{Kind::I32} && r == async_bool.task) return WaitAsyncInt;
            if (p.size() == 1 && p[0] == Type{Kind::TimeSpan} && r == async_bool.task) return WaitAsyncSpan;
            if (p.size() == 2 && p[0] == Type{Kind::TimeSpan} && p[1] == Type{Kind::CancelToken} &&
                r == async_bool.task)
                return WaitAsyncSpanToken;
            if (p.size() == 2 && p[0] == Type{Kind::I32} && p[1] == Type{Kind::CancelToken} &&
                r == async_bool.task)
                return WaitAsyncIntToken;
            return Size;
        }
        return Size;
    }

    static bool candidate(const Call& call) { return entry(call) != Size; }
};

}  // namespace novaclr::vm::typed

#endif
