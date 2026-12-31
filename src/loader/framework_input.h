#ifndef NOVACLR_LOADER_FRAMEWORK_INPUT_H
#define NOVACLR_LOADER_FRAMEWORK_INPUT_H

#include "base/kernel.h"
#include "metadata/cli_image.h"

#include <array>
#include <cstdint>
#include <memory>
#include <string_view>

namespace novaclr::loader {

enum class FrameworkRole { CoreLib, Runtime, Collections, Console, Additional };

// Identity belongs to this verified image instance. The caller may release
// the original input on return. All scopes borrowing it must finish first.
class FrameworkInput final {
public:
    static constexpr std::uint32_t package_count = 172;

    explicit FrameworkInput(Bytes file, std::string_view target);
    FrameworkInput(Bytes file, std::string_view target, FrameworkRole expected);
    FrameworkInput(const FrameworkInput&) = delete;
    FrameworkInput& operator=(const FrameworkInput&) = delete;

    const metadata::CliImage& image() const noexcept { return *image_; }
    FrameworkRole role() const noexcept { return role_; }
    std::array<std::uint8_t, 8> token() const noexcept { return token_; }
    std::string_view digest() const noexcept { return digest_; }
    // Both endpoints are authenticated. This waives only the version
    // comparison for a reviewed AssemblyRef row within this one package.
    bool permits_redirect(std::uint32_t reference, const FrameworkInput& target) const;

private:
    std::unique_ptr<const metadata::CliImage> image_;
    FrameworkRole role_{};
    std::array<std::uint8_t, 8> token_{};
    std::string_view digest_;
};

}  // namespace novaclr::loader

#endif
