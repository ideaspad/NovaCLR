#include "registry.h"

#include <utility>

namespace novaclr::vm {
namespace {

constexpr std::size_t max_registry_bytes = 256u * 1024 * 1024;

// Odd values belong to contexts. A child is 4 * serial + kind, with a
// one-based serial per kind. The active interval starts after all retired
// serials, so reusing a vector slot never reinstates an old handle.
constexpr std::uint64_t assembly_kind = 2;
constexpr std::uint64_t method_kind = 0;
constexpr std::uint64_t max_serial = UINT64_MAX / 4;

bool decode(std::uint64_t handle, std::uint64_t kind, std::uint64_t retired,
            std::size_t count, std::size_t& index) noexcept {
    const std::uint64_t serial = handle / 4;
    if (handle % 4 != kind || serial <= retired || serial - retired > count) {
        return false;
    }
    index = static_cast<std::size_t>(serial - retired - 1);
    return true;
}

bool charge(std::size_t& total, std::size_t count, std::size_t width = 1) noexcept {
    if (count > (max_registry_bytes - total) / width) {
        return false;
    }
    total += count * width;
    return true;
}

}  // namespace

Registry::Assembly::Assembly(const std::uint8_t* data, std::size_t size)
    : image(metadata::parse_image(data, size)), handles(image.methods.size(), 0) {}

std::size_t Registry::assembly_count() const noexcept {
    return storage_ ? storage_->assemblies.size() : 0;
}

std::size_t Registry::method_count() const noexcept {
    return storage_ ? storage_->methods.size() : 0;
}

std::vector<const metadata::Image*> Registry::loaded_images() const {
    std::vector<const metadata::Image*> result;
    if (storage_ && storage_->assemblies.size() > 1) {
        result.reserve(storage_->assemblies.size());
        for (const auto& entry : storage_->assemblies) result.push_back(&entry->image);
    }
    return result;
}

bool Registry::load(const std::uint8_t* data, std::size_t size, std::uint64_t& out) {
    std::size_t total = storage_ ? storage_->charged_bytes : 0;
    // parse_image also checks its single-image limit before copying bytes.
    if (size > max_registry_bytes - total ||
        assembly_count() >= max_serial - retired_assemblies_) {
        return false;
    }

    auto candidate = std::make_unique<Assembly>(data, size);
    const metadata::Image& image = candidate->image;
    // Bound retained data, including one potential binding for every row.
    // This is a logical budget, independent of allocator bookkeeping.
    if (!charge(total, sizeof(Assembly) + sizeof(candidate)) ||
        !charge(total, image.bytes.capacity()) ||
        !charge(total, image.methods.capacity(), sizeof(metadata::Method)) ||
        !charge(total, candidate->handles.capacity(), sizeof(std::uint64_t) + sizeof(Binding)) ||
        !charge(total, image.assembly_name.capacity()) ||
        !charge(total, image.assembly_identity.capacity()) ||
        !charge(total, image.module_name.capacity())) {
        return false;
    }
    for (const metadata::Method& method : image.methods) {
        if (!charge(total, method.type.capacity()) || !charge(total, method.name.capacity()) ||
            !charge(total, method.signature.capacity())) {
            return false;
        }
    }

    if (!storage_) {
        storage_.emplace();
    }
    storage_->assemblies.push_back(std::move(candidate));
    storage_->charged_bytes = total;
    out = (retired_assemblies_ + assembly_count()) * 4 + assembly_kind;
    return true;
}

std::int32_t Registry::resolve(std::uint64_t assembly, std::string_view type,
                               std::string_view name, std::string_view signature,
                               std::uint64_t& out) {
    std::size_t index = 0;
    if (!decode(assembly, assembly_kind, retired_assemblies_, assembly_count(), index)) {
        return 2;
    }
    Assembly& entry = *storage_->assemblies[index];
    const metadata::Method* method = nullptr;
    const std::int32_t status =
        metadata::resolve_method(entry.image, type, name, signature, method);
    if (status != 0) {
        return status;
    }

    // The resolver returns an element of this immutable MethodDef array.
    const auto row = static_cast<std::size_t>(method - entry.image.methods.data());
    std::uint64_t& handle = entry.handles[row];
    if (handle == 0) {
        if (method_count() >= max_serial - retired_methods_) {
            return 7;
        }
        storage_->methods.push_back({&entry.image, method});
        handle = (retired_methods_ + method_count()) * 4 + method_kind;
    }
    out = handle;
    return 0;
}

bool Registry::find_method(std::uint64_t handle, const metadata::Image*& image,
                           const metadata::Method*& method) const noexcept {
    std::size_t index = 0;
    if (!decode(handle, method_kind, retired_methods_, method_count(), index)) {
        return false;
    }
    const Binding& binding = storage_->methods[index];
    image = binding.image;
    method = binding.method;
    return true;
}

void Registry::close() noexcept {
    retired_methods_ += method_count();
    retired_assemblies_ += assembly_count();
    storage_.reset();  // Bindings are destroyed before their images.
}

}  // namespace novaclr::vm
