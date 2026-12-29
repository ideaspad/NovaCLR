#include "bcl/net10/encoding/utf16.h"

namespace novaclr::bcl::net10::encoding {
namespace {

bool valid(const void* data, size_t length) noexcept {
    return length <= INT32_MAX && (data || !length);
}

Conversion full(Conversion result) noexcept {
    if (!result.written) result.status = Status::NoSpace;
    return result;
}

bool high(char16_t ch) noexcept { return ch >= 0xd800 && ch < 0xdc00; }
bool low(char16_t ch) noexcept { return ch >= 0xdc00 && ch < 0xe000; }

void emit(ByteOrder order, uint8_t* dst, char16_t ch) noexcept {
    const size_t lsb = order == ByteOrder::Big ? 1 : 0;
    dst[lsb] = static_cast<uint8_t>(ch);
    dst[1 - lsb] = static_cast<uint8_t>(ch >> 8);
}

Conversion invalid_unit(Conversion result, ByteOrder order, char16_t ch, size_t end) noexcept {
    // UnicodeEncoding reports the fallback cursor minus the rejected byte
    // count, even when lookahead has already advanced past a high surrogate.
    uint8_t bytes[2]{};
    emit(order, bytes, ch);
    result.status = Status::InvalidData;
    result.index = static_cast<int32_t>(end) - 2;
    result.invalid = {bytes[0], bytes[1]};
    result.invalid_count = 2;
    return result;
}

}  // namespace

Conversion Utf16Decoder::convert(const uint8_t* input, size_t length, char16_t* output,
                                 size_t capacity, bool flush) noexcept {
    if (!valid(input, length) || !valid(output, capacity)) return {Status::InvalidArgument};
    Conversion result;
    while (result.consumed < length) {
        const size_t needed = pending_ < 0 ? 2 : 1;
        if (length - result.consumed < needed) {
            pending_ = input[result.consumed++];
            break;
        }
        const auto end = result.consumed + needed;
        const int first = pending_ < 0 ? input[result.consumed] : pending_;
        const int second = input[end - 1];
        const auto ch = static_cast<char16_t>(order_ == ByteOrder::Big ?
            (first << 8) | second : first | (second << 8));
        if (high_ && !low(ch)) {
            if (mode_ == Fallback::Strict) return invalid_unit(result, order_, high_, end);
            if (result.written == capacity) return full(result);
            output[result.written++] = 0xfffd;
            high_ = 0;
            if (pending_ >= 0 && result.written == capacity && !high(ch)) {
                // Convert rewinds the complete following code unit, including
                // the first byte that came from the preceding block.
                result.replay = 1;
                pending_ = -1;
                return full(result);
            }
        }
        if (high(ch)) {
            high_ = ch;
        } else if (high_) {
            if (capacity - result.written < 2) return full(result);
            output[result.written++] = high_;
            output[result.written++] = ch;
            high_ = 0;
        } else {
            if (low(ch) && mode_ == Fallback::Strict) return invalid_unit(result, order_, ch, end);
            if (result.written == capacity) return full(result);
            output[result.written++] = low(ch) ? static_cast<char16_t>(0xfffd) : ch;
        }
        pending_ = -1;
        result.consumed = end;
    }
    if (flush && high_) {
        if (mode_ == Fallback::Strict) return invalid_unit(result, order_, high_, result.consumed);
        if (result.written == capacity) return full(result);
        output[result.written++] = 0xfffd;
        high_ = 0;
    }
    if (flush && pending_ >= 0) {
        if (mode_ == Fallback::Strict) {
            result.status = Status::InvalidData;
            result.index = static_cast<int32_t>(result.consumed) - 1;
            result.invalid[0] = static_cast<uint16_t>(pending_);
            result.invalid_count = 1;
            return result;
        }
        if (result.written == capacity) return full(result);
        output[result.written++] = 0xfffd;
        pending_ = -1;
    }
    result.completed = true;
    return result;
}

Conversion Utf16Encoder::convert(const char16_t* input, size_t length, uint8_t* output,
                                 size_t capacity, bool flush) noexcept {
    if (!valid(input, length) || !valid(output, capacity)) return {Status::InvalidArgument};
    Conversion result;
    if (replacement_) {
        if (capacity < 2) return full(result);
        emit(order_, output, 0xfffd);
        result.written = 2;
        replacement_ = false;
    }
    while (high_ || result.consumed < length) {
        const auto first = high_ ? high_ : input[result.consumed];
        const size_t next = result.consumed + (high_ ? 0 : 1);
        if (high(first) && next == length && !flush) {
            high_ = first;
            result.consumed = length;
            break;
        }
        const bool pair = high(first) && next < length && low(input[next]);
        const bool fallback = !pair && (high(first) || low(first));
        if (fallback && mode_ == Fallback::Strict) {
            result.status = Status::InvalidData;
            result.index = high_ ? -1 : static_cast<int32_t>(result.consumed);
            result.invalid[0] = first;
            result.invalid_count = 1;
            return result;
        }
        if (capacity - result.written < (pair ? 4u : 2u)) {
            if (fallback && result.written) {
                replacement_ = true;
                result.consumed = next;
                high_ = 0;
            }
            return full(result);
        }
        emit(order_, output + result.written, fallback ? static_cast<char16_t>(0xfffd) : first);
        result.written += 2;
        result.consumed = next;
        if (pair) {
            emit(order_, output + result.written, input[result.consumed++]);
            result.written += 2;
        }
        high_ = 0;
    }
    result.completed = true;
    return result;
}

}  // namespace novaclr::bcl::net10::encoding
