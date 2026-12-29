#include "bcl/net10/encoding/utf8.h"

namespace novaclr::bcl::net10::encoding {
namespace {

bool valid(const void* data, size_t length) noexcept {
    return length <= INT32_MAX && (data || !length);
}

Conversion full(Conversion result) noexcept {
    if (!result.written) result.status = Status::NoSpace;
    return result;
}

bool continuation(uint8_t lead, size_t index, uint8_t byte) noexcept {
    if ((byte & 0xc0) != 0x80) return false;
    if (index != 1) return true;
    // The second octet excludes overlong forms, surrogates and > U+10FFFF.
    return !(lead == 0xe0 && byte < 0xa0) && !(lead == 0xed && byte >= 0xa0) &&
           !(lead == 0xf0 && byte < 0x90) && !(lead == 0xf4 && byte >= 0x90);
}

size_t width(uint8_t lead) noexcept {
    if (lead < 0x80) return 1;
    if (lead < 0xc2 || lead > 0xf4) return 0;
    return lead < 0xe0 ? 2 : (lead < 0xf0 ? 3 : 4);
}

void emit(uint32_t scalar, uint8_t* dst, size_t size) noexcept {
    constexpr uint8_t prefix[] = {0, 0, 0xc0, 0xe0, 0xf0};
    for (size_t i = size - 1; i != 0; --i) {
        dst[i] = static_cast<uint8_t>(0x80 | (scalar & 0x3f));
        scalar >>= 6;
    }
    dst[0] = static_cast<uint8_t>(prefix[size] | scalar);
}

}  // namespace

Conversion Decoder::convert(const uint8_t* input, size_t length, char16_t* output,
                            size_t capacity, bool flush) noexcept {
    if (!valid(input, length) || !valid(output, capacity)) return {Status::InvalidArgument};
    Conversion result;
    while (count_ || result.consumed < length) {
        // Only consume new bytes after the scalar or complete fallback fits.
        const size_t available = length - result.consumed + count_;
        const auto at = [&](size_t index) {
            return index < count_ ? pending_[index] : input[result.consumed + index - count_];
        };
        const auto lead = at(0);
        const size_t needed = width(lead);
        size_t used = 1;
        while (used < needed && used < available && continuation(lead, used, at(used))) ++used;
        if (used < needed && used == available && !flush) {
            for (size_t i = count_; i < used; ++i) pending_[i] = at(i);
            count_ = used;
            result.consumed = length;
            break;
        }
        uint32_t scalar = 0xfffd;
        if (used == needed) {
            constexpr uint8_t masks[] = {0, 0x7f, 0x1f, 0x0f, 0x07};
            scalar = lead & masks[needed];
            for (size_t i = 1; i < used; ++i) scalar = (scalar << 6) | (at(i) & 0x3f);
        } else if (mode_ == Fallback::Strict) {
            result.status = Status::InvalidData;
            result.index = static_cast<int32_t>(result.consumed) - static_cast<int32_t>(count_);
            result.invalid_count = used;
            for (size_t i = 0; i < used; ++i) result.invalid[i] = at(i);
            return result;
        }
        // A non-continuation byte begins a new sequence, even after fallback.
        const size_t units = scalar <= 0xffff ? 1 : 2;
        if (capacity - result.written < units) return full(result);
        if (units == 1) {
            output[result.written++] = static_cast<char16_t>(scalar);
        } else {
            scalar -= 0x10000;
            output[result.written++] = static_cast<char16_t>(0xd800 + (scalar >> 10));
            output[result.written++] = static_cast<char16_t>(0xdc00 + (scalar & 0x3ff));
        }
        result.consumed += used - count_;
        count_ = 0;
    }
    result.completed = true;
    return result;
}

Conversion Encoder::convert(const char16_t* input, size_t length, uint8_t* output,
                            size_t capacity, bool flush) noexcept {
    if (!valid(input, length) || !valid(output, capacity)) return {Status::InvalidArgument};
    Conversion result;
    if (replacement_) {
        if (capacity < 3) return full(result);
        emit(0xfffd, output, 3);
        result.written = 3;
        replacement_ = false;
    }
    while (high_ || result.consumed < length) {
        const uint32_t first = high_ ? high_ : input[result.consumed];
        size_t used = high_ ? 0 : 1;
        uint32_t scalar = first;
        bool fallback = false;
        if (first >= 0xd800 && first <= 0xdbff) {
            const size_t next = result.consumed + used;
            if (next == length && !flush) {
                high_ = static_cast<char16_t>(first);
                result.consumed = length;
                break;
            }
            if (next < length && input[next] >= 0xdc00 && input[next] <= 0xdfff) {
                scalar = 0x10000 + ((first - 0xd800) << 10) + (input[next] - 0xdc00);
                ++used;
            } else {
                fallback = true;
            }
        } else if (first >= 0xdc00 && first <= 0xdfff) {
            fallback = true;
        }
        if (fallback) {
            if (mode_ == Fallback::Strict) {
                result.status = Status::InvalidData;
                result.index = high_ ? -1 : static_cast<int32_t>(result.consumed);
                result.invalid[0] = static_cast<uint16_t>(first);
                result.invalid_count = 1;
                return result;
            }
            scalar = 0xfffd;
        }
        const size_t bytes = scalar < 0x80 ? 1 : (scalar < 0x800 ? 2 : (scalar < 0x10000 ? 3 : 4));
        if (capacity - result.written < bytes) {
            // Encoder.Convert may consume an invalid unit and retain the
            // replacement in its fallback buffer after earlier output.
            if (fallback && result.written) {
                replacement_ = true;
                result.consumed += used;
                high_ = 0;
            }
            return full(result);
        }
        emit(scalar, output + result.written, bytes);
        result.written += bytes;
        result.consumed += used;
        high_ = 0;
    }
    result.completed = true;
    return result;
}

}  // namespace novaclr::bcl::net10::encoding
