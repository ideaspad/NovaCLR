#ifndef NOVACLR_HOST_DIAGNOSTIC_H
#define NOVACLR_HOST_DIAGNOSTIC_H

#include <stdint.h>
#include <string_view>

namespace novaclr::host {

// Copies UTF-8 into caller-thread storage, including when allocation failed.
// Keep the stage, location and cause first in longer messages.
int32_t fail(int32_t status, std::string_view reason) noexcept;

}  // namespace novaclr::host

#endif
