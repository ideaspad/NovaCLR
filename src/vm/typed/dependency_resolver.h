#ifndef NOVACLR_VM_TYPED_DEPENDENCY_RESOLVER_H
#define NOVACLR_VM_TYPED_DEPENDENCY_RESOLVER_H

#include "vm/typed/assembly_context.h"

namespace novaclr::vm::typed {

constexpr uint32_t dependency_resolver_tag = 0x20000000u;

bool bind_dependency_resolver(const BindingRequest& request, Call& result);

// The embedded component directory contains only the image supplied by the
// host. A logical DLL name never grants access to any native file or path.
class DependencyResolvers final {
public:
    static std::u16string_view parameter(const Call& call);
    Number invoke(const Call& call, uint32_t receiver, uint32_t argument,
                  StringPool& strings, const Image& image, const AssemblyContexts& contexts);

private:
    uint32_t count_ = 0;
    uint32_t component_ = 0;
};

}  // namespace novaclr::vm::typed

#endif
