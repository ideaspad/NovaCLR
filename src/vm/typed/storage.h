#ifndef NOVACLR_VM_TYPED_STORAGE_H
#define NOVACLR_VM_TYPED_STORAGE_H

#include "gc/heap.h"
#include "vm/typed/plan.h"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <optional>
#include <vector>

namespace novaclr::vm::typed {

enum class GCOperation : uint32_t;
class Delegates;
struct Number;

// An invocation list stored outside a GC object. The publisher, not the
// native table that stores its list ID, owns the listener references.
struct DelegateDependency {
    uint32_t publisher;
    uint32_t list;
};

struct MemoryReport {
    gc::SweepInfo sweep{};
    uint64_t index = 0;
    uint64_t pending = 0;
    uint64_t heap_size = 0;
    uint64_t pause_ticks = 0;
    uint64_t available = 0;
    uint32_t generation = 0;
    double pause_percent = 0;
};

struct StorageError {
    int32_t status;
    const char* reason;
};

// Own the heap, roots and layout metadata independently of any one checked
// plan. A persistent store belongs to a single live image. The verifier owns
// initonly checks and static fields, since both depend on the active method.
class Storage final {
    friend class StringRoots;
    friend class ArrayHandles;
    friend class StructArrayBoxes;
    friend class ManagedRoots;
    friend class ListFields;
    friend class TypeMemory;
    friend class LinkedListStorage;
    friend class SortedSetStorage;
    uint32_t new_struct_box_handle();
public:
    explicit Storage(const Plan& plan);
    void attach_arrays(const std::shared_ptr<ArrayStatics>& arrays) { linked_arrays_ = arrays; }
    void attach(const Plan& plan);
    // A zero token constructs System.Object. Clone the actual local class
    // without running its constructor, preserving reference identity.
    uint32_t object(uint32_t type);
    // DBNull.Value and Convert.DBNull share a GC-managed object. Its identity
    // is unique within the same invocation, independent of its aliases.
    uint32_t db_null() {
        if (!db_null_) db_null_ = object(0);
        return db_null_;
    }
    bool is_db_null(uint32_t ref) const { return ref && ref == db_null_; }
    uint32_t event_args(const Module& module, uint32_t type_ref);
    uint32_t memberwise_clone(uint32_t ref);
    // Explicit safepoints only. The caller supplies all live managed slots
    // outside this store. A finalizer scope pins its job until managed return.
    void collect(std::vector<gc::Ref> roots, int32_t generation = gc::Heap::max_generation,
                 const Delegates* delegates = nullptr,
                 const std::vector<DelegateDependency>& subscriptions = {});
    // A temporary managed result held by native code across a reentrant
    // callback. Stack unwinding removes the root even when a listener throws.
    class CallbackRoot final {
    public:
        CallbackRoot(Storage& storage, uint32_t ref) : owner_(ref ? &storage : nullptr) {
            if (owner_) owner_->callback_roots_.push_back(ref);
        }
        CallbackRoot(const CallbackRoot&) = delete;
        CallbackRoot& operator=(const CallbackRoot&) = delete;
        ~CallbackRoot() {
            if (owner_) owner_->callback_roots_.pop_back();
        }
    private:
        Storage* owner_;
    };
    int32_t generation(uint32_t ref) const;
    bool alive(uint32_t ref) const { return heap_.alive(ref); }
    uint32_t collection_count(int32_t generation) const;
    uint64_t thread_allocated() const;
    uint64_t live_bytes() const;
    void pressure(uint64_t bytes, bool add);
    bool should_collect(int32_t generation, int32_t mode, bool blocking, bool compacting) const;
    bool start_region(uint64_t total, std::optional<uint64_t> large);
    void end_region();
    Number gc_monitor(GCOperation operation, Number first, int32_t second);
    const gc::Stats& memory_stats() const noexcept { return heap_.stats(); }
    const MemoryReport& memory_report(uint32_t kind) const {
        if (kind >= reports_.size()) throw StorageError{6, "System.ArgumentOutOfRangeException"};
        return reports_[kind];
    }
    // An inherited runtime finalizer has a bound service ID instead of a
    // local MethodDef. Both use the same heap job, weak refs and cancellation.
    void register_inherited_finalizer(uint32_t ref, uint32_t service) {
        if (!heap_.register_finalizer(ref, service))
            throw StorageError{3, "inherited finalizer registration failed"};
    }
    void control_finalizer(uint32_t ref, bool suppress);
    uint32_t wrap_handle(uint32_t type);
    bool wrapped_handle_type(uint32_t token) const { return wrapper_types_.count(token) != 0; }
    uint32_t handle_part(uint32_t ref, uint32_t part) const;
    void set_handle_part(uint32_t ref, uint32_t part, uint32_t value);
    gc::FinalizerScope next_finalizer() { return gc::FinalizerScope(heap_); }
    uint32_t array(int32_t length);
    uint32_t empty_array();
    struct ObjectElement {
        uint32_t bits;
        Kind kind;
    };
    uint32_t object_array(int32_t length);
    uint32_t object_array(int32_t length, uint32_t identity);
    // Only invocation-owned vectors of ordinary references. A linked
    // static belongs to another heap even when its element type agrees.
    bool local_object_vector(uint32_t ref) const;
    bool local_i32_vector(uint32_t ref) const;
    bool borrow_local_i32_bytes(uint32_t ref, size_t offset, size_t count, uint8_t*& out) {
        return local_i32_vector(ref) && heap_.borrow_i32_bytes(ref, offset, count, out);
    }
    uint32_t object_vector_element(uint32_t ref) const;
    bool object_vector_interface(uint32_t ref) const;
    bool can_cast_vector(uint32_t source, uint32_t destination) const;
    bool matches_vector_slot(uint32_t destination, ObjectElement value) const;
    bool disjoint_object_vectors(uint32_t source, uint32_t destination) const;
    void copy_object_slots(uint32_t destination, size_t to, uint32_t source, size_t from, size_t count);
    ObjectElement object_element(uint32_t ref, int32_t index) const;
    // A closed Object slot can carry a pool string or a real GC edge.
    ObjectElement object_field(uint32_t ref, uint32_t field) const;
    void set_object_field(uint32_t ref, uint32_t field, ObjectElement value);
    bool object_element_assignable(uint32_t ref, ObjectElement value) const;
    void set_object_element(uint32_t ref, int32_t index, ObjectElement value);
    // Only a GC identity lives in the array. Execution owns the exception.
    uint32_t set_exception_element(uint32_t ref, int32_t index);
    uint32_t box(int32_t value, Kind kind = Kind::I32);
    uint32_t box_i64(uint64_t bits, Kind kind);
    uint32_t box_complex(uint64_t real, uint64_t imaginary);
    std::array<uint64_t, 2> unbox_complex(uint32_t ref) const;
    using InteropCells = std::array<uint64_t, 21>;
    uint32_t box_interop(uint32_t token, uint32_t width, const InteropCells& cells, uint32_t edge);
    uint32_t read_interop(uint32_t ref, uint32_t width, InteropCells& cells) const;
    uint32_t box_wide(const std::array<uint32_t, 4>& words, Kind kind);
    std::array<uint32_t, 4> unbox_wide(uint32_t ref, Kind kind) const;
    uint32_t box_big_integer(const std::vector<uint32_t>& words, bool negative);
    std::vector<uint32_t> unbox_big_integer(uint32_t ref, bool& negative) const;
    uint32_t box_geometry(uint32_t token, const std::array<uint32_t, 16>& words, uint32_t count);
    void read_geometry(uint32_t ref, std::array<uint32_t, 16>& words, uint32_t count) const;
    uint32_t box_guid(const std::array<uint8_t, 16>& bytes);
    std::array<uint8_t, 16> unbox_guid(uint32_t ref) const;
    bool boxed(uint32_t ref, Kind kind = Kind::I32) const;
    int32_t unbox(uint32_t ref, Kind kind = Kind::I32) const;
    uint64_t unbox_i64(uint32_t ref, Kind kind) const;
    void set_box(uint32_t ref, int32_t value);
    void store_box_payload(uint32_t ref, Kind kind, uint64_t bits);
    // System.Object, Int32[] and Object[] lack a local TypeDef and report zero.
    uint32_t type(uint32_t ref) const;
    // Int32[] only. A shared length operation does not imply shared element types.
    bool is_array(uint32_t ref) const;
    bool is_object_array(uint32_t ref) const;
    bool array_accepts(uint32_t ref, uint32_t expected) const;
    int32_t length(uint32_t ref) const;
    int32_t element(uint32_t ref, int32_t index) const;
    void set_element(uint32_t ref, int32_t index, int32_t value);
    void copy(uint32_t src, int32_t src_index, uint32_t dest, int32_t dest_index, int32_t count);
    void clear(uint32_t ref, int32_t index, int32_t count);
    void clear(uint32_t ref);
    void reverse(uint32_t ref, int32_t index, int32_t count);
    void reverse(uint32_t ref);
    void fill(uint32_t ref, int32_t value);
    void fill(uint32_t ref, int32_t value, int32_t start, int32_t count);
    int32_t index_of(uint32_t ref, int32_t value, int32_t start = 0,
                     std::optional<int32_t> count = {}) const;
    int32_t last_index_of(uint32_t ref, int32_t value, std::optional<int32_t> start = {},
                          std::optional<int32_t> count = {}) const;
    // Decimal fields persist four GetBits words across invocations. Pool
    // handles belong to just one execution and cannot be stored in the heap.
    std::array<uint32_t, 4> read_decimal(uint32_t ref, uint32_t field) const;
    void write_decimal(uint32_t ref, uint32_t field, const std::array<uint32_t, 4>& words);
    uint32_t read(uint32_t ref, uint32_t field) const;
    void write(uint32_t ref, uint32_t field, uint32_t bits);
    // Task sources carry an opaque execution cookie and an independently
    // traced managed AsyncState edge, never a pointer to the task table.
    void write_task_source(uint32_t ref, uint32_t field, uint32_t cookie, uint32_t state);
    // I64, F32 and F64 instance fields use raw bits, without FP conversion.
    // F32 stores the low word and reads it back zero extended.
    uint64_t read_bits(uint32_t ref, uint32_t field) const;
    void write_bits(uint32_t ref, uint32_t field, uint64_t bits);
    // GC-managed System.Diagnostics.Stopwatch instances backed by CoreLib IL.
    uint32_t new_stopwatch();
    bool is_stopwatch(uint32_t ref) const;
    uint64_t read_stopwatch_i64(uint32_t ref, uint32_t index) const;
    void write_stopwatch_i64(uint32_t ref, uint32_t index, uint64_t value);
    bool read_stopwatch_bool(uint32_t ref) const;
    void write_stopwatch_bool(uint32_t ref, bool value);

    // Follow the same strong slots as the collector without marking or
    // collecting this image. Pool tags and weak descriptors are not edges.
    template<class Visit>
    void visit_references(uint32_t id, Visit visit) const {
        const auto edge = [&](std::size_t offset) {
            gc::Ref child = 0;
            if (!heap_.read_ref(id, offset, child)) throw StorageError{3, "invalid projected GC edge"};
            if (child) visit(static_cast<uint32_t>(child));
        };
        const auto array = array_strings_.find(id);
        if (array != array_strings_.end()) {
            for (size_t i = 0; i < array->second.size(); ++i) edge(i * sizeof(gc::RefSlot));
            return;
        }
        const auto object = objects_.find(id);
        if (object == objects_.end()) return;
        if (object->second == 0xa6000001u || object->second == 0xa6000002u) {
            edge(0);
            return;
        }
        if (object->second == 0xa6000003u || object->second == 0xa6000004u) {
            edge(0);
            edge(sizeof(gc::RefSlot));
            edge(2 * sizeof(gc::RefSlot));
            return;
        }
        if ((object->second & 0xfffffff0u) == 0xa7000000u) {
            for (const auto child : sorted_set_edges(id, object->second)) visit(child);
            return;
        }
        const auto layout = layouts_.find(object->second);
        if (layout == layouts_.end()) return;
        for (const auto offset : layout->second.references) edge(offset);
    }

    uint32_t create_lazy_wrapper(uint32_t lazy_id);
    void set_lazy_value_ref(uint32_t wrapper, uint32_t value_ref);
    void set_lazy_state_ref(uint32_t wrapper, uint32_t state_ref);
    uint32_t read_lazy_id(uint32_t wrapper) const;
    bool is_lazy_wrapper(uint32_t ref) const;
    void write_lazy_field(uint32_t owner, uint32_t field, uint32_t wrapper);
    void write_lazy_element(uint32_t array, int32_t index, uint32_t wrapper);

    // Only objects that survived the sweep may keep a non-GC loader
    // handle alive. A dead publisher's delegate must not pin its image.
    template<class Visit>
    void visit_delegate_fields(Visit visit) const {
        for (const auto& object : objects_) {
            const auto layout = layouts_.find(object.second);
            if (layout == layouts_.end()) continue;
            for (const auto& field : layout->second.slots) {
                if (field.second.type.kind != Kind::Delegate) continue;
                if (const auto id = read(object.first, field.first)) visit(id);
            }
        }
    }

private:
    struct Slot {
        uint32_t offset;
        Type type;
    };
    struct Layout {
        uint32_t size = 0;
        std::map<uint32_t, Slot> slots;
        std::vector<uint32_t> references;
    };
    struct Descriptor {
        Class type;
        bool frozen = false;
    };

    const Layout& layout(uint32_t token);
    const Slot& slot(uint32_t ref, uint32_t field) const;
    std::size_t element_offset(uint32_t ref, int32_t index) const;
    int32_t i32_length(uint32_t ref) const;
    std::size_t object_index(uint32_t ref, int32_t index) const;
    int32_t array_argument_length(uint32_t ref) const;
    void fill_range(uint32_t ref, int32_t value, int32_t start, int32_t count);
    uint32_t publish(gc::Ref ref, uint32_t token);
    bool accepts(Type expected, uint32_t ref) const;
    ObjectElement read_object_slot(uint32_t ref, std::size_t offset, uint32_t text) const;
    uint32_t write_object_slot(uint32_t ref, std::size_t offset, ObjectElement value);
    std::vector<uint32_t> sorted_set_edges(uint32_t id, uint32_t tag) const;
    void charge(std::size_t bytes);

    const Image* const image_; // identity only, never dereferenced
    gc::Heap heap_;
    // Image-local accounting. A native thread can service different images.
    std::map<uint64_t, uint64_t> thread_bytes_;
    uint64_t last_publication_ = 0;
    uint64_t last_collection_ = 0;
    uint64_t pressure_ = 0;
    std::optional<uint64_t> region_end_;
    uint64_t pause_ticks_ = 0;
    std::chrono::steady_clock::time_point observation_start_ = std::chrono::steady_clock::now();
    std::array<MemoryReport, 4> reports_{};
    struct GCNotifications {
        int32_t generation_threshold;
        int32_t large_object_threshold;
    };
    std::optional<GCNotifications> notifications_;
    void count_publication();
    uint32_t db_null_ = 0;
    std::vector<gc::Ref> callback_roots_;
    std::map<uint32_t, Descriptor> classes_;
    std::set<uint32_t> wrapper_types_;
    std::map<uint32_t, Field> fields_;
    std::multimap<uint32_t, uint32_t> declared_;
    std::map<uint32_t, Layout> layouts_;
    std::map<uint32_t, uint32_t> finalizers_; // concrete type -> bound MethodDef
    std::map<uint32_t, uint32_t> objects_; // GC reference -> TypeDef, EventArgs TypeRef, array identity, box tag or zero
    // A string ID is owned by the image's StringPool, never by the GC.
    // Only a live logical GC reference occupies the corresponding heap slot.
    std::map<uint32_t, std::vector<uint32_t>> array_strings_;
    uint32_t empty_array_ = 0; // Array.Empty<int>() identity within this store
    static constexpr std::size_t allocation_limit = 16 * 1024 * 1024;
    std::size_t remaining_ = allocation_limit;
    std::shared_ptr<ArrayStatics> linked_arrays_;
};

}  // namespace novaclr::vm::typed
#endif
