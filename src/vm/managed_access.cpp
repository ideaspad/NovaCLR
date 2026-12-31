#include "managed_access.h"

#include "base/kernel.h"

#include <algorithm>
#include <cstring>

namespace novaclr::vm {
namespace {

constexpr std::uint32_t word_bytes = sizeof(std::uintptr_t);

void check_range(std::uint32_t first, std::uint32_t count, std::uint32_t limit) {
    if (first > limit || count > limit - first) {
        throw Failure{Error::BadArgument, "managed borrow exceeds its range"};
    }
}

}  // namespace

ManagedAccess::ManagedAccess(gc::PreciseHeap& heap, gc::ObjectRef owner, std::uint32_t offset,
                             std::uint32_t size, bool writable) noexcept
    : heap_(&heap), owner_(owner), offset_(offset), size_(size), writable_(writable) {}

ManagedAccess ManagedAccess::payload(gc::PreciseHeap& heap, gc::ObjectRef owner) {
    const auto& type = heap.type(owner);
    if (type.shape == gc::HeapShape::Array) {
        throw Failure{Error::BadArgument, "array requires an element range"};
    }
    if (type.shape != gc::HeapShape::Object && type.shape != gc::HeapShape::Box) {
        throw Failure{Error::Unsupported, "shape requires a specialized payload projection"};
    }
    return ManagedAccess(heap, owner, 0, type.layout.size_bytes(), true);
}

ManagedAccess ManagedAccess::string_field(gc::PreciseHeap& heap, gc::ObjectRef owner,
                                          std::uint32_t offset, std::uint32_t width) {
    const auto& type = heap.type(owner);
    if (type.shape != gc::HeapShape::String) {
        throw Failure{Error::BadArgument, "string field requires a string owner"};
    }
    // Allocation checked the two-field layout and the extra UTF-16 zero
    // unit. Even an empty string therefore has the complete fixed prefix.
    const auto& fields = type.layout.field_offsets();
    const auto end = type.layout.size_bytes();
    if (fields.size() != 2 || !((offset == fields[0] && width == fields[1] - fields[0]) ||
                                (offset == fields[1] && width == end - fields[1]))) {
        throw Failure{Error::BadArgument, "expected one complete string prefix field"};
    }
    if (offset == fields[1] && heap.building_string(owner)) {
        throw Failure{Error::Unsupported, "unpublished string character"};
    }
    return ManagedAccess(heap, owner, offset, width, false);
}

ManagedAccess ManagedAccess::string_units(gc::PreciseHeap& heap, gc::ObjectRef owner) {
    auto units = string_range(heap, owner);
    if (heap.building_string(owner)) {
        throw Failure{Error::Unsupported, "unpublished string contents"};
    }
    return units;
}

ManagedAccess ManagedAccess::string_terminated_units(gc::PreciseHeap& heap, gc::ObjectRef owner) {
    auto units = string_units(heap, owner);
    units.size_ += sizeof(std::uint16_t);
    // CoreCLR guarantees at least 4 zeroed bytes starting at _firstChar even on
    // string.Empty (2-byte NUL + 2-byte object alignment padding); e.g.
    // String::CompareOrdinalHelper reads *(firstChar + 1) unconditionally.
    if (units.size_ < 4u) {
        units.size_ = 4u;
        units.zero_padded_ = true;
    }
    return units;
}

ManagedAccess ManagedAccess::string_range(gc::PreciseHeap& heap, gc::ObjectRef owner) {
    const auto count = heap.string_length(owner);
    const auto first = heap.layout(owner).field_offsets()[1];
    const auto size = heap.data(owner).size;
    constexpr std::uint32_t unit = sizeof(std::uint16_t);
    if (size < first || (size - first) / unit <= count) {
        throw Failure{Error::InternalError, "string lacks complete UTF-16 storage"};
    }
    return ManagedAccess(heap, owner, first, count * unit, false);
}

void ManagedAccess::check_return() const {
    if (clone_array_ || zero_padded_) {
        throw Failure{Error::Unsupported, "array clone or padded string window cannot be returned"};
    }
    if (heap_->type(owner_).shape != gc::HeapShape::String) {
        return;
    }
    // A helper may return a derived slice to the *still active* constructor.
    // ManagedValues::install separately enforces its activation and epoch.
    const auto units = string_range(*heap_, owner_);
    if (constructing_string_ != heap_->building_string(owner_) ||
        (writable_ && !constructing_string_) || offset_ < units.offset_ ||
        offset_ - units.offset_ > units.size_ || size_ > units.size_ - (offset_ - units.offset_)) {
        throw Failure{Error::Unsupported, "invalid string borrow returned to caller"};
    }
}

ManagedAccess ManagedAccess::string_constructor(gc::PreciseHeap& heap, gc::ObjectRef owner) {
    auto units = string_range(heap, owner);
    if (!units.size_) {
        throw Failure{Error::Unsupported, "empty string has no initialization range"};
    }
    // Check the exact UTF-16 payload before consuming the one-shot grant.
    // Neither the length nor the trailing zero is part of this interval.
    heap.begin_string_write(owner);
    units.writable_ = true;
    units.constructing_string_ = true;
    return units;
}

ManagedAccess ManagedAccess::elements(gc::PreciseHeap& heap, gc::ObjectRef array,
                                      std::uint32_t first, std::uint32_t count) {
    check_range(first, count, heap.length(array));
    const auto& layout = heap.layout(array);
    const auto prefix = gc::PreciseHeap::array_prefix(layout);
    const auto size = heap.data(array).size;
    if (size < prefix) {
        throw Failure{Error::InternalError, "array payload lacks length prefix"};
    }
    const auto offset = prefix + layout.array_bytes(first, size - prefix);
    return ManagedAccess(heap, array, offset, layout.array_bytes(count, size - offset), true);
}

ManagedAccess ManagedAccess::clone_array(gc::PreciseHeap& heap, gc::ObjectRef source,
                                         gc::ObjectRef destination, bool original) {
    const auto& type = heap.type(source);
    if (source == destination || type.shape != gc::HeapShape::Array || &type != &heap.type(destination) ||
        heap.length(source) != heap.length(destination) || heap.data(source).size != heap.data(destination).size) {
        throw Failure{Error::Unsupported, "array clone requires distinct matching allocations"};
    }
    const auto owner = original ? source : destination;
    ManagedAccess access(heap, owner, 0, heap.data(owner).size, !original);
    access.clone_array_ = true;
    return access;
}

std::uint32_t ManagedAccess::checked_prefix(const std::uint8_t* data) const {
    if (!clone_array_ || !size_) {
        return 0;
    }
    const auto prefix_bytes = gc::PreciseHeap::array_prefix(heap_->layout(owner_));
    if (offset_ >= prefix_bytes) {
        return 0;
    }
    const auto prefix = std::min(size_, prefix_bytes - offset_);
    // Allocation initialized this prefix (length word and any alignment
    // padding). Account for it in the managed move budget and cursor,
    // never pass it to a heap byte store.
    if (!data || std::memcmp(heap_->data(owner_).data + offset_, data, prefix)) {
        throw Failure{Error::Unsupported, "array clone would modify its length word"};
    }
    return prefix;
}

ManagedAccess ManagedAccess::slice(std::uint32_t start_bytes, std::uint32_t count_bytes) const {
    check_range(start_bytes, count_bytes, size_);
    auto result = *this;
    result.offset_ += start_bytes;
    result.size_ = count_bytes;
    return result;
}

ManagedAccess ManagedAccess::read_only() const noexcept {
    auto result = *this;
    result.writable_ = false;
    return result;
}

void ManagedAccess::check_writable() const {
    if (!writable_ || zero_padded_ || (constructing_string_ && !heap_->building_string(owner_))) {
        throw Failure{Error::Unsupported, "write through read-only managed borrow"};
    }
}

gc::ObjectRef ManagedAccess::load_reference() const {
    if (zero_padded_) {
        throw Failure{Error::Unsupported, "padded empty string cannot load a reference"};
    }
    if (size_ != word_bytes) {
        throw Failure{Error::BadArgument, "expected a complete reference slot"};
    }
    return heap_->read_reference(owner_, offset_);
}

void ManagedAccess::store_reference(gc::ObjectRef value) const {
    check_writable();
    if (size_ != word_bytes) {
        throw Failure{Error::BadArgument, "expected a complete reference slot"};
    }
    heap_->write_reference(owner_, offset_, value);
}

void ManagedAccess::check_scalar() const {
    if (size_ != 1 && size_ != 2 && size_ != 4 && size_ != 8) {
        throw Failure{Error::BadArgument, "unsupported scalar access width"};
    }
    if (zero_padded_) {
        if (writable_ || constructing_string_ || clone_array_ ||
            heap_->type(owner_).shape != gc::HeapShape::String ||
            heap_->string_length(owner_) != 0 ||
            heap_->data(owner_).size != 6u ||
            offset_ < 4u || size_ > 4u || offset_ > 8u - size_) {
            throw Failure{Error::Unsupported, "invalid empty string terminated range"};
        }
        return;
    }
    if (heap_->contains_reference(owner_, offset_, size_)) {
        throw Failure{Error::Unsupported, "numeric access overlaps a reference"};
    }
}

std::uint64_t ManagedAccess::load_bits() const {
    // Before a large move, SpanHelpers probes the destination's first
    // byte with Unsafe.ReadUnaligned<byte> and discards it. The owner is
    // zero-initialized and private. Do not permit a character or bulk read.
    if (constructing_string_ &&
        (size_ != 1 || offset_ != heap_->layout(owner_).field_offsets()[1] ||
         !heap_->building_string(owner_))) {
        throw Failure{Error::Unsupported, "invalid read from a string constructor window"};
    }
    check_scalar();
    if (zero_padded_) {
        return 0;
    }
    // R3 runs on native little-endian x64. Use byte copies for packed fields.
    std::uint64_t bits = 0;
    std::memcpy(&bits, heap_->data(owner_).data + offset_, size_);
    return bits;
}

void ManagedAccess::store_bits(std::uint64_t bits) const {
    check_writable();
    check_scalar();
    if (constructing_string_) {
        heap_->write_string_bytes(owner_, offset_, &bits, size_);
    } else {
        const auto* data = reinterpret_cast<const std::uint8_t*>(&bits);
        const auto prefix = checked_prefix(data);
        if (prefix < size_) {
            heap_->write_bytes(owner_, offset_ + prefix, data + prefix, size_ - prefix);
        }
    }
}

bool ManagedAccess::reference_piece(std::uint32_t relative, std::uint32_t width) const {
    const auto offset = offset_ + relative;
    if (!heap_->contains_reference(owner_, offset, width)) {
        return false;
    }
    if (width != word_bytes || !heap_->reference_slot(owner_, offset)) {
        throw Failure{Error::Unsupported, "transfer splits a managed reference"};
    }
    return true;
}

void ManagedAccess::copy_from(const ManagedAccess& source) const {
    transfer(&source);
}

void ManagedAccess::clear() const {
    transfer(nullptr);
}

void ManagedAccess::transfer(const ManagedAccess* source) const {
    check_writable();
    if (constructing_string_ && !source) {
        throw Failure{Error::Unsupported, "string initialization requires a copy"};
    }
    if (source && (source->heap_ != heap_ || source->size_ != size_)) {
        throw Failure{Error::BadArgument, "managed copy requires matching heap and size"};
    }
    if (source && (source->constructing_string_ || source->zero_padded_)) {
        throw Failure{Error::Unsupported, "string constructor or padded window cannot be a copy source"};
    }
    if (size_ > max_batch_bytes) {
        throw Failure{Error::LimitExceeded, "managed transfer exceeds one batch"};
    }
    const bool has_refs = heap_->contains_reference(owner_, offset_, size_);
    const bool source_refs = source && heap_->contains_reference(source->owner_, source->offset_, size_);
    if (source && source_refs != has_refs) {
        throw Failure{Error::Unsupported, "incompatible reference maps"};
    }
    if (size_ == 0) {
        return;
    }
    const auto* data = source ? heap_->data(source->owner_).data + source->offset_ : nullptr;
    const auto prefix = checked_prefix(data);
    if (prefix) {
        if (prefix < size_) {
            slice(prefix, size_ - prefix).copy_from(source->slice(prefix, size_ - prefix));
        }
        return;
    }
    if (source && !has_refs) {
        if (constructing_string_) {
            heap_->write_string_bytes(owner_, offset_, data, size_);
        } else {
            heap_->write_bytes(owner_, offset_, data, size_);
        }
        return;
    }

    // A full preflight prevents a trailing partial reference from turning a
    // rejected operation into a partial write. All slots are word-aligned
    // relative to D. Reversing traversal must preserve those same boundaries.
    if (has_refs) {
        for (std::uint32_t i = 0; i < size_;) {
            const auto width = std::min(size_ - i, word_bytes - (offset_ + i) % word_bytes);
            const bool is_ref = reference_piece(i, width);
            if (source && source->reference_piece(i, width) != is_ref) {
                throw Failure{Error::Unsupported, "incompatible reference positions"};
            }
            i += width;
        }
    }
    const bool reverse = source && owner_ == source->owner_ && offset_ > source->offset_ &&
                         offset_ - source->offset_ < size_;
    const std::uint8_t zeros[word_bytes] = {};
    for (std::uint32_t remaining = size_; remaining != 0;) {
        const auto boundary = reverse ? (offset_ + remaining - 1) % word_bytes + 1
                                      : word_bytes - (offset_ + size_ - remaining) % word_bytes;
        const auto width = std::min(remaining, boundary);
        const auto i = reverse ? remaining - width : size_ - remaining;
        if (has_refs && reference_piece(i, width)) {
            const auto value = source ? heap_->read_reference(source->owner_, source->offset_ + i)
                                      : gc::ObjectRef{};
            heap_->write_reference(owner_, offset_ + i, value);
        } else {
            heap_->write_bytes(owner_, offset_ + i, data ? data + i : zeros, width);
        }
        remaining -= width;
    }
}

}  // namespace novaclr::vm
