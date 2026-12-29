#ifndef NOVACLR_VM_TYPED_LINKED_STRING_CONSTRUCTION_H
#define NOVACLR_VM_TYPED_LINKED_STRING_CONSTRUCTION_H

#include "vm/typed/storage.h"
#include "vm/typed/strings.h"

#include <cstdint>
#include <string>
#include <utility>

namespace novaclr::vm::typed {

// An InternalCall allocates the storage. Only an authenticated byref to
// this unpublished object can write it. Managed ret publishes it exactly
// once, and an exception discards it without exposing a partially filled ID.
class LinkedStringConstruction final {
public:
    void allocate(StringPool& pool, uint32_t length) {
        if (active_) throw StorageError{3, "overlapping string construction"};
        pool.check_length(length);
        value_.resize(length);
        active_ = true;
        reverse_ = false;
        written_ = 0;
    }

    uint32_t length() const {
        if (!active_) throw StorageError{3, "missing pending string"};
        return static_cast<uint32_t>(value_.size());
    }

    unsigned char* region(uint32_t start, uint32_t count) {
        if (reverse_ || start != written_ || start > length() || count > length() - start)
            throw StorageError{3, "invalid string initialization extent"};
        written_ += count;
        return reinterpret_cast<unsigned char*>(value_.data() + start);
    }

    // Integer formatters fill one disjoint suffix at a time. Apply the
    // same completeness check to this direction before publication.
    unsigned char* suffix(uint32_t start, uint32_t count) {
        const auto available = length() - written_;
        if ((!reverse_ && written_) || count > available || start != available - count)
            throw StorageError{3, "invalid reverse string initialization"};
        reverse_ = true;
        written_ += count;
        return reinterpret_cast<unsigned char*>(value_.data() + start);
    }

    uint32_t publish(StringPool& pool) {
        if (written_ != length()) throw StorageError{3, "incomplete string construction"};
        active_ = false;
        return pool.publish(std::move(value_));
    }

private:
    std::u16string value_;
    uint32_t written_ = 0;
    bool active_ = false;
    bool reverse_ = false;
};

}  // namespace novaclr::vm::typed

#endif
