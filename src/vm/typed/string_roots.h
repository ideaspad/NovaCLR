#ifndef NOVACLR_VM_TYPED_STRING_ROOTS_H
#define NOVACLR_VM_TYPED_STRING_ROOTS_H

#include "vm/typed/linked_sorted_set.h"
#include "vm/typed/storage.h"
#include "vm/typed/strings.h"

#include <cstdint>
#include <map>
#include <set>
#include <utility>
#include <vector>

namespace novaclr::vm::typed {

// A StringPool ID can collide with any heap ID. As with a delegate, only
// weak observation requires an identity on the managed heap. Neither lookup
// table owns a root. Weak.Target always returns the original pool value.
class StringRoots final {
public:
    StringRoots(Storage& storage, StringPool& strings) : storage_(storage), strings_(strings) {}

    static bool interned(const StringPool& strings, uint32_t id) {
        const auto found = strings.interned_.find(strings.text(id));
        return found != strings.interned_.end() && found->second == id;
    }

    static uint32_t project(StringPool& strings, const std::u16string& value) {
        // A noncanonical empty string also needs its own identity.
        strings.check_length(value.size());
        return strings.publish(value);
    }

    uint32_t observe(uint32_t id) {
        if (const auto existing = identity(id)) return existing;
        if (identities_.size() >= 65536) throw StorageError{7, "observed string limit"};
        (void)strings_.text(id);
        const auto object = storage_.object(0);
        const auto inserted = identities_.emplace(id, object);
        try {
            if (!values_.emplace(object, id).second)
                throw StorageError{3, "duplicate observed string identity"};
        } catch (...) {
            identities_.erase(inserted.first);
            throw;
        }
        return object;
    }

    uint32_t identity(uint32_t id) const {
        const auto found = identities_.find(id);
        return found == identities_.end() ? 0 : found->second;
    }

    uint32_t value(uint32_t object) const {
        const auto found = values_.find(object);
        return found == values_.end() ? 0 : found->second;
    }

    bool empty() const { return identities_.empty(); }

    void append(uint32_t id, std::vector<gc::Ref>& roots) const {
        if (const auto object = identity(id)) roots.push_back(object);
    }

    void append_array(uint32_t array, std::vector<gc::Ref>& roots) const {
        for (const auto id : strings_.array(array)) append(id, roots);
    }

    // Use the same string-bearing slots when observing a reachable peer
    // object and when creating dependent edges for this image's own GC.
    template<class Visit>
    void visit_strings(uint32_t owner, Visit visit) const {
        const auto array = storage_.array_strings_.find(owner);
        if (array != storage_.array_strings_.end()) {
            for (const auto id : array->second) if (id) visit(id);
            return;
        }
        const auto object = storage_.objects_.find(owner);
        if (object != storage_.objects_.end()) visit_fields(owner, object->second, visit);
    }

    void collect(std::vector<gc::Ref> roots, int32_t generation, const Delegates& delegates,
                 const std::vector<DelegateDependency>& subscriptions) {
        if (empty()) {
            storage_.collect(std::move(roots), generation, &delegates, subscriptions);
            return;
        }
        for (const auto& item : identities_) {
            if (interned(strings_, item.first)) roots.push_back(item.second);
        }

        // Edges from a heap object must be conditional on that object's
        // reachability. A cycle containing the final string owner is garbage.
        struct Edges {
            gc::Heap& heap;
            std::vector<gc::DependentHandle> handles;
            ~Edges() {
                for (auto it = handles.rbegin(); it != handles.rend(); ++it)
                    if (it->id) heap.release_dependent(*it);
            }
        } edges{storage_.heap_, {}};
        const auto link = [&](uint32_t owner, uint32_t id) {
            if (!id) return;
            const auto target = identity(id);
            if (!target) return;
            if (edges.handles.size() >= 262144) throw StorageError{7, "string field edge limit"};
            edges.handles.emplace_back();
            edges.handles.back() = edges.heap.retain_dependent(owner, target);
            if (!edges.handles.back().id) throw StorageError{3, "invalid string field target"};
        };
        for (const auto& array : storage_.array_strings_) {
            for (const auto id : array.second) link(array.first, id);
        }
        for (const auto& object : storage_.objects_) {
            visit_fields(object.first, object.second, [&](uint32_t id) { link(object.first, id); });
        }
        storage_.collect(std::move(roots), generation, &delegates, subscriptions);
        for (auto it = values_.begin(); it != values_.end();) {
            if (storage_.alive(it->first)) {
                ++it;
            } else {
                identities_.erase(it->second);
                it = values_.erase(it);
            }
        }
    }

private:
    template<class Visit>
    void visit_fields(uint32_t owner, uint32_t type, Visit visit) const {
        if (type == 0xa6000004u) {
            int32_t raw = 0;
            if (storage_.heap_.read_i32(owner, 3 * sizeof(gc::RefSlot), raw) && raw)
                visit(static_cast<uint32_t>(raw));
            return;
        }
        if (type == sorted_node_string_tag) {
            if (const auto id = SortedSetStorage::read_node_item_for_roots(storage_, owner)) visit(id);
            return;
        }
        if (type == sorted_subset_string_tag) {
            if (const auto lo = SortedSetStorage::read_sub_min_for_roots(storage_, owner)) visit(lo);
            if (const auto hi = SortedSetStorage::read_sub_max_for_roots(storage_, owner)) visit(hi);
            return;
        }
        if (type == sorted_rev_string_tag) {
            if (const auto id = SortedSetStorage::read_rev_current_for_roots(storage_, owner)) visit(id);
            return;
        }
        const auto layout = storage_.layouts_.find(type);
        if (layout == storage_.layouts_.end()) return;
        for (const auto& slot : layout->second.slots) {
            const auto member = slot.second.type;
            if (member == Type{Kind::String}) {
                if (const auto id = storage_.read(owner, slot.first)) visit(id);
            } else if (member == Type{Kind::Object} && storage_.fields_.at(slot.first).owner_instance) {
                const auto item = storage_.object_field(owner, slot.first);
                if (item.kind == Kind::String && item.bits) visit(item.bits);
            } else if (member == Type{Kind::StringArray}) {
                const auto array = storage_.read(owner, slot.first);
                if (array) {
                    for (const auto id : strings_.array(array)) if (id) visit(id);
                }
            }
        }
    }

    Storage& storage_;
    StringPool& strings_;
    std::map<uint32_t, uint32_t> identities_;
    std::map<uint32_t, uint32_t> values_;
};

}  // namespace novaclr::vm::typed

#endif
