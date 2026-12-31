#ifndef NOVACLR_VM_MANAGED_ACCESS_H
#define NOVACLR_VM_MANAGED_ACCESS_H

#include "base/kernel.h"
#include "gc/precise_heap.h"

#include <cstdint>

namespace novaclr::vm {

// Checked heap portion of a managed borrow. The heap must outlive the view.
// At each stop the frame publishes owner() for every live borrow, including
// aliases and values returned by other frames. The C++ view is not a root.
// The caller proves nominal type compatibility and authorizes the operation.
class ManagedAccess {
public:
    static ManagedAccess payload(gc::PreciseHeap& heap, gc::ObjectRef owner);
    // Exactly one verified prefix field. This does not authorize reading
    // the variable-length tail or modifying an already published string.
    static ManagedAccess string_field(gc::PreciseHeap& heap, gc::ObjectRef owner,
                                      std::uint32_t offset, std::uint32_t width);
    // Authorized indexing uses a read-only window of length UTF-16 units,
    // excluding the length prefix and trailing terminator.
    static ManagedAccess string_units(gc::PreciseHeap& heap, gc::ObjectRef owner);
    // Checked read-only string pinning includes the guaranteed trailing UTF-16
    // NUL terminator while still prohibiting mutation or escape past length.
    static ManagedAccess string_terminated_units(gc::PreciseHeap& heap, gc::ObjectRef owner);
    // Only after proving the private constructor's allocation and field use.
    // The heap grants this window once and revokes every alias on freeze.
    static ManagedAccess string_constructor(gc::PreciseHeap& heap, gc::ObjectRef owner);
    bool constructing_string() const noexcept { return constructing_string_; }
    // Check the complete String range, including backwards steps. Only
    // an active constructor's scoped writer may refer to unpublished units.
    void check_return() const;
    static ManagedAccess elements(gc::PreciseHeap& heap, gc::ObjectRef array,
                                  std::uint32_t first, std::uint32_t count);
    // The raw clone extent includes the immutable array length word. Only
    // the destination's elements are writable, even for split scalar stores.
    static ManagedAccess clone_array(gc::PreciseHeap& heap, gc::ObjectRef source,
                                     gc::ObjectRef destination, bool original);

    gc::ObjectRef owner() const noexcept { return owner_; }
    std::uint32_t offset_bytes() const noexcept { return offset_; }  // Relative to D.
    std::uint32_t size_bytes() const noexcept { return size_; }
    ManagedAccess slice(std::uint32_t start_bytes, std::uint32_t count_bytes) const;
    ManagedAccess read_only() const noexcept;
    bool writable_storage() const noexcept { return writable_ && !constructing_string_ && !clone_array_; }

    // The result of a reference load needs its own root before the next stop.
    gc::ObjectRef load_reference() const;
    void store_reference(gc::ObjectRef value) const;
    std::uint64_t load_bits() const;
    void store_bits(std::uint64_t bits) const;

    // R3 single executor. One bounded, non-suspending segment per operation.
    // The caller prechecks a larger operation and schedules its segments in
    // overlap-safe order, keeping both owners live across intermediate stops.
    static constexpr std::uint32_t max_batch_bytes = max_transfer_bytes;
    void copy_from(const ManagedAccess& source) const;
    void clear() const;

private:
    friend class ManagedAddress;
    static ManagedAccess string_range(gc::PreciseHeap& heap, gc::ObjectRef owner);
    ManagedAccess(gc::PreciseHeap& heap, gc::ObjectRef owner, std::uint32_t offset,
                  std::uint32_t size, bool writable) noexcept;
    void check_writable() const;
    void check_scalar() const;
    std::uint32_t checked_prefix(const std::uint8_t* data) const;
    bool reference_piece(std::uint32_t relative, std::uint32_t width) const;
    void transfer(const ManagedAccess* source) const;

    gc::PreciseHeap* heap_;
    gc::ObjectRef owner_;
    std::uint32_t offset_;
    std::uint32_t size_;
    bool writable_;
    bool constructing_string_ = false;
    bool clone_array_ = false;
    bool zero_padded_ = false;
};

}  // namespace novaclr::vm

#endif
