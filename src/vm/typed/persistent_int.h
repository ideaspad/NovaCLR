#ifndef NOVACLR_VM_TYPED_PERSISTENT_INT_H
#define NOVACLR_VM_TYPED_PERSISTENT_INT_H

#include "vm/typed/bind_extension.h"

#include <deque>

namespace novaclr::vm::typed::persistent {

constexpr bool container(Kind k) {
    return k >= Kind::PersistentQueue && k <= Kind::PersistentSetInterface;
}
constexpr bool builder(Kind k) {
    return k == Kind::PersistentHashBuilder || k == Kind::PersistentSortedBuilder;
}
constexpr bool set(Kind k) {
    return k == Kind::PersistentHash || k == Kind::PersistentSorted;
}
constexpr bool converts(Kind actual, Kind expected) {
    return (actual == Kind::PersistentStack && expected == Kind::PersistentStackInterface) ||
           (actual == Kind::PersistentQueue && expected == Kind::PersistentQueueInterface) ||
           (set(actual) && expected == Kind::PersistentSetInterface);
}

Kind reference(const Module& module, uint32_t token);
Type iterator(const Module& module, uint32_t token);
bool bind(const BindingRequest& request, Call& result);

// Separate from mutable ListOp numbers. Constrained disposal uses the
// shared IntListEnumerator protocol with a persistent family discriminator.
enum class Action : uint32_t {
    Empty = 0x7800, Single, Range, CreateBuilder, Snapshot,
    Clear, Peek, Take, Insert, Remove, IsEmpty, Count,
    Item, IndexOf, Min, Max, Contains, TryGet, Comparer, WithComparer,
    Union, Intersect, Except, Symmetric, Overlaps, Equals,
    Subset, Superset, StrictSubset, StrictSuperset,
    Enumerator, Current, MoveNext, Reset, Dispose,
};
constexpr bool operation(uint32_t id) {
    return id >= static_cast<uint32_t>(Action::Empty) && id <= static_cast<uint32_t>(Action::Dispose);
}

// Handles are private to this invocation. Immutable snapshots never change,
// while builders own private copies and invalidate their cached snapshot on
// mutation. A pushed stack remembers its tail to preserve reference equality.
class Collections final {
public:
    using Values = std::vector<int32_t>;
    Kind kind(uint32_t id) const { return get(id).kind; }
    uint32_t version(uint32_t id) const { return get(id).version; }
    const Values& values(uint32_t id) const { return get(id).data; }
    uint32_t step(Action action, uint32_t id, uint32_t& version, uint32_t& position);
    uint32_t invoke(const Call& call, uint32_t receiver, int32_t item, Values values,
                    int32_t& output, uint32_t source);
private:
    struct Instance {
        Kind kind;
        Values data;
        uint32_t prior = 0;
        uint32_t version = 0;
    };
    std::deque<Instance> objects_;
    uint32_t used_ = 0;
    uint32_t empty_[4]{};
    const Instance& get(uint32_t id) const { return objects_.at(id - 1); }
    uint32_t make(Kind kind, Values values, uint32_t prior = 0);
    uint32_t replace(uint32_t id, Values values, uint32_t prior = 0);
};

}  // namespace novaclr::vm::typed::persistent

#endif
