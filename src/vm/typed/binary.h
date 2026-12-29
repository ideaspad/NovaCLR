#ifndef NOVACLR_VM_TYPED_BINARY_H
#define NOVACLR_VM_TYPED_BINARY_H

#include "metadata/type_spec.h"
#include "vm/typed/numbers.h"

#include <cstdint>
#include <vector>

namespace novaclr::vm::typed {

struct BinaryView;
class FrameBlocks;
struct BindingRequest;
bool bind_memory_marshal(const BindingRequest& request, Call& result);
bool bind_binary(const BindingRequest& request, Call& result);
bool try_bind_binary_cast(const Module& module, const metadata::MethodSpec& spec, Call& result);

// Mutable arrays belong to one invocation. The owning context can also
// supply immutable empty vectors. Spans retain IDs, never payload pointers.
class Bytes final {
public:
    void attach_arrays(const std::shared_ptr<ArrayStatics>& arrays) { linked_arrays_ = arrays; }
    uint32_t create(int32_t size);
    uint32_t size(uint32_t id) const;
    uint8_t read(uint32_t id, uint32_t index) const;
    void write(uint32_t id, uint32_t index, uint8_t value);
    void zero_memory(BinaryView view);
    bool fixed_time_equals(BinaryView left, BinaryView right) const;

private:
    uint32_t used_ = 0;
    std::shared_ptr<ArrayStatics> linked_arrays_;
    std::vector<std::vector<uint8_t>> arrays_;
};

enum class BinaryOp : uint32_t {
    FromArray, AsReadOnly, Length, IsEmpty, Slice, Reverse, Read, TryRead, Write, TryWrite,
    CastBytes, ReverseSpan, ReverseInt32Span, Item, WriteReference, TryWriteReference, AsBytes,
    ClearSensitive, FixedTimeEquals, AsRef, FirstReference, ArrayReference, CreateSpan, AsMemory
};

struct BinaryResult {
    Number value;
    bool success;
    uint64_t upper = 0;
};

struct BinaryView {
    uint32_t array;
    uint32_t index; // bytes
    uint32_t count; // elements
};

BinaryOp binary_operation_kind(uint32_t id);
uint32_t binary_element_size(uint32_t id);
void reverse_binary_span(uint32_t id, Bytes& bytes, BinaryView source, BinaryView destination,
                         FrameBlocks* source_blocks = nullptr, FrameBlocks* destination_blocks = nullptr);
BinaryResult run_binary(uint32_t id, Bytes& bytes, uint32_t array, uint32_t index,
                        uint32_t count, Number input, uint64_t upper = 0, FrameBlocks* blocks = nullptr);

}  // namespace novaclr::vm::typed
#endif
