#ifndef NOVACLR_VM_STATIC_STATE_H
#define NOVACLR_VM_STATIC_STATE_H

#include "base/kernel.h"
#include "gc/precise_heap.h"
#include "vm/managed_access.h"

#include <atomic>
#include <cstdint>
#include <optional>
#include <vector>

namespace novaclr::types { class ManagedLayout; }

namespace novaclr::vm {

class ManagedHeap;

enum class StaticTrigger { Method, Field };

struct InitCall {
    std::uint32_t owner = 0;
    std::uint32_t method = 0;
};

// One sealed scope, one owner thread, no concurrent entry. All IDs belong to
// that scope's instance table. They survive code eviction and are never tokens.
class StaticState final {
public:
    static std::uint64_t native_mask(const types::ManagedLayout& layout);
    static std::uint64_t current_owner_identity();

    explicit StaticState(std::uint32_t max_id = 65536);
    StaticState(const StaticState&) = delete;
    StaticState& operator=(const StaticState&) = delete;

    // Exclusive execution handoff (e.g. parent <-> finalizer worker). Single-
    // thread scopes stay unpaired until first suspend. Allowed while aborted so
    // a waiting parent can resume and unwind after a worker-side abort.
    void suspend_owner();
    void resume_owner(std::uint64_t identity, bool swap_thread_statics);
    bool has_active_initializer() const noexcept { return active_ != 0; }
    bool failed_precise_initializer(std::uint32_t owner, std::uint32_t expected_method,
                                    bool expected_bfi) const;

    // Idempotent preparation of validated definitions. Prepare <Module> first
    // if it has an initializer. Zero means no module obligation or no .cctor.
    void prepare_type(std::uint32_t type_id, std::uint32_t module_type_id,
                      std::uint32_t cctor_method_id, bool before_field_init);
    void prepare_field(std::uint32_t field_id, std::uint32_t type_id, bool thread_static = false);
    // Immutable null is a sealed-scope proof. Never infer it from the
    // current contents of a normal, writable slot.
    void prepare_reference(std::uint32_t field_id, std::uint32_t type_id, bool immutable_null = false,
                           bool thread_static = false);

    // Nonzero method: push an initializer frame and retry the original
    // trigger after complete(). Zero: proceed with the original operation.
    [[nodiscard]] InitCall begin(std::uint32_t type_id, StaticTrigger trigger);
    void complete(std::uint32_t owner);
    // Record a managed failure at its initializer boundary after inner unwind.
    // Forced termination instead makes the entire scope unusable.
    void fail(std::uint32_t owner, Failure failure, gc::ObjectRef exception = {});
    gc::ObjectRef failure_root(std::uint32_t type_id) const;
    void abort(Failure failure);

    // The driver normalizes narrow integer and enum values before store.
    // It checks shape and access rights and calls begin(Field) before access.
    std::uint32_t load(std::uint32_t type_id, std::uint32_t field_id) const;
    void store(std::uint32_t type_id, std::uint32_t field_id, std::uint32_t bits);
    // Preserve 64-bit integers and IEEE payloads. The driver masks Single
    // to the low four bytes and performs no floating-point conversion.
    std::uint64_t load_bits(std::uint32_t type_id, std::uint32_t field_id) const;
    void store_bits(std::uint32_t type_id, std::uint32_t field_id, std::uint64_t bits);
    gc::ObjectRef load_reference(std::uint32_t type_id, std::uint32_t field_id) const;
    void store_reference(std::uint32_t type_id, std::uint32_t field_id, gc::ObjectRef value);
    // The domain heap outlives every use of the cell. A first address
    // migrates the inline value once, without a poll between copy and commit.
    bool has_storage(std::uint32_t type_id, std::uint32_t field_id, bool reference) const;
    ManagedAccess storage(ManagedHeap& heap, std::uint32_t type_id, std::uint32_t field_id,
                          std::uint32_t array_type, bool reference, bool aggregate);
    std::uint64_t retained_bytes() const;

    // The active heap validates generation and ownership. A failed initializer
    // can leave both a cached exception and prior writes to reference fields.
    // The owner grants the collector a read-only view. The view borrows
    // this scope and remains valid only while its owner keeps it alive.
    // A non-owner may enumerate it only under a complete execution stop.
    class RootSource final {
        friend class StaticState;
        explicit RootSource(const StaticState& source) : source_(source) {}
        const StaticState& source_;

    public:
        template<class Visit>
        void scan(Visit&& visit) const {
            source_.enumerate(visit);
        }
    };

    RootSource root_source() const {
        check_owner();
        return RootSource(*this);
    }

    template<class Visit>
    void visit_roots(Visit&& visit) const {
        root_source().scan(visit);
    }

private:
    template<class Visit>
    void enumerate(Visit& visit) const {
        const auto scan = [&](const auto& values) {
            for (const auto& slot : values) {
                if (slot.storage) {
                    const auto owner = slot.storage->owner();
                    visit(owner.address, owner.generation);
                } else if (slot.reference.address) {
                    visit(slot.reference.address, slot.reference.generation);
                }
            }
        };
        scan(domain_values_);
        scan(thread_values_);
        scan(parked_values_);
        for (const auto& slot : types_) {
            if (slot.exception.address) {
                visit(slot.exception.address, slot.exception.generation);
            }
        }
    }

    enum class Status { Missing, Uninitialized, Running, Complete, Failed };
    struct TypeSlot {
        Status status = Status::Missing;
        bool before_field_init = false;
        std::uint32_t module = 0;
        std::uint32_t cctor = 0;
        std::uint32_t previous = 0;
        Failure failure{};
        gc::ObjectRef exception;
    };
    struct FieldSlot {
        std::uint32_t owner = 0;
        std::uint32_t index = 0;
        bool is_reference = false;
        bool immutable_null = false;
        bool thread_static = false;
    };
    struct Value {
        std::uint64_t bits = 0;
        gc::ObjectRef reference{};
        std::optional<ManagedAccess> storage;
    };

    void check_owner() const;
    void check_live() const;
    void check_id(std::uint32_t id) const;
    const TypeSlot& type(std::uint32_t id) const;
    InitCall enter(std::uint32_t id);
    TypeSlot& pop(std::uint32_t owner);
    void declare_field(std::uint32_t field_id, std::uint32_t type_id, bool is_reference,
                       bool immutable_null, bool thread_static);
    const FieldSlot& check_field(std::uint32_t type_id, std::uint32_t field_id, bool is_reference) const;

    std::uint32_t max_id_;
    std::uint32_t active_ = 0;
    std::optional<Failure> aborted_;
    std::vector<TypeSlot> types_;
    std::vector<FieldSlot> fields_;
    std::vector<Value> domain_values_;
    // Exclusive single owner at a time; zero while suspended during handoff.
    // Thread-static values swap with parked_values_ when paired across a
    // second worker thread, while .cctor status and failures remain scope-wide.
    std::atomic<std::uint64_t> thread_owner_;
    bool paired_ = false;
    std::vector<Value> thread_values_;
    std::vector<Value> parked_values_;
};

}  // namespace novaclr::vm

#endif
