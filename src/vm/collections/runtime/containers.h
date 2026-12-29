#ifndef NOVACLR_VM_COLLECTIONS_RUNTIME_CONTAINERS_H
#define NOVACLR_VM_COLLECTIONS_RUNTIME_CONTAINERS_H

#include "gc/heap.h"

#include <cstdint>

namespace novaclr::vm::collections {

// Internal, exclusive execution only. The heap outlives all containers.
// Managed failures carry a type and optional parameter name. Resource failures
// (std::length_error, std::bad_alloc) are separate and must not cross the ABI.
struct CollectionError {
    const char* type;
    const char* parameter = "";
};

namespace detail {
class Storage final {
public:
    explicit Storage(gc::Heap& heap, int32_t slots = 0);
    ~Storage();
    Storage(const Storage&) = delete;
    Storage& operator=(const Storage&) = delete;
    int32_t read(int32_t slot) const;
    void write(int32_t slot, int32_t value);
    void swap(Storage& other);
    gc::Heap& heap() const { return heap_; }

private:
    gc::Heap& heap_;
    gc::Ref data_ = 0;
    gc::Handle root_{};
};
}  // namespace detail

// A cursor borrows its owner until destruction. Copies advance independently.
class Cursor final {
public:
    int32_t key() const { return key_; }
    int32_t value() const { return value_; }

private:
    friend class IntList;
    friend class IntDictionary;
    Cursor(const void* owner, uint32_t version) : owner_(owner), version_(version) {}
    void validate(const void* owner, uint32_t version) const;
    bool end(int32_t used);
    const void* owner_;
    uint32_t version_;
    int32_t position_ = 0;
    int32_t key_ = 0;
    int32_t value_ = 0;
};

class IntList final {
public:
    explicit IntList(gc::Heap& heap, int32_t capacity = 0);
    int32_t count() const { return count_; }
    int32_t capacity() const { return capacity_; }
    int32_t ensure_capacity(int32_t capacity);
    void set_capacity(int32_t capacity);
    void trim_excess();
    void add(int32_t value) { insert(count_, value); }
    void insert(int32_t index, int32_t value);
    int32_t at(int32_t index) const;
    void set(int32_t index, int32_t value);
    int32_t index_of(int32_t value) const;
    bool remove(int32_t value);
    void remove_at(int32_t index);
    void remove_range(int32_t index, int32_t count);
    void reverse(int32_t index, int32_t count);
    void clear();
    Cursor enumerate() const { return Cursor(this, version_); }
    bool move_next(Cursor& cursor) const;

private:
    detail::Storage items_;
    int32_t count_ = 0;
    int32_t capacity_ = 0;
    uint32_t version_ = 0;
};

class IntDictionary final {
public:
    explicit IntDictionary(gc::Heap& heap, int32_t capacity = 0);
    int32_t count() const { return count_; }
    int32_t capacity() const { return capacity_; }
    int32_t ensure_capacity(int32_t capacity);
    void trim_excess(int32_t capacity);
    void add(int32_t key, int32_t value);
    bool try_add(int32_t key, int32_t value);
    void set(int32_t key, int32_t value);
    int32_t at(int32_t key) const;
    bool try_get(int32_t key, int32_t& value) const;
    bool remove(int32_t key, int32_t& value);
    void clear();
    Cursor enumerate() const { return Cursor(this, version_); }
    bool move_next(Cursor& cursor) const;

private:
    int32_t find_link(int32_t key) const;
    void rehash(int32_t minimum, bool compact = false);
    bool insert(int32_t key, int32_t value, bool overwrite);
    detail::Storage data_;
    int32_t capacity_ = 0;
    int32_t used_ = 0;
    int32_t free_ = 0;
    int32_t count_ = 0;
    uint32_t version_ = 0;
};

}  // namespace novaclr::vm::collections
#endif
