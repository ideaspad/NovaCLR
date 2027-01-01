#ifndef NOVACLR_GC_PRECISE_HEAP_H
#define NOVACLR_GC_PRECISE_HEAP_H

#include "base/kernel.h"
#include "types/managed_layout.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <unordered_map>

namespace novaclr::gc {

// VM-internal. Managed slots contain only O (address). A retained owner also
// needs the allocation generation to reject an address reused after collection.
struct ObjectRef {
    std::uintptr_t address = 0;
    std::uint64_t generation = 0;
};

inline bool operator==(ObjectRef left, ObjectRef right) noexcept {
    return left.address == right.address && left.generation == right.generation;
}

inline bool operator!=(ObjectRef left, ObjectRef right) noexcept {
    return !(left == right);
}

enum class HeapShape { Object, Array, Box, String };

// The VM interns one immutable record per closed type. Both the record and
// layout must outlive the heap. Array layouts describe one element.
struct HeapType {
    const HeapShape shape;
    const types::ManagedLayout& layout;
    const bool requires_finalization = false;
    const std::uint32_t type_id = 0;  // Zero reserved for unnamed storage tests.
};

// Valid only in this heap while the matching work is outstanding.
struct FinalizerWork {
    ObjectRef object{};
    std::uint32_t method = 0;
    std::uint64_t ticket = 0;
};

// Counts revoked by the first close_finalizers() transition, excluding any
// ticket already handed to the execution owner.
struct Cancellations {
    std::uint32_t queued = 0;
    std::uint32_t registered = 0;
};

enum class WeakKind { Short, TrackResurrection, Dependent };

struct WeakHandle {
    std::uint64_t serial = 0;
};

struct WeakTargets {
    ObjectRef primary;
    ObjectRef secondary;
};

enum class CollectionPhase { Full, Begin, Finish };

struct CollectionStats {
    std::uint64_t roots = 0;  // Non-null root slots, including aliases.
    std::uint64_t objects_marked = 0;
    std::uint64_t references_scanned = 0;  // Includes empty reference slots.
    std::uint64_t objects_freed = 0;
    std::uint64_t bytes_freed = 0;
    std::uint64_t barrier_marks = 0;  // Successful first discoveries via stores.
    std::uint64_t slices = 0;         // Explicit marking slices, excluding final drain.
    bool fell_back = false;           // Discarded an incremental mark and ran full.
};

// One execution owner. Neither allocation nor mutation polls or runs managed
// code. Publish the new reference in a protected slot before the next poll.
// The byte budget counts aligned blocks. The object cap bounds side records.
class PreciseHeap {
public:
    PreciseHeap(std::uint64_t heap_budget_bytes, std::uint32_t object_limit);
    PreciseHeap(const PreciseHeap&) = delete;
    PreciseHeap& operator=(const PreciseHeap&) = delete;

    ObjectRef allocate(const HeapType& type, std::uint32_t length = 0);
    ObjectRef allocate(const HeapType&&, std::uint32_t = 0) = delete;
    // Internal only. The VM authenticates the closed method and must
    // provide a separate execution owner before admitting such a class.
    ObjectRef allocate_finalizable(const HeapType& type, std::uint32_t method);
    ObjectRef allocate_finalizable(const HeapType&&, std::uint32_t) = delete;
    bool should_collect_finalizable(const HeapType& type, std::uint32_t method) const;
    bool has_finalizer(ObjectRef object) const;
    // Zero for non-finalizable objects. Remains stable across suppression,
    // completion, and shutdown while the object stays alive.
    std::uint32_t finalizer_method(ObjectRef object) const;
    ObjectRef allocate_string(const HeapType& type, Bytes utf16_le);
    ObjectRef allocate_string(const HeapType&&, Bytes) = delete;
    // Internal calls from the verified String.Ctor path only. Construction
    // is held by ordinary managed roots, never by this bookkeeping.
    ObjectRef begin_string(const HeapType& type, std::uint32_t length);
    ObjectRef begin_string(const HeapType&&, std::uint32_t) = delete;
    bool building_string(ObjectRef owner) const;
    void begin_string_write(ObjectRef owner);
    void write_string_bytes(ObjectRef owner, std::uint32_t offset, const void* source, std::uint32_t count);
    void finish_string(ObjectRef owner);
    // Freeze a claimed string whose zero-initialized UTF-16 payload was left
    // completely untouched (0 bytes written). Never accepts partial writes.
    void finish_zero_string(ObjectRef owner);

    bool alive(ObjectRef object) const noexcept;

    // Zero denotes null or an object which has never requested a hash.
    std::uint32_t try_identity_hash(ObjectRef object) const;
    std::uint32_t identity_hash(ObjectRef object);

    // VM-private. Root any returned target before the next stop. Dependent
    // entries expose their secondary only with a surviving primary.
    WeakHandle make_weak(WeakKind kind, ObjectRef primary, ObjectRef secondary = {});
    WeakKind weak_kind(WeakHandle handle) const;
    WeakTargets weak_targets(WeakHandle handle) const;
    WeakTargets weak_targets(WeakHandle handle, WeakKind expected) const;
    // The owner serializes the complete operation. No managed poll or
    // concurrent collection may intervene in the compare and replacement.
    void set_weak_target(WeakHandle handle, ObjectRef value);
    void set_weak_target(WeakHandle handle, WeakKind expected, ObjectRef value);
    ObjectRef compare_exchange_weak_target(WeakHandle handle, ObjectRef value,
                                           ObjectRef comparand);
    ObjectRef compare_exchange_weak_target(WeakHandle handle, WeakKind expected,
                                           ObjectRef value, ObjectRef comparand);
    void set_dependent_value(WeakHandle handle, ObjectRef value);
    void clear_dependent_target(WeakHandle handle);
    void release_weak(WeakHandle handle);
    void release_weak(WeakHandle handle, WeakKind expected);

    // Only the execution owner can hand off work at a separate stop.
    // The heap retains the target until it receives a matching completion.
    bool take_finalizer(FinalizerWork& out);
    bool owns_finalizer(FinalizerWork work) const noexcept;
    void complete_finalizer(FinalizerWork work, bool succeeded);
    bool finalizer_running() const noexcept { return running_ != nullptr; }
    void suppress_finalize(ObjectRef object);
    void reregister_finalize(ObjectRef object);
    void close_finalizers();
    bool finalizers_closed() const noexcept { return finalizers_closed_; }
    Cancellations canceled_finalizers() const noexcept { return canceled_finalizers_; }
    // A pending suppression is consumed at handoff. The result of
    // take_finalizer, not this count, authorizes one invocation.
    std::uint32_t pending_finalizers() const noexcept { return ready_count_; }
    // Monotone count of completed collections (sweeps). Waiters record this
    // epoch on entry and wait for a drain receipt covering at least that epoch.
    std::uint64_t collection_epoch() const noexcept { return collection_epoch_; }
    std::uint64_t finalizer_drain_epoch() const noexcept { return finalizer_drain_epoch_; }
    bool finalizers_drained(std::uint64_t epoch) const noexcept {
        return !finalizers_closed_ && epoch <= finalizer_drain_epoch_;
    }

    // Pressure hints only. The caller may collect once at a published stop
    // BEFORE an allocation, never by replaying a partially executed operation.
    // The second query accounts for the next aligned block. Array and string
    // lengths count elements and UTF-16 code units respectively.
    bool should_collect() const noexcept;
    bool should_collect(const HeapType& type, std::uint32_t length = 0) const;
    // A wrapper may require a second fixed-size object before any next poll.
    bool should_collect(const HeapType& first, std::uint32_t length, const HeapType& second) const;
    struct AllocationRequest {
        const HeapType* type = nullptr;
        std::uint32_t length = 0;
    };
    // Back-to-back wrapper allocations without an intervening poll check
    // combined object-count and byte headroom before allocating.
    bool should_collect_batch(const AllocationRequest* requests, std::size_t count) const;

    // Only for a currently rooted, verified managed slot. Never reconstruct
    // rights from a scalar, an interior address, or an old copy of an address.
    ObjectRef checked_ref(std::uintptr_t address) const;
    const HeapType& type(ObjectRef object) const;
    const types::ManagedLayout& layout(ObjectRef object) const;
    std::uint32_t length(ObjectRef array) const;
    std::uint32_t string_length(ObjectRef string) const;

    // Offsets start at D = O + P. Array elements start at D + array_prefix(layout)
    // (length word plus any alignment padding up to block alignment). A borrowed
    // view is valid only while its owner remains rooted. The VM checks access,
    // assignment compatibility and source provenance before calling the heap.
    static std::uint32_t array_prefix(const types::ManagedLayout& layout) noexcept;
    Bytes data(ObjectRef object) const;
    bool reference_slot(ObjectRef object, std::uint32_t offset) const;
    bool contains_reference(ObjectRef object, std::uint32_t offset, std::uint32_t count) const;
    bool function_slot(ObjectRef object, std::uint32_t offset) const;
    bool contains_function(ObjectRef object, std::uint32_t offset, std::uint32_t count) const;
    bool complete_function_slots(ObjectRef object, std::uint32_t offset, std::uint32_t count) const;
    ObjectRef read_reference(ObjectRef object, std::uint32_t offset) const;
    void write_reference(ObjectRef object, std::uint32_t offset, ObjectRef value);
    void write_bytes(ObjectRef object, std::uint32_t offset, const void* source, std::uint32_t count);

    // Called at a full stop after frame and non-frame roots have been combined.
    // Supply the owner of each heap byref, even when its current slot is null.
    CollectionStats collect(const ObjectRef* roots, std::size_t count);

    // Incremental update, one exclusive owner at a time. Reserve scratch
    // storage outside any pause or write lock. Begin and finish each require
    // a complete, current snapshot. A slice visits at most budget reference
    // positions or leaf objects. True permits a final stop, never a sweep
    // without that stop. Allocation and mutation may resume between slices.
    void prepare_incremental(std::size_t queue_bytes);
    std::size_t queue_capacity() const noexcept { return capacity_; }
    void begin_incremental(const ObjectRef* roots, std::size_t count);
    bool mark_slice(std::uint32_t budget);
    CollectionStats finish_incremental(const ObjectRef* roots, std::size_t count);
    // Synchronous root visitors must not change stack or heap roots.
    bool tracing() const noexcept { return tracing_; }
    bool incremental_active() const noexcept { return active_; }
    bool needs_full() const noexcept { return fallback_; }

    // The final enumerator must be replayable under this stop if late roots
    // exhaust scratch storage. Full collection preempts an unfinished cycle.
    // A VM-only enumerator visits roots synchronously without allocating a
    // snapshot at the stop. It may read the heap but cannot mutate it.
    template<class Enumerate>
    CollectionStats collect_from(const Enumerate& enumerate, CollectionPhase phase = CollectionPhase::Full) {
        return trace(&enumerate, [](const void* source, void* state, Visit visit) {
            (*static_cast<const Enumerate*>(source))([&](ObjectRef ref) { visit(state, ref); });
        }, phase);
    }

    std::uint64_t live_bytes() const noexcept { return live_bytes_; }
    std::uint64_t budget_bytes() const noexcept { return heap_budget_bytes_; }
    std::uint32_t live_objects() const noexcept { return static_cast<std::uint32_t>(blocks_.size()); }

private:
    // Only for an unfinished string. One bit per UTF-16 payload byte permits
    // overlapping and out-of-order writes by the managed copy implementation.
    struct Construction {
        std::unique_ptr<std::uint8_t[]> covered;
        std::uint32_t remaining;
        bool claimed = false;
    };

    // Sparse side records never enter copied object bytes. Queue links
    // are reserved on allocation, not during the stop.
    struct Finalizer {
        ObjectRef object;
        std::uint32_t method;
        // Counts are independent. A queued or running receiver can have
        // additional registrations for a later collection.
        std::uint32_t registered = 1;
        std::uint32_t queued = 0;
        bool suppressed = false;
        bool stage = false;
        Finalizer* next = nullptr;
    };

    struct WeakEntry {
        WeakKind kind;
        WeakTargets targets;
        // Scratch link valid only during a full trace.
        WeakEntry* next = nullptr;
        bool clear = false;
    };

    struct Block {
        std::unique_ptr<std::uint8_t[]> storage;
        const HeapType* type;
        std::uint64_t generation;
        std::uint32_t length;
        std::uint32_t data_bytes;
        std::uint32_t block_bytes;
        std::uint32_t identity_hash = 0;
        bool marked = false;
        Block* next = nullptr;
        std::unique_ptr<Construction> construction{};
        WeakEntry* dependents = nullptr;
    };

    using Visit = void (*)(void*, ObjectRef);
    using RootSource = void (*)(const void*, void*, Visit);
    struct Work {
        Block* block;
        std::uint32_t element;
        std::uint32_t field;
    };

    CollectionStats snapshot(const ObjectRef* roots, std::size_t count, CollectionPhase phase);
    CollectionStats trace(const void* source, RootSource enumerate, CollectionPhase phase);
    CollectionStats full_mark(const void* source, RootSource enumerate);
    bool enqueue(Block& block) noexcept;
    void mark_roots(const void* source, RootSource enumerate);
    void drain(std::uint64_t budget);
    void reset_marks() noexcept;
    Finalizer* finalizer_target(ObjectRef object);
    void dequeue_registration() noexcept;
    WeakEntry& mutable_weak(WeakHandle handle);
    WeakEntry& mutable_weak(WeakHandle handle, WeakKind expected);
    void check_weak_target(ObjectRef target) const;
    void sweep(CollectionStats& stats);
    ObjectRef allocate_block(const HeapType& type, std::uint32_t length, Bytes utf16_le,
                             bool constructing = false, std::uint32_t method = 0);
    Block& require_building(ObjectRef owner);
    bool pressure(const HeapType& first, std::uint32_t length, const HeapType* second,
                  std::uint32_t method = 0) const;
    void require_mutable() const;
    const Block& require(ObjectRef object) const;
    static bool overlaps_slots(const Block& block, std::uint32_t offset, std::uint32_t count,
                               const std::vector<std::uint32_t>& slots);
    static bool straddles_slot(const Block& block, std::uint32_t pos,
                               const std::vector<std::uint32_t>& slots);
    static bool overlaps_reference(const Block& block, std::uint32_t offset, std::uint32_t count);
    static void check_reference(const Block& block, std::uint32_t offset);

    std::uint64_t heap_budget_bytes_;
    std::uint32_t object_limit_;
    std::uint64_t live_bytes_ = 0;
    std::uint64_t survivor_bytes_ = 0;
    std::uint32_t survivor_count_ = 0;
    std::uint32_t hash_sequence_ = 0;
    bool tracing_ = false;  // Inside a synchronous scan, heap mutations forbidden.
    bool active_ = false;   // Includes time between incremental pauses.
    bool fallback_ = false;
    std::unique_ptr<Work[]> queue_;
    std::size_t capacity_ = 0;
    std::size_t pending_ = 0;
    CollectionStats cycle_{};
    std::unordered_map<std::uintptr_t, Block> blocks_;
    std::unordered_map<std::uint64_t, WeakEntry> weak_;
    std::unordered_map<std::uintptr_t, Finalizer> finalizers_;
    // Each outstanding registration (queued or waiting for a later
    // collection) consumes one bounded credit until removal or dispatch.
    std::uint32_t registrations_ = 0;
    std::uint32_t ready_count_ = 0;
    Finalizer* ready_ = nullptr;
    Finalizer* tail_ = nullptr;
    Finalizer* running_ = nullptr;
    std::uint64_t running_ticket_ = 0;
    std::uint64_t collection_epoch_ = 0;
    std::uint64_t finalizer_drain_epoch_ = 0;
    Cancellations canceled_finalizers_{};
    bool finalizers_closed_ = false;
};

}  // namespace novaclr::gc

#endif
