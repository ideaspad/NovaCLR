#ifndef NOVACLR_VM_TYPED_LINKED_THREAD_POOL_H
#define NOVACLR_VM_TYPED_LINKED_THREAD_POOL_H

#include "vm/typed/ambient.h"

#include <map>
#include <string>

namespace novaclr::vm::typed {

// Symbols belong to the pinned implementation, never to the user assembly.
// Only physical operands resolved in that image can denote these operations.
class LinkedThreadPool final {
public:
    enum class Routine {
        Unsupported, Queue, QueueState, UnsafeQueue, Capture, Current, Initialize, IsDefault,
        ThrowNull, ArgumentName, NullCtor, ObjectCtor, BaseCtor, ItemCtor, BaseExecute, Execute,
        Enqueue, ConcurrentEnqueue, TryEnqueue, EnsureRequested, Request, WindowsFlag, WindowsRequest,
        DispatchAddress, Create, Submit, Close, Handle, GetThread, Exchange, CompareExchange,
        CompareHandle, Read, Write, Invoke, CompareWide, As, AsRef,
        CaptureCtor, CaptureExecute, ClassInit, ClosureInit, ClosureCtor, Shim, HasNotifications,
        RunCaptured, ActionCtor, ActionInvoke
    };
    enum class Field {
        Unsupported, ThreadSlot, ExecutionContext, DefaultContext, Suppressed, DefaultFlag, WorkQueue,
        Callback, State, Logging, Experiment, Assignable, WorkItems, Separated, Outstanding,
        Segment, Slots, Mask, Positions, Tail, Sequence, Item, Windows, Work, Zero, VolatileValue,
        CapturedCallback, CapturedState, Context, ContextShim, Closure, Notifications
    };
    LinkedThreadPool(const Module& core, uint32_t definition, Type delegate, bool state);
    const Function& body(Routine id) const { return functions_.at(id); }
    const Method& entry() const { return *body(entry_).method; }
    Routine root() const { return entry_; }
    const Image& image() const { return core_.image; }
    const Signature& signature() const { return signature_; }
    size_t bytes() const { return bytes_; }
    Routine call(uint32_t token) const {
        const auto at = calls_.find(token);
        return at == calls_.end() ? Routine::Unsupported : at->second;
    }
    Field field(uint32_t token) const {
        const auto at = fields_.find(token);
        return at == fields_.end() ? Field::Unsupported : at->second;
    }
    const std::u16string& text(uint32_t token) const { return literals_.at(token); }

private:
    const Module& core_;
    Routine entry_ = Routine::Unsupported;
    Signature signature_;
    size_t bytes_ = 0;
    std::map<Routine, Function> functions_;
    std::map<uint32_t, Routine> calls_;
    std::map<uint32_t, Field> fields_;
    std::map<uint32_t, std::u16string> literals_;
};

}  // namespace novaclr::vm::typed
#endif
