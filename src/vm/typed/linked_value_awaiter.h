#ifndef NOVACLR_VM_TYPED_LINKED_VALUE_AWAITER_H
#define NOVACLR_VM_TYPED_LINKED_VALUE_AWAITER_H

#include "vm/typed/linked_value_read.h"

namespace novaclr::vm::typed {

// Keep the result constructor, the copying awaiter and the read closures
// under the same authenticated scalar instance. Borrowed inputs never escape.
class LinkedValueAwaiter final {
public:
    LinkedValueAwaiter(const Module& core, uint32_t getter, uint32_t value_type, uint32_t awaiter_type,
                       const Call& call);

    static const AsyncScalar* scalar(Type type) {
        for (const auto& family : async_scalars)
            if (type == family.value || type == family.value_awaiter) return &family;
        return nullptr;
    }

    static bool candidate(const Call& call) {
        if (call.builtin == Builtin::TaskValue && !call.specialization && call.signature.parameters.empty()) {
            const auto op = static_cast<TaskOp>(call.id);
            if (call.owner == Type{Kind::TaskValue})
                return !call.signature.instance && op == TaskOp::Completed && call.signature.result == call.owner;
            if (call.owner == Type{Kind::ValueTaskInt, 1}) {
                if (op == TaskOp::AsTask)
                    return call.signature.instance && call.signature.result == Type{Kind::TaskValue};
                return call.signature.result == call.owner &&
                       (call.signature.instance ? op == TaskOp::Preserve : op == TaskOp::ValueCompleted);
            }
        }
        const auto* family = scalar(call.owner);
        if (!family || !call.signature.instance || call.specialization) return false;
        if (call.builtin == Builtin::TaskValueCtor)
            return call.owner == family->value && call.id == static_cast<uint32_t>(TaskOp::ValueCtor) &&
                   call.signature.result == Type{} && call.signature.parameters.size() == 1 &&
                   call.signature.parameters.front() == family->payload;
        if (call.builtin != Builtin::TaskValue || !call.signature.parameters.empty()) return false;
        const auto op = static_cast<TaskOp>(call.id);
        if (call.owner == family->value && op == TaskOp::GetAwaiter)
            return call.signature.result == family->value_awaiter;
        if (op == TaskOp::AsTask || op == TaskOp::Preserve)
            return call.owner == family->value &&
                   call.signature.result == (op == TaskOp::AsTask ? family->task : family->value);
        const bool payload = op == TaskOp::GetResult || op == TaskOp::Result;
        return call.signature.result == (payload ? family->payload : Type{Kind::I32}) &&
               LinkedValueRead::entry_name(op, call.owner == family->value_awaiter) != nullptr;
    }

    bool matches(const Call& call, uint32_t token) const {
        return call.builtin == Builtin::LinkedValueAwaiter && call.method == token && !call.specialization &&
               call.owner == input_ && !call.id && call.signature.result == output_ &&
               call.signature.instance == !completed_ && (initializes() ? call.signature.parameters.size() == 1 &&
               call.signature.parameters.front() == argument_ : call.signature.parameters.empty());
    }

    const Image& image() const { return image_; }
    const Function& getter() const { return entry_.method ? entry_ : read_->entry(); }
    bool completed() const { return completed_; }
    bool preserves() const { return read_ && entry_.method; }
    const LinkedValueRead* read_program() const { return read_.get(); }
    const Function& constructor() const { return copy_; }
    Type output() const { return output_; }
    size_t bytes() const {
        return (read_ ? read_->bytes() : 0) + (entry_.method ? entry_.method->il_size : 0) +
               (copy_.method ? copy_.method->il_size : 0);
    }
    enum class Field { None, Result, Object, Token, Capture };
    bool initializes() const { return argument_.kind != Kind::Void; }
    Type argument() const { return argument_; }
    Type input() const { return input_; }
    Field store(size_t pc) const { return stores_.at(pc); }

private:
    const Image& image_;
    void bind_initializer(const Module& core, uint32_t getter, uint32_t type);
    void bind_preserve(const Module& core, uint32_t getter, uint32_t type, uint32_t awaiter, const Call& call);
    Type input_, output_, argument_;
    bool completed_ = false;
    std::vector<Field> stores_;
    std::unique_ptr<LinkedValueRead> read_;
    Function entry_, copy_;
};

}  // namespace novaclr::vm::typed

#endif
