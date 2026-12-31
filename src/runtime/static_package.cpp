#include "aot/static_package.h"

namespace novaclr::aot {

// Keep this as a stand-alone archive member. A directly linked generated
// object satisfies the reference first. No runtime symbol lookup is involved.
const StaticPackage* linked_package() noexcept {
    return nullptr;
}

}  // namespace novaclr::aot
