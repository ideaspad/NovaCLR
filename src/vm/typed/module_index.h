#ifndef NOVACLR_VM_TYPED_MODULE_INDEX_H
#define NOVACLR_VM_TYPED_MODULE_INDEX_H

#include "vm/typed/plan.h"

namespace novaclr::vm::typed {

// One read-only metadata index per owning context. All loads outlive the
// index, and each has its own immutable Image. A plan is still verified for
// every invocation. No plan, execution state or negative result is retained.
class ModuleIndex {
public:
    std::shared_ptr<ManagedCalls> managed(const std::vector<const Image*>& images);
    Plan compile(const Image& image, const Method& entry,
                 const std::vector<const Image*>& images = {});
private:
    std::unique_ptr<const Module> current_;
    std::shared_ptr<ManagedCalls> managed_;
};

}  // namespace novaclr::vm::typed

#endif
