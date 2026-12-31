#include "call_stack.h"

#include "base/kernel.h"

#include <algorithm>

namespace novaclr::vm {
namespace {

void validate_root(std::uintptr_t address, std::uint64_t generation) {
    if ((address == 0) != (generation == 0)) {
        throw Failure{Error::BadArgument, "invalid frame root identity"};
    }
}

}  // namespace

CallStack::CallStack(std::uint32_t max_depth, std::uint32_t max_slots, std::uint32_t max_frame_slots)
    : max_depth_(max_depth),
      max_slots_(static_cast<std::uint32_t>(std::min<std::uint64_t>(
          max_slots, std::uint64_t{max_depth} * max_frame_slots))) {
    // Reject unrepresentable caller limits even when the physical bound
    // would fit. No push or replacement may grow these vectors after entry.
    if (max_depth > frames_.max_size() || max_slots > slots_.max_size() ||
        max_slots > roots_.max_size()) {
        throw Failure{Error::LimitExceeded, "frame storage exceeds address space"};
    }
    frames_.reserve(max_depth);
    slots_.reserve(max_slots_);
    roots_.reserve(max_slots_);
}

std::uint32_t CallStack::depth() const noexcept {
    return static_cast<std::uint32_t>(frames_.size());
}

std::uint32_t CallStack::used_slots() const noexcept {
    return static_cast<std::uint32_t>(slots_.size());
}

Frame& CallStack::at(std::uint32_t index) {
    if (index >= depth()) {
        throw Failure{Error::BadArgument, "invalid frame index"};
    }
    return frames_[index].frame;
}

Frame& CallStack::top() {
    if (frames_.empty()) {
        throw Failure{Error::WrongState, "empty call stack"};
    }
    return frames_.back().frame;
}

Frame& CallStack::push(FrameSpec spec, std::uint32_t resume_pc, std::uint32_t result_slot) {
    if (spec.argument_count > spec.slot_count) {
        throw Failure{Error::InternalError, "arguments exceed frame size"};
    }
    const auto begin = used_slots();
    if (depth() >= max_depth_ || spec.slot_count > max_slots_ - begin) {
        const auto reason = depth() >= max_depth_ ? "frame depth limit" : "frame slot limit";
        throw Failure{Error::LimitExceeded, reason, unknown_offset,
                      frames_.empty() ? unknown_offset : top().il_offset,
                      frames_.empty() ? spec.token : top().spec.token};
    }
    // Capacity is fixed, so no allocation or publication of a partially built
    // frame can interrupt this handoff. Resizing clears reused slots and roots.
    slots_.resize(begin + spec.slot_count);
    roots_.resize(begin + spec.slot_count);
    Slot* slots = spec.slot_count == 0 ? nullptr : slots_.data() + begin;
    frames_.push_back({{spec, slots, 0, unknown_offset}, begin, resume_pc, result_slot});
    return top();
}

Frame& CallStack::start(FrameSpec spec, const void* args, std::uint32_t count) {
    if (!frames_.empty()) {
        throw Failure{Error::WrongState, "root frame already active"};
    }
    if (count != spec.argument_count || (count != 0 && args == nullptr)) {
        throw Failure{Error::BadArgument, "invalid entry arguments"};
    }
    return push(spec, 0, no_slot);
}

Frame& CallStack::enter(FrameSpec spec, const Slot* args, std::uint32_t count) {
    Frame& frame = start(spec, args, count);
    if (count != 0) {
        std::copy_n(args, count, frame.slots);
    }
    return frame;
}

Frame& CallStack::enter_i32(FrameSpec spec, const std::int32_t* args, std::uint32_t count) {
    Frame& frame = start(spec, args, count);
    for (std::uint32_t i = 0; i < count; ++i) {
        frame.slots[i] = static_cast<std::uint32_t>(args[i]);
    }
    return frame;
}

Frame& CallStack::enter_typed(FrameSpec spec) {
    if (!frames_.empty()) {
        throw Failure{Error::WrongState, "root frame already active"};
    }
    return push(spec, 0, no_slot);
}

Frame& CallStack::call(FrameSpec spec, std::uint32_t first_arg,
                       std::uint32_t resume_pc, std::uint32_t result_slot) {
    const Frame& caller = top();
    const auto count = caller.spec.slot_count;
    if (first_arg > count || spec.argument_count > count - first_arg ||
        (result_slot != no_slot && result_slot >= count)) {
        throw Failure{Error::InternalError, "invalid call positions", unknown_offset,
                      caller.il_offset, caller.spec.token};
    }
    const auto source = frames_.back().begin + first_arg;
    Frame& target = push(spec, resume_pc, result_slot);
    if (spec.argument_count != 0) {
        std::copy_n(slots_.data() + source, spec.argument_count, target.slots);
        std::copy_n(roots_.data() + source, spec.argument_count, roots_.data() + frames_.back().begin);
    }
    return target;
}

void CallStack::replace_i32(FrameSpec spec, std::uint32_t first_arg) {
    const auto& current = top();
    const auto begin = frames_.back().begin;
    const auto count = spec.argument_count;
    if (count > spec.slot_count || first_arg > current.spec.slot_count ||
        count > current.spec.slot_count - first_arg) {
        throw Failure{Error::InternalError, "invalid replacement argument range",
                      unknown_offset, current.il_offset, current.spec.token};
    }
    if (spec.slot_count > max_slots_ - begin) {
        throw Failure{Error::LimitExceeded, "frame slot limit",
                      unknown_offset, current.il_offset, current.spec.token};
    }
    for (std::uint32_t i = 0; i < count; ++i) {
        if (roots_[begin + first_arg + i].generation) {
            throw Failure{Error::Unsupported, "managed argument in scalar frame transfer",
                          unknown_offset, current.il_offset, current.spec.token};
        }
    }
    // The destination starts at or below the source. Move arguments forward
    // before shrinking the old frame, then zero every other position.
    for (std::uint32_t i = 0; i < count; ++i) {
        slots_[begin + i] = static_cast<std::uint32_t>(slots_[begin + first_arg + i]);
    }
    const auto resume = frames_.back().resume_pc;
    const auto result = frames_.back().result_slot;
    slots_.resize(begin + count);
    slots_.resize(begin + spec.slot_count);
    roots_.resize(begin);
    roots_.resize(begin + spec.slot_count);
    frames_.pop_back();
    auto* slots = spec.slot_count == 0 ? nullptr : slots_.data() + begin;
    frames_.push_back({{spec, slots, 0, unknown_offset}, begin, resume, result});
}

std::uint32_t CallStack::return_slot(std::uint32_t source) const {
    if (depth() < 2) {
        throw Failure{Error::WrongState, "missing return continuation"};
    }
    const auto& callee = frames_.back();
    if ((source == no_slot) != (callee.result_slot == no_slot) ||
        (source != no_slot && source >= callee.frame.spec.slot_count)) {
        throw Failure{Error::InternalError, "invalid return position", unknown_offset,
                      callee.frame.il_offset, callee.frame.spec.token};
    }
    return callee.result_slot;
}

void CallStack::ret(std::uint32_t source) {
    const auto result = return_slot(source);
    // Publish both the value and its owner before dropping the callee. No stop
    // or managed callback may occur during this transition.
    if (source != no_slot) {
        const auto& callee = frames_.back();
        const auto dest = frames_[depth() - 2].begin + result;
        slots_[dest] = slots_[callee.begin + source];
        roots_[dest] = roots_[callee.begin + source];
    }
    finish_return();
}

void CallStack::finish_return() {
    auto& caller = frames_[depth() - 2];
    caller.frame.pc = frames_.back().resume_pc;
    caller.frame.il_offset = unknown_offset;
    discard();
}

void CallStack::discard() {
    if (frames_.empty()) {
        throw Failure{Error::WrongState, "cannot pop empty stack"};
    }
    const auto begin = frames_.back().begin;
    frames_.pop_back();
    roots_.resize(begin);
    slots_.resize(begin);
}

void CallStack::clear() noexcept {
    frames_.clear();
    roots_.clear();
    slots_.clear();
}

std::uint32_t CallStack::position(std::uint32_t frame, std::uint32_t slot) {
    if (slot >= at(frame).spec.slot_count) {
        throw Failure{Error::BadArgument, "invalid frame root position"};
    }
    return frames_[frame].begin + slot;
}

void CallStack::set_reference(std::uint32_t frame, std::uint32_t slot,
                              std::uintptr_t address, std::uint64_t generation) {
    validate_root(address, generation);
    const auto index = position(frame, slot);
    slots_[index] = address;
    roots_[index] = {0, generation};
}

void CallStack::set_owner(std::uint32_t frame, std::uint32_t slot,
                          std::uintptr_t address, std::uint64_t generation) {
    validate_root(address, generation);
    roots_[position(frame, slot)] = {address, generation};
}

void CallStack::clear_root(std::uint32_t frame, std::uint32_t slot) {
    roots_[position(frame, slot)] = {};
}

}  // namespace novaclr::vm
