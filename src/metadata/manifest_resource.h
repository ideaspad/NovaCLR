#ifndef NOVACLR_METADATA_MANIFEST_RESOURCE_H
#define NOVACLR_METADATA_MANIFEST_RESOURCE_H

#include "base/kernel.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace novaclr::metadata {

class CliImage;

// Descriptive only. Strings borrow the immutable image. Resolve a satellite
// assembly first, never infer its culture by parsing the resource filename.
struct ResourceLocation {
    std::string_view assembly;
    std::string_view culture;
    std::string_view name;
    std::uint32_t attributes;
    std::uint32_t offset; // Payload relative to the CLI resources directory.
    std::uint32_t length;
};

// One embedded ManifestResource row. This descriptor grants no assembly
// access or execution rights. The caller supplies a live authorized image
// on every read. Only the returned Bytes borrow that image's lifetime.
class ManifestResource {
public:
    static std::optional<ManifestResource> find(const CliImage& image, std::string_view name);
    static std::optional<ManifestResource> find_utf16(const CliImage& image, Bytes utf16_le);
    static std::vector<std::string> list_names(const CliImage& image);
    ResourceLocation location(const CliImage& image) const;
    std::uint32_t token() const noexcept { return token_; }
    std::uint32_t size() const noexcept { return size_; }
    Bytes read(const CliImage& image, std::uint64_t start, std::uint64_t count) const;

private:
    static std::optional<ManifestResource> embedded(const CliImage& image, std::uint32_t token);
    ManifestResource(const std::shared_ptr<const Bytes>& directory, std::uint32_t token,
                     std::uint32_t offset, std::uint32_t size)
        : directory_(directory), token_(token), offset_(offset), size_(size) {}

    std::weak_ptr<const Bytes> directory_;
    std::uint32_t token_;
    std::uint32_t offset_;
    std::uint32_t size_;
};

}  // namespace novaclr::metadata

#endif
