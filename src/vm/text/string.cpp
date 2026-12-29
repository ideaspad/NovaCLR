#include "vm/text/string.h"

#include <algorithm>
#include <limits>
#include <utility>
#include <vector>

namespace novaclr::vm::text {
namespace {

// Match the GC scalar array cap. Bound input sizes before offsets or sums.
constexpr std::size_t max_units = 64 * 1024 * 1024 / sizeof(std::int32_t);

bool valid_range(std::int32_t length, std::int32_t start, std::int32_t count) {
    return start >= 0 && start <= length && count >= 0 && count <= length - start;
}

}  // namespace

String::String(String&& other) noexcept {
    *this = std::move(other);
}

String& String::operator=(String&& other) noexcept {
    if (this != &other) {
        if (heap_) {
            heap_->release(root_);
        }
        heap_ = std::exchange(other.heap_, nullptr);
        root_ = std::exchange(other.root_, {});
        array_ = std::exchange(other.array_, 0);
        count_ = std::exchange(other.count_, 0);
    }
    return *this;
}

String::~String() {
    if (heap_) {
        heap_->release(root_);
    }
}

Status String::allocate(gc::Heap& heap, std::size_t count, String& candidate) {
    if (count > max_units) {
        return Status::Limit;
    }
    const auto array = heap.allocate_i32_array(count);
    if (!array) {
        return Status::Limit;
    }
    const auto root = heap.retain(array);
    if (!root.id) {
        return Status::Limit;
    }
    candidate.heap_ = &heap;
    candidate.root_ = root;
    candidate.array_ = array;
    candidate.count_ = static_cast<std::int32_t>(count);
    return Status::Ok;
}

bool String::write(std::int32_t index, char16_t unit) {
    return heap_->write_i32(array_, static_cast<std::size_t>(index) * sizeof(std::int32_t), unit);
}

bool String::read(std::int32_t index, char16_t& out) const {
    std::int32_t value = 0;
    if (!heap_->read_i32(array_, static_cast<std::size_t>(index) * sizeof(value), value) ||
        value < 0 || value > std::numeric_limits<char16_t>::max()) {
        return false;
    }
    out = static_cast<char16_t>(value);
    return true;
}

Status String::from_units(gc::Heap& heap, std::u16string_view units, String& out) {
    String candidate;
    const auto status = allocate(heap, units.size(), candidate);
    if (status != Status::Ok) {
        return status;
    }
    for (std::int32_t i = 0; i < candidate.count_; ++i) {
        if (!candidate.write(i, units[i])) {
            return Status::InvalidReference;
        }
    }
    out = std::move(candidate);
    return Status::Ok;
}

Status String::from_user_string(gc::Heap& heap, const std::uint8_t* bytes,
                               std::size_t size_bytes, String& out) {
    if (!bytes || !(size_bytes & 1)) {
        return Status::InvalidLiteral;
    }
    if (size_bytes / 2 > max_units) {
        return Status::Limit;
    }
    if (bytes[size_bytes - 1] > 1) {
        return Status::InvalidLiteral;
    }
    String candidate;
    const auto status = allocate(heap, size_bytes / 2, candidate);
    if (status != Status::Ok) {
        return status;
    }
    for (std::int32_t i = 0; i < candidate.count_; ++i) {
        const auto unit = static_cast<char16_t>(bytes[i * 2] | (bytes[i * 2 + 1] << 8));
        if (!candidate.write(i, unit)) {
            return Status::InvalidReference;
        }
    }
    out = std::move(candidate);
    return Status::Ok;
}

Status String::length(std::int32_t& out) const {
    if (!heap_) {
        return Status::NullReference;
    }
    out = count_;
    return Status::Ok;
}

Status String::at(std::int32_t index, char16_t& out) const {
    if (!heap_) {
        return Status::NullReference;
    }
    if (index < 0 || index >= count_) {
        return Status::IndexOutOfRange;
    }
    return read(index, out) ? Status::Ok : Status::InvalidReference;
}

bool String::copy_into(std::int32_t start, std::int32_t count, String& dst, std::int32_t base) const {
    for (std::int32_t i = 0; i < count; ++i) {
        char16_t unit = 0;
        if (!read(start + i, unit) || !dst.write(base + i, unit)) {
            return false;
        }
    }
    return true;
}

Status String::substring(std::int32_t start, std::int32_t count, String& out) const {
    if (!heap_) {
        return Status::NullReference;
    }
    if (!valid_range(count_, start, count)) {
        return Status::ArgumentOutOfRange;
    }
    String candidate;
    const auto status = allocate(*heap_, count, candidate);
    if (status != Status::Ok) {
        return status;
    }
    if (!copy_into(start, count, candidate, 0)) {
        return Status::InvalidReference;
    }
    out = std::move(candidate);
    return Status::Ok;
}

Status String::substring(std::int32_t start, String& out) const {
    if (!heap_) {
        return Status::NullReference;
    }
    if (start < 0 || start > count_) {
        return Status::ArgumentOutOfRange;
    }
    return substring(start, count_ - start, out);
}

Status String::concat(gc::Heap& heap, const String& left, const String& right, String& out) {
    if ((left.heap_ && left.heap_ != &heap) || (right.heap_ && right.heap_ != &heap)) {
        return Status::InvalidReference;
    }
    String candidate;
    const auto status = allocate(heap, static_cast<std::size_t>(left.count_) + right.count_, candidate);
    if (status != Status::Ok) {
        return status;
    }
    if (!left.copy_into(0, left.count_, candidate, 0) ||
        !right.copy_into(0, right.count_, candidate, left.count_)) {
        return Status::InvalidReference;
    }
    out = std::move(candidate);
    return Status::Ok;
}

Status String::compare_ordinal(const String& left, const String& right, std::int32_t& out) {
    if (!left.heap_ || !right.heap_) {
        out = static_cast<int>(!!left.heap_) - static_cast<int>(!!right.heap_);
        return Status::Ok;
    }
    if (left.heap_ != right.heap_) {
        return Status::InvalidReference;
    }
    // Match .NET 10's first two units and subsequent pairs. For unequal
    // lengths the trailing zero can affect the magnitude, not just the sign.
    const auto common = std::min(left.count_, right.count_);
    const auto compared = std::max<std::int32_t>(2, common + (common & 1));
    for (std::int32_t i = 0; i < compared; ++i) {
        char16_t a = 0, b = 0;
        if ((i < left.count_ && !left.read(i, a)) || (i < right.count_ && !right.read(i, b))) {
            return Status::InvalidReference;
        }
        if (a != b) {
            out = static_cast<std::int32_t>(a) - b;
            return Status::Ok;
        }
    }
    out = left.count_ - right.count_;
    return Status::Ok;
}

Status String::equals(const String& left, const String& right, bool& out) {
    std::int32_t comparison = 0;
    const auto status = compare_ordinal(left, right, comparison);
    if (status == Status::Ok) {
        out = comparison == 0;
    }
    return status;
}

Status String::index_of(const String& needle, std::int32_t start, std::int32_t count,
                        std::int32_t& out) const {
    if (!heap_) {
        return Status::NullReference;
    }
    if (!needle.heap_) {
        return Status::ArgumentNull;
    }
    if (heap_ != needle.heap_) {
        return Status::InvalidReference;
    }
    if (!valid_range(count_, start, count)) {
        return Status::ArgumentOutOfRange;
    }
    if (!needle.count_ || needle.count_ > count) {
        out = !needle.count_ ? start : -1;
        return Status::Ok;
    }

    // KMP avoids quadratic rescanning on repeated UTF-16 prefixes.
    std::vector<std::int32_t> prefix(needle.count_);
    std::int32_t matched = 0;
    const auto advance = [&](char16_t unit) {
        for (;;) {
            char16_t expected = 0;
            if (!needle.read(matched, expected)) {
                return false;
            }
            if (unit == expected) {
                ++matched;
                return true;
            }
            if (!matched) {
                return true;
            }
            matched = prefix[matched - 1];
        }
    };
    for (std::int32_t i = 1; i < needle.count_; ++i) {
        char16_t unit = 0;
        if (!needle.read(i, unit) || !advance(unit)) {
            return Status::InvalidReference;
        }
        prefix[i] = matched;
    }
    matched = 0;
    for (std::int32_t i = start; i < start + count; ++i) {
        char16_t unit = 0;
        if (!read(i, unit) || !advance(unit)) {
            return Status::InvalidReference;
        }
        if (matched == needle.count_) {
            out = i + 1 - matched;
            return Status::Ok;
        }
    }
    out = -1;
    return Status::Ok;
}

Status String::contains(const String& needle, bool& out) const {
    std::int32_t index = 0;
    const auto status = index_of(needle, 0, count_, index);
    if (status == Status::Ok) {
        out = index >= 0;
    }
    return status;
}

}  // namespace novaclr::vm::text
