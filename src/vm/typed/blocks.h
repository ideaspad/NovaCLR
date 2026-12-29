#ifndef NOVACLR_VM_TYPED_BLOCKS_H
#define NOVACLR_VM_TYPED_BLOCKS_H

#include "vm/typed/storage.h"

#include <cstdint>
#include <map>
#include <vector>

namespace novaclr::vm::typed {

// One instance per execution, shared by nested frames. Only block IDs and
// byte offsets cross this interface. Release the owner on every frame exit.
class FrameBlocks final {
public:
    FrameBlocks() = default;
    FrameBlocks(const FrameBlocks&) = delete;
    FrameBlocks& operator=(const FrameBlocks&) = delete;

    uint32_t allocate(uint32_t frame, uint64_t length);
    void release(uint32_t frame) noexcept;
    uint64_t size(uint32_t id) const;
    // Pass signed deltas as two's-complement bits, sign extending narrow
    // operands first. A pointer may reach one past the block, never beyond.
    uint32_t offset(uint32_t id, uint32_t start, uint64_t delta_bits, bool subtract) const;
    void validate_i32_span(uint32_t id, uint64_t byte_offset, int32_t count) const;

    // Width is in bytes. Read zero extends, write stores the low bits.
    uint64_t read(uint32_t id, uint64_t offset, uint32_t width) const;
    void write(uint32_t id, uint64_t offset, uint32_t width, uint64_t value);
    void copy(uint32_t dest, uint64_t dest_offset, uint32_t src, uint64_t src_offset,
              uint64_t length);
    void fill(uint32_t dest, uint64_t offset, uint8_t value, uint64_t length);

private:
    std::map<uint32_t, std::vector<uint8_t>> blocks_;
    std::multimap<uint32_t, uint32_t> owners_; // frame -> block
    uint64_t remaining_ = 16 * 1024 * 1024;
    uint32_t last_id_ = 0;
};

}  // namespace novaclr::vm::typed
#endif
