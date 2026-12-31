#ifndef NOVACLR_VM_OBJECT_OPS_H
#define NOVACLR_VM_OBJECT_OPS_H

#include <cstdint>

namespace novaclr::ir {
struct ManagedSite;
}

namespace novaclr::types {
class LayoutTable;
}

namespace novaclr::vm {

class ManagedHeap;
class ManagedValues;

enum class FaultKind {
    NullReference, IndexOutOfRange, Overflow, ArrayTypeMismatch, InvalidCast, SynchronizationLock,
    DivideByZero
};

// The exception boundary constructs the managed exception using the
// bound system type. This signal does not carry an address or unwind frames.
struct ObjectFault {
    FaultKind kind;
    const char* type_name() const noexcept;
};

// Canonical i32 evaluation value for a field, array cell or return value
// with the specified CLI storage type, including an enum's underlying type.
std::uint32_t static_bits(ManagedHeap& heap, std::uint32_t type, std::uint32_t bits);

// The precise allocation target for a value-type box. An empty nullable
// returns zero and needs neither a block nor a pressure collection.
std::uint32_t boxing_type(ManagedHeap& heap, ManagedValues& values, std::uint32_t type, std::uint32_t slot);

// The driver has already charged and validated this site. It publishes the
// input roots before entry and updates liveness before the next suspension.
// NewObject writes the allocated receiver into a reserved destination. The
// driver preserves constructor arguments and enters the real constructor.
void execute_object(const ir::ManagedSite& site, ManagedValues& values,
                    ManagedHeap& heap, types::LayoutTable& layouts,
                    bool allow_finalizable = false);

}  // namespace novaclr::vm

#endif
