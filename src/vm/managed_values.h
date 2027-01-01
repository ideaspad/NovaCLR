#ifndef NOVACLR_VM_MANAGED_VALUES_H
#define NOVACLR_VM_MANAGED_VALUES_H

#include "vm/call_stack.h"
#include "vm/managed_access.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace novaclr::types {
struct StackLayout;
struct NullableLayout;
}

namespace novaclr::vm {

class ManagedValues;
class ResourceWindow;

// Interior address with lifetime and access rights, never reconstructed from
// integer slot bits. Its ManagedValues instance must outlive all of its uses.
class ManagedAddress {
public:
    std::uint32_t size_bytes() const noexcept { return size_; }
    gc::ObjectRef owner() const noexcept;
    bool belongs_to(const gc::PreciseHeap& heap) const noexcept;
    // A null byref is a distinct value. An empty slice may still own an array.
    bool is_null() const noexcept { return null_; }
    // An empty clearing request can also use a null base, but it is
    // not an ordinary CLI byref and must keep its restricted use.
    bool ordinary_null() const noexcept { return null_ && !zero_only_ && !pending_zero_; }
    ManagedAddress slice(std::uint32_t offset, std::uint32_t size) const;
    ManagedAddress advance(std::int64_t delta_bytes) const;
    // Only for authorized managed address comparisons. Returns exact modular
    // offset within the same root, or a fixed midpoint sentinel for disjoint
    // roots without inspecting raw host pointers.
    std::uintptr_t byte_offset(const ManagedAddress& target) const;
    // 64-bit Slot form for Service::ByteDistance (sign-extended on same root,
    // INT64_MIN sentinel on disjoint roots; rejects zero-only windows).
    std::uint64_t byte_distance(const ManagedAddress& target) const;
    bool are_same(const ManagedAddress& target) const;
    // The service authenticates the caller, its local declaration and
    // index. Check the exact active storage, independent of slot contents.
    bool is_caller_local(std::uint32_t index) const;
    // For verified alignment probes only. Never export the underlying address.
    std::uint32_t alignment_bits() const;
    bool contains_reference() const;  // Includes partial and stack byref fields.
    bool contains_function() const;   // Includes any overlapping 0x1b function pointer slot.
    bool is_exact_function_slot() const;
    bool complete_function_slots() const;
    bool same_typed_function_elements(const ManagedAddress& source, std::uint32_t count) const;
    // Validates the original permission even for a zero-length operation.
    void check_block_permission(bool writing) const;
    // Validate a complete localloc for a bounded output operation. The
    // caller independently verifies the operation, element and permissions.
    void check_stack_output(std::uint64_t byte_count, std::uint32_t alignment) const;
    ManagedAddress load_address() const;
    // For a verified typed load of a definitely initialized byref field.
    ManagedAddress load_address_or_null() const;
    void store_address(const ManagedAddress& address) const;
    ManagedAddress read_only() const noexcept;
    // A verified caller can narrow a writable region to native-word zero
    // stores. Neither the address bits nor the contents become readable.
    ManagedAddress zero_window(const types::ManagedLayout& element, std::uint64_t count) const;
    // The layout directory outlives the staged request. Managed code
    // supplies the count in native words for references, bytes otherwise.
    ManagedAddress stage_zero_window(const types::ManagedLayout& element) const;
    ManagedAddress stage_byte_window(const types::ManagedLayout& element) const;
    bool staged_zero_window() const noexcept { return pending_zero_ != nullptr; }
    ManagedAddress materialize_zero_window(std::uint64_t count) const;
    bool only_zero() const noexcept { return zero_only_; }
    void store_zero_word(std::uint64_t bits) const;
    bool writable_storage() const noexcept {
        return !zero_only_ && writable_ && (!heap_ || heap_->writable_storage());
    }
    bool is_read_only_plain() const noexcept {
        return !null_ && !zero_only_ && !pending_zero_ &&
               (!heap_ ? !writable_ : ((!writable_ || !heap_->writable_) &&
                                       !heap_->constructing_string_ && !heap_->clone_array_));
    }
    gc::ObjectRef load_reference() const;
    void store_reference(gc::ObjectRef value) const;
    std::uint64_t load_bits() const;
    void store_bits(std::uint64_t bits) const;
    void copy_from(const ManagedAddress& source) const;
    void clear() const;

private:
    friend class ManagedValues;
    explicit ManagedAddress(ManagedValues& values) noexcept;
    explicit ManagedAddress(ManagedValues& values, ManagedAccess access);
    ManagedAddress(ManagedValues& values, Bytes bytes);
    ManagedAddress(ManagedValues& values, std::uint32_t frame, std::uint32_t slot,
                   std::uint64_t epoch, const types::ManagedLayout& layout);
    void validate() const;
    void validate_transport() const;
    std::uintptr_t storage_bits() const;
    void require_ordinary() const;
    ManagedAddress stage_clear(const types::ManagedLayout& element) const;
    bool scoped() const noexcept;
    ManagedAccess heap_access() const;
    std::optional<ManagedAddress>* borrow_slot() const;
    void require_write() const;
    bool reference_piece() const;
    std::uint8_t* local_data() const;
    std::uint32_t active_frame() const;
    std::uintptr_t position() const;
    bool same_root_distance(const ManagedAddress& target, std::int64_t& delta) const;
    void transfer(const ManagedAddress* source) const;

    ManagedValues* values_;
    std::optional<ManagedAccess> heap_;
    Bytes image_{};
    std::uint32_t frame_ = 0;
    std::uint32_t slot_ = 0;
    std::uint64_t epoch_ = 0;
    std::uint64_t position_epoch_ = 0;
    const types::ManagedLayout* layout_ = nullptr;
    const types::ManagedLayout* pending_zero_ = nullptr;
    std::uint32_t offset_ = 0;
    std::uint32_t start_ = 0;
    std::uint32_t size_;
    bool writable_ = true;
    bool zero_only_ = false;
    bool null_ = false;
};

// One side table per execution stack. The driver pairs push/enter with the
// just-pushed CallStack frame, returned/discard before ret/discard. No stop
// inside those transitions. Layout records outlive all active frames.
class ManagedValues {
public:
    ManagedValues(CallStack& stack, gc::PreciseHeap& heap, std::uint32_t value_limit = 32u * 1024 * 1024);
    ManagedValues(const ManagedValues&) = delete;
    ManagedValues& operator=(const ManagedValues&) = delete;

    void push();
    void enter(std::uint32_t first_arg, std::uint32_t count);
    void enter_constructor(std::uint32_t receiver, std::uint32_t first_arg, std::uint32_t count);
    void returned(std::uint32_t from, std::uint32_t to, bool read_only_borrows = false);
    void discard();
    void filter(std::uint32_t frame_index, std::uint32_t shared_count);
    void finish_filter(std::uint32_t frame_index, std::uint32_t shared_count);

    void copy(std::uint32_t to, std::uint32_t from);
    // Release dead metadata, preserving raw slot bits written by scalar code.
    void clear(std::uint32_t slot);
    void clear_at(std::uint32_t frame, std::uint32_t slot);
    std::uint64_t load_bits(std::uint32_t slot) const;
    void set_bits(std::uint32_t slot, std::uint64_t bits);
    gc::ObjectRef reference(std::uint32_t slot) const;
    void set_reference(std::uint32_t slot, gc::ObjectRef value);
    // Only a verified resource signature may consume these slots. Their
    // scalar presence bit never grants access to the mapped image.
    void set_resource(std::uint32_t slot, const ResourceWindow& window);
    bool is_resource(std::uint32_t slot) const;
    ResourceWindow resource(std::uint32_t slot) const;
    bool call_chain(std::uint32_t caller_method, std::uint32_t caller_offset,
                    std::uint32_t method, std::uint32_t offset) const;
    // Only for an authorized producer of a managed null byref. No integer
    // slot or missing borrow metadata can construct this value.
    ManagedAddress null_address() noexcept { return ManagedAddress(*this); }
    void set_address(std::uint32_t slot, const ManagedAddress& address);
    void set_address(std::uint32_t slot, ManagedAccess address);

    // Stack-only typed references. The first word retains a checked borrow.
    // The companion type id is not authority to fabricate a borrow.
    void write_typed(const ManagedAddress& output, const ManagedAddress& source, std::uint32_t type);
    std::uint32_t typed_type(std::uint32_t slot, const types::StackLayout& layout) const;
    ManagedAddress typed_address(std::uint32_t slot, const types::StackLayout& layout) const;

    // A vararg activation owns its optional Int32 arguments. Iterators only
    // carry an index and an epoch, never a pointer into native argument memory.
    void capture_arguments(std::uint32_t first, std::uint32_t count);
    void argument_list(std::uint32_t output, const types::StackLayout& layout);
    struct IteratorFields {
        std::uint32_t cookie;
        std::uint32_t remaining;
    };
    void iterator_init(const ManagedAddress& iterator, IteratorFields fields, std::uint64_t cookie);
    ManagedAddress iterator_next(const ManagedAddress& iterator, IteratorFields fields, bool advance);
    void set_value(std::uint32_t slot, const types::ManagedLayout& layout);
    void set_value(std::uint32_t slot, const types::StackLayout& layout);
    void load_value(std::uint32_t slot, const types::ManagedLayout& layout, const ManagedAddress& source);
    void load_value(std::uint32_t slot, const types::StackLayout& layout, const ManagedAddress& source);
    // Replace an object root only after the complete nullable result has
    // been prepared, including all embedded references of the underlying T.
    void load_nullable(std::uint32_t slot, const types::ManagedLayout& layout,
                       const types::NullableLayout& shape, gc::ObjectRef object);
    ManagedAddress view(ManagedAccess access);
    // Internal only. Image-owned immutable bytes, never a caller-owned buffer.
    // The sealed module directory must outlive this execution stack.
    ManagedAddress image_data(Bytes bytes);
    bool is_null(std::uint32_t slot) const;
    // A default ref field carries a typed null address. Preserve the
    // separate validation rules for restricted clearing windows.
    bool is_null_byref(std::uint32_t slot) const {
        const auto& address = cell(top(), slot).address;
        return address && address->ordinary_null();
    }
    bool collecting() const noexcept { return heap_.tracing(); }
    bool belongs_to(const gc::PreciseHeap& heap) const noexcept { return &heap_ == &heap; }
    void validate_result_slot(std::uint32_t slot) const { (void)cell(top(), slot); }
    ManagedAddress address(std::uint32_t slot) const;
    ManagedAddress borrow(std::uint32_t slot, std::uint32_t offset, std::uint32_t width);
    ManagedAddress local(std::uint32_t slot, const types::ManagedLayout& layout);
    // Zeroed, non-reference storage owned by this logical frame. The
    // invocation limit covers payload bytes across every live frame.
    ManagedAddress allocate_local(std::uint64_t bytes, std::uint32_t max_live_bytes);
    std::uint32_t local_bytes() const noexcept { return local_bytes_; }

    template<class Visit>
    void visit_roots(Visit&& visit) const {
        // A push, return or filter handoff must have completed before
        // tracing. A missing or conflicting owner aborts the entire scan.
        if (frames_.size() != stack_.depth()) {
            throw Failure{Error::InternalError, "incomplete managed frame handoff"};
        }
        for (std::uint32_t i = 0; i < frames_.size(); ++i) {
            const auto& frame = frames_[i];
            const auto& physical = stack_.at(i);
            if (frame.cells.size() != physical.spec.slot_count) {
                throw Failure{Error::InternalError, "inconsistent managed frame size"};
            }
            for (std::uint32_t slot = 0; slot < frame.cells.size(); ++slot) {
                const auto& cell = frame.cells[slot];
                const auto& root = cell.reference;
                if (!stack_.root_matches(i, slot, cell.is_reference ? 0 : root.address, root.generation) ||
                    (cell.is_reference && physical.slots[slot] != root.address)) {
                    throw Failure{Error::InternalError, "inconsistent managed frame root"};
                }
                if (root.address) {
                    visit(root.address, root.generation);
                }
                if (cell.layout) {
                    for (const auto& borrow : cell.borrows) {
                        if (borrow.address) {
                            const auto embedded = borrow.address->owner();
                            if (embedded.address) {
                                visit(embedded.address, embedded.generation);
                            }
                        }
                    }
                    for (auto offset : cell.layout->reference_offsets()) {
                        const auto ref = read_embedded(cell, offset);
                        if (ref.address) {
                            visit(ref.address, ref.generation);
                        }
                    }
                }
            }
        }
    }

private:
    friend class ManagedAddress;
    struct Borrow {
        std::uint32_t offset;
        std::optional<ManagedAddress> address;
    };
    struct Cell {
        // Keep the scan descriptor together. This is the direct reference
        // when is_reference is set, otherwise the retained owner or null.
        const types::ManagedLayout* layout = nullptr;
        gc::ObjectRef reference;
        bool is_reference = false;
        std::uint32_t typed_type = 0;
        std::uint64_t position_epoch = 0;
        std::uint64_t argument_epoch = 0;
        std::vector<std::uint8_t> bytes;
        std::vector<Borrow> borrows;
        std::optional<ManagedAddress> address;
        std::shared_ptr<const ResourceWindow> resource;
    };
    struct LocalBlock {
        explicit LocalBlock(std::uint32_t size);
        types::ManagedLayout layout;
        Cell storage;
    };
    struct Activation {
        std::vector<Cell> cells;
        std::uint64_t epoch;
        std::uint32_t filter_parent = no_slot;
        std::uint32_t filter_child = no_slot;
        std::uint32_t shared_count = 0;
        // Outside the IL slot namespace and root graph. Unique storage keeps
        // both the descriptor and payload stable as this directory grows.
        std::vector<std::unique_ptr<LocalBlock>> blocks{};
        std::uint32_t local_bytes = 0;
        std::uint32_t local_charge = 0;
        std::uint32_t argument_start = no_slot;
        std::uint32_t argument_count = 0;
    };
    Cell& local_cell(const ManagedAddress& address);
    void move_shared(std::uint32_t source, std::uint32_t target, std::uint32_t count);
    std::uint32_t canonical(std::uint32_t frame, std::uint32_t slot) const;
    std::uint32_t active(std::uint32_t frame, std::uint32_t slot) const;
    std::uint32_t top() const;
    Cell& cell(std::uint32_t frame, std::uint32_t slot);
    Cell& address_cell(std::uint32_t frame, std::uint32_t slot);
    const Cell& cell(std::uint32_t frame, std::uint32_t slot) const;
    gc::ObjectRef read_embedded(const Cell& cell, std::uint32_t offset) const;
    void install(std::uint32_t frame, std::uint32_t slot, Cell value, Slot bits);
    void check_room(std::uint32_t added, std::uint32_t removed) const;
    void assign(std::uint32_t dst_frame, std::uint32_t dst,
                std::uint32_t src_frame, std::uint32_t src);

    CallStack& stack_;
    gc::PreciseHeap& heap_;
    std::vector<Activation> frames_;
    std::uint64_t epoch_ = 0;
    std::uint32_t value_bytes_ = 0;
    std::uint32_t local_bytes_ = 0;
    const std::uint32_t value_limit_;
};

inline bool ManagedAddress::belongs_to(const gc::PreciseHeap& heap) const noexcept {
    return values_ && values_->belongs_to(heap);
}

}  // namespace novaclr::vm

#endif
