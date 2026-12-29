#ifndef NOVACLR_VM_REGISTRY_H
#define NOVACLR_VM_REGISTRY_H

#include "metadata/image.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

namespace novaclr::vm {

// One owner thread, one active context. Only the serial numbers survive
// close. Pointers into an image stay valid across subsequent loads.
class Registry {
public:
    Registry() = default;
    Registry(const Registry&) = delete;
    Registry& operator=(const Registry&) = delete;

    // May throw ParseError or allocation errors before publishing a handle.
    bool load(const std::uint8_t* data, std::size_t size, std::uint64_t& out);
    std::int32_t resolve(std::uint64_t assembly, std::string_view type,
                         std::string_view name, std::string_view signature,
                         std::uint64_t& out);
    bool find_method(std::uint64_t handle, const metadata::Image*& image,
                     const metadata::Method*& method) const noexcept;
    void close() noexcept;

    std::size_t assembly_count() const noexcept;
    std::size_t method_count() const noexcept;
    std::vector<const metadata::Image*> loaded_images() const;

private:
    struct Assembly {
        Assembly(const std::uint8_t* data, std::size_t size);
        const metadata::Image image;
        std::vector<std::uint64_t> handles;  // Indexed by MethodDef row minus one.
    };
    struct Binding {
        const metadata::Image* image;
        const metadata::Method* method;
    };
    struct Storage {
        std::vector<std::unique_ptr<Assembly>> assemblies;
        std::vector<Binding> methods;
        std::size_t charged_bytes = 0;
    };

    // Defer even debug STL allocations until the first load.
    std::optional<Storage> storage_;
    std::uint64_t retired_assemblies_ = 0;
    std::uint64_t retired_methods_ = 0;
};

}  // namespace novaclr::vm

#endif
