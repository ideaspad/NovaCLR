#ifndef NOVACLR_BCL_NET10_STREAMS_MEMORY_STREAM_H
#define NOVACLR_BCL_NET10_STREAMS_MEMORY_STREAM_H

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace novaclr::bcl::net10::streams {

enum class StreamError { Null, Range, Argument, Closed, Unsupported, Access, Io, Index, EndOfStream };

// Native failure information for the eventual managed exception adapter.
struct StreamFailure {
    StreamError error;
    const char* parameter = "";
};

enum class SeekOrigin : std::int32_t { Begin, Current, End };

// Unlike a vector exposed to callers, an array backing a live view cannot
// be resized or moved. A previously exposed buffer survives stream growth.
class ByteArray {
public:
    explicit ByteArray(std::int32_t length);
    ByteArray(const ByteArray&) = delete;
    ByteArray& operator=(const ByteArray&) = delete;

    std::int32_t size() const noexcept { return static_cast<std::int32_t>(bytes_.size()); }
    std::uint8_t* data() noexcept { return bytes_.data(); }
    const std::uint8_t* data() const noexcept { return bytes_.data(); }

private:
    std::vector<std::uint8_t> bytes_;
};

using Buffer = std::shared_ptr<ByteArray>;

struct Segment {
    Buffer buffer;
    std::int32_t offset;
    std::int32_t count;
};

// The host serializes calls. Stream coordinates are relative to the view.
class MemoryStream {
public:
    explicit MemoryStream(std::int32_t capacity = 0);
    MemoryStream(Buffer array, std::int32_t index, std::int32_t count,
                 bool writable = true, bool publicly_visible = false);
    MemoryStream(const MemoryStream&) = delete;
    MemoryStream& operator=(const MemoryStream&) = delete;

    bool can_read() const noexcept { return open_; }
    bool can_seek() const noexcept { return open_; }
    bool can_write() const noexcept { return open_ && writable_; }
    std::int32_t capacity() const;
    std::int32_t length() const;
    std::int32_t position() const;
    void set_capacity(std::int32_t value);
    void set_length(std::int64_t value);
    void set_position(std::int64_t value);
    std::int32_t seek(std::int64_t offset, SeekOrigin origin);
    std::int32_t read(const Buffer& destination, std::int32_t offset, std::int32_t count);
    void read_exactly(const Buffer& destination, std::int32_t offset, std::int32_t count);
    std::int32_t read_at_least(const Segment& destination, std::int32_t minimum_bytes,
                               bool throw_on_end = true);
    std::int32_t read_byte();
    void write(Buffer source, std::int32_t offset, std::int32_t count);
    void write_byte(std::uint8_t value);
    // Synchronous MemoryStream destinations only. A null pointer represents
    // a null managed stream argument, not an external writer callback.
    void copy_to(MemoryStream* destination, std::int32_t buffer_size = 81920);
    void write_to(MemoryStream* destination) const;
    void flush() const noexcept {}  // All writes are immediately visible in memory.
    void close() noexcept { open_ = false; }

    Buffer get_buffer() const;
    std::optional<Segment> try_get_buffer() const noexcept;
    std::vector<std::uint8_t> to_array() const;

private:
    void require_open() const;
    void ensure_capacity(std::int32_t required);
    void extend(std::int32_t end, bool clear);
    std::int32_t read_core(const Buffer& destination, std::int32_t offset, std::int32_t count,
                           bool array_overload);
    std::int32_t maximum() const noexcept { return INT32_MAX - origin_; }

    Buffer buffer_;
    std::int32_t origin_ = 0;
    std::int32_t position_ = 0;
    std::int32_t length_ = 0;
    std::int32_t capacity_ = 0;
    bool open_ = true;
    bool expandable_ = true;
    bool writable_ = true;
    bool visible_ = true;
};

}  // namespace novaclr::bcl::net10::streams

#endif
