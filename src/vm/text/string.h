#ifndef NOVACLR_VM_TEXT_STRING_H
#define NOVACLR_VM_TEXT_STRING_H

#include "gc/heap.h"

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace novaclr::vm::text {

enum class Status {
    Ok, NullReference, IndexOutOfRange, ArgumentOutOfRange, ArgumentNull,
    InvalidReference, InvalidLiteral, Limit
};

// Immutable, nullable UTF-16 value. The owning heap must outlive every
// non-null value. All operations including release require execution rights.
// Failure preserves out, including when it aliases an input.
class String final {
public:
    String() = default;
    String(const String&) = delete;
    String& operator=(const String&) = delete;
    String(String&& other) noexcept;
    String& operator=(String&& other) noexcept;
    ~String();

    static Status from_units(gc::Heap& heap, std::u16string_view units, String& out);
    // A bounded CLI #US entry after the compressed length, including the flag.
    static Status from_user_string(gc::Heap& heap, const std::uint8_t* bytes,
                                   std::size_t size_bytes, String& out);
    bool is_null() const { return !heap_; }
    Status length(std::int32_t& out) const;
    Status at(std::int32_t index, char16_t& out) const;
    Status substring(std::int32_t start, std::int32_t count, String& out) const;
    Status substring(std::int32_t start, String& out) const;
    static Status concat(gc::Heap& heap, const String& left, const String& right, String& out);
    static Status compare_ordinal(const String& left, const String& right, std::int32_t& out);
    static Status equals(const String& left, const String& right, bool& out);
    Status index_of(const String& needle, std::int32_t start, std::int32_t count,
                    std::int32_t& out) const;
    Status contains(const String& needle, bool& out) const;

private:
    static Status allocate(gc::Heap& heap, std::size_t count, String& candidate);
    bool copy_into(std::int32_t start, std::int32_t count, String& dst, std::int32_t base) const;
    bool read(std::int32_t index, char16_t& out) const;
    bool write(std::int32_t index, char16_t unit);
    gc::Heap* heap_ = nullptr;
    gc::Ref array_ = 0;
    gc::Handle root_{};
    std::int32_t count_ = 0;
};

}  // namespace novaclr::vm::text
#endif
