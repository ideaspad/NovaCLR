#include "diagnostic.h"

#include "novaclr.h"

#include <cstring>

namespace {

// Recording a failure must work even during out-of-memory handling. Neither
// candidate image storage nor the diagnostic producer needs to stay alive.
thread_local char last_failure[1024]{};

}  // namespace

namespace novaclr::host {

int32_t fail(int32_t status, std::string_view reason) noexcept {
    std::size_t length = reason.size();
    if (length >= sizeof(last_failure)) {
        length = sizeof(last_failure) - 1;
        // Drop a partial final code point at the UTF-8 boundary.
        while (length != 0 && (static_cast<unsigned char>(reason[length]) & 0xc0u) == 0x80u) {
            --length;
        }
    }
    if (length != 0) {
        std::memcpy(last_failure, reason.data(), length);
    }
    last_failure[length] = '\0';
    return status;
}

}  // namespace novaclr::host

extern "C" int32_t novaclr_diagnostic(char* dest, uint32_t capacity, uint32_t* needed) {
    // A failed query must not overwrite the error the caller is trying to read.
    if (needed == nullptr || (dest == nullptr && capacity != 0)) {
        return 2;
    }

    const std::size_t length = std::strlen(last_failure);
    const uint32_t size_bytes = static_cast<uint32_t>(length) + 1;
    *needed = size_bytes;
    if (dest == nullptr) {
        return 0;
    }
    if (capacity < size_bytes) {
        return 9;
    }
    std::memcpy(dest, last_failure, size_bytes);
    return 0;
}
