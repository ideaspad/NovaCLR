#ifndef NOVACLR_AOT_STATIC_PACKAGE_H
#define NOVACLR_AOT_STATIC_PACKAGE_H

#include "mixed.h"

#include <cstdint>

// Private same-build C++ contract. Only the offline tool emits these records.
// No host-visible C API consumes a pointer, object file or function address.
namespace novaclr::aot {

enum class Selection : std::uint32_t { Root = 1, Callees = 2, All = 3 };

struct StaticImage {
    const std::uint8_t* data;
    std::uint32_t size;
};

struct StaticSymbol {
    std::uint32_t method;
    std::uint32_t token;
    MixedEntry entry;
};

struct StaticPackage {
    std::uint32_t package_id;
    std::uint32_t target;    // 1 = Windows x64, 2 = Emscripten Wasm32 scalar.
    std::uint32_t protocol;  // 3 = resumable mixed calls.
    std::uint32_t managed;   // 0 = scalar, 1 = authenticated framework.
    std::uint32_t token;     // Public static MethodDef in the first user image.
    Selection selection;
    const StaticImage* images;
    std::uint32_t image_count;
    const std::uint32_t* words;
    std::uint32_t word_count;
    const StaticSymbol* symbols;
    std::uint32_t symbol_count;
};

// One trusted provider per final static link. All views have static lifetime.
// The runtime library supplies an isolated null definition if none is linked.
const StaticPackage* linked_package() noexcept;

}  // namespace novaclr::aot

#endif
