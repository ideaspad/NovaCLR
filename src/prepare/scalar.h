#ifndef NOVACLR_PREPARE_SCALAR_H
#define NOVACLR_PREPARE_SCALAR_H

#include "ir/checked.h"

#include <cstdint>

namespace novaclr::metadata {
class CliImage;
}

namespace novaclr::prepare {

// The caller owns the sealed image. The returned IR owns its operands and
// positions. No image-relative addresses or backend state escape verification.
ir::CheckedMethod verify_scalar(const metadata::CliImage& image, std::uint32_t token);

}  // namespace novaclr::prepare

#endif
