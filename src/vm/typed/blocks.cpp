#include "vm/typed/blocks.h"

#include <cstddef>
#include <cstring>
#include <limits>
#include <new>

namespace novaclr::vm::typed {
namespace {

// Bound metadata growth even when localloc repeatedly requests a single byte.
constexpr uint64_t record_charge = 192;

[[noreturn]] void exhausted() {
    throw StorageError{7, "typed local block budget exhausted"};
}

void check_width(uint32_t width) {
    if (width != 1 && width != 2 && width != 4 && width != 8) {
        throw StorageError{3, "invalid local block access width"};
    }
}

// Used with mutable and const indices. Never narrow a user-controlled offset
// or length before proving that the complete range fits its live block.
template<class Index>
auto checked(Index& blocks, uint32_t id, uint64_t offset, uint64_t length) {
    if (!id && !offset && !length) {
        return blocks.end();
    }
    const auto it = blocks.find(id);
    if (it == blocks.end()) {
        throw StorageError{3, "invalid local block id"};
    }
    const uint64_t size = it->second.size();
    if (offset > size || length > size - offset) {
        throw StorageError{3, "local block range out of bounds"};
    }
    return it;
}

}  // namespace

uint32_t FrameBlocks::allocate(uint32_t frame, uint64_t length) {
    if (!frame) {
        throw StorageError{3, "invalid local block owner"};
    }
    if (!length) {
        return 0;
    }
    if (last_id_ == std::numeric_limits<uint32_t>::max() || remaining_ < record_charge ||
        length > remaining_ - record_charge) {
        exhausted();
    }

    const uint32_t id = last_id_ + 1;
    try {
        // Stage both indices. No budget or ID is consumed on allocation failure.
        const auto owner = owners_.emplace(frame, id);
        try {
            blocks_.try_emplace(id, static_cast<std::size_t>(length), uint8_t{0});
        } catch (...) {
            owners_.erase(owner);
            throw;
        }
    } catch (const std::bad_alloc&) {
        exhausted();
    }
    last_id_ = id;
    remaining_ -= length + record_charge;
    return id;
}

void FrameBlocks::release(uint32_t frame) noexcept {
    const auto range = owners_.equal_range(frame);
    for (auto it = range.first; it != range.second; ++it) {
        const auto block = blocks_.find(it->second);
        remaining_ += record_charge + block->second.size();
        blocks_.erase(block);
    }
    owners_.erase(range.first, range.second);
}

uint64_t FrameBlocks::size(uint32_t id) const {
    return id ? checked(blocks_, id, 0, 0)->second.size() : 0;
}

uint32_t FrameBlocks::offset(uint32_t id, uint32_t start, uint64_t delta_bits, bool subtract) const {
    const uint64_t length = size(id);
    const bool negative = (delta_bits >> 63) != 0;
    const bool backwards = negative != subtract;
    // Unsigned negation also handles INT64_MIN without signed overflow.
    const uint64_t magnitude = negative ? uint64_t{0} - delta_bits : delta_bits;
    if (start > length || magnitude > (backwards ? start : length - start)) {
        throw StorageError{3, "stack block offset outside allocation"};
    }
    return static_cast<uint32_t>(backwards ? start - magnitude : start + magnitude);
}

void FrameBlocks::validate_i32_span(uint32_t id, uint64_t byte_offset, int32_t count) const {
    if (count < 0) {
        throw StorageError{6, "System.ArgumentOutOfRangeException"};
    }
    checked(blocks_, id, byte_offset, static_cast<uint64_t>(count) * sizeof(int32_t));
}

uint64_t FrameBlocks::read(uint32_t id, uint64_t offset, uint32_t width) const {
    check_width(width);
    const auto& bytes = checked(blocks_, id, offset, width)->second;
    uint64_t value = 0;
    for (uint32_t i = 0; i < width; ++i) {
        value |= uint64_t{bytes[static_cast<std::size_t>(offset) + i]} << (8 * i);
    }
    return value;
}

void FrameBlocks::write(uint32_t id, uint64_t offset, uint32_t width, uint64_t value) {
    check_width(width);
    auto& bytes = checked(blocks_, id, offset, width)->second;
    for (uint32_t i = 0; i < width; ++i) {
        bytes[static_cast<std::size_t>(offset) + i] = static_cast<uint8_t>(value >> (8 * i));
    }
}

void FrameBlocks::copy(uint32_t dest, uint64_t dest_offset, uint32_t src, uint64_t src_offset,
                       uint64_t length) {
    const auto to = checked(blocks_, dest, dest_offset, length);
    const auto from = checked(blocks_, src, src_offset, length);
    if (length) {
        std::memmove(to->second.data() + static_cast<std::size_t>(dest_offset),
                     from->second.data() + static_cast<std::size_t>(src_offset),
                     static_cast<std::size_t>(length));
    }
}

void FrameBlocks::fill(uint32_t dest, uint64_t offset, uint8_t value, uint64_t length) {
    const auto to = checked(blocks_, dest, offset, length);
    if (length) {
        std::memset(to->second.data() + static_cast<std::size_t>(offset), value,
                    static_cast<std::size_t>(length));
    }
}

}  // namespace novaclr::vm::typed
