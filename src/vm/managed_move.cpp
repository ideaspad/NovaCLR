#include "managed_move.h"

#include "base/kernel.h"
#include "vm/managed_access.h"
#include "vm/managed_values.h"

#include <algorithm>

namespace novaclr::vm {

void buffer_move(const ManagedAddress& destination, const ManagedAddress& source,
                 std::uint64_t byte_count, bool with_barrier) {
    if (!byte_count) {
        return;
    }
    // Compare before narrowing native uint. Reject a bad tail before writing
    // the first batch, even when the authorized windows have different sizes.
    if (byte_count > destination.size_bytes() || byte_count > source.size_bytes()) {
        throw Failure{Error::BadArgument, "Buffer move exceeds a managed borrow"};
    }
    const auto count = static_cast<std::uint32_t>(byte_count);
    const auto target = destination.slice(0, count);
    const auto input = source.slice(0, count);
    if (with_barrier) {
        // CoreLib selects traversal order for a larger reference move and
        // polls between calls. Never fuse those calls or turn stack byrefs
        // into ordinary references. The heap preflights both complete maps
        // and calls write_reference for each slot, including null stores.
        if (count > ManagedAccess::max_batch_bytes) {
            throw Failure{Error::LimitExceeded, "Reference move exceeds one CoreLib batch"};
        }
        if (!target.owner().address || !input.owner().address) {
            throw Failure{Error::Unsupported, "Reference move requires heap-backed borrows"};
        }
        // The final data field of a class can end before the next word.
        // Require aligned origins, then let each actual map decide whether
        // a short last piece is data or an invalid partial reference.
        constexpr auto mask = sizeof(std::uintptr_t) - 1;
        if ((input.alignment_bits() | target.alignment_bits()) & mask) {
            throw Failure{Error::Unsupported, "Barrier move requires aligned regions"};
        }
        if ((input.contains_function() || target.contains_function()) &&
            !target.same_typed_function_elements(input, count)) {
            throw Failure{Error::Unsupported, "Barrier move overlaps a managed function pointer"};
        }
        target.copy_from(input);
        return;
    }

    if (input.contains_reference() || target.contains_reference()) {
        throw Failure{Error::Unsupported, "Raw buffer move overlaps a managed slot"};
    }
    if ((input.contains_function() || target.contains_function()) &&
        !target.same_typed_function_elements(input, count)) {
        throw Failure{Error::Unsupported, "Raw buffer move overlaps a managed function pointer"};
    }
    // Unsigned displacement is used only to select direction. It cannot
    // grant access outside either borrow. A destination inside the source
    // must consume the tail first, even across the bounded access segments.
    const auto displacement = input.byte_offset(target);
    const bool reverse = displacement != 0 && displacement < count;
    for (std::uint32_t remaining = count; remaining;) {
        const auto length = std::min(remaining, ManagedAccess::max_batch_bytes);
        const auto start = reverse ? remaining - length : count - remaining;
        target.slice(start, length).copy_from(input.slice(start, length));
        remaining -= length;
    }
}

void buffer_clear(const ManagedAddress& destination, std::uint64_t byte_count) {
    // Check the entire logical request before touching any part. A short
    // or reference-containing tail must not leave a cleared prefix.
    destination.check_block_permission(true);
    if (byte_count > destination.size_bytes()) {
        throw Failure{Error::BadArgument, "Buffer clear exceeds a managed borrow"};
    }
    const auto count = static_cast<std::uint32_t>(byte_count);
    const auto target = destination.slice(0, count);
    if (target.contains_reference()) {
        throw Failure{Error::Unsupported, "Raw buffer clear overlaps a managed slot"};
    }
    if (target.contains_function() && !target.complete_function_slots()) {
        throw Failure{Error::Unsupported, "Raw buffer clear partially overlaps a managed function pointer"};
    }
    for (std::uint32_t start = 0; start < count;) {
        const auto length = std::min(count - start, ManagedAccess::max_batch_bytes);
        target.slice(start, length).clear();
        start += length;
    }
}

}  // namespace novaclr::vm
