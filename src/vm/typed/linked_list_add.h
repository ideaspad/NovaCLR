#ifndef NOVACLR_VM_TYPED_LINKED_LIST_ADD_H
#define NOVACLR_VM_TYPED_LINKED_LIST_ADD_H

#include "interp/execute.h"
#include "vm/typed/linked_scalar.h"
#include "vm/typed/linked_list_capacity.h"

#include <array>
#include <cstdint>
#include <vector>

namespace novaclr::vm::typed {

class ListArrayViews;

// Exclusive projection of an existing array-backed IntLists entry. The
// owning invocation keeps the entry stable (including during internal
// observations). Never give this projection to managed or host callbacks.
struct ListAddStorage {
    std::vector<int32_t>& data;
    uint32_t& count;
    uint32_t& capacity;
    uint32_t& version;
    uint64_t& array_key;
    uint32_t& allocated;
    uint32_t item_limit;
    bool array_backed;
    ListArrayViews* views = nullptr;
    uint8_t element = 8;
};

// The dependency registry resolves the physical instance MethodDef and
// retains its immutable module. The caller handles null and charges its
// own callsite. Like other managed writes, completed stores survive failure.
class LinkedListAdd final {
public:
    // Append and capacity operations share the same array replacement IL. The entry
    // identity and its argument count are fixed for the lifetime of a plan.
    enum class Entry { Add, Trim, Ensure, Set, Construct, ReadCount, ReadCapacity };
    bool constructs() const { return root_ == Construct; }
    uint8_t element() const { return element_; }
    LinkedListAdd(const Module& core, const LinkedTarget& closed, Entry entry = Entry::Add);
    const LinkedListItem* failure() const { return boundary_.failure(); }
    const Signature& signature() const { return bodies_[root_].fn.signature; }
    const Method& target() const { return *bodies_[root_].fn.method; }
    const Image& image() const { return *bodies_[root_].fn.origin; }
    size_t bytes() const {
        size_t total = initializer_bytes_ + boundary_.bytes();
        for (const auto& body : bodies_) {
            if (body.fn.method) total += body.fn.method->il_size;
        }
        return total;
    }

    // Copy and ThrowHelper use the same checked event buffer as List<T> mutations.
    using Trace = LinkedListItem::Trace;
    [[nodiscard]] interp::Result execute(ListAddStorage receiver, uint64_t item,
                                         const interp::Options& options = {}, Trace* trace = nullptr) const;

    // Nonvirtual call enters the method even for a null receiver. Preserve
    // the ordering of managed argument checks and the first field access.
    [[nodiscard]] interp::Result execute_null(uint64_t item, const interp::Options& options = {},
                                              Trace* trace = nullptr) const;

private:
    friend class LinkedListItem;
    enum Body : uint8_t {
        Add, Resize, Grow, Capacity, SetCapacity, Trim, Ensure,
        Construct, ReadCount, ReadCapacity, ObjectCtor, Count, Copy, Throw
    };
    interp::Result run_entry(ListAddStorage* receiver, uint64_t item, const interp::Options& options,
                             Trace* trace, Body start, uint32_t depth) const;
    Body root_;
    uint8_t element_ = 8;
    ListCapacityBoundary boundary_;
    size_t initializer_bytes_ = 0;
    enum class Field : uint8_t { Items, Size, Version, Empty };
    struct Edge {
        Body callee = Count;
        Field field = Field::Items;
        const Method* method = nullptr;
    };
    struct Bound {
        Function fn;
        std::vector<Edge> edges;
    };
    std::array<Bound, Count> bodies_;
    struct Binder;
    struct Execution;
};

}  // namespace novaclr::vm::typed

#endif
