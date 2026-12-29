#ifndef NOVACLR_BASE_SHA256_H
#define NOVACLR_BASE_SHA256_H

#include <array>
#include <cstddef>
#include <cstdint>

namespace novaclr::base {

// One-shot artifact digest. Borrow size readable bytes, null only for an empty input.
std::array<uint8_t, 32> sha256(const uint8_t* bytes, size_t size) noexcept;

}  // namespace novaclr::base

#endif
