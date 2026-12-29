#ifndef NOVACLR_VM_SEMANTICS_SPAN_H
#define NOVACLR_VM_SEMANTICS_SPAN_H

#include "gc/heap.h"

#include <cstdint>

namespace novaclr::vm::semantics {

// VM values, not CoreLib field overlays. The caller roots owner in its live
// frame for the lifetime of every copy, including across calls and backedges.
struct ReadOnlyI32Span {
    gc::Ref owner;
    std::uint32_t length;
};

enum class Access { Ok, IndexOutOfRange, InvalidReference };

// Use only after resolving the exact closed ReadOnlySpan<Int32> members.
// InvalidReference is a VM error, never a catchable bounds exception.
Access as_span(const gc::Heap& heap, gc::Ref owner, ReadOnlyI32Span& out);
Access get_item(const gc::Heap& heap, ReadOnlyI32Span span, std::int32_t index,
                gc::ByRef& out);
Access load_i32(const gc::Heap& heap, gc::ByRef location, std::int32_t& out);

}  // namespace novaclr::vm::semantics
#endif
