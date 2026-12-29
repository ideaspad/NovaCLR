#ifndef NOVACLR_VM_TYPED_STRUCT_ARRAY_BOXES_H
#define NOVACLR_VM_TYPED_STRUCT_ARRAY_BOXES_H

#include "vm/typed/static_struct_roots.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <set>
#include <vector>

namespace novaclr::vm::typed {

// Heap handles and mutable ValuePool records are distinct identities. Only
// the same image's committed static object arrays can restore a previous
// handle, and the current execution always assigns the actual record ID.
class StructArrayBoxes final {
public:
    StructArrayBoxes(Storage& storage, ValuePool& pool, StaticStructRoots::Invocation* retained = nullptr)
        : storage_(storage), pool_(pool), retained_(retained) {}
    StructArrayBoxes(const StructArrayBoxes&) = delete;
    StructArrayBoxes& operator=(const StructArrayBoxes&) = delete;

    uint32_t wrap(uint32_t record) {
        if (!std::binary_search(pool_.boxes_.begin(), pool_.boxes_.end(), record))
            throw StorageError{3, "expected boxed value record"};
        const auto found = handles_.find(record);
        if (found != handles_.end() && storage_.alive(found->second)) return found->second;
        pool_.charge(160);
        auto handle = retained_ ? retained_->attached_handle(record) : 0;
        if (!handle || !storage_.alive(handle)) handle = storage_.new_struct_box_handle();
        else if (!local() || storage_.type(handle) != boxed_kind_tag(Kind::BoxedStruct))
            throw StorageError{5, "foreign struct box handle"};
        records_.emplace(handle, record);
        handles_[record] = handle;
        return handle;
    }

    uint32_t resolve(uint32_t handle) {
        if (storage_.type(handle) != boxed_kind_tag(Kind::BoxedStruct)) return 0;
        const auto found = records_.find(handle);
        if (found != records_.end()) return found->second;
        const auto record = retained_ && local() ? retained_->load_handle(handle) : 0;
        if (!record) throw StorageError{5, "foreign struct box handle"};
        pool_.charge(160);
        records_.emplace(handle, record);
        handles_[record] = handle;
        return record;
    }

    // A temporary object[] can contain invocation-local box layouts.
    // Reject a direct escape before mutating an existing static element or
    // replacing a static array with a populated local vector.
    template<class Statics>
    void check_element(const Statics& statics, uint32_t array, uint32_t record) const {
        if (persistent(record)) return;
        for (const auto& field : statics) {
            if (field.first >> 24 == 4 && field.second.kind == Kind::ObjectArray && field.second.bits == array)
                throw StorageError{5, "unsupported static box element layout"};
        }
    }

    void check_vector(uint32_t array) const {
        if (records_.empty() || !storage_.local_object_vector(array) || storage_.type(array)) return;
        storage_.visit_references(array, [&](uint32_t handle) {
            const auto found = records_.find(handle);
            if (found != records_.end() && !persistent(found->second))
                throw StorageError{5, "unsupported static box element layout"};
        });
    }

    // Bounds and element identities have already been validated by the
    // selected CoreLib graph. Project the source from the original contents,
    // including for an overlapping Array.Copy within a single vector.
    template<class Statics>
    bool prepare_copy(const Statics& statics, bool boxing, uint32_t source, int32_t first,
                      uint32_t destination, int32_t last, int32_t count) {
        if (!retained_ || !local() || !count || !storage_.local_object_vector(destination) ||
            storage_.type(destination)) return false;
        const auto target = std::find_if(statics.begin(), statics.end(), [&](const auto& field) {
            return field.first >> 24 == 4 && field.second.kind == Kind::ObjectArray &&
                   field.second.bits == destination;
        });
        if (target == statics.end()) return false;
        if (!boxing && records_.empty() && !retained_->has_handles()) return false;
        auto handles = owners(statics, destination, last, count);
        if (boxing) {
            retained_->prepare_handles(handles, records_, pool_.array(source).layout, static_cast<size_t>(count));
        } else {
            gather(handles, source, first, count);
            retained_->prepare_handles(handles, records_);
        }
        // A local variable may still refer to a vector whose static field
        // was replaced earlier in this invocation. Preserve its mapping and
        // conditional GC edges when retiring the previous image ownership.
        retained_->visit_removed(handles, [&](uint32_t handle) {
            if (!records_.count(handle) && storage_.alive(handle)) (void)resolve(handle);
        });
        return true;
    }

    template<class Statics>
    void commit(const Statics& statics) {
        if (!retained_ || !local() || (records_.empty() && !retained_->has_handles())) return;
        retained_->keep_handles(owners(statics), records_);
    }

    // Rebuild the edges at collection time. A managed unbox byref may have
    // mutated the payload since publication. A table entry is never a root.
    class Edges final {
    public:
        explicit Edges(StructArrayBoxes& boxes) : heap_(boxes.storage_.heap_) {}
        Edges(const Edges&) = delete;
        Edges& operator=(const Edges&) = delete;
        ~Edges() {
            for (auto it = handles_.rbegin(); it != handles_.rend(); ++it)
                if (it->id) heap_.release_dependent(*it);
        }
        void link(uint32_t owner, gc::Ref target) {
            if (!target) return;
            handles_.emplace_back();
            handles_.back() = heap_.retain_dependent(owner, target);
            if (!handles_.back().id) throw StorageError{3, "invalid boxed field edge"};
        }

    private:
        gc::Heap& heap_;
        std::vector<gc::DependentHandle> handles_;
    };

    template<class Project>
    void trace(Edges& edges, std::vector<DelegateDependency>& delegates, Project project) {
        std::vector<uint32_t> work;
        for (auto it = records_.begin(); it != records_.end();) {
            if (!storage_.alive(it->first)) {
                if (handles_.at(it->second) == it->first) handles_.erase(it->second);
                it = records_.erase(it);
            } else {
                work.push_back(it->first);
                ++it;
            }
        }
        // Nested boxes may form cycles. Discover each identity just once.
        size_t remaining = 262144;
        // Unread persisted boxes have no local record yet. Use their committed
        // edges without allocating records or turning the handle into a root.
        if (retained_) retained_->visit_handles([&](uint32_t owner, ValueReference item) {
            if (records_.count(owner) || !storage_.alive(owner)) return;
            if (!remaining--) throw StorageError{7, "boxed field edge limit"};
            switch (item.kind) {
            case Kind::Object: case Kind::Array: case Kind::ObjectArray:
                edges.link(owner, item.bits);
                break;
            case Kind::String:
                edges.link(owner, project(item));
                break;
            default: throw StorageError{3, "invalid persisted boxed field reference"};
            }
        });
        while (!work.empty()) {
            const auto owner = work.back();
            work.pop_back();
            const auto record = records_.at(owner);
            const auto& descriptor = pool_.record(record).layout->descriptor();
            for (const auto offset : descriptor.reference_offsets) {
                if (!remaining--) throw StorageError{7, "boxed field edge limit"};
                uint64_t raw = 0;
                std::memcpy(&raw, pool_.data(record) + offset, sizeof(gc::RefSlot));
                const auto item = pool_.decode_reference(raw);
                if (!item.bits) continue;
                switch (item.kind) {
                case Kind::Object: case Kind::Array: case Kind::ObjectArray:
                    edges.link(owner, item.bits);
                    break;
                case Kind::String: case Kind::WeakTarget:
                    edges.link(owner, project(item));
                    break;
                case Kind::Delegate:
                    delegates.push_back({owner, item.bits});
                    break;
                case Kind::BoxedStruct: {
                    const auto count = records_.size();
                    const auto child = wrap(item.bits);
                    if (records_.size() != count) work.push_back(child);
                    edges.link(owner, child);
                    break;
                }
                default: throw StorageError{3, "invalid boxed field reference"};
                }
            }
        }
    }

private:
    void gather(std::set<uint32_t>& handles, uint32_t array, int32_t start, int32_t count) const {
        for (int32_t i = 0; i < count; ++i) {
            const auto item = storage_.object_element(array, start + i);
            if (item.kind == Kind::Object && item.bits &&
                (records_.count(item.bits) || retained_->has_handle(item.bits))) handles.insert(item.bits);
        }
    }

    // Reconcile distinct handles across all ordinary local object arrays.
    // A prospective overwrite excludes just its own destination interval.
    template<class Statics>
    std::set<uint32_t> owners(const Statics& statics, uint32_t destination = 0,
                              int32_t last = 0, int32_t count = 0) const {
        std::set<uint32_t> arrays;
        std::set<uint32_t> handles;
        for (const auto& field : statics) {
            const auto& value = field.second;
            if (field.first >> 24 != 4 || value.kind != Kind::ObjectArray || !value.bits ||
                !storage_.local_object_vector(value.bits) || storage_.type(value.bits) ||
                !arrays.insert(value.bits).second) continue;
            if (value.bits == destination) {
                const auto end = last + count;
                gather(handles, destination, 0, last);
                gather(handles, destination, end, storage_.length(destination) - end);
                continue;
            }
            storage_.visit_references(value.bits, [&](uint32_t handle) {
                if (records_.count(handle) || retained_->has_handle(handle)) handles.insert(handle);
            });
        }
        return handles;
    }

    friend class LinkedValueArray;
    bool local() const { return storage_.image_ == pool_.plan_.image; }
    bool persistent(uint32_t record) const {
        return local() && pool_.type(record) >> 24 == 2 && pool_.record(record).layout->static_storage();
    }
    Storage& storage_;
    ValuePool& pool_;
    StaticStructRoots::Invocation* retained_;
    std::map<uint32_t, uint32_t> handles_;
    std::map<uint32_t, uint32_t> records_;
};

}  // namespace novaclr::vm::typed

#endif
