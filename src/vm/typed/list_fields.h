#ifndef NOVACLR_VM_TYPED_LIST_FIELDS_H
#define NOVACLR_VM_TYPED_LIST_FIELDS_H

#include "vm/typed/list_value.h"
#include "vm/typed/storage.h"

#include <map>

namespace novaclr::vm::typed {

// Instance fields point at real, barriered heap identities. The side table
// owns no roots, and only the array and scalar state cross entry boundaries.
// Keep borrowed views and every other collection in the invocation arena.
class ListFields final {
    struct Saved {
        std::vector<int32_t> data;
        uint64_t array_key = 0;
        uint32_t count = 0;
        uint32_t version = 0;
        uint32_t local = 0;
    };
public:
    class Image final {
        friend class ListFields;
        std::map<uint32_t, Saved> entries_;
        uint32_t capacity_ = 0;
        bool active_ = false;
    };

    ListFields(Image& image, IntLists& lists, Storage& storage)
        : image_(image), lists_(lists), storage_(storage) {
        if (image_.active_ || lists_.allocated_ || !lists_.lists_.empty())
            throw StorageError{3, "expected exclusive list arena"};
        // Dormant arrays share the item budget. Loading an array transfers
        // this charge in place. A collection can release it before a load.
        lists_.allocated_ = image_.capacity_;
        image_.active_ = true;
    }
    ListFields(const ListFields&) = delete;
    ListFields& operator=(const ListFields&) = delete;

    ~ListFields() noexcept {
        // Commit on both normal and exceptional exits. A throwing callback
        // may already have changed physical slots without changing Count.
        for (const auto& item : identities_) {
            auto& saved = image_.entries_.find(item.second)->second;
            auto& list = lists_.lists_[item.first - 1];
            saved.data.swap(list.data);
            saved.count = list.count;
            saved.version = list.version;
            saved.array_key = list.array_key;
            saved.local = 0;
            image_.capacity_ += list.capacity;
        }
        image_.active_ = false;
    }

    uint32_t root(uint32_t local) const {
        const auto it = identities_.find(local);
        return it != identities_.end() ? it->second : 0;
    }

    uint32_t load(uint32_t owner, uint32_t field) {
        gc::Ref ref = 0;
        if (!storage_.heap_.read_ref(owner, offset(owner, field), ref))
            throw StorageError{3, "invalid list field read"};
        if (!ref) return 0;
        const auto id = static_cast<uint32_t>(ref);
        const auto entry = image_.entries_.find(id);
        if (ref != id || entry == image_.entries_.end())
            throw StorageError{3, "invalid list field identity"};
        auto& saved = entry->second;
        if (saved.local) return saved.local;
        const auto local = static_cast<uint32_t>(lists_.materialize({}, true).bits);
        identities_.emplace(local, id);
        auto& list = lists_.lists_[local - 1];
        list.data.swap(saved.data);
        list.capacity = static_cast<uint32_t>(list.data.size());
        list.count = saved.count;
        list.version = saved.version;
        list.array_key = saved.array_key;
        saved.local = local;
        image_.capacity_ -= list.capacity;
        return local;
    }

    void store(uint32_t owner, uint32_t field, uint32_t local) {
        const auto at = offset(owner, field);
        auto id = root(local);
        if (local && !id) {
            (void)lists_.items(local);
            if (image_.entries_.size() >= IntLists::list_limit)
                throw StorageError{7, "list field identity budget"};
            // This zero-payload object is private to verified List<int>
            // slots. Ordinary scalar and reference stores cannot forge it.
            id = storage_.object(0);
            const auto entry = image_.entries_.try_emplace(id).first;
            try {
                identities_.emplace(local, id);
            } catch (...) {
                image_.entries_.erase(entry);
                throw;
            }
            entry->second.local = local;
        }
        if (!storage_.heap_.write_ref(owner, at, id))
            throw StorageError{3, "invalid list field write"};
    }

    void after_collect() {
        auto& entries = image_.entries_;
        for (auto it = entries.begin(); it != entries.end();) {
            if (storage_.alive(it->first)) {
                ++it;
                continue;
            }
            const auto& saved = it->second;
            if (saved.local) {
                // The invocation still owns any local buffer and its views.
                identities_.erase(saved.local);
            } else {
                const auto capacity = static_cast<uint32_t>(saved.data.size());
                image_.capacity_ -= capacity;
                lists_.allocated_ -= capacity;
            }
            it = entries.erase(it);
        }
    }

private:
    uint32_t offset(uint32_t owner, uint32_t field) const {
        const auto& slot = storage_.slot(owner, field);
        if (slot.type.kind != Kind::IntList) throw StorageError{3, "expected List<Int32> field"};
        return slot.offset;
    }

    Image& image_;
    IntLists& lists_;
    Storage& storage_;
    std::map<uint32_t, uint32_t> identities_;
};

} // namespace novaclr::vm::typed
#endif
