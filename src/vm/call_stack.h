#ifndef NOVACLR_VM_CALL_STACK_H
#define NOVACLR_VM_CALL_STACK_H

#include <cstdint>
#include <vector>

namespace novaclr::vm {

using Slot = std::uint64_t;
constexpr std::uint32_t no_slot = UINT32_MAX;

struct FrameSpec {
    std::uint32_t method;  // Opaque prepared instance leased by the driver.
    std::uint32_t token;   // Diagnostic only.
    std::uint32_t slot_count;
    std::uint32_t argument_count;
};

struct Frame {
    const FrameSpec spec;
    Slot* const slots;
    std::uint32_t pc;
    std::uint32_t il_offset;
};

// One owner and one active invocation. The driver validates call shapes, charges
// the original IL and records the call site before requesting another frame.
// All storage is reserved once. Frame and slot addresses remain stable until pop.
class CallStack {
public:
    // Only a closed program can bound every frame, including hidden calls.
    // Unknown widths keep the full requested slot reservation.
    CallStack(std::uint32_t max_depth, std::uint32_t max_slots,
              std::uint32_t max_frame_slots = UINT32_MAX);
    CallStack(const CallStack&) = delete;
    CallStack& operator=(const CallStack&) = delete;

    std::uint32_t depth() const noexcept;
    bool at_stop(std::uint32_t method, std::uint32_t pc, std::uint32_t il) const noexcept {
        if (frames_.empty()) {
            return false;
        }
        const auto& frame = frames_.back().frame;
        return frame.spec.method == method && frame.pc == pc && frame.il_offset == il;
    }
    std::uint32_t used_slots() const noexcept;
    Frame& at(std::uint32_t index);
    Frame& top();

    // Root arguments are copied as scalar bits. Register any managed positions
    // before publishing the first stop. Nested calls copy their root descriptions.
    Frame& enter(FrameSpec spec, const Slot* args, std::uint32_t count);
    Frame& enter_i32(FrameSpec spec, const std::int32_t* args, std::uint32_t count);
    // Reserve a zeroed root. The typed store installs every argument and
    // its ownership before execution, initialization or the first stop.
    Frame& enter_typed(FrameSpec spec);
    Frame& call(FrameSpec spec, std::uint32_t first_arg,
                std::uint32_t resume_pc, std::uint32_t result_slot);
    // Consume the current activation, inheriting only its caller's
    // continuation. Its Frame and slot views expire on success.
    void replace_i32(FrameSpec spec, std::uint32_t first_arg);
    void ret(std::uint32_t source);  // Single slot, or no_slot for void.
    // The typed store validates every borrowed position before publishing
    // a result. It installs both the raw slot and its roots, so do not copy
    // the old source bits over the narrowed result. No stop in this handoff.
    template<class Values>
    void ret(std::uint32_t source, Values& values, bool read_only_borrows) {
        const auto destination = return_slot(source);
        values.returned(source, destination, read_only_borrows);
        finish_return();
    }
    void discard();                  // No result, no change to the caller's PC.
    void clear() noexcept;

    // Only active positions are roots. After raw scalar writes or changes of
    // address owner the driver must update this metadata before the next stop.
    void set_reference(std::uint32_t frame, std::uint32_t slot,
                       std::uintptr_t address, std::uint64_t generation);
    void set_owner(std::uint32_t frame, std::uint32_t slot,
                   std::uintptr_t address, std::uint64_t generation);
    void clear_root(std::uint32_t frame, std::uint32_t slot);

    // The typed side table checks the physical root map at a stop. A zero
    // owner describes an ordinary slot, including a managed reference.
    bool root_matches(std::uint32_t frame, std::uint32_t slot, std::uintptr_t owner,
                      std::uint64_t generation) const noexcept {
        if (frame >= frames_.size() || slot >= frames_[frame].frame.spec.slot_count) {
            return false;
        }
        const auto& root = roots_[frames_[frame].begin + slot];
        return root.owner == owner && root.generation == generation;
    }

    // Invoke only on a stopped stack. The visitor must not mutate the stack.
    // Duplicate live positions can designate the same object during a handoff.
    template<class Visit>
    void visit_roots(Visit&& visit) const {
        for (std::uint32_t i = 0; i < used_slots(); ++i) {
            const Root& root = roots_[i];
            if (root.generation != 0) {
                const auto address = root.owner ? root.owner : static_cast<std::uintptr_t>(slots_[i]);
                visit(address, root.generation);
            }
        }
    }

private:
    struct Record {
        Frame frame;
        std::uint32_t begin;
        std::uint32_t resume_pc;
        std::uint32_t result_slot;
    };

    struct Root {
        std::uintptr_t owner;  // Zero for direct references, read from the actual slot.
        std::uint64_t generation;  // Zero for scalars, dead slots and null.
    };

    Frame& push(FrameSpec spec, std::uint32_t resume_pc, std::uint32_t result_slot);
    Frame& start(FrameSpec spec, const void* args, std::uint32_t count);
    std::uint32_t return_slot(std::uint32_t source) const;
    void finish_return();
    std::uint32_t position(std::uint32_t frame, std::uint32_t slot);

    const std::uint32_t max_depth_;
    const std::uint32_t max_slots_;
    std::vector<Record> frames_;
    std::vector<Slot> slots_;
    std::vector<Root> roots_;
};

}  // namespace novaclr::vm

#endif
