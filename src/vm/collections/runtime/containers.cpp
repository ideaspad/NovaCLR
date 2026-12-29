#include "containers.h"

#include <algorithm>
#include <iterator>
#include <new>
#include <stdexcept>
#include <utility>

namespace novaclr::vm::collections {
namespace {

// Capacity observations from Dictionary<int,int>.EnsureCapacity on .NET 10.
// The finite profile keeps all slot arithmetic below 4 * 8419.
constexpr int32_t prime_sizes[] = {
    3, 7, 11, 17, 23, 29, 37, 47, 59, 71, 89, 107, 131, 163, 197, 239, 293,
    353, 431, 521, 631, 761, 919, 1103, 1327, 1597, 1931, 2333, 2801, 3371,
    4049, 4861, 5839, 7013, 8419
};
constexpr int32_t list_limit = 8192;

void require_range(bool valid, const char* parameter) {
    if (!valid) {
        throw CollectionError{"System.ArgumentOutOfRangeException", parameter};
    }
}

void validate_segment(int32_t length, int32_t index, int32_t count) {
    require_range(index >= 0, "index");
    require_range(count >= 0, "count");
    if (length - index < count) {
        throw CollectionError{"System.ArgumentException"};
    }
}

// One GC array holds capacity bucket heads followed by (key, value, next)
// triples. One-based links use 0 for end. Negative next encodes ~free_head.
int32_t bucket(int32_t key, int32_t capacity) {
    return static_cast<int32_t>(static_cast<uint32_t>(key) % static_cast<uint32_t>(capacity));
}

int32_t entry(int32_t capacity, int32_t link) {
    return capacity + 3 * (link - 1);
}

}  // namespace

detail::Storage::Storage(gc::Heap& heap, int32_t slots) : heap_(heap) {
    if (slots != 0) {
        data_ = heap_.allocate_i32_array(static_cast<std::size_t>(slots));
        if (!data_) {
            throw std::bad_alloc{};
        }
        root_ = heap_.retain(data_);
        if (!root_.id) {
            throw std::bad_alloc{};
        }
    }
}

detail::Storage::~Storage() {
    if (root_.id) {
        heap_.release(root_);
    }
}

int32_t detail::Storage::read(int32_t slot) const {
    int32_t value = 0;
    if (!heap_.read_i32(data_, static_cast<std::size_t>(slot) * sizeof(value), value)) {
        throw std::logic_error("invalid collection read");
    }
    return value;
}

void detail::Storage::write(int32_t slot, int32_t value) {
    if (!heap_.write_i32(data_, static_cast<std::size_t>(slot) * sizeof(value), value)) {
        throw std::logic_error("invalid collection write");
    }
}

void detail::Storage::swap(Storage& other) {
    if (&heap_ != &other.heap_) {
        throw std::logic_error("cross-heap collection storage");
    }
    std::swap(data_, other.data_);
    std::swap(root_, other.root_);
}

void Cursor::validate(const void* owner, uint32_t version) const {
    if (owner != owner_ || version != version_) {
        throw CollectionError{"System.InvalidOperationException"};
    }
}

bool Cursor::end(int32_t used) {
    position_ = used + 1;
    key_ = 0;
    value_ = 0;
    return false;
}

IntList::IntList(gc::Heap& heap, int32_t capacity) : items_(heap) {
    require_range(capacity >= 0, "capacity");
    set_capacity(capacity);
}

void IntList::set_capacity(int32_t capacity) {
    require_range(capacity >= count_, "value");
    if (capacity == capacity_) {
        return;
    }
    if (capacity > list_limit) {
        throw std::length_error("list capacity limit");
    }
    detail::Storage next(items_.heap(), capacity);
    for (int32_t i = 0; i < count_; ++i) {
        next.write(i, items_.read(i));
    }
    items_.swap(next);
    capacity_ = capacity;
}

int32_t IntList::ensure_capacity(int32_t capacity) {
    require_range(capacity >= 0, "capacity");
    if (capacity > capacity_) {
        set_capacity(std::max(capacity, capacity_ == 0 ? 4 : 2 * capacity_));
    }
    return capacity_;
}

void IntList::trim_excess() {
    if (count_ < capacity_ * 9 / 10) {
        set_capacity(count_);
    }
}

void IntList::insert(int32_t index, int32_t value) {
    require_range(index >= 0 && index <= count_, "index");
    ensure_capacity(count_ + 1);
    for (int32_t i = count_; i > index; --i) {
        items_.write(i, items_.read(i - 1));
    }
    items_.write(index, value);
    ++count_;
    ++version_;
}

int32_t IntList::at(int32_t index) const {
    require_range(index >= 0 && index < count_, "index");
    return items_.read(index);
}

void IntList::set(int32_t index, int32_t value) {
    require_range(index >= 0 && index < count_, "index");
    items_.write(index, value);
    ++version_;
}

int32_t IntList::index_of(int32_t value) const {
    for (int32_t i = 0; i < count_; ++i) {
        if (items_.read(i) == value) {
            return i;
        }
    }
    return -1;
}

bool IntList::remove(int32_t value) {
    const auto index = index_of(value);
    if (index < 0) {
        return false;
    }
    remove_at(index);
    return true;
}

void IntList::remove_at(int32_t index) {
    require_range(index >= 0 && index < count_, "index");
    remove_range(index, 1);
}

void IntList::remove_range(int32_t index, int32_t count) {
    validate_segment(count_, index, count);
    if (count == 0) {
        return;
    }
    for (int32_t i = index + count; i < count_; ++i) {
        items_.write(i - count, items_.read(i));
    }
    count_ -= count;
    ++version_;
}

void IntList::reverse(int32_t index, int32_t count) {
    validate_segment(count_, index, count);
    for (int32_t i = index, j = index + count - 1; i < j; ++i, --j) {
        const auto first = items_.read(i);
        items_.write(i, items_.read(j));
        items_.write(j, first);
    }
    ++version_;
}

void IntList::clear() {
    count_ = 0;
    ++version_;
}

bool IntList::move_next(Cursor& cursor) const {
    cursor.validate(this, version_);
    if (cursor.position_ >= count_) {
        return cursor.end(count_);
    }
    cursor.value_ = items_.read(cursor.position_++);
    return true;
}

IntDictionary::IntDictionary(gc::Heap& heap, int32_t capacity) : data_(heap) {
    require_range(capacity >= 0, "capacity");
    if (capacity > 0) {
        rehash(capacity);
    }
}

void IntDictionary::rehash(int32_t minimum, bool compact) {
    const auto size = std::lower_bound(std::begin(prime_sizes), std::end(prime_sizes), minimum);
    if (size == std::end(prime_sizes)) {
        throw std::length_error("dictionary capacity limit");
    }
    detail::Storage next(data_.heap(), *size * 4);
    int32_t dest = 0;
    for (int32_t link = 1; link <= used_; ++link) {
        const auto old = entry(capacity_, link);
        const auto chain = data_.read(old + 2);
        if (compact && chain < 0) {
            continue;
        }
        const auto slot = entry(*size, ++dest);
        if (chain < 0) {
            next.write(slot + 2, chain);
            continue;
        }
        const auto key = data_.read(old);
        const auto head = bucket(key, *size);
        next.write(slot, key);
        next.write(slot + 1, data_.read(old + 1));
        next.write(slot + 2, next.read(head));
        next.write(head, dest);
    }
    data_.swap(next);
    capacity_ = *size;
    used_ = dest;
    if (compact) {
        free_ = 0;
    }
}

int32_t IntDictionary::ensure_capacity(int32_t capacity) {
    require_range(capacity >= 0, "capacity");
    if (capacity > capacity_) {
        rehash(capacity);
        ++version_;
    }
    return capacity_;
}

void IntDictionary::trim_excess(int32_t capacity) {
    require_range(capacity >= count_, "capacity");
    if (capacity >= capacity_) {
        return;
    }
    const auto size = std::lower_bound(std::begin(prime_sizes), std::end(prime_sizes), capacity);
    if (*size < capacity_) {
        rehash(capacity, true);
        ++version_;
    }
}

// Return the referencing slot, so removal can unlink a head or interior node.
int32_t IntDictionary::find_link(int32_t key) const {
    auto current = bucket(key, capacity_);
    for (int32_t visited = 0; ; ++visited) {
        const auto link = data_.read(current);
        if (link == 0) {
            return current;
        }
        if (visited >= count_ || link < 0 || link > used_) {
            throw std::logic_error("corrupt dictionary chain");
        }
        const auto slot = entry(capacity_, link);
        if (data_.read(slot) == key) {
            return current;
        }
        current = slot + 2;
    }
}

bool IntDictionary::insert(int32_t key, int32_t value, bool overwrite) {
    if (count_ != 0) {
        const auto existing = data_.read(find_link(key));
        if (existing != 0) {
            if (overwrite) {
                data_.write(entry(capacity_, existing) + 1, value);
            }
            return false;
        }
    }
    if (count_ == capacity_) {
        rehash(capacity_ * 2);
    }
    int32_t link;
    if (free_ != 0) {
        link = free_;
        free_ = -1 - data_.read(entry(capacity_, link) + 2);
    } else {
        link = ++used_;
    }
    const auto head = bucket(key, capacity_);
    const auto slot = entry(capacity_, link);
    data_.write(slot, key);
    data_.write(slot + 1, value);
    data_.write(slot + 2, data_.read(head));
    data_.write(head, link);
    ++count_;
    ++version_;
    return true;
}

void IntDictionary::add(int32_t key, int32_t value) {
    if (!insert(key, value, false)) {
        throw CollectionError{"System.ArgumentException"};
    }
}

bool IntDictionary::try_add(int32_t key, int32_t value) {
    return insert(key, value, false);
}

void IntDictionary::set(int32_t key, int32_t value) {
    insert(key, value, true);
}

int32_t IntDictionary::at(int32_t key) const {
    int32_t value;
    if (!try_get(key, value)) {
        throw CollectionError{"System.Collections.Generic.KeyNotFoundException"};
    }
    return value;
}

bool IntDictionary::try_get(int32_t key, int32_t& value) const {
    const auto link = count_ == 0 ? 0 : data_.read(find_link(key));
    value = link == 0 ? 0 : data_.read(entry(capacity_, link) + 1);
    return link != 0;
}

bool IntDictionary::remove(int32_t key, int32_t& value) {
    if (count_ != 0) {
        const auto pointer = find_link(key);
        const auto link = data_.read(pointer);
        if (link != 0) {
            const auto slot = entry(capacity_, link);
            value = data_.read(slot + 1);
            data_.write(pointer, data_.read(slot + 2));
            data_.write(slot + 2, -1 - free_);
            free_ = link;
            --count_;
            return true;
        }
    }
    value = 0;
    return false;
}

void IntDictionary::clear() {
    for (int32_t i = 0; i < capacity_; ++i) {
        data_.write(i, 0);
    }
    used_ = 0;
    count_ = 0;
    free_ = 0;
}

bool IntDictionary::move_next(Cursor& cursor) const {
    cursor.validate(this, version_);
    while (cursor.position_ < used_) {
        const auto slot = entry(capacity_, ++cursor.position_);
        if (data_.read(slot + 2) >= 0) {
            cursor.key_ = data_.read(slot);
            cursor.value_ = data_.read(slot + 1);
            return true;
        }
    }
    return cursor.end(used_);
}

}  // namespace novaclr::vm::collections
