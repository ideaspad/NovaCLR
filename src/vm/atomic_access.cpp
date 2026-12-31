#include "atomic_access.h"

#include "vm/managed_values.h"

#include <atomic>

namespace novaclr::vm {
namespace {

using Id = std::uint32_t;

ManagedAddress check(AtomicOp op, ManagedValues& values, Id source, Id destination, Id width) {
    if (values.collecting()) {
        throw Failure{Error::InternalError, "Atomic access during collection"};
    }
    if (source > UINT32_MAX - 2 || (width != 1 && width != 2 && width != 4 && width != 8) ||
        (op != AtomicOp::Read && op != AtomicOp::Write && op != AtomicOp::Exchange &&
         op != AtomicOp::CompareExchange && op != AtomicOp::ExchangeAdd) ||
        (op == AtomicOp::ExchangeAdd && width != 4 && width != 8)) {
        throw Failure{Error::Unsupported, "Unsupported atomic operation"};
    }
    if (op != AtomicOp::Write) {
        values.validate_result_slot(destination);
    }
    auto target = values.address(source).slice(0, width);
    if ((target.alignment_bits() & (width - 1)) != 0 ||
        (op != AtomicOp::Read && !target.writable_storage())) {
        throw Failure{Error::Unsupported, "Unaligned or unauthorized atomic operation"};
    }
    return target;
}

// Fences enforce ordering. Indivisibility comes from the same execution
// lease as ordinary accesses through every other alias. An atomic cast of
// arbitrary managed storage would violate C++ object lifetime rules.
void before(AtomicOp op) noexcept {
    if (op == AtomicOp::Write) {
        std::atomic_thread_fence(std::memory_order_release);
    } else if (op != AtomicOp::Read) {
        atomic_barrier();
    }
}

void after(AtomicOp op) noexcept {
    if (op == AtomicOp::Read) {
        std::atomic_thread_fence(std::memory_order_acquire);
    } else if (op != AtomicOp::Write) {
        atomic_barrier();
    }
}
}  // namespace

void atomic_barrier() noexcept {
    std::atomic_thread_fence(std::memory_order_seq_cst);
}

bool atomic_reference(AtomicOp op, ManagedValues& values, Id source, Id destination) {
    if (op == AtomicOp::ExchangeAdd) {
        throw Failure{Error::Unsupported, "No arithmetic on references"};
    }
    const auto target = check(op, values, source, destination, sizeof(std::uintptr_t));
    const auto replacement = op == AtomicOp::Read ? gc::ObjectRef{} : values.reference(source + 1);
    const auto comparand = op == AtomicOp::CompareExchange ? values.reference(source + 2) : gc::ObjectRef{};
    before(op);
    const auto old = target.load_reference();
    const bool write = op != AtomicOp::Read && (op != AtomicOp::CompareExchange || old == comparand);
    if (write) {
        target.store_reference(replacement);
    }
    // Publish the old object in the real frame before any stop. The
    // destination may replace the byref that kept the container alive.
    if (op != AtomicOp::Write) {
        values.set_reference(destination, old);
    }
    after(op);
    return write;
}

bool atomic_bits(AtomicOp op, ManagedValues& values, Id source, Id destination, Id width) {
    const auto target = check(op, values, source, destination, width);
    if (target.contains_reference() || target.contains_function()) {
        throw Failure{Error::Unsupported, "Atomic integer overlaps a reference"};
    }
    const auto mask = width == 1 ? std::uint64_t{0xffu}
                    : width == 2 ? std::uint64_t{0xffffu}
                    : width == 4 ? std::uint64_t{UINT32_MAX}
                                 : UINT64_MAX;
    const auto replacement = op == AtomicOp::Read ? 0 : values.load_bits(source + 1) & mask;
    const auto comparand = op == AtomicOp::CompareExchange ? values.load_bits(source + 2) & mask : 0;
    before(op);
    const auto old = target.load_bits();
    const bool write = op != AtomicOp::Read && (op != AtomicOp::CompareExchange || old == comparand);
    if (write) {
        target.store_bits(op == AtomicOp::ExchangeAdd ? (old + replacement) & mask : replacement);
    }
    if (op != AtomicOp::Write) {
        values.set_bits(destination, old);
    }
    after(op);
    return write;
}

}  // namespace novaclr::vm
