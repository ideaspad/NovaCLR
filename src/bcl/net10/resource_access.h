#ifndef NOVACLR_BCL_NET10_RESOURCE_ACCESS_H
#define NOVACLR_BCL_NET10_RESOURCE_ACCESS_H

#include "vm/resource_windows.h"

namespace novaclr::vm {
class AssemblyBorrow;
class ManagedValues;
}

namespace novaclr::bcl::net10 {

// One private AssemblyNative_GetResource site. The owning plan keeps the
// instantiation table alive. No general pointer or import authorization.
class ResourceAccess {
public:
    static ResourceAccess bind(types::InstantiationTable& table, types::Definition consumer,
                               std::uint32_t wrapper_offset, types::Definition wrapper,
                               std::uint32_t import_offset, types::Definition target);

    // In GetResource's frame the original rooted name and out length are
    // arguments 1 and 2. The length must already have been zeroed by IL_0002.
    // ResourceResolve and managed argument exceptions are not lowered here.
    vm::ResourceWindow open(vm::ManagedHeap& heap, const vm::AssemblyBorrow& assembly,
                            vm::ManagedValues& values) const;

private:
    ResourceAccess(types::InstantiationTable& table, types::MethodId consumer, types::MethodId wrapper)
        : table_(table), consumer_(consumer), wrapper_(wrapper) {}
    types::InstantiationTable& table_;
    types::MethodId consumer_;
    types::MethodId wrapper_;
};

}  // namespace novaclr::bcl::net10

#endif
