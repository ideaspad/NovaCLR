#include "memory_stream.h"

#include <algorithm>
#include <cstring>
#include <utility>

namespace novaclr::bcl::net10::streams {
namespace {

void validate_range(const Buffer& buffer, std::int32_t offset, std::int32_t count) {
    if (!buffer) {
        throw StreamFailure{StreamError::Null, "buffer"};
    }
    if (offset < 0) {
        throw StreamFailure{StreamError::Range, "offset"};
    }
    if (count < 0 || offset > buffer->size() || count > buffer->size() - offset) {
        throw StreamFailure{StreamError::Range, "count"};
    }
}

}  // namespace

ByteArray::ByteArray(std::int32_t length) {
    if (length < 0) {
        throw StreamFailure{StreamError::Range, "length"};
    }
    bytes_.resize(static_cast<std::size_t>(length));
}

MemoryStream::MemoryStream(std::int32_t capacity) : capacity_(capacity) {
    if (capacity < 0) {
        throw StreamFailure{StreamError::Range, "capacity"};
    }
    buffer_ = std::make_shared<ByteArray>(capacity);
}

MemoryStream::MemoryStream(Buffer array, std::int32_t index, std::int32_t count,
                           bool writable, bool publicly_visible)
    : buffer_(std::move(array)), origin_(index), length_(count), capacity_(count),
      expandable_(false), writable_(writable), visible_(publicly_visible) {
    if (!buffer_) {
        throw StreamFailure{StreamError::Null, "buffer"};
    }
    if (index < 0) {
        throw StreamFailure{StreamError::Range, "index"};
    }
    if (count < 0) {
        throw StreamFailure{StreamError::Range, "count"};
    }
    if (index > buffer_->size() || count > buffer_->size() - index) {
        throw StreamFailure{StreamError::Argument};
    }
}

void MemoryStream::require_open() const {
    if (!open_) {
        throw StreamFailure{StreamError::Closed};
    }
}

std::int32_t MemoryStream::capacity() const {
    require_open();
    return capacity_;
}

std::int32_t MemoryStream::length() const {
    require_open();
    return length_;
}

std::int32_t MemoryStream::position() const {
    require_open();
    return position_;
}

void MemoryStream::set_capacity(std::int32_t value) {
    require_open();
    if (value < length_) {
        throw StreamFailure{StreamError::Range, "value"};
    }
    if (value == capacity_) {
        return;
    }
    if (!expandable_) {
        throw StreamFailure{StreamError::Unsupported};
    }
    // Only a zero-origin stream can grow. Do not copy truncated tail bytes.
    auto replacement = std::make_shared<ByteArray>(value);
    if (length_ != 0) {
        std::memcpy(replacement->data(), buffer_->data(), static_cast<std::size_t>(length_));
    }
    buffer_ = std::move(replacement);
    capacity_ = value;
}

void MemoryStream::ensure_capacity(std::int32_t required) {
    if (required <= capacity_) {
        return;
    }
    // Widen before doubling. Array.MaxLength bounds speculative growth,
    // while an explicit larger request is left to the allocator.
    constexpr std::int64_t array_limit = 0x7fffffc7;
    const auto doubled = std::min(array_limit, std::int64_t{2} * capacity_);
    set_capacity(std::max({required, std::int32_t{256}, static_cast<std::int32_t>(doubled)}));
}

void MemoryStream::extend(std::int32_t end, bool clear) {
    if (end <= length_) {
        return;
    }
    if (end > capacity_) {
        ensure_capacity(end);  // Replacement storage already has a zero tail.
    } else if (clear) {
        std::memset(buffer_->data() + origin_ + length_, 0, static_cast<std::size_t>(end - length_));
    }
    length_ = end;
}

void MemoryStream::set_length(std::int64_t value) {
    if (value < 0 || value > INT32_MAX) {
        throw StreamFailure{StreamError::Range, "value"};
    }
    // SetLength checks CanWrite even after close, unlike Write and WriteByte.
    if (!can_write()) {
        throw StreamFailure{StreamError::Unsupported};
    }
    if (value > maximum()) {
        throw StreamFailure{StreamError::Range, "value"};
    }
    const auto size = static_cast<std::int32_t>(value);
    extend(size, true);
    length_ = size;
    position_ = std::min(position_, length_);
}

void MemoryStream::set_position(std::int64_t value) {
    if (value < 0) {
        throw StreamFailure{StreamError::Range, "value"};
    }
    require_open();
    if (value > maximum()) {
        throw StreamFailure{StreamError::Range, "value"};
    }
    position_ = static_cast<std::int32_t>(value);
}

std::int32_t MemoryStream::seek(std::int64_t offset, SeekOrigin origin) {
    require_open();
    std::int32_t base;
    switch (origin) {
        case SeekOrigin::Begin: base = 0; break;
        case SeekOrigin::Current: base = position_; break;
        case SeekOrigin::End: base = length_; break;
        default: throw StreamFailure{StreamError::Argument};
    }
    if (offset < -base) {
        throw StreamFailure{StreamError::Io};
    }
    if (offset > maximum() - base) {
        throw StreamFailure{StreamError::Range, "offset"};
    }
    position_ = static_cast<std::int32_t>(base + offset);
    return position_;
}

std::int32_t MemoryStream::read(const Buffer& destination, std::int32_t offset, std::int32_t count) {
    validate_range(destination, offset, count);
    return read_core(destination, offset, count, true);
}

void MemoryStream::read_exactly(const Buffer& destination, std::int32_t offset, std::int32_t count) {
    read_at_least({destination, offset, count}, count);
}

std::int32_t MemoryStream::read_at_least(const Segment& destination, std::int32_t minimum_bytes,
                                         bool throw_on_end) {
    validate_range(destination.buffer, destination.offset, destination.count);
    if (minimum_bytes < 0 || minimum_bytes > destination.count) {
        throw StreamFailure{StreamError::Range, "minimumBytes"};
    }
    // No read is issued for minimum zero, even if the stream is closed.
    if (!minimum_bytes) {
        return 0;
    }
    // A synchronous MemoryStream fills the entire span or reaches EOF in
    // one read. The partial copy and position change survive an EOF error.
    const auto bytes = read_core(destination.buffer, destination.offset, destination.count, false);
    if (bytes < minimum_bytes && throw_on_end) {
        throw StreamFailure{StreamError::EndOfStream};
    }
    return bytes;
}

std::int32_t MemoryStream::read_core(const Buffer& destination, std::int32_t offset,
                                     std::int32_t count, bool array_overload) {
    require_open();
    if (position_ >= length_ || count == 0) {
        return 0;
    }
    const auto bytes = std::min(count, length_ - position_);
    auto* target = destination->data() + offset;
    const auto* source = buffer_->data() + origin_ + position_;
    // The .NET 10 array overload copies short reads from high to low.
    // With an overlapping destination below the source this differs from
    // memmove. The threshold uses bytes returned, even on a short read.
    if (array_overload && bytes <= 8 && destination == buffer_) {
        for (auto i = bytes; i > 0; --i) {
            target[i - 1] = source[i - 1];
        }
    } else {
        std::memmove(target, source, static_cast<std::size_t>(bytes));
    }
    position_ += bytes;
    return bytes;
}

std::int32_t MemoryStream::read_byte() {
    require_open();
    if (position_ >= length_) {
        return -1;
    }
    return buffer_->data()[origin_ + position_++];
}

void MemoryStream::write(Buffer source, std::int32_t offset, std::int32_t count) {
    validate_range(source, offset, count);
    require_open();
    if (!writable_) {
        throw StreamFailure{StreamError::Unsupported};
    }
    if (count > maximum() - position_) {
        throw StreamFailure{StreamError::Io};
    }
    // A gap is cleared through the new end before reading an aliased source.
    // Keep the old buffer alive by value if growth detached it.
    const auto end = position_ + count;
    extend(end, position_ > length_);
    if (count != 0) {
        std::memmove(buffer_->data() + origin_ + position_, source->data() + offset,
                     static_cast<std::size_t>(count));
    }
    position_ = end;
}

void MemoryStream::write_byte(std::uint8_t value) {
    require_open();
    if (!writable_) {
        throw StreamFailure{StreamError::Unsupported};
    }
    // At the last representable absolute position the .NET 10 single-byte
    // path reports IndexOutOfRangeException, unlike Write(byte[], ...).
    if (position_ == maximum()) {
        throw StreamFailure{StreamError::Index};
    }
    extend(position_ + 1, position_ > length_);
    buffer_->data()[origin_ + position_++] = value;
}

void MemoryStream::copy_to(MemoryStream* destination, std::int32_t buffer_size) {
    if (!destination) {
        throw StreamFailure{StreamError::Null, "destination"};
    }
    if (buffer_size <= 0) {
        throw StreamFailure{StreamError::Range, "bufferSize"};
    }
    destination->require_open();
    if (!destination->writable_) {
        throw StreamFailure{StreamError::Unsupported};
    }
    require_open();
    if (position_ < length_) {
        // The MemoryStream fast path consumes all remaining bytes before
        // the destination write, including on self-copy and write failure.
        const auto start = position_;
        position_ = length_;
        destination->write(buffer_, origin_ + start, length_ - start);
    }
}

void MemoryStream::write_to(MemoryStream* destination) const {
    if (!destination) {
        throw StreamFailure{StreamError::Null, "stream"};
    }
    require_open();
    destination->write(buffer_, origin_, length_);
}

Buffer MemoryStream::get_buffer() const {
    if (!visible_) {
        throw StreamFailure{StreamError::Access};
    }
    return buffer_;
}

std::optional<Segment> MemoryStream::try_get_buffer() const noexcept {
    if (!visible_) {
        return std::nullopt;
    }
    return Segment{buffer_, origin_, length_};
}

std::vector<std::uint8_t> MemoryStream::to_array() const {
    if (length_ == 0) {
        return {};
    }
    const auto* first = buffer_->data() + origin_;
    return {first, first + length_};
}

}  // namespace novaclr::bcl::net10::streams
