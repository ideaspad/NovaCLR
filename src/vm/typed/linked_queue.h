#ifndef NOVACLR_VM_TYPED_LINKED_QUEUE_H
#define NOVACLR_VM_TYPED_LINKED_QUEUE_H

#include "interp/execute.h"
#include "vm/typed/linked_list_item.h"
#include "vm/typed/linked_scalar.h"
#include "vm/typed/list_value.h"

#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <string>

namespace novaclr::vm::typed {

class Storage;
class StringPool;

struct QueueRefSlot {
    uint32_t array_ref = 0;
    uint32_t head = 0;
    uint32_t tail = 0;
    uint32_t count = 0;
    uint32_t version = 0;
    uint8_t element = 0;
};

// Invocation-owned storage for Queue<string> and Queue<object>.
// Backing arrays live in Storage::object_array so GC roots and slot clearing
// are exact for both object references and observed non-interned strings.
class RefQueues final {
public:
    static constexpr uint32_t queue_limit = 4096;

    uint32_t allocate(uint8_t element) {
        if (element != 14 && element != 28) throw StorageError{3, "invalid reference queue element"};
        if (queues_.size() >= queue_limit) throw StorageError{7, "queue allocation limit"};
        queues_.push_back({0, 0, 0, 0, 0, element});
        return static_cast<uint32_t>(queues_.size());
    }

    QueueRefSlot& get(uint32_t id, uint8_t element) {
        if (!id || id > queues_.size()) throw StorageError{3, "invalid reference queue handle"};
        auto& slot = queues_[id - 1];
        if (slot.element != element) throw StorageError{3, "mismatched reference queue element"};
        return slot;
    }

    uint32_t array(uint32_t id) const noexcept {
        return id && id <= queues_.size() ? queues_[id - 1].array_ref : 0;
    }

private:
    std::deque<QueueRefSlot> queues_;
};

struct QueueItem {
    uint32_t bits = 0;
    Kind kind = Kind::Null;
};

struct QueueException {
    bool has_message = false;
    bool has_parameter = false;
    bool has_actual = false;
    std::u16string message;
    std::u16string parameter;
    int32_t actual_i32 = 0;
};

struct QueueContext {
    IntLists* int_lists = nullptr;
    RefQueues* ref_queues = nullptr;
    Storage* storage = nullptr;
    StringPool* strings = nullptr;
    uint32_t* empty_objects = nullptr;
    uint32_t* empty_strings = nullptr;
    std::function<bool(uint32_t)> overrides_equals{};
};

// Sealed CoreLib IL execution plan for System.Collections.Generic.Queue<T>
// instantiated at Int32, String, or Object. Binds and verifies all reachable
// Queue<T> and CoreLib helper bodies at load time.
class LinkedQueue final {
public:
    enum class Entry : uint8_t {
        CtorEmpty, CtorCap, GetCount, GetCapacity,
        Enqueue, Dequeue, TryDequeue, Peek, TryPeek,
        Clear, Contains, EnsureCapacity, Trim, TrimCap,
        ToArray, CopyTo, Count
    };

    using Trace = LinkedListItem::Trace;

    LinkedQueue(const Module& core, const LinkedTarget& closed, Entry entry);
    ~LinkedQueue() = default;

    bool constructs() const noexcept { return entry_ == Entry::CtorEmpty || entry_ == Entry::CtorCap; }
    bool outputs_byref() const noexcept { return entry_ == Entry::TryDequeue || entry_ == Entry::TryPeek; }
    uint8_t element() const noexcept { return element_; }
    Type element_type() const noexcept {
        return element_ == 8 ? Type{Kind::I32} :
               element_ == 14 ? Type{Kind::String} : Type{Kind::Object};
    }
    const Signature& signature() const noexcept { return signature_; }
    const Method& target() const noexcept;
    const Image& image() const noexcept;
    size_t bytes() const noexcept;

    [[nodiscard]] interp::Result execute(QueueContext& ctx, uint32_t receiver,
                                         QueueItem arg0, int32_t arg1,
                                         QueueItem& returned, QueueItem& out_value,
                                         QueueException& fault,
                                         const interp::Options& options = {},
                                         Trace* trace = nullptr) const;

    [[nodiscard]] interp::Result execute_null(QueueContext& ctx,
                                              QueueItem arg0, int32_t arg1,
                                              QueueException& fault,
                                              const interp::Options& options = {},
                                              Trace* trace = nullptr) const;

private:
    struct Graph;
    Entry entry_;
    uint8_t element_ = 8;
    Signature signature_;
    std::shared_ptr<const Graph> graph_;
};

}  // namespace novaclr::vm::typed

#endif
