#ifndef NOVACLR_VM_TYPED_BIT_CONVERTER_H
#define NOVACLR_VM_TYPED_BIT_CONVERTER_H

#include "vm/typed/binary.h"

namespace novaclr::vm::typed {

class StringPool;

bool bind_bit_converter(const BindingRequest& request, Call& result);
bool bind_bit_converter_endian(const Module& module, uint32_t token, Call& result);
bool bit_converter_little_endian() noexcept;

struct ConverterValue {
    uint64_t bits;
    uint64_t upper = 0;
};

ConverterValue run_bit_converter(const Call& call, Bytes& bytes, StringPool& strings,
                                 BinaryView input, ConverterValue value, uint32_t start, uint32_t count,
                                 FrameBlocks* blocks = nullptr);

}  // namespace novaclr::vm::typed
#endif
