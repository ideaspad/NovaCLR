#ifndef NOVACLR_VM_TYPED_MANAGED_ROOTS_H
#define NOVACLR_VM_TYPED_MANAGED_ROOTS_H

#include "vm/typed/root_bind.h"
#include "vm/typed/numbers.h"
#include "vm/typed/storage.h"

namespace novaclr::vm::typed {

// IDs here name descriptors in their owning execution or image. Only gc::Heap owns the
// corresponding weak and dependent edges; the descriptors never root payloads.
class ManagedRoots final {
    struct Weak {
        gc::Handle handle{};
        Kind kind = Kind::Null;
        uint32_t target_wrapper = 0; // Descriptor only. The heap decides whether it is still reachable.
        bool track = false;
        bool live = false;
    };
    struct WeakSlot {
        Weak item{};
        uint32_t descriptor = 0;
        uint32_t type_token = 0; // Zero for WeakReference, exact argument identity for WeakReference<T>.
        uint32_t next_free = 0;
        // A surviving wrapper has a generation of its own, distinct from
        // the target. A short monitor observes the wrapper's ordinary roots.
        gc::Ref wrapper = 0;
        gc::Handle monitor{};
        bool finalized = false;
        bool escaped = false; // The wrapper itself can now be observed in the heap.
    };
    struct Edge {
        gc::DependentHandle handle{};
        Kind key = Kind::Null;
        Kind value = Kind::Null;
    };
    struct Table {
        std::map<uint32_t, Edge> entries;
        bool live = false;
    };
    Storage& storage_;
    gc::Heap& heap_;
    std::vector<WeakSlot> weak_;
    uint32_t free_weak_ = 0;  // One-based slot, zero if no dead wrapper is reusable.
    // Unlike a WeakReference descriptor, an allocated GCHandle lives until
    // Free or invocation teardown, even if only its IntPtr survives a GC.
    std::map<uint32_t, Weak> weak_cookies_;
    std::vector<Edge> handles_;
    std::vector<Table> tables_;
    uint32_t edges_ = 0;
    static constexpr uint32_t limit = 65536;

    // A wrapper can die while slots on either side of it are still live.
    // Keep its table index stable and change its identity on every reuse.
    uint32_t weak_index(uint32_t descriptor) const {
        const auto index = (descriptor - 1u) % limit;
        if (!descriptor || index >= weak_.size() || weak_[index].descriptor != descriptor ||
            !weak_[index].item.handle.id) throw StorageError{3, "invalid weak descriptor"};
        return index;
    }

    gc::Ref materialize(WeakSlot& slot);

    void retire(uint32_t index) {
        auto& slot = weak_[index];
        heap_.release(slot.item.handle);
        if (slot.monitor.id) heap_.release(slot.monitor);
        const auto descriptor = slot.descriptor;
        slot = {};
        // Do not let a reused slot wrap back to a previous descriptor.
        if (descriptor <= UINT32_MAX - limit) {
            slot.descriptor = descriptor + limit;
            slot.next_free = free_weak_;
            free_weak_ = index + 1;
        }
    }

    static uint32_t id(Number value) {
        if (!value.bits) return 0;
        if ((value.kind != Kind::Object && value.kind != Kind::LinkedList &&
             value.kind != Kind::LinkedListNode && value.kind != Kind::SortedSet &&
             value.kind != Kind::SortedSetReverse && value.kind != Kind::SortedSetStringEnum &&
             !root_bind::heap_array(value.kind)) ||
            value.bits > UINT32_MAX)
            throw StorageError{5, "weak target requires a managed heap object"};
        return static_cast<uint32_t>(value.bits);
    }

    static Number result(Kind kind, gc::Ref ref) {
        if (ref > UINT32_MAX) throw StorageError{3, "invalid weak reference"};
        return {ref ? kind : Kind::Null, ref};
    }

    gc::Ref weak_id(Number value) {
        if (value.kind != Kind::WeakTarget) return id(value);
        if (!value.bits) return 0;
        if (value.bits > UINT32_MAX) throw StorageError{3, "invalid weak wrapper descriptor"};
        auto& slot = weak_[weak_index(static_cast<uint32_t>(value.bits))];
        const auto wrapper = materialize(slot);
        slot.escaped = true;
        return wrapper;
    }

    static void remember(Weak& weak, Number value) {
        weak.kind = value.kind;
        weak.target_wrapper = value.kind == Kind::WeakTarget ? static_cast<uint32_t>(value.bits) : 0;
    }

    void allocate(Weak& weak, Number value, bool track) {
        const auto kind = track ? gc::RootKind::WeakTrackResurrection : gc::RootKind::Weak;
        weak.handle = heap_.allocate_handle(weak_id(value), kind);
        if (!weak.handle.id) throw StorageError{7, "weak root unavailable"};
        remember(weak, value);
        weak.track = track;
    }

    Number read(const Weak& weak) const {
        gc::Ref ref{};
        if (!heap_.resolve(weak.handle, ref)) throw StorageError{3, "invalid weak handle"};
        if (ref && weak.kind == Kind::WeakTarget) {
            if (weak_[weak_index(weak.target_wrapper)].wrapper != ref)
                throw StorageError{3, "invalid weak wrapper observation"};
            return {Kind::WeakTarget, weak.target_wrapper};
        }
        return result(weak.kind, ref);
    }

    void replace(Weak& weak, Number value) {
        if (!heap_.set_weak_target(weak.handle, weak_id(value))) throw StorageError{3, "invalid weak assignment"};
        remember(weak, value);
    }

    void allocate(Edge& edge, Number key, Number value) {
        if (edges_ >= limit) throw StorageError{7, "dependent edge limit"};
        edge.handle = heap_.allocate_dependent_handle(id(key), id(value));
        if (!edge.handle.id) throw StorageError{7, "dependent root unavailable"};
        edge.key = key.kind;
        edge.value = value.kind;
        ++edges_;
    }

    void release(Edge& edge) {
        if (edge.handle.id) {
            heap_.release_dependent(edge.handle);
            edge = {};
            --edges_;
        }
    }

    void replace(Edge& edge, Number value) {
        if (!heap_.set_dependent_value(edge.handle, id(value)))
            throw StorageError{3, "invalid dependent value"};
        edge.value = value.kind;
    }

    void clear(Table& table) {
        for (auto& item : table.entries) release(item.second);
        table.entries.clear();
    }

    Edge& lookup(uint32_t handle) {
        if (!handle) throw StorageError{6, "System.InvalidOperationException"};
        auto& edge = handles_.at(handle - 1);
        if (!edge.handle.id) throw StorageError{5, "released dependent handle"};
        return edge;
    }

    Number read(const Edge& edge, bool primary) const {
        gc::Ref key{}, value{};
        if (!heap_.resolve_dependent(edge.handle, key, value))
            throw StorageError{3, "invalid dependent handle"};
        return primary ? result(edge.key, key) : result(edge.value, value);
    }

public:
    explicit ManagedRoots(Storage& storage) : storage_(storage), heap_(storage.heap_) {}
    ManagedRoots(const ManagedRoots&) = delete;
    ManagedRoots& operator=(const ManagedRoots&) = delete;
    ~ManagedRoots() {
        for (const auto& slot : weak_) {
            if (slot.item.handle.id) heap_.release(slot.item.handle);
            if (slot.monitor.id) heap_.release(slot.monitor);
        }
        for (const auto& entry : weak_cookies_) heap_.release(entry.second.handle);
        for (auto& handle : handles_) release(handle);
        for (auto& table : tables_) clear(table);
    }

    // Table wrappers may also occur in image statics. Drop registrations
    // before marking when no live slot names the wrapper. A DependentHandle is
    // explicitly owned until Dispose (or invocation teardown).
    void retain(Kind kind, uint32_t handle) {
        if (kind == Kind::WeakTable) tables_.at(handle - 1).live = true;
        else weak_[weak_index(handle)].item.live = true;
    }
    // A local wrapper can have survived a collection without ever escaping
    // through a field. Static aliases and normal GCHandles survive this call.
    template<class Statics>
    void end_invocation(const Statics& statics, const Statics* strong = nullptr) noexcept {
        if (weak_.empty()) return;
        // A failed root walk can leave temporary frame marks behind.
        for (auto& slot : weak_) slot.item.live = false;
        const auto mark = [&](const Statics& roots) {
            for (const auto& entry : roots) {
                const auto& value = entry.second;
                if (value.kind != Kind::WeakTarget || !value.bits) continue;
                const auto index = (value.bits - 1u) % limit;
                if (index < weak_.size() && weak_[index].descriptor == value.bits)
                    weak_[index].item.live = true;
            }
        };
        mark(statics);
        if (strong) mark(*strong);
        for (uint32_t index = 0; index < weak_.size(); ++index) {
            auto& slot = weak_[index];
            if (!slot.escaped && !slot.item.live && slot.item.handle.id) retire(index);
            slot.item.live = false;
        }
    }

    void before_collect(std::vector<gc::Ref>* roots = nullptr) {
        for (uint32_t index = 0; index < weak_.size(); ++index) {
            auto& slot = weak_[index];
            if (slot.item.live) {
                // A local or static can be promoted before its first field
                // store. Trace only the wrapper, never its weak target.
                if (roots) roots->push_back(materialize(slot));
                else if (slot.wrapper) throw StorageError{3, "missing weak wrapper root snapshot"};
            } else if (!slot.escaped && slot.item.handle.id) {
                retire(index);
            }
            slot.item.live = false;
        }
        // Preserve every reachable descriptor's index. Reclaim a trailing
        // run of unreachable tables even if the image lives for many calls.
        while (!tables_.empty() && !tables_.back().live) {
            clear(tables_.back());
            tables_.pop_back();
        }
        for (auto& table : tables_) {
            if (!table.live) clear(table);
            table.live = false;
        }
    }
    void after_collect() {
        for (uint32_t index = 0; index < weak_.size(); ++index) {
            auto& slot = weak_[index];
            if (!slot.wrapper) continue;
            if (!heap_.alive(slot.wrapper)) {
                retire(index);
                continue;
            }
            if (slot.finalized) continue;
            gc::Ref ordinary = 0;
            if (!heap_.resolve(slot.monitor, ordinary))
                throw StorageError{3, "invalid weak wrapper monitor"};
            // A wrapper reachable only through newly queued finalizers
            // survives as an object, but its target handle is already spent.
            // Keep tracking mode and identity for resurrection observers.
            if (!ordinary) {
                replace(slot.item, {Kind::Null, 0});
                slot.finalized = true;
            }
        }
        for (auto& table : tables_) {
            auto& entries = table.entries;
            for (auto it = entries.begin(); it != entries.end();) {
                if (read(it->second, true).bits) ++it;
                else {
                    release(it->second);
                    it = entries.erase(it);
                }
            }
        }
    }

    uint32_t create_dependent(Number key, Number value) {
        if (handles_.size() >= limit) throw StorageError{7, "dependent handle limit"};
        handles_.emplace_back();
        allocate(handles_.back(), key, value);
        return static_cast<uint32_t>(handles_.size());
    }
    void dispose(uint32_t handle) {
        if (handle) release(lookup(handle));
    }
    Number get(uint32_t handle, bool primary) { return read(lookup(handle), primary); }
    void set(uint32_t handle, bool primary, Number value) {
        auto& edge = lookup(handle);
        if (!primary) return replace(edge, value);
        if (value.bits || !heap_.set_dependent_target(edge.handle, 0))
            throw StorageError{6, "System.InvalidOperationException"};
    }

    uint32_t create_weak(Number value, bool track, Type owner = root_bind::untyped) {
        if (owner.kind != Kind::WeakTarget || !root_bind::reference(owner))
            throw StorageError{3, "invalid weak wrapper type"};
        if (free_weak_) {
            auto& slot = weak_[free_weak_ - 1];
            // Leave the free list intact if the target is invalid or allocation fails.
            allocate(slot.item, value, track);
            free_weak_ = slot.next_free;
            slot.next_free = 0;
            slot.type_token = owner.token;
            return slot.descriptor;
        }
        if (weak_.size() >= limit) throw StorageError{7, "weak reference limit"};
        weak_.emplace_back();
        try {
            allocate(weak_.back().item, value, track);
        } catch (...) {
            weak_.pop_back();
            throw;
        }
        weak_.back().descriptor = static_cast<uint32_t>(weak_.size());
        weak_.back().type_token = owner.token;
        return weak_.back().descriptor;
    }
    // Trace the wrapper itself through a conditional owner, never its target.
    gc::Ref wrapper_edge(uint32_t descriptor) {
        return weak_id({Kind::WeakTarget, descriptor});
    }
    Type wrapper_type(uint32_t descriptor) const {
        return {Kind::WeakTarget, weak_[weak_index(descriptor)].type_token};
    }
    bool tracks(uint32_t handle) const { return weak_[weak_index(handle)].item.track; }
    uint64_t tagged_handle(uint32_t handle) const {
        const auto& slot = weak_[weak_index(handle)];
        const uint64_t tag = slot.item.track ? 1ull : 0ull;
        return slot.finalized ? tag : ((static_cast<uint64_t>(handle) << 2) | tag);
    }
    void rollback_weak(uint32_t handle) {
        const auto index = weak_index(handle);
        if (!weak_[index].escaped) retire(index);
    }
    Number target(uint32_t handle) const { return read(weak_[weak_index(handle)].item); }
    void retarget(uint32_t handle, Number value) {
        auto& slot = weak_[weak_index(handle)];
        if (slot.finalized) throw StorageError{6, "System.InvalidOperationException"};
        replace(slot.item, value);
    }
    int32_t wrapper_generation(uint32_t descriptor) const {
        if (!descriptor) throw StorageError{6, "System.ArgumentNullException"};
        const auto wrapper = weak_[weak_index(descriptor)].wrapper;
        // The VM materializes every live wrapper before its first eligible
        // promotion. Until then it is in generation zero. Reads allocate nothing.
        int32_t age = 0;
        if (wrapper && !heap_.get_generation(wrapper, age)) throw StorageError{3, "invalid weak wrapper"};
        return age;
    }
    void write_field(Storage& storage, uint32_t owner, uint32_t field, uint32_t descriptor);
    void write_element(uint32_t array, int32_t index, uint32_t descriptor);

    void create_weak_cookie(uint32_t cookie, Number value, bool track) {
        if (weak_cookies_.size() >= limit) throw StorageError{7, "weak handle limit"};
        auto item = weak_cookies_.try_emplace(cookie);
        if (!item.second) throw StorageError{3, "duplicate weak handle"};
        try {
            allocate(item.first->second, value, track);
        } catch (...) {
            weak_cookies_.erase(item.first);
            throw;
        }
    }
    bool has_weak_cookie(uint32_t cookie) const { return weak_cookies_.count(cookie) != 0; }
    Number weak_cookie_target(uint32_t cookie) const { return read(weak_cookies_.at(cookie)); }
    void set_weak_cookie(uint32_t cookie, Number value) { replace(weak_cookies_.at(cookie), value); }
    void free_weak_cookie(uint32_t cookie) {
        if (!heap_.release(weak_cookies_.at(cookie).handle)) throw StorageError{3, "invalid weak release"};
        weak_cookies_.erase(cookie);
    }

    uint32_t create_table() {
        if (tables_.size() >= limit) throw StorageError{7, "weak table limit"};
        tables_.emplace_back();
        return static_cast<uint32_t>(tables_.size());
    }
    void clear(uint32_t handle) { clear(tables_.at(handle - 1)); }

    // Keys are VM object identities. A stored null value still counts as a hit.
    bool find(uint32_t handle, Number key, Number& value, bool remove) {
        const auto ref = id(key);
        if (!ref) throw StorageError{6, "System.ArgumentNullException"};
        auto& entries = tables_.at(handle - 1).entries;
        const auto it = entries.find(ref);
        if (it == entries.end()) {
            value = {Kind::Null, 0};
            return false;
        }
        value = read(it->second, false);
        if (remove) {
            release(it->second);
            entries.erase(it);
        }
        return true;
    }

    bool add(uint32_t handle, Number key, Number value, bool update) {
        const auto ref = id(key);
        if (!ref) throw StorageError{6, "System.ArgumentNullException"};
        auto& entries = tables_.at(handle - 1).entries;
        const auto item = entries.try_emplace(ref);
        if (item.second) {
            // A persistent table must not expose a half-constructed edge if
            // allocation fails or the VM cannot represent the value.
            try {
                allocate(item.first->second, key, value);
            } catch (...) {
                entries.erase(item.first);
                throw;
            }
        } else if (update) {
            replace(item.first->second, value);
        }
        return item.second;
    }
};

}  // namespace novaclr::vm::typed

#endif
