#ifndef NOVACLR_BCL_NET10_ENCODING_UTF8_H
#define NOVACLR_BCL_NET10_ENCODING_UTF8_H

#include <array>
#include <cstddef>
#include <cstdint>

namespace novaclr::bcl::net10::encoding {

enum class Fallback { Replace, Strict };
enum class Status { Ok, NoSpace, InvalidData, InvalidArgument };

struct Conversion {
    Status status = Status::Ok;
    size_t consumed = 0;
    size_t written = 0;
    bool completed = false;
    // Strict fallback. Index is relative to this input and can be negative
    // when the ill-formed sequence began in a preceding block.
    int32_t index = 0;
    std::array<uint16_t, 3> invalid{};
    size_t invalid_count = 0;
    // UnicodeEncoding may rewind one byte into the preceding block after
    // emitting a replacement. Return a separate count to avoid unsigned wrap.
    size_t replay = 0;
    int32_t reported_consumed() const noexcept {
        return static_cast<int32_t>(consumed) - static_cast<int32_t>(replay);
    }
};

// Borrow disjoint source and destination for one call. Counts are in bytes
// or UTF-16 code units, respectively, and must fit Int32. Pass null only for
// an empty span. On Ok with !completed, retry the unconsumed input. NoSpace
// corresponds to ArgumentException without output progress. Reset after a
// strict exception. No BOM is inserted or stripped by either converter.
class Decoder {
public:
    explicit Decoder(Fallback mode = Fallback::Replace) noexcept : mode_(mode) {}
    [[nodiscard]] Conversion convert(const uint8_t* input, size_t length,
                                     char16_t* output, size_t capacity, bool flush) noexcept;
    void reset() noexcept { count_ = 0; }

private:
    Fallback mode_;
    std::array<uint8_t, 3> pending_{};
    size_t count_ = 0;
};

class Encoder {
public:
    explicit Encoder(Fallback mode = Fallback::Replace) noexcept : mode_(mode) {}
    [[nodiscard]] Conversion convert(const char16_t* input, size_t length,
                                     uint8_t* output, size_t capacity, bool flush) noexcept;
    void reset() noexcept { high_ = 0; replacement_ = false; }

private:
    Fallback mode_;
    char16_t high_ = 0;
    bool replacement_ = false;
};

}  // namespace novaclr::bcl::net10::encoding

#endif
