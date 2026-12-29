#ifndef NOVACLR_VM_TYPED_LINKED_BYTES_H
#define NOVACLR_VM_TYPED_LINKED_BYTES_H

#include "vm/typed/linked_scalar.h"

namespace novaclr::vm::typed {

// The CLI length is an element count. Word-backed byte tables use all four
// bytes in each word. Single uses one word and Double uses two per element.
// A truncated Double cannot expose a final partial element.
inline uint32_t linked_table_count(const LinkedEdge& field) {
    if (field.signature.result == Type{Kind::FieldHandle, 13}) {
        if (field.kind != LinkedKind::FieldToken || field.field != LinkedField::None ||
            field.data.size() % 2 || field.data.size() / 2 > INT32_MAX) return 0;
        return static_cast<uint32_t>(field.data.size() / 2);
    }
    const bool packed = field.field == LinkedField::PackedBytes;
    if (field.kind != LinkedKind::FieldToken ||
        (packed ? field.signature.result != linked_byte_handle : field.field != LinkedField::None) ||
        field.data.size() > (packed ? INT32_MAX / 4u : static_cast<uint32_t>(INT32_MAX))) return 0;
    return static_cast<uint32_t>(field.data.size()) * (packed ? 4u : 1u);
}

// Subtraction precedes all address arithmetic. Keep the offset at its CLI
// native width until the remaining length has been proved. No raw pointers
// or byte order assumptions about the host vector's UInt32 storage.
inline bool linked_byte_offset(const LinkedEdge& field, uint32_t count, uint32_t start,
                               uint64_t offset, uint32_t& position) {
    if (field.kind != LinkedKind::FieldToken || field.signature.result != linked_byte_handle ||
        linked_table_count(field) != count || start >= count || offset >= count - start) return false;
    position = start + static_cast<uint32_t>(offset);
    return true;
}

inline bool linked_byte_read(const LinkedEdge& field, uint32_t count, uint32_t start,
                             uint32_t width, uint32_t& result) {
    uint32_t next;
    if ((width != 1 && width != 2) || !linked_byte_offset(field, count, start, width - 1, next))
        return false;
    const auto byte_at = [&](uint32_t i) {
        if (field.field != LinkedField::PackedBytes) return field.data[i];
        return (field.data[i / 4] >> (8 * (i % 4))) & 0xffu;
    };
    const auto first = byte_at(start);
    const auto last = byte_at(next);
    if ((first | last) > 0xffu) return false;
    result = width == 1 ? first : first | (last << 8);
    return true;
}

// Unsafe.ReadUnaligned<Double> reads exactly eight immutable bytes. Check
// the entire extent before the first load and publish the raw bits only
// after every element has proved to be a byte, including the interior.
inline bool linked_byte_read_r8(const LinkedEdge& field, uint32_t count, uint32_t start,
                                uint64_t& result) {
    uint32_t last;
    if (!linked_byte_offset(field, count, start, 7, last)) return false;
    uint64_t bits = 0;
    for (uint32_t at = last; ; --at) {
        const auto byte = field.data[at];
        if (byte > 0xffu) return false;
        bits = (bits << 8) | byte;
        if (at == start) break;
    }
    result = bits;
    return true;
}

}  // namespace novaclr::vm::typed

#endif
