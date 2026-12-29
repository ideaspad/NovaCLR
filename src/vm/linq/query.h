#ifndef NOVACLR_VM_LINQ_QUERY_H
#define NOVACLR_VM_LINQ_QUERY_H

#include "vm/collections/runtime/containers.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace novaclr::vm::linq {

struct QueryError {
    const char* type;
    const char* parameter;
};

// Exclusive VM execution. Dispose explicitly to observe cleanup exceptions.
class IntEnumerator {
public:
    virtual ~IntEnumerator() = default;
    virtual bool move_next() = 0;
    virtual int32_t current() const = 0;
    virtual void dispose() = 0;
};

class IntQuery final {
public:
    using Factory = std::function<std::unique_ptr<IntEnumerator>()>;
    using Predicate = std::function<bool(int32_t)>;
    using Selector = std::function<int32_t(int32_t)>;

    // Source and callbacks are shared across derived queries and enumerations.
    // The owner must keep the heap and borrowed callback captures alive.
    explicit IntQuery(Factory source);
    static IntQuery from_list(std::shared_ptr<collections::IntList> list);
    // Fixed length, live read callback. The VM retains the array root while
    // the query or its enumerators can access it. Callback errors propagate.
    static IntQuery from_indexed(int32_t length, Selector read);
    IntQuery where(Predicate predicate) const;
    IntQuery select(Selector selector) const;
    IntQuery take(int32_t count) const;
    IntQuery skip(int32_t count) const;
    // The workspace heap must outlive the derived queries and enumerators.
    // Each enumeration owns an independent set of keys in this heap.
    IntQuery distinct(gc::Heap& heap) const;
    IntQuery union_with(const IntQuery& other, gc::Heap& heap) const;
    IntQuery intersect(const IntQuery& other, gc::Heap& heap) const;
    IntQuery except(const IntQuery& other, gc::Heap& heap) const;
    std::unique_ptr<IntEnumerator> enumerate() const;
    // Return false from visit to stop before the next source access.
    void for_each(const Predicate& visit) const;
    int32_t first() const;
    int32_t first(const Predicate& predicate) const;
    int32_t first_or_default(int32_t fallback = 0) const;
    int32_t first_or_default(const Predicate& predicate, int32_t fallback = 0) const;
    int32_t last() const;
    int32_t last_or_default(int32_t fallback = 0) const;
    int32_t single() const;
    int32_t single(const Predicate& predicate) const;
    int32_t single_or_default(int32_t fallback = 0) const;
    int32_t single_or_default(const Predicate& predicate, int32_t fallback = 0) const;
    bool any() const;
    bool any(const Predicate& predicate) const;
    bool all(const Predicate& predicate) const;
    bool contains(int32_t value) const;
    int32_t element_at(int32_t index) const;
    int32_t element_at_or_default(int32_t index) const;
    int32_t min() const;
    int32_t max() const;
    int32_t count() const;
    int32_t count(const Predicate& predicate) const;
    int32_t sum() const;
    int64_t long_count() const;
    double average() const;
    bool sequence_equal(const IntQuery& other) const;
    std::vector<int32_t> to_array() const;
    bool try_get_non_enumerated_count(int32_t& result) const;

private:
    class Enumerator;
    class SetFactory;
    class SkipFactory;
    struct Stage {
        Predicate predicate;
        Selector selector;
        int32_t count;
    };
    explicit IntQuery(std::shared_ptr<collections::IntList> list);
    IntQuery(int32_t length, Selector read);
    IntQuery append(Stage stage) const;
    std::unique_ptr<IntEnumerator> open_source() const;
    bool known_count(bool skip_selectors, int32_t& count) const;
    int32_t read_index(int32_t index) const;
    bool nested() const;
    bool try_one(int32_t& value, bool unique, const Predicate* predicate) const;
    bool try_last(int32_t& value) const;
    bool try_element(int32_t index, int32_t& value) const;
    int32_t extremum(bool maximum) const;
    int32_t one(bool unique, const Predicate* predicate, const int32_t* fallback) const;
    std::shared_ptr<collections::IntList> list_;
    int32_t length_ = -1;
    std::shared_ptr<const Selector> read_;
    std::shared_ptr<const Factory> source_;
    std::vector<std::shared_ptr<const Stage>> stages_;
};

}  // namespace novaclr::vm::linq
#endif
