#ifndef NOVACLR_VM_TYPED_ARRAY_HANDLE_STORE_H
#define NOVACLR_VM_TYPED_ARRAY_HANDLE_STORE_H

#include "vm/typed/array_handle.h"
#include "vm/typed/finalization.h"
#include "vm/typed/storage.h"

namespace novaclr::vm::typed {

// The cookie table owns heap roots, not managed references. A weak target
// cleared by the heap remains observable as null until the handle is freed.
class ArrayHandles final {
public:
    explicit ArrayHandles(Storage& storage) : heap_(storage.heap_) {}
    ArrayHandles(const ArrayHandles&) = delete;
    ArrayHandles& operator=(const ArrayHandles&) = delete;
    ~ArrayHandles() {
        for (const auto& entry : slots_) heap_.release(entry.second.root);
    }

    uint32_t allocate(Type owner, uint32_t target, bool track) {
        if (slots_.size() >= 65536) throw StorageError{7, "array handle limit"};
        const auto mode = owner == array_handle::strong ? gc::RootKind::Strong :
                          owner == array_handle::pinned ? gc::RootKind::Pinned :
                          track ? gc::RootKind::WeakTrackResurrection : gc::RootKind::Weak;
        const auto cookie = new_gc_handle_id();
        if (!cookie) throw StorageError{7, "GC handle identity budget"};
        auto& slot = slots_.emplace(cookie, Entry{owner, {}}).first->second;
        slot.root = heap_.allocate_handle(target, mode);
        if (!slot.root.id) {
            slots_.erase(cookie);
            throw StorageError{7, "array handle root unavailable"};
        }
        return cookie;
    }

    gc::Handle lookup(Type owner, uint64_t token) const {
        if (!token) throw StorageError{6, "System.InvalidOperationException"};
        const auto it = slots_.find(static_cast<uint32_t>(token));
        if (token > UINT32_MAX || it == slots_.end() || it->second.owner != owner)
            throw StorageError{5, "stale or foreign array handle"};
        return it->second.root;
    }

    uint32_t target(Type owner, uint32_t id) const {
        gc::Ref value{};
        if (!heap_.resolve(lookup(owner, id), value) || value > UINT32_MAX)
            throw StorageError{3, "invalid array handle target"};
        return static_cast<uint32_t>(value);
    }

    void set(Type owner, uint32_t id, uint32_t value) {
        if (!heap_.set_handle_target(lookup(owner, id), value))
            throw StorageError{3, "invalid array handle assignment"};
    }

    void release(Type owner, uint32_t id) {
        if (!id) return;
        if (!heap_.release(lookup(owner, id))) throw StorageError{3, "invalid array handle release"};
        slots_.erase(id);
    }

private:
    struct Entry { Type owner; gc::Handle root; };
    gc::Heap& heap_;
    std::map<uint32_t, Entry> slots_;
};

}  // namespace novaclr::vm::typed

#endif
