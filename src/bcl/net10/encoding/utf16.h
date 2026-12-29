#ifndef NOVACLR_BCL_NET10_ENCODING_UTF16_H
#define NOVACLR_BCL_NET10_ENCODING_UTF16_H

#include "bcl/net10/encoding/utf8.h"

namespace novaclr::bcl::net10::encoding {

enum class ByteOrder { Little, Big };

struct Preamble {
    std::array<uint8_t, 3> bytes{};
    size_t size = 0;
};

// Encoding.GetPreamble is independent of Encoder and Decoder state.
constexpr Preamble utf8_preamble(bool emit) noexcept {
    return emit ? Preamble{{0xef, 0xbb, 0xbf}, 3} : Preamble{};
}

constexpr Preamble utf16_preamble(ByteOrder order, bool emit) noexcept {
    if (!emit) return {};
    return order == ByteOrder::Big ? Preamble{{0xfe, 0xff}, 2} : Preamble{{0xff, 0xfe}, 2};
}

// Same buffer and reset contract as the UTF-8 converters. An incomplete
// code unit and an unpaired high surrogate can coexist across calls. Keep
// the preceding block's last byte. If replay == 1 prepend that byte to the
// unconsumed input on retry (UnicodeEncoding.Convert reports -1 bytes used).
class Utf16Decoder {
public:
    explicit Utf16Decoder(ByteOrder order, Fallback mode = Fallback::Replace) noexcept
        : order_(order), mode_(mode) {}
    [[nodiscard]] Conversion convert(const uint8_t* input, size_t length,
                                     char16_t* output, size_t capacity, bool flush) noexcept;
    void reset() noexcept { high_ = 0; pending_ = -1; }

private:
    ByteOrder order_;
    Fallback mode_;
    char16_t high_ = 0;
    int pending_ = -1;
};

class Utf16Encoder {
public:
    explicit Utf16Encoder(ByteOrder order, Fallback mode = Fallback::Replace) noexcept
        : order_(order), mode_(mode) {}
    [[nodiscard]] Conversion convert(const char16_t* input, size_t length,
                                     uint8_t* output, size_t capacity, bool flush) noexcept;
    void reset() noexcept { high_ = 0; replacement_ = false; }

private:
    ByteOrder order_;
    Fallback mode_;
    char16_t high_ = 0;
    bool replacement_ = false;
};

}  // namespace novaclr::bcl::net10::encoding

#endif
