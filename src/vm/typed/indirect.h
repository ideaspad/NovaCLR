#ifndef NOVACLR_VM_TYPED_INDIRECT_H
#define NOVACLR_VM_TYPED_INDIRECT_H

#include "vm/typed/plan.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace novaclr::vm::typed::indirect {

// ECMA-335 II.23.2.3 and II.23.2.12. Only ordinary managed static
// signatures are projected here. The original bytes still distinguish
// signedness, native widths and all other equal stack representations.
inline bool scalar(uint8_t tag, bool result, Type& type) {
    switch (tag) {
    case 0x01: type = {Kind::Void}; return result;
    case 0x02: type = {Kind::I32, result ? 0u : 2u}; return true;
    case 0x08: type = {Kind::I32}; return true;
    case 0x0a: case 0x0b: type = {Kind::I64}; return true;
    case 0x0c: type = {Kind::F32}; return true;
    case 0x0d: type = {Kind::F64}; return true;
    case 0x0e: type = {Kind::String}; return true;
    case 0x18: case 0x19: type = {sizeof(void*) == 4 ? Kind::I32 : Kind::I64}; return true;
    case 0x1c: type = {Kind::Object}; return true;
    default: return false;
    }
}

// Preserve the element tags that are erased by stack projection (Int64
// versus UInt64, IntPtr, Boolean returns, etc.). A signature can express
// directed borrows inline or via the exact MethodDef's Param rows.
struct Projection {
    Signature signature;
    std::vector<uint8_t> elements;
    uint32_t readonly_mask = 0;
    uint32_t out_mask = 0;
    uint32_t location_mask = 0;
    bool readonly_result = false;
};

// Consume one embedded signature, leaving subsequent local slots intact.
// Unsupported shapes return zero. Malformed encodings use metadata errors.
size_t project(const Module& module, size_t offset, size_t available, Projection& output);

inline bool equal(const Signature& lhs, const Signature& rhs) {
    return lhs.instance == rhs.instance && lhs.result == rhs.result && lhs.parameters == rhs.parameters;
}

inline bool equal(const Projection& lhs, const Projection& rhs) {
    return equal(lhs.signature, rhs.signature) && lhs.elements == rhs.elements &&
           lhs.readonly_mask == rhs.readonly_mask && lhs.out_mask == rhs.out_mask &&
           lhs.location_mask == rhs.location_mask && lhs.readonly_result == rhs.readonly_result;
}

// A FunctionLocal token normally denotes a signature offset in the image.
// Zero retains the established canonical Int32(Int32) local type. A join of
// two ldftn producers may need a MethodDef witness for its Param attributes.
// This bit cannot be set by an image offset. It is verifier state only.
inline constexpr uint32_t method_witness = 0x80000000u;
inline constexpr uint8_t unary[]{0, 1, 8, 8};
struct Shape {
    const uint8_t* data = nullptr;
    size_t size = 0;

    bool matches(const uint8_t* other, size_t length) const {
        return size == length && size && std::equal(data, data + size, other);
    }

    Type local(uint32_t offset) const {
        return {Kind::FunctionLocal, matches(unary, sizeof(unary)) ? 0u : offset};
    }
};

}  // namespace novaclr::vm::typed::indirect
#endif
