#include "block_ops.h"

#include "base/kernel.h"

namespace novaclr::vm {
namespace {

constexpr std::uint32_t word = sizeof(std::uintptr_t);

std::uint32_t block_alignment(std::uint8_t prefix) {
    if (prefix != 0 && prefix != 1 && prefix != 2 && prefix != 4) {
        throw Failure{Error::BadImage, "invalid CIL block alignment"};
    }
    return prefix ? prefix : word;
}

ManagedAddress interval(const ManagedAddress& address, std::uint64_t count,
                        std::uint32_t alignment, bool writing) {
    address.check_block_permission(writing);
    if (count > ManagedAccess::max_batch_bytes) {
        throw Failure{Error::LimitExceeded, "CIL block exceeds a single managed batch"};
    }
    if (count > address.size_bytes()) {
        throw Failure{Error::Unsupported, "CIL block exceeds its borrowed storage"};
    }
    if (count) {
        check_alignment(address, alignment);
    }
    return address.slice(0, static_cast<std::uint32_t>(count));
}

void check_distinct(const ManagedAddress& target, const ManagedAddress& source, bool typed) {
    // Unsigned modular distances avoid pointer subtraction across unrelated
    // allocations. Only a typed assignment permits the exact same cell.
    const auto forward = target.byte_offset(source);
    if (typed && forward == 0) {
        return;
    }
    if (forward < target.size_bytes() || source.byte_offset(target) < target.size_bytes()) {
        throw Failure{Error::Unsupported, "overlapping CIL block operation"};
    }
}

void check_copy_layout(const types::ManagedLayout& layout) {
    if (layout.kind() == types::StorageKind::ObjectData || layout.target().pointer_bytes != word) {
        throw Failure{Error::Unsupported, "cpobj requires a closed storage layout"};
    }
}

void check_projection(const ManagedAddress& address, const types::ManagedLayout& layout) {
    // Equal maps on the operands alone would allow two raw numeric cells to
    // masquerade as a pair of reference slots. Compare each against the token.
    std::uint32_t next = 0;
    for (const auto offset : layout.reference_offsets()) {
        if (address.slice(next, offset - next).contains_reference()) {
            throw Failure{Error::Unsupported, "unexpected managed slot before cpobj reference"};
        }
        // A complete reference load rejects byrefs, partial slots and raw
        // bytes. No poll occurs between this preflight and the copy.
        (void)address.slice(offset, word).load_reference();
        next = offset + word;
    }
    if (address.slice(next, address.size_bytes() - next).contains_reference()) {
        throw Failure{Error::Unsupported, "unexpected managed slot in cpobj payload"};
    }
    std::uint32_t next_fn = 0;
    for (const auto offset : layout.function_offsets()) {
        if (address.slice(next_fn, offset - next_fn).contains_function()) {
            throw Failure{Error::Unsupported, "unexpected managed function pointer before cpobj slot"};
        }
        if (!address.slice(offset, word).is_exact_function_slot()) {
            throw Failure{Error::Unsupported, "cpobj function slot disagrees with target storage"};
        }
        next_fn = offset + word;
    }
    if (address.slice(next_fn, address.size_bytes() - next_fn).contains_function()) {
        throw Failure{Error::Unsupported, "unexpected managed function pointer in cpobj payload"};
    }
}

}  // namespace

ManagedAddress ManagedAddress::stage_zero_window(const types::ManagedLayout& element) const {
    if ((element.reference_offsets().empty() && !element.contains_functions()) || element.size_bytes() % word) {
        throw Failure{Error::Unsupported, "expected a reference-bearing native layout"};
    }
    return stage_clear(element);
}

ManagedAddress ManagedAddress::stage_byte_window(const types::ManagedLayout& element) const {
    if (!element.reference_offsets().empty() || element.contains_functions()) {
        throw Failure{Error::Unsupported, "byte clearing requires a reference-free layout"};
    }
    return stage_clear(element);
}

ManagedAddress ManagedAddress::stage_clear(const types::ManagedLayout& element) const {
    if (is_null()) {
        require_ordinary();
    } else {
        check_block_permission(true);
    }
    if (element.kind() == types::StorageKind::ObjectData || element.target().pointer_bytes != word ||
        !element.size_bytes()) {
        throw Failure{Error::Unsupported, "expected a complete native element layout"};
    }
    auto result = *this;
    result.pending_zero_ = &element;
    result.zero_only_ = true;
    return result;
}

ManagedAddress ManagedAddress::materialize_zero_window(std::uint64_t count) const {
    validate_transport();
    if (!pending_zero_) {
        throw Failure{Error::Unsupported, "unproven zero request"};
    }
    const bool bytes = pending_zero_->reference_offsets().empty() && !pending_zero_->contains_functions();
    const auto unit = bytes ? 1u : word;
    const auto stride = pending_zero_->size_bytes() / unit;
    if (count > size_ / unit || count % stride) {
        throw Failure{Error::Unsupported, bytes ? "zero byte count does not describe complete elements"
                                                : "zero word count does not describe complete elements"};
    }
    auto base = *this;
    base.pending_zero_ = nullptr;
    if (is_null()) {
        // A null byref has size zero, so the bound above permits only the
        // empty operation. Do not grant a readable or returnable address.
        return base;
    }
    base.zero_only_ = false;
    if (!bytes) return base.zero_window(*pending_zero_, count / stride);

    // The restricted consumer is verified separately. Its ordinary byte
    // operations are allowed only inside the narrowed, reference-free slice.
    base.check_block_permission(true);
    const auto view = base.slice(0, static_cast<std::uint32_t>(count));
    if (view.contains_reference() || view.contains_function()) {
        throw Failure{Error::Unsupported, "byte clearing overlaps a managed slot"};
    }
    return view;
}

ManagedAddress ManagedAddress::zero_window(const types::ManagedLayout& element,
                                           std::uint64_t count) const {
    check_block_permission(true);
    const auto stride = element.size_bytes();
    if (element.kind() == types::StorageKind::ObjectData || element.target().pointer_bytes != word ||
        (element.reference_offsets().empty() && !element.contains_functions()) || !stride || stride % word != 0) {
        throw Failure{Error::Unsupported, "zero window requires a reference-bearing element"};
    }
    if (count > size_ / stride) {
        throw Failure{Error::BadArgument, "zero window exceeds its borrow"};
    }
    const auto bytes = static_cast<std::uint32_t>(count) * stride;
    auto view = slice(0, bytes);
    if (bytes) {
        check_alignment(view, word);
        // Large vectors have one repeating map. Never scan a whole array
        // during the borrow conversion, before the managed loop can poll.
        if (heap_ && values_->heap_.type(owner()).shape == gc::HeapShape::Array) {
            const auto& actual = values_->heap_.layout(owner());
            const auto prefix = gc::PreciseHeap::array_prefix(actual);
            if (offset_ < prefix || (offset_ - prefix) % stride || actual.size_bytes() != stride ||
                actual.reference_offsets() != element.reference_offsets() ||
                actual.function_offsets() != element.function_offsets()) {
                throw Failure{Error::Unsupported, "zero window conflicts with array layout"};
            }
        } else {
            if (bytes > ManagedAccess::max_batch_bytes) {
                throw Failure{Error::LimitExceeded, "zero window has no bounded layout proof"};
            }
            for (std::uint32_t i = 0; i < bytes; i += stride) {
                check_projection(view.slice(i, stride), element);
            }
        }
    }
    view.zero_only_ = true;
    return view;
}

void ManagedAddress::store_zero_word(std::uint64_t bits) const {
    if (!zero_only_ || pending_zero_ || bits || size_ != word) {
        throw Failure{Error::Unsupported, "expected a complete native-word zero store"};
    }
    check_alignment(*this, word);
    // Only the local copy for this one store can use ordinary access.
    // clear() revalidates the live region, enforces readonly and uses
    // the actual reference map, including the null write barrier.
    auto single = *this;
    single.zero_only_ = false;
    single.clear();
}

void ManagedAddress::check_stack_output(std::uint64_t byte_count, std::uint32_t alignment) const {
    check_block_permission(true);
    if (heap_ || image_.data || !byte_count || byte_count != size_ || offset_ || start_) {
        throw Failure{Error::Unsupported, "output requires a complete nonempty stack allocation"};
    }
    const auto& frame = values_->frames_[frame_];
    if (slot_ < frame.cells.size()) {
        throw Failure{Error::Unsupported, "ordinary local cannot act as an output block"};
    }
    const auto index = slot_ - frame.cells.size();
    // The directory also holds copies of optional arguments. Their storage
    // was not allocated by the managed localloc instruction.
    if ((index >= frame.argument_start && index - frame.argument_start < frame.argument_count) ||
        index >= frame.blocks.size() || size_ != frame.blocks[index]->storage.bytes.size() ||
        contains_reference() || contains_function()) {
        throw Failure{Error::Unsupported, "output requires a complete unmanaged stack block"};
    }
    check_alignment(*this, alignment);
    if (size_ % alignment) {
        throw Failure{Error::Unsupported, "output length splits an aligned element"};
    }
}

void check_alignment(const ManagedAddress& address, std::uint32_t alignment) {
    if (!alignment || alignment > 8 || (alignment & (alignment - 1))) {
        throw Failure{Error::BadImage, "invalid managed alignment"};
    }
    if ((address.alignment_bits() & (alignment - 1)) != 0) {
        throw Failure{Error::Unsupported, "managed address violates promised alignment"};
    }
}

void copy_block(const ManagedAddress& destination, const ManagedAddress& source,
                std::uint64_t count, std::uint8_t unaligned) {
    const auto alignment = block_alignment(unaligned);
    const auto target = interval(destination, count, alignment, true);
    const auto input = interval(source, count, alignment, false);
    if (target.contains_reference() || input.contains_reference() ||
        target.contains_function() || input.contains_function()) {
        throw Failure{Error::Unsupported, "cpblk overlaps a reference, byref or function pointer"};
    }
    check_distinct(target, input, false);
    if (count) {
        target.copy_from(input);
    }
}

void init_block(const ManagedAddress& destination, std::uint8_t value,
                std::uint64_t count, std::uint8_t unaligned) {
    const auto target = interval(destination, count, block_alignment(unaligned), true);
    if (target.contains_reference() || target.contains_function()) {
        throw Failure{Error::Unsupported, "initblk overlaps a reference, byref or function pointer"};
    }
    const auto bits = UINT64_C(0x0101010101010101) * value;
    for (std::uint32_t i = 0; i < target.size_bytes();) {
        const auto left = target.size_bytes() - i;
        const auto width = left >= 8 ? 8u : left >= 4 ? 4u : left >= 2 ? 2u : 1u;
        target.slice(i, width).store_bits(bits);
        i += width;
    }
}

std::uint32_t copy_alignment(const types::ManagedLayout& layout) {
    const auto align = layout.alignment_bytes();
    if (!align || align > 16 || (align & (align - 1))) {
        throw Failure{Error::Unsupported, "cpobj requires a supported storage alignment"};
    }
    return align > 8 ? 8u : align;
}

void check_copy_peer(const ManagedAddress& address, const types::ManagedLayout& layout, bool writing) {
    check_copy_layout(layout);
    const auto part = interval(address, layout.size_bytes(), copy_alignment(layout), writing);
    check_projection(part, layout);
}

void copy_object(const ManagedAddress& destination, const ManagedAddress& source,
                 const types::ManagedLayout& layout) {
    check_copy_layout(layout);
    const auto align = copy_alignment(layout);
    const auto target = interval(destination, layout.size_bytes(), align, true);
    const auto input = interval(source, layout.size_bytes(), align, false);
    check_distinct(target, input, true);
    check_projection(target, layout);
    check_projection(input, layout);
    // The ordinary managed transfer preserves aliasing and routes reference
    // writes, including null, through the heap barrier.
    target.copy_from(input);
}

}  // namespace novaclr::vm
