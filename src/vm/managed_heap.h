#ifndef NOVACLR_VM_MANAGED_HEAP_H
#define NOVACLR_VM_MANAGED_HEAP_H

#include "gc/precise_heap.h"
#include "types/delegate_target.h"
#include "types/delegate_targets.h"
#include "types/layout_table.h"
#include "vm/literal_pool.h"
#include "vm/monitor_state.h"
#include "vm/resource_windows.h"

#include <cstddef>
#include <cstdint>
#include <set>
#include <unordered_map>

namespace novaclr::vm {

class ManagedValues;
class StaticState;

// Matches System.Runtime.InteropServices.GCHandleType. Pinned is always rejected.
enum class GcHandleKind : std::int32_t {
    Weak = 0,
    WeakTrackResurrection = 1,
    Normal = 2,
    Pinned = 3,
};

// One sealed scope. Instances and layouts outlive this service. Closed
// descriptors stay resident independently of all executable code caches.
class ManagedHeap {
public:
    ManagedHeap(types::InstantiationTable& instances, types::LayoutTable& layouts,
                std::uint64_t heap_bytes = 16u << 20, std::uint32_t object_limit = 65536);
    ManagedHeap(const ManagedHeap&) = delete;
    ManagedHeap& operator=(const ManagedHeap&) = delete;

    types::InstantiationTable& instances() noexcept { return instances_; }
    types::LayoutTable& layouts() noexcept { return layouts_; }
    gc::PreciseHeap& heap() noexcept { return heap_; }
    const gc::PreciseHeap& heap() const noexcept { return heap_; }
    MonitorState& monitors() noexcept { return monitors_; }
    ResourceWindows& resources() noexcept { return resources_; }
    const MonitorState& monitors() const noexcept { return monitors_; }

    // For SZ arrays pass the actual closed array type, not its element.
    // Value types here denote a box. The VM checks initialization obligations
    // and protects the result in a frame slot before the next stop.
    const gc::HeapType& descriptor(types::TypeId type);
    gc::ObjectRef allocate(types::TypeId type, std::uint32_t length = 0, bool track_receiver = true);
    const std::set<types::TypeId>& known_receivers() const noexcept { return known_receivers_; }
    // Internal opt-in finalization path (ADR-0032 / DESIGN-036). Default
    // descriptor() and allocate() keep rejecting finalizable classes. The
    // caller must prepare the closed override and own an independent executor.
    // Registration precedes .ctor entry and survives a constructor throw.
    types::MethodId finalizer_method(types::TypeId type, bool allow_framework = false);
    bool finalizable_pressure(types::TypeId type, types::MethodId approved, bool allow_framework = false);
    gc::ObjectRef allocate_finalizable(types::TypeId type, types::MethodId approved,
                                       bool allow_framework = false);
    void require_finalizable_clone_source(gc::ObjectRef source) const;
    // Fresh zeroed shell with an independent registration, hash and monitor.
    gc::ObjectRef allocate_finalizable_clone_shell(gc::ObjectRef source, types::MethodId approved);
    // Shallow payload copy with GC write barriers and independent registration.
    gc::ObjectRef clone_finalizable(gc::ObjectRef source, types::MethodId approved);
    // Check receiver class hierarchy for a failed precise .cctor without
    // triggering or re-running any initializer.
    bool skip_failed_initializer(gc::FinalizerWork work, const StaticState& state);
    // Validate before pressure collection, then recheck the rooted source
    // when allocating. The caller publishes the fresh shell before polling.
    void require_clone_source(gc::ObjectRef source) const;
    gc::ObjectRef allocate_clone_shell(gc::ObjectRef source);
    // The original managed body owns the copy. Its two raw views must
    // describe distinct resident objects with identical payload extents.
    void require_clone_pair(gc::ObjectRef source, gc::ObjectRef destination,
                            bool allow_finalizable = false) const;

    // Scoped weak and dependent handle operations. Every non-null target must
    // belong to this ManagedHeap's resident descriptors and be published.
    gc::WeakHandle make_weak(gc::WeakKind kind, gc::ObjectRef primary, gc::ObjectRef secondary = {});
    gc::WeakKind weak_kind(gc::WeakHandle handle) const;
    gc::WeakTargets weak_targets(gc::WeakHandle handle) const;
    gc::WeakTargets weak_targets(gc::WeakHandle handle, gc::WeakKind expected) const;
    void set_weak_target(gc::WeakHandle handle, gc::ObjectRef value);
    void set_weak_target(gc::WeakHandle handle, gc::WeakKind expected, gc::ObjectRef value);
    gc::ObjectRef compare_exchange_weak_target(gc::WeakHandle handle, gc::ObjectRef value,
                                               gc::ObjectRef comparand);
    gc::ObjectRef compare_exchange_weak_target(gc::WeakHandle handle, gc::WeakKind expected,
                                               gc::ObjectRef value, gc::ObjectRef comparand);
    void set_dependent_value(gc::WeakHandle handle, gc::ObjectRef value);
    void clear_dependent_target(gc::WeakHandle handle);
    void release_weak(gc::WeakHandle handle);
    void release_weak(gc::WeakHandle handle, gc::WeakKind expected);

    // Opaque low-tag-preserving lifetime handles (ADR-0032 / DESIGN-036).
    // Every handle is (serial << 2) with serial >= 1 (low 2 tag bits zero,
    // positive 64-bit value, never reused across frees or scopes).
    std::uint64_t alloc_dependent_handle(gc::ObjectRef target, gc::ObjectRef dependent);
    gc::ObjectRef dependent_handle_target(std::uint64_t handle) const;
    gc::ObjectRef dependent_handle_value(std::uint64_t handle) const;
    gc::WeakTargets dependent_handle_targets(std::uint64_t handle) const;
    void set_dependent_handle_value(std::uint64_t handle, gc::ObjectRef dependent);
    void clear_dependent_handle_target(std::uint64_t handle);
    void free_dependent_handle(std::uint64_t handle);

    std::uint64_t alloc_gc_handle(gc::ObjectRef value, GcHandleKind kind);
    void free_gc_handle(std::uint64_t handle);
    gc::ObjectRef gc_handle_target(std::uint64_t handle) const;
    void check_gc_handle(std::uint64_t handle) const;
    void set_gc_handle_target(std::uint64_t handle, gc::ObjectRef value);
    gc::ObjectRef compare_exchange_gc_handle_target(std::uint64_t handle, gc::ObjectRef value,
                                                    gc::ObjectRef comparand);
    std::uint32_t lifetime_handle_count() const noexcept {
        return static_cast<std::uint32_t>(lifetime_handles_.size());
    }
    bool has_finalizable_descriptors() const noexcept { return has_finalizable_descriptors_; }
    bool has_lifetime_state() const noexcept {
        return has_finalizable_descriptors_ || has_lifetime_handles_;
    }
    types::TypeId type_id(gc::ObjectRef object) const;
    const types::DelegateLayout& delegate_layout(types::TypeId owner);
    const types::DelegateTargets& delegate_targets() const noexcept { return delegate_targets_; }
    const types::DelegateTargets& function_targets() const noexcept { return function_targets_; }
    void record_function(types::TypeId signature, types::MethodId target);

    gc::ObjectRef allocate_string(types::TypeId type, Bytes utf16_le);
    // Nonempty, non-interned String.Ctor result. The caller roots the result
    // before polling and freezes it once at the verified constructor return.
    bool string_pressure(std::uint32_t length);
    gc::ObjectRef begin_string(std::uint32_t length);
    void finish_string(gc::ObjectRef owner);
    void finish_zero_string(gc::ObjectRef owner);

    // The pair (0, 0) denotes String.Empty. Ordinary #US tokens are nonzero.
    bool literal_pressure(std::uint32_t image, std::uint32_t token);
    gc::ObjectRef literal(std::uint32_t image, std::uint32_t token);
    gc::ObjectRef empty_string();

    // One GC-rooted RuntimeType (and optional RuntimeTypeCache mirror) per represented identity.
    bool has_runtime_type(types::TypeId represented) const;
    gc::ObjectRef runtime_type(types::TypeId represented);
    bool has_runtime_type_cache(types::TypeId represented) const;
    gc::ObjectRef runtime_type_cache(gc::ObjectRef runtime_type, types::TypeId cache_type,
                                     types::FieldId runtime_type_field,
                                     types::FieldId is_global_field);

    // Scope-local identities. A RuntimeAssembly object is canonical per image.
    types::TypeId runtime_assembly_type();
    gc::ObjectRef runtime_assembly(std::uint32_t image);
    std::uint32_t assembly_image(gc::ObjectRef assembly);
    std::uint32_t type_image(types::TypeId represented) const;
    types::TypeId represented_type(gc::ObjectRef runtime_type) const;
    std::uint32_t represented_image(gc::ObjectRef runtime_type) const;
    bool has_runtime_assembly(std::uint32_t image) const;

    // Exclusive context owner. Reserve before executing managed code so
    // returning a result or unhandled exception never allocates a root.
    // Unpublished reservations consume capacity but are not references.
    std::uint64_t host_reserve();
    bool host_publish(std::uint64_t handle, gc::ObjectRef value) noexcept;
    gc::ObjectRef host_read(std::uint64_t handle) const;
    void host_release(std::uint64_t handle);
    std::uint32_t host_count() const noexcept {
        return static_cast<std::uint32_t>(host_roots_.size());
    }

    // The caller supplies stack, static and independent registration roots
    // at a complete stop. Full fallback may replay the same enumeration.
    template<class Enumerate>
    gc::CollectionStats collect_from(Enumerate enumerate, gc::CollectionPhase phase) {
        if (collecting_) throw Failure{Error::InternalError, "Nested managed heap collection"};
        struct Stop {
            bool& active;
            ~Stop() { active = false; }
        } stop{collecting_};
        collecting_ = true;
        const auto stats = heap_.collect_from([&](auto visit) {
            enumerate(visit);
            for (const auto& root : host_roots_) {
                if (root.second.address) visit(root.second);
            }
            literals_.visit_roots(visit);
            for (const auto& entry : runtime_assemblies_) {
                visit(entry.second);
            }
            for (const auto& entry : runtime_types_) {
                visit(entry.second);
            }
            for (const auto& entry : runtime_type_caches_) {
                visit(entry.second);
            }
            for (const auto& entry : lifetime_handles_) {
                if (entry.second.kind == LifetimeHandleKind::GcNormal && entry.second.strong.address) {
                    visit(entry.second.strong);
                }
            }
            monitors_.visit_roots(visit);
        }, phase);
        if (phase != gc::CollectionPhase::Begin) {
            // Weak stream metadata must retire only after a completed sweep.
            resources_.sweep();
        }
        return stats;
    }

    // One stopped execution. ManagedValues includes direct CallStack roots.
    // The caller also publishes all active exception and service temporaries.
    gc::CollectionStats collect(const StaticState& statics, const ManagedValues& values,
                                const gc::ObjectRef* extra = nullptr, std::size_t count = 0,
                                gc::CollectionPhase phase = gc::CollectionPhase::Full);

private:
    friend void initialize_delegate(ManagedHeap&, gc::ObjectRef, gc::ObjectRef, types::MethodId);
    enum class LifetimeHandleKind { Dependent, GcWeakShort, GcWeakLong, GcNormal };
    struct LifetimeHandleEntry {
        LifetimeHandleKind kind = LifetimeHandleKind::Dependent;
        gc::WeakHandle weak{};
        gc::ObjectRef strong{};
    };
    const gc::HeapType& finalizable_descriptor(types::TypeId type, types::MethodId approved,
                                               bool allow_framework = false);
    void check_receiver_capacity(types::TypeId type) const;
    void record_receiver(types::TypeId type);
    void check_weak_target(gc::ObjectRef target) const;
    std::unordered_map<std::uint64_t, LifetimeHandleEntry>::iterator
    require_lifetime_handle(std::uint64_t handle, bool dependent);
    std::unordered_map<std::uint64_t, LifetimeHandleEntry>::const_iterator
    require_lifetime_handle(std::uint64_t handle, bool dependent) const;
    types::InstantiationTable& instances_;
    types::LayoutTable& layouts_;
    std::unordered_map<types::TypeId, gc::HeapType> descriptors_;
    std::unordered_map<types::TypeId, types::DelegateLayout> delegates_;
    types::DelegateTargets delegate_targets_;
    std::uint32_t delegate_pairs_ = 0;
    types::DelegateTargets function_targets_;
    std::uint32_t function_pairs_ = 0;
    std::set<types::TypeId> known_receivers_;
    gc::PreciseHeap heap_;
    MonitorState monitors_{heap_};
    ResourceWindows resources_{*this};
    LiteralPool literals_;
    std::unordered_map<types::TypeId, gc::ObjectRef> runtime_types_;
    std::unordered_map<types::TypeId, gc::ObjectRef> runtime_type_caches_;
    std::unordered_map<std::uint32_t, gc::ObjectRef> runtime_assemblies_;
    std::unordered_map<std::uint64_t, gc::ObjectRef> host_roots_;
    std::unordered_map<std::uint64_t, LifetimeHandleEntry> lifetime_handles_;
    bool has_finalizable_descriptors_ = false;
    bool has_lifetime_handles_ = false;
    bool collecting_ = false;
};

}  // namespace novaclr::vm

#endif
