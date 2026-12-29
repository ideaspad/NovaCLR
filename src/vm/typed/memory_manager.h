#ifndef NOVACLR_VM_TYPED_MEMORY_MANAGER_H
#define NOVACLR_VM_TYPED_MEMORY_MANAGER_H

#include "vm/typed/bind_extension.h"

namespace novaclr::vm::typed {

constexpr Type manager_type{Kind::Object, 0xffe00101};
constexpr Type memory_owner_type{Kind::Object, 0xffe00102};
constexpr Type pinnable_type{Kind::Object, 0xffe00103};

inline bool memory_manager_base(const Module& module, uint32_t token) {
    const auto row = token & 0xffffffu;
    if (token >> 24 != 0x1b || !row || row > module.tables.count(27)) return false;
    Shape shape(module, module.tables.blob(module.tables.get(27, row, 0)));
    return shape.take({0x15, 0x12}) && shape.runtime("MemoryManager`1", "System.Buffers") &&
           shape.end({1, 8});
}

enum class ManagerOp : uint32_t {
    Construct = 1, Create, Array, Dispose, GetMemory, GetSpan, Pin, Unpin
};

bool memory_manager_override(const Module&, uint32_t method, const Signature& sig);
bool bind_memory_manager(const BindingRequest& request, Call& result);
std::vector<uint32_t> memory_manager_targets(const Module& module, uint32_t type);

}  // namespace novaclr::vm::typed
#endif
