#ifndef NOVACLR_VM_TYPED_SPAN_ELEMENT_H
#define NOVACLR_VM_TYPED_SPAN_ELEMENT_H

#include "vm/typed/plan.h"

namespace novaclr::vm::typed {

// A closed generic argument retains its ECMA element tag even when the
// evaluation stack represents several element types at the same width.
struct SpanElement {
    uint8_t tag;
    Type scalar;
    Kind array;
    Type span(bool readonly) const {
        if (tag == 5) return {readonly ? Kind::ReadOnlyByteSpan : Kind::ByteSpan};
        if (tag == 12) return {readonly ? Kind::ReadOnlySingleSpan : Kind::SingleSpan};
        if (tag == 8 || tag == 9)
            return {readonly ? Kind::ReadOnlySpan : Kind::Span, tag == 9 ? 9u : 0u};
        return {readonly ? Kind::ReadOnlyNumericSpan : Kind::NumericSpan, tag};
    }
    uint32_t width() const {
        return tag == 5 ? 1u : tag == 8 || tag == 9 || tag == 12 ? 4u : numeric_span_width(tag);
    }
};

inline constexpr SpanElement span_elements[] = {
    {2, {Kind::I32, 2}, Kind::BooleanArray},
    {4, {Kind::I32, 4}, Kind::I8Array}, {5, {Kind::I32, 5}, Kind::ByteArray},
    {6, {Kind::I32, 6}, Kind::I16Array}, {7, {Kind::I32, 7}, Kind::U16Array},
    {8, {Kind::I32}, Kind::Array}, {9, {Kind::I32, 9}, Kind::U32Array},
    {10, {Kind::I64}, Kind::LongArray}, {11, {Kind::I64, 11}, Kind::ULongArray},
    {13, {Kind::F64}, Kind::DoubleArray}
};

}  // namespace novaclr::vm::typed
#endif
