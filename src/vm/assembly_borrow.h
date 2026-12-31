#ifndef NOVACLR_VM_ASSEMBLY_BORROW_H
#define NOVACLR_VM_ASSEMBLY_BORROW_H

#include "vm/managed_values.h"

namespace novaclr::types {
class BindingScope;
}

namespace novaclr::vm {

class ManagedHeap;

// Non-escaping QCallAssembly view. The caller keeps the ManagedValues and
// ManagedHeap alive for the synchronous service window. The frame's rooted
// local takes the place of _ptr. No native address or integer grants access.
class AssemblyBorrow {
public:
    AssemblyBorrow(ManagedHeap& heap, ManagedValues& values, std::uint32_t local);
    AssemblyBorrow(const AssemblyBorrow&) = delete;
    AssemblyBorrow& operator=(const AssemblyBorrow&) = delete;
    bool belongs_to(const ManagedHeap& heap) const noexcept { return &heap_ == &heap; }
    bool belongs_to(const ManagedValues& values) const noexcept { return &values_ == &values; }
    bool from_caller_local(std::uint32_t index) const { return root_.is_caller_local(index); }
    std::uint32_t image(const types::BindingScope& scope) const;

private:
    ManagedHeap& heap_;
    ManagedValues& values_;
    ManagedAddress root_;
    gc::ObjectRef object_;
    std::uint32_t image_;
};

}  // namespace novaclr::vm

#endif
