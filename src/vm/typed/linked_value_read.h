#ifndef NOVACLR_VM_TYPED_LINKED_VALUE_READ_H
#define NOVACLR_VM_TYPED_LINKED_VALUE_READ_H

#include "vm/typed/task_value.h"

namespace novaclr::vm::typed {

// The receiver and its source token are local to the closure. AsTask can
// return a backing task, a shared cache entry, or a newly allocated task.
class LinkedValueRead final {
public:
    enum class Role { Awaiter, Value, State, Completed, Validate, Notify, Success, AsTask, Count };
    enum class Edge { None, Value, Object, Immediate, Token, Flags, Result,
                      AsSource, SourceStatus, SourceResult, SlowEnd, Child, FromResult, SourceTask, CompletedTask };
    struct Step {
        Edge edge = Edge::None;
        Role child = Role::Count;
        const Method* cast = nullptr;
    };
    struct Body {
        Function fn;
        std::vector<Step> steps;
    };
    // Only result readers bind the slow TaskAwaiter path. A wait can pump
    // continuations, so these bodies contain metadata, never task pointers.
    enum class WaitOp : uint8_t {
        Handle, Fail, Completed, Bits, Notify, Enabled, Success, Status, Wait,
        Infos, Cancellation, List, CanceledInfo, Mark, Count, Item, Read,
        Suppress, Guard, Finalizable, Dispatch, BodyCount,
        Pump, AllocateCanceled, GetTable, SuppressInternal, AsRef, Recast, As,
        Flags, Properties, Holder, Errors, Cause, Handled, Size, Items, VolatileObject, TableFlags,
        Unreachable, None
    };
    struct WaitStep {
        WaitOp op = WaitOp::None;
        const Method* target = nullptr;
    };
    struct WaitBody {
        Function fn;
        std::vector<WaitStep> steps;
    };
    const WaitBody& wait(WaitOp op) const { return wait_.at(static_cast<size_t>(op)); }
    // AsTask only. Original method bodies and projected VM operations are
    // deliberately separate, including for the pending-source constructor.
    enum class MaterialOp : uint8_t {
        Source, FromResult, FromException, Cancellation, Wrapper, Promise, Ready,
        TypeFromHandle, TypeEqual, Completed, BodyCount,
        SourceStatus, SourceResult, Register, Allocate, Initialize, SetFault, SetCanceled, ContainsRefs,
        SourceToken, SourceField, TokenField, CompletionAction, CancelField, ResultField, RuntimeType,
        DefaultTask, FalseTask, TrueTask, IntTasks, GenericType, BooleanType, IntegerType, LargeType,
        Unreachable, None
    };
    struct MaterialStep {
        MaterialOp op = MaterialOp::None;
        const Method* target = nullptr;
    };
    struct MaterialBody {
        Function fn;
        std::vector<MaterialStep> steps;
    };
    const MaterialBody& material(MaterialOp op) const { return material_.at(static_cast<size_t>(op)); }
    struct Status {
        uint32_t success = 0, fault = 0, canceled = 0;
        uint32_t pending_source = 0, success_source = 0, fault_source = 0, canceled_source = 0;
    };
    static const char* entry_name(TaskOp op, bool awaiter) {
        switch (op) {
        case TaskOp::AsTask: return awaiter ? nullptr : "AsTask";
        case TaskOp::IsCompleted: return "get_IsCompleted";
        case TaskOp::IsFaulted: return awaiter ? nullptr : "get_IsFaulted";
        case TaskOp::IsCanceled: return awaiter ? nullptr : "get_IsCanceled";
        case TaskOp::IsCompletedSuccessfully: return awaiter ? nullptr : "get_IsCompletedSuccessfully";
        case TaskOp::Result: return awaiter ? nullptr : "get_Result";
        case TaskOp::GetResult: return awaiter ? "GetResult" : nullptr;
        default: return nullptr;
        }
    }

    LinkedValueRead(const Module& core, uint32_t getter, uint32_t value_type, uint32_t awaiter_type, const Call& call);
    const Body& body(Role role) const { return bodies_.at(static_cast<size_t>(role)); }
    Role root() const { return root_; }
    Kind output() const { return output_; }
    Type owner() const { return owner_; }
    const Function& entry() const { return body(root_).fn; }
    const Status& status() const { return status_; }
    size_t bytes() const { return bytes_; }

private:
    struct Binder;
    Role root_;
    Kind output_;
    Type owner_;
    std::array<Body, static_cast<size_t>(Role::Count)> bodies_{};
    std::vector<WaitBody> wait_;
    std::vector<MaterialBody> material_;
    Status status_;
    size_t bytes_ = 0;
};

}  // namespace novaclr::vm::typed

#endif
