#ifndef NOVACLR_METADATA_UTF8_H
#define NOVACLR_METADATA_UTF8_H

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace novaclr::metadata {

inline bool valid_utf8(std::string_view text) noexcept {
    size_t i = 0;
    while (i < text.size()) {
        const uint8_t lead = static_cast<uint8_t>(text[i++]);
        if (lead < 0x80) {
            continue;
        }
        if (lead < 0xc2 || lead > 0xf4) {
            return false;
        }
        const size_t trailing = lead < 0xe0 ? 1 : (lead < 0xf0 ? 2 : 3);
        if (trailing > text.size() - i) {
            return false;
        }
        // Reject overlong forms, surrogate code points and values above U+10FFFF.
        const uint8_t second = static_cast<uint8_t>(text[i]);
        if ((lead == 0xe0 && second < 0xa0) || (lead == 0xed && second >= 0xa0) ||
            (lead == 0xf0 && second < 0x90) || (lead == 0xf4 && second >= 0x90)) {
            return false;
        }
        for (size_t j = 0; j < trailing; ++j) {
            if ((static_cast<uint8_t>(text[i++]) & 0xc0) != 0x80) {
                return false;
            }
        }
    }
    return true;
}

}  // namespace novaclr::metadata

#endif
