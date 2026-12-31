#ifndef NOVACLR_LOADER_CATALOG_IMAGE_H
#define NOVACLR_LOADER_CATALOG_IMAGE_H

#include "framework_input.h"

#include <memory>

namespace novaclr::loader {

// One immutable image per catalog row. Reallocation moves ownership without
// changing addresses borrowed by the sealed scope. Only the explicit
// framework path can publish a grant.
class CatalogImage final {
public:
    CatalogImage(Bytes file, bool framework) {
        if (!framework) {
            ordinary_ = std::make_unique<metadata::CliImage>(file);
            return;
        }
#if defined(__wasm32__)
        framework_ = std::make_unique<FrameworkInput>(file, "browser-wasm");
#elif defined(_WIN32) && (defined(_M_X64) || defined(__x86_64__))
        framework_ = std::make_unique<FrameworkInput>(file, "win-x64");
#else
        throw Failure{Error::Unsupported, "No framework manifest for this target"};
#endif
    }

    const FrameworkInput* grant() const noexcept { return framework_.get(); }
    const metadata::CliImage* get() const noexcept {
        return framework_ ? &framework_->image() : ordinary_.get();
    }
    const metadata::CliImage* operator->() const noexcept { return get(); }
    const metadata::CliImage& operator*() const noexcept { return *get(); }

private:
    std::unique_ptr<const metadata::CliImage> ordinary_;
    std::unique_ptr<const FrameworkInput> framework_;
};

}  // namespace novaclr::loader

#endif
