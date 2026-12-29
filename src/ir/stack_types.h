#ifndef NOVACLR_IR_STACK_TYPES_H
#define NOVACLR_IR_STACK_TYPES_H

#include "ir/frame_layout.h"
#include "ir/program.h"
#include "metadata/type_spec.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

namespace novaclr::ir::stack {

using Element = metadata::ElementType;

// A resolved storage type. Named types use binder-assigned module and closed
// type IDs. A zero root layout means a value type contains no references.
// Byref-like aggregates need field-level escape facts not represented here.
struct Type {
    Element element = Element::Void;
    uint64_t module = 0;
    uint64_t identity = 0;
    uint32_t root_layout = 0;
    Access access = Access::Direct;
    bool byref_like = false;
};

inline bool same_storage(const Type& a, const Type& b) noexcept {
    return a.element == b.element && a.module == b.module &&
           a.identity == b.identity && a.root_layout == b.root_layout && a.byref_like == b.byref_like;
}

// Parameters are in evaluation order, including any explicit receiver.
struct Signature {
    std::vector<Type> parameters;
    Type result;
};

struct Slot {
    Type type;
    Lifetime lifetime = Lifetime::None;
    bool initialized = true;
    bool is_null = false;

    Kind kind() const noexcept {
        if (is_null) {
            return Kind::Null;
        }
        if (type.access != Access::Direct) {
            return Kind::ByRef;
        }
        switch (type.element) {
        case Element::Void: return Kind::Void;
        case Element::I8: case Element::U8: return Kind::I64;
        case Element::NativeInt: case Element::NativeUInt: return Kind::NativeInt;
        case Element::R4: case Element::R8: return Kind::Float;
        case Element::Class: case Element::Object: case Element::String:
        case Element::Array: case Element::SzArray: return Kind::Reference;
        case Element::ValueType: return Kind::Value;
        default: return Kind::I32;  // Smaller integers after declaration validation.
        }
    }

    // GC-visible physical variable slots must be zeroed before publication,
    // even when IL definite assignment still prohibits reading their value.
    Root root() const noexcept {
        switch (kind()) {
        case Kind::Reference: case Kind::Null: return Root::Object;
        case Kind::ByRef: return Root::Interior;
        case Kind::Value: return type.root_layout ? Root::Aggregate : Root::None;
        default: return Root::None;
        }
    }

    FrameSlot frame_slot() const noexcept {
        return {kind(), root(), lifetime, initialized, type.root_layout, type.access};
    }
};

// Abstract transfer operations for the existing IR worklist. No runtime
// values, execution, or metadata pointers are retained. Branches copy State.
class State {
public:
    State(uint32_t token, uint16_t max_stack, Signature method,
          const std::vector<Type>& locals = {}, bool init_locals = false)
        : token_(token), max_stack_(max_stack), init_locals_(init_locals),
          method_(std::make_shared<const Signature>(std::move(method))) {
        validate_signature(*method_, 0);
        if (locals.size() > 65536) {
            reject(0, "local count limit", 7);
        }
        for (const Type& type : method_->parameters) {
            variables_.push_back({type, scope(type)});
        }
        for (const Type& type : locals) {
            validate(type, false, 0);
            // Zero does not represent a valid managed address.
            variables_.push_back({type, Lifetime::None, init_locals && type.access == Access::Direct});
        }
    }

    // Register order: arguments, locals, then bottom-to-top evaluation slots.
    const std::vector<Slot>& variables() const noexcept { return variables_; }
    const std::vector<Slot>& evaluation() const noexcept { return stack_; }

    // MaxStack bounds this abstract state. A compiled function can tighten
    // stack_capacity to its observed peak after reaching a fixed point.
    FrameLayout layout() const noexcept {
        const auto arguments = static_cast<uint32_t>(method_->parameters.size());
        const auto locals = static_cast<uint32_t>(variables_.size()) - arguments;
        const Slot result{method_->result, scope(method_->result)};
        return {arguments, locals, max_stack_, result.frame_slot(), {}, init_locals_};
    }

    std::vector<FrameSlot> slots() const {
        std::vector<FrameSlot> result;
        result.reserve(variables_.size() + stack_.size());
        for (const Slot& slot : variables_) {
            result.push_back(slot.frame_slot());
        }
        for (const Slot& slot : stack_) {
            result.push_back(slot.frame_slot());
        }
        return result;
    }

    void push(Type type, uint32_t il) {
        validate(type, false, il);
        if (type.access != Access::Direct) {
            reject(il, "managed address requires a proven origin");
        }
        append({type}, il);
    }

    void push_null(uint32_t il) {
        append({{}, Lifetime::None, true, true}, il);
    }

    void duplicate(uint32_t il) { append(top(il), il); }

    void pop(uint32_t il) {
        top(il);
        stack_.pop_back();
    }

    void load_argument(uint32_t index, uint32_t il) { load(argument(index, il), il); }
    void load_local(uint32_t index, uint32_t il) { load(local(index, il), il); }
    void store_argument(uint32_t index, uint32_t il) { store(argument(index, il), il); }
    void store_local(uint32_t index, uint32_t il) { store(local(index, il), il); }

    void address_local(uint32_t index, uint32_t il, bool read_only = false) {
        address(local(index, il), il, read_only);
    }

    void address_argument(uint32_t index, uint32_t il, bool read_only = false) {
        address(argument(index, il), il, read_only);
    }

    // The owning field/array verifier consumes the receiver separately.
    void store_heap_value(Type target, uint32_t il) {
        validate(target, false, il);
        if (target.access != Access::Direct || !accepts(target, top(il))) {
            reject(il, "invalid heap store or escaping managed address");
        }
        stack_.pop_back();
    }

    void load_indirect(Type type, uint32_t il) {
        validate(type, false, il);
        const auto& pointer = top(il);
        if (type.access != Access::Direct || pointer.kind() != Kind::ByRef ||
            !same_storage(pointer.type, type)) {
            reject(il, "indirect load type mismatch");
        }
        stack_.back() = evaluated({type});
    }

    void store_indirect(Type type, uint32_t il) {
        validate(type, false, il);
        if (stack_.size() < 2) {
            reject(il, "indirect store underflow");
        }
        const auto& pointer = stack_[stack_.size() - 2];
        if (type.access != Access::Direct || pointer.type.access != Access::Writable ||
            !same_storage(pointer.type, type) || !accepts(type, stack_.back())) {
            reject(il, "invalid indirect store");
        }
        stack_.resize(stack_.size() - 2);
    }

    // Only signatures of independently verified non-capturing callees may
    // be used. Without alias information, any frame address can taint a
    // byref result. Validate all operands before consuming the first one.
    void call(const Signature& signature, uint32_t il) {
        validate_signature(signature, il);
        const auto count = signature.parameters.size();
        if (stack_.size() < count) {
            reject(il, "call argument underflow");
        }
        const auto base = stack_.size() - count;
        auto lifetime = scope(signature.result);
        for (size_t i = 0; i < count; ++i) {
            const Slot& actual = stack_[base + i];
            if (!accepts(signature.parameters[i], actual)) {
                reject(il, "call argument type mismatch");
            }
            if (lifetime != Lifetime::None && actual.lifetime == Lifetime::Frame) {
                lifetime = Lifetime::Frame;
            }
        }
        if (signature.result.element == Element::Void) {
            stack_.resize(base);
        } else if (count == 0) {
            append({signature.result, lifetime}, il);
        } else {
            stack_[base] = evaluated({signature.result, lifetime});
            stack_.resize(base + 1);
        }
    }

    void check_return(uint32_t il) const {
        const auto& result = method_->result;
        if (result.element == Element::Void) {
            if (!stack_.empty()) {
                reject(il, "void return with nonempty stack");
            }
        } else if (stack_.size() != 1 || !accepts(result, stack_.back()) ||
                   stack_.back().lifetime == Lifetime::Frame) {
            reject(il, "invalid return type, stack height or escaping frame address");
        }
    }

    // Called on an already discovered block. A changed join must requeue it.
    // Stage the stack so an incompatible later slot cannot widen earlier ones.
    [[nodiscard]] bool merge(const State& incoming, uint32_t target_il) {
        if (method_ != incoming.method_ || stack_.size() != incoming.stack_.size()) {
            reject(target_il, "different method or stack height at join");
        }
        auto joined = stack_;
        bool changed = false;
        for (size_t i = 0; i < joined.size(); ++i) {
            Slot& slot = joined[i];
            const auto& other = incoming.stack_[i];
            if (slot.is_null && other.kind() == Kind::Reference) {
                slot = other;
                changed = true;
            } else if (slot.kind() == Kind::ByRef && other.kind() == Kind::ByRef &&
                       same_storage(slot.type, other.type)) {
                if (other.type.access == Access::ReadOnly && slot.type.access == Access::Writable) {
                    slot.type.access = Access::ReadOnly;
                    changed = true;
                }
                changed |= shorten(slot, other);
            } else if (!(slot.is_null && other.is_null) && !accepts(slot.type, other)) {
                reject(target_il, "incompatible stack types at join");
            }
        }
        for (size_t i = 0; i < variables_.size(); ++i) {
            Slot& slot = variables_[i];
            const Slot& other = incoming.variables_[i];
            if (slot.initialized && !other.initialized) {
                slot.initialized = false;
                slot.lifetime = Lifetime::None;
                changed = true;
            } else if (slot.initialized) {
                changed |= shorten(slot, other);
            }
        }
        if (changed) {
            stack_.swap(joined);
        }
        return changed;
    }

private:
    [[noreturn]] void reject(uint32_t il, const char* reason, int32_t status = 3) const {
        throw Error{status, token_, il, reason};
    }

    void validate(Type type, bool allow_void, uint32_t il) const {
        if (type.byref_like) {
            reject(il, "byref-like value requires a field escape map", 5);
        }
        if (type.access != Access::Direct && type.access != Access::Writable &&
            type.access != Access::ReadOnly) {
            reject(il, "invalid address access");
        }
        switch (type.element) {
        case Element::Void:
            if (!allow_void || type.access != Access::Direct) {
                reject(il, "invalid void slot");
            }
            break;
        case Element::Class: case Element::Object: case Element::String:
        case Element::Array: case Element::SzArray: case Element::ValueType:
            if (!type.module || !type.identity ||
                (type.element != Element::ValueType && type.root_layout)) {
                reject(il, "missing or invalid resolved type identity");
            }
            return;
        case Element::Boolean: case Element::Char: case Element::I1: case Element::U1:
        case Element::I2: case Element::U2: case Element::I4: case Element::U4:
        case Element::I8: case Element::U8: case Element::R4: case Element::R8:
        case Element::NativeInt: case Element::NativeUInt:
            break;
        default:
            reject(il, "unresolved or unsupported stack type", 5);
        }
        if (type.module || type.identity || type.root_layout) {
            reject(il, "invalid scalar type identity");
        }
    }

    void validate_signature(const Signature& signature, uint32_t il) const {
        if (signature.parameters.size() > 65536) {
            reject(il, "parameter count limit", 7);
        }
        validate(signature.result, true, il);
        for (const Type& type : signature.parameters) {
            validate(type, false, il);
        }
    }

    static Lifetime scope(Type type) noexcept {
        return type.access == Access::Direct ? Lifetime::None : Lifetime::External;
    }

    static bool shorten(Slot& slot, const Slot& other) noexcept {
        if (slot.lifetime == Lifetime::External && other.lifetime == Lifetime::Frame) {
            slot.lifetime = Lifetime::Frame;
            return true;
        }
        return false;
    }

    static bool accepts(Type target, const Slot& actual) noexcept {
        const auto kind = Slot{target}.kind();
        if (actual.is_null) {
            return kind == Kind::Reference;
        }
        if (actual.kind() != kind) {
            return false;
        }
        if (kind == Kind::ByRef) {
            return same_storage(target, actual.type) &&
                   (target.access == Access::ReadOnly || actual.type.access == Access::Writable);
        }
        return (kind != Kind::Reference && kind != Kind::Value) || same_storage(target, actual.type);
    }

    // Use a deterministic representative for each CLI evaluation category.
    // R8 here denotes F, not a policy for runtime precision. A managed
    // address always retains the exact storage type of its referent.
    static Slot evaluated(Slot slot) noexcept {
        switch (slot.kind()) {
        case Kind::I32: slot.type.element = Element::I4; break;
        case Kind::I64: slot.type.element = Element::I8; break;
        case Kind::Float: slot.type.element = Element::R8; break;
        case Kind::NativeInt: slot.type.element = Element::NativeInt; break;
        default: break;
        }
        return slot;
    }

    void append(Slot slot, uint32_t il) {
        if (stack_.size() >= max_stack_) {
            reject(il, "stack exceeds MaxStack");
        }
        stack_.push_back(evaluated(slot));
    }

    const Slot& top(uint32_t il) const {
        if (stack_.empty()) {
            reject(il, "stack underflow");
        }
        return stack_.back();
    }

    Slot& argument(uint32_t index, uint32_t il) {
        if (index >= method_->parameters.size()) {
            reject(il, "invalid argument index");
        }
        return variables_[index];
    }

    Slot& local(uint32_t index, uint32_t il) {
        const auto base = method_->parameters.size();
        if (index >= variables_.size() - base) {
            reject(il, "invalid local index");
        }
        return variables_[base + index];
    }

    void load(const Slot& slot, uint32_t il) {
        if (!slot.initialized) {
            reject(il, "uninitialized local");
        }
        append(slot, il);
    }

    void store(Slot& slot, uint32_t il) {
        const Slot& value = top(il);
        if (!accepts(slot.type, value)) {
            reject(il, "variable type mismatch");
        }
        slot.initialized = true;
        slot.lifetime = value.lifetime;
        stack_.pop_back();
    }

    void address(const Slot& slot, uint32_t il, bool read_only) {
        if (!slot.initialized || slot.type.access != Access::Direct) {
            reject(il, "uninitialized or nested managed address");
        }
        Type type = slot.type;
        type.access = read_only ? Access::ReadOnly : Access::Writable;
        append({type, Lifetime::Frame}, il);
    }

    uint32_t token_;
    uint16_t max_stack_;
    bool init_locals_;
    std::shared_ptr<const Signature> method_;
    std::vector<Slot> variables_;
    std::vector<Slot> stack_;
};

}  // namespace novaclr::ir::stack

#endif
