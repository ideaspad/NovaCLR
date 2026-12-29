#ifndef NOVACLR_GC_HEAP_H
#define NOVACLR_GC_HEAP_H

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace novaclr::gc {

// Keep logical references wide at VM boundaries so high bits cannot be
// silently discarded before validating a thread snapshot, handle or write.
using Ref = std::uint64_t;
using RefSlot = std::uintptr_t;
static_assert(sizeof(RefSlot) == 4 || sizeof(RefSlot) == 8);

namespace detail {

class IdSequence final {
public:
    constexpr explicit IdSequence(RefSlot first = 1) : next_(first) {}
    Ref issue();

private:
    std::atomic<RefSlot> next_;
};

}  // namespace detail

struct ByRef {
    Ref owner;
    std::size_t offset;
};

struct Handle {
    std::uint64_t id = 0;
};

struct DependentHandle {
    std::uint64_t id = 0;
};

enum class RootKind { Static, Strong, Exception, Weak, WeakTrackResurrection, Pinned };
enum class Slice { Pending, Complete, Fallback, Rejected };
enum class PrimitiveElement : std::uint8_t {
    None, Boolean, Byte, SByte, Char, Int16, UInt16, Int32, UInt32, Int64, UInt64,
    Single, Double, IntPtr, UIntPtr
};

// Exact managed payload sizes at the most recent completed sweep. Object
// bookkeeping and host allocator overhead are not part of the managed heap.
struct SweepInfo {
    std::array<std::uint64_t, 3> before{};
    std::array<std::uint64_t, 3> after{};
    std::uint64_t promoted = 0;
    std::uint64_t committed = 0;
    std::uint64_t pinned = 0;
};

struct Stats {
    std::size_t full = 0;
    std::size_t incremental = 0;
    std::size_t fallbacks = 0;
    std::size_t retraces = 0;
    std::size_t barriers = 0;
    std::size_t weak_cleared = 0;
    std::size_t reclaimed = 0;
    std::size_t peak_frontier = 0;
    std::size_t finalizers_queued = 0;
    std::size_t finalizers_completed = 0;
    std::array<std::uint64_t, 3> generation_collections{};
    std::size_t promotions = 0;
    std::size_t remembered_scans = 0;
    // Managed payloads only, independent of the host container's bookkeeping.
    std::uint64_t allocated_bytes = 0;
    std::uint64_t survived_bytes = 0;
    SweepInfo last;
};

class Frame;
class FinalizerScope;

// Internal native-width payload layout. Mutations require exclusive execution rights.
class Heap final {
public:
    Heap() = default;
    Heap(const Heap&) = delete;
    Heap& operator=(const Heap&) = delete;

    Ref allocate(std::size_t size_bytes, std::vector<std::uint32_t> reference_offsets = {},
                 std::uint32_t pointer_bits = sizeof(RefSlot) * 8);
    Ref allocate_i32_array(std::size_t count);
    // Immutable UTF-16. Logical lengths and indices exclude the trailing
    // zero code unit. The empty string is canonical within this heap.
    Ref allocate_string(std::u16string_view units);
    bool string_length(Ref owner, std::uint32_t& out) const;
    bool read_string_unit(Ref owner, std::size_t index, char16_t& out) const;
    // Raw, zero-extended element bits. No numeric conversion, sign extension
    // or reinterpretation between arrays of equal-width element types.
    Ref allocate_primitive_array(PrimitiveElement element, std::size_t count);
    bool primitive_array_length(Ref owner, PrimitiveElement element, std::uint32_t& out) const;
    bool read_primitive_bits(Ref owner, PrimitiveElement element, std::size_t index,
                             std::uint64_t& out) const;
    bool write_primitive_bits(Ref owner, PrimitiveElement element, std::size_t index,
                              std::uint64_t bits);
    Ref allocate_ref_array(std::size_t count);
    bool i32_array_length(Ref owner, std::uint32_t& out) const;
    // A single VM byte operation may borrow a checked portion of a live
    // Int32 array. The caller must not retain it across a safepoint or call.
    bool borrow_i32_bytes(Ref owner, std::size_t offset, std::size_t size_bytes, std::uint8_t*& out) {
        auto it = objects_.find(owner);
        if (it == objects_.end() || it->second.kind != Kind::PrimitiveArray ||
            it->second.element != PrimitiveElement::Int32) return false;
        auto& bytes = it->second.bytes;
        if (offset > bytes.size() || size_bytes > bytes.size() - offset) return false;
        out = offset ? bytes.data() + offset : bytes.data();
        return true;
    }
    bool write_i32(Ref owner, std::size_t offset, std::int32_t value);
    bool read_i32(Ref owner, std::size_t offset, std::int32_t& out) const;
    bool write_ref(Ref owner, std::size_t offset, Ref value);
    bool read_ref(Ref owner, std::size_t offset, Ref& out) const;
    bool copy_refs(Ref dst, std::size_t dst_index, Ref src, std::size_t src_index,
                   std::size_t count);
    // VM checks type identity. Both object ranges must have identical relative
    // reference slots and contain them whole. Overlap follows memmove.
    bool copy_fields(ByRef dst, ByRef src, std::size_t size_bytes);

    Handle retain(Ref object, RootKind kind = RootKind::Strong);
    // Managed handles may be allocated with a null target. Static and
    // exception roots remain internal and cannot be retargeted.
    Handle allocate_handle(Ref target, RootKind kind = RootKind::Strong);
    bool set_handle_target(Handle handle, Ref target);
    bool resolve(Handle handle, Ref& out) const;
    bool release(Handle handle);
    bool set_weak_target(Handle handle, Ref target);
    // Internal read-only borrow. Ends upon target replacement or release.
    // A valid pin with no target returns nullptr and zero bytes. Empty arrays
    // have distinct non-null addresses but no readable bytes.
    // String storage includes a final two-byte zero after the logical text.
    bool pinned_bytes(Handle handle, const std::uint8_t*& data, std::size_t& size_bytes) const;
    DependentHandle retain_dependent(Ref primary, Ref secondary);
    DependentHandle allocate_dependent_handle(Ref primary, Ref secondary);
    // A primary can only be cleared. A cleared edge cannot be revived.
    bool set_dependent_target(DependentHandle handle, Ref primary);
    bool set_dependent_value(DependentHandle handle, Ref secondary);
    bool resolve_dependent(DependentHandle handle, Ref& primary, Ref& secondary) const;
    bool release_dependent(DependentHandle handle);

    // The VM supplies a bound finalizer identity. No method runs inside GC.
    bool register_finalizer(Ref object, std::uint32_t method);
    bool suppress_finalize(Ref object);
    bool reregister_finalize(Ref object);
    std::size_t pending_finalizers() const { return queued_; }

    // An explicit full collection cancels marking. During a coordinated cycle
    // cancellation requires an explicit snapshot, even if it is now empty.
    bool collect();
    bool collect(const std::vector<Ref>& extra_roots, bool all_stopped = true);
    // Explicit, nonmoving generations for small objects. Existing full and
    // incremental collections still cover the entire heap. No automatic policy.
    static constexpr std::int32_t max_generation = 2;
    bool get_generation(Ref object, std::int32_t& out) const;
    bool collection_count(std::int32_t generation, std::uint64_t& out) const;
    bool collect_generation(std::int32_t generation);
    bool collect_generation(std::int32_t generation, const std::vector<Ref>& extra_roots,
                            bool all_stopped = true);
    Slice step(std::size_t object_budget, std::size_t frontier_bytes, bool all_stopped = true);
    // Invoke inside each coordinator pause with the complete current snapshot.
    // Borrowed only until return. Disable allocation stress for this heap.
    Slice step_with_roots(std::size_t object_budget, std::size_t frontier_bytes,
                          const std::vector<Ref>& extra_roots, bool all_stopped = true);
    void set_stress(bool enabled) { stress_ = enabled; }
    bool alive(Ref object) const { return objects_.count(object) != 0; }
    std::size_t live_count() const { return objects_.size(); }
    std::size_t frame_depth() const { return depth_; }
    const Stats& stats() const { return stats_; }

private:
    friend class Frame;
    friend class FinalizerScope;
    enum class Kind { Object, PrimitiveArray, RefArray, String };
    struct Object {
        Kind kind;
        PrimitiveElement element;
        std::vector<std::uint8_t> bytes;
        std::vector<std::uint32_t> offsets;
        Object* next = nullptr;
        alignas(8) std::uint8_t empty_pin = 0;
        bool marked = false;
        bool external = false;
        bool in_snapshot = false;
        std::uint8_t generation = 0;
        bool remembered = false;
        bool pinned_at_sweep = false;
        std::uint64_t dependents = 0;
        bool accepts(std::size_t offset, bool reference) const;
    };
    struct Root {
        Ref object;
        RootKind kind;
    };
    enum class Suppressed { None, Registered, Queued, Unregistered };
    struct Finalizer {
        std::uint32_t method;
        // A single node can represent multiple calls. Registrations made
        // during a finalizer must not join the already queued batch.
        std::size_t registered = 1;
        std::size_t queued = 0;
        Suppressed suppressed = Suppressed::None;
        Ref next = 0;
    };
    struct Dependency {
        Ref primary;
        Ref secondary;
        std::uint64_t next;
    };
    Ref create(Kind kind, std::size_t size_bytes, std::vector<std::uint32_t> offsets,
               PrimitiveElement element = PrimitiveElement::None);
    Handle create_handle(Ref object, RootKind kind);
    bool accepts_target(Ref target, RootKind kind) const;
    void detach_dependency(DependentHandle handle, Dependency& edge);
    void replace(Ref old_value, Ref new_value);
    void before_ref_write(Object& owner, const std::uint8_t* field, Ref value);
    void remember_write(Object& owner, Ref target);
    void mark(Ref object, Object* owner = nullptr);
    void begin(std::int32_t through = max_generation);
    void refresh_roots(const std::vector<Ref>& roots);
    Slice advance(std::size_t object_budget, std::size_t frontier_bytes,
                  const std::vector<Ref>* roots);
    void scan();
    void clear_weak(RootKind kind);
    void trace_finalizers();
    void sweep(std::int32_t through = max_generation);
    std::unordered_map<Ref, Object> objects_;
    std::unordered_map<std::uint64_t, Root> handles_;
    std::unordered_map<Ref, Finalizer> finalizers_;
    std::unordered_map<std::uint64_t, Dependency> dependencies_;
    Ref empty_string_ = 0;
    Ref queue_head_ = 0;
    Ref running_ = 0;
    std::size_t queued_ = 0;
    std::size_t outstanding_ = 0;  // All registered and queued calls, excluding suppressions.
    Frame* top_ = nullptr;
    Object* gray_ = nullptr;
    std::size_t depth_ = 0;
    std::size_t pending_ = 0;
    std::size_t peak_ = 0;
    std::size_t external_count_ = 0;
    Stats stats_;
    bool stress_ = false;
    bool marking_ = false;
    bool dirty_ = false;
    bool coordinated_ = false;
};

// The VM may claim one job only between collections. The receiver remains
// rooted even during a nested collection. A non-started scope has object 0.
class FinalizerScope final {
public:
    explicit FinalizerScope(Heap& heap);
    ~FinalizerScope();
    FinalizerScope(const FinalizerScope&) = delete;
    FinalizerScope& operator=(const FinalizerScope&) = delete;
    Ref object() const { return object_; }
    std::uint32_t method() const { return method_; }

private:
    Heap& heap_;
    Ref object_ = 0;
    std::uint32_t method_ = 0;
};

// The heap must outlive its frames. Versioned callers supply both IDs.
class Frame final {
public:
    Frame(Heap& heap, std::size_t slot_count, std::uint64_t method_version = 1,
          std::uint64_t map_version = 1);
    Frame(const Frame&) = delete;
    Frame& operator=(const Frame&) = delete;
    ~Frame();
    bool valid() const { return heap_ != nullptr; }
    bool set(std::size_t index, Ref object);
    bool set_byref(std::size_t index, ByRef location);

private:
    friend class Heap;
    Heap* heap_ = nullptr;
    Frame* previous_ = nullptr;
    std::vector<RefSlot> slots_;
};

}  // namespace novaclr::gc
#endif
