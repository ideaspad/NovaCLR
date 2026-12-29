#ifndef NOVACLR_VM_TYPED_FRAME_MAP_H
#define NOVACLR_VM_TYPED_FRAME_MAP_H

#include "ir/frame_layout.h"
#include "vm/typed/plan.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace novaclr::vm::typed {

struct LinkedFunction;

// Retained verification maps in one plan, including separately linked graphs.
inline constexpr size_t frame_map_limit = 128u * 1024u * 1024u;

struct FrameVariable {
    // The declaration for a variable, the verified projection for a stack item.
    // Named tokens and aggregate layouts belong to this function's own image.
    Type type;
    ir::FrameSlot slot;
    // A byref-like value (such as a span) can borrow its backing store
    // without itself being a managed pointer.
    ir::stack::Lifetime backing = ir::stack::Lifetime::None;
};

struct FramePoint {
    // Fixed arguments (including this), locals, then the evaluation stack on
    // instruction entry. Optional varargs are additional runtime-only I4 slots
    // between arguments and locals. An unassigned variable can still own roots.
    std::vector<FrameVariable> slots;
};

struct FrameMap {
    ir::FrameLayout layout;

    // A plan copy retains the image and method, but has its own Function
    // objects. Same-width closures of one MethodDef must remain distinct.
    bool belongs_to(const Image& image, const Function& fn,
                    const LinkedFunction* linked = nullptr) const noexcept;

    // pc is a decoded instruction index. Unreachable instructions have no
    // map. Identical points can share storage until the owning plan dies.
    const FramePoint* point(uint32_t pc) const noexcept {
        if (pc >= indices_.size() || indices_[pc] == UINT32_MAX) {
            return nullptr;
        }
        return &points_[indices_[pc]];
    }

    // Charge retained capacity, including deduplicated point storage only
    // once. This excludes allocator metadata and temporary verifier state.
    size_t storage_bytes() const noexcept {
        return sizeof(*this) + indices_.capacity() * sizeof(uint32_t) +
               points_.capacity() * sizeof(FramePoint) + slots_bytes_ +
               arguments_.capacity() * sizeof(uint64_t);
    }

private:
    friend struct FrameMapBuilder;
    std::vector<uint32_t> indices_;
    std::vector<FramePoint> points_;
    size_t slots_bytes_ = 0;
    const Image* image_ = nullptr;
    const Method* method_ = nullptr;
    uint32_t owner_ = 0;
    uint32_t owner_instance_ = 0;
    bool linked_ = false;
    size_t declaring_count_ = 0;
    // Declaring and method arguments, followed by local closure signature
    // facts or linked image identities. All retained capacity is charged above.
    std::vector<uint64_t> arguments_;
};

// Throws ir::Error before publication on a verification or resource failure.
std::shared_ptr<const FrameMap> verify_frame(const Module& module, const Plan& plan,
                                             const Function& function);
std::shared_ptr<const FrameMap> verify_linked_frame(const LinkedFunction& linked);

}  // namespace novaclr::vm::typed

#endif
