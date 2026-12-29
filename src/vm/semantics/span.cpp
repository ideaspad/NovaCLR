#include "span.h"

#include <cstddef>
#include <limits>

namespace novaclr::vm::semantics {

Access as_span(const gc::Heap& heap, gc::Ref owner, ReadOnlyI32Span& out) {
    std::uint32_t length = 0;
    // A null array converts to the default, empty span.
    if (owner != 0 && !heap.i32_array_length(owner, length)) {
        return Access::InvalidReference;
    }
    out = {owner, length};
    return Access::Ok;
}

Access get_item(const gc::Heap& heap, ReadOnlyI32Span span, std::int32_t index,
                gc::ByRef& out) {
    ReadOnlyI32Span actual{};
    if (as_span(heap, span.owner, actual) != Access::Ok || actual.length != span.length) {
        return Access::InvalidReference;
    }
    if (index < 0 || static_cast<std::uint32_t>(index) >= span.length) {
        return Access::IndexOutOfRange;
    }
    constexpr auto width = sizeof(std::int32_t);
    const auto element = static_cast<std::size_t>(index);
    if (element > std::numeric_limits<std::size_t>::max() / width) {
        return Access::InvalidReference;
    }
    out = {span.owner, element * width};
    return Access::Ok;
}

Access load_i32(const gc::Heap& heap, gc::ByRef location, std::int32_t& out) {
    std::uint32_t count = 0;
    constexpr auto width = sizeof(std::int32_t);
    if (!heap.i32_array_length(location.owner, count) || location.offset % width != 0 ||
        location.offset / width >= count || !heap.read_i32(location.owner, location.offset, out)) {
        return Access::InvalidReference;
    }
    return Access::Ok;
}

}  // namespace novaclr::vm::semantics
