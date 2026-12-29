#ifndef NOVACLR_VM_TYPED_STATIC_STRUCT_ROOTS_H
#define NOVACLR_VM_TYPED_STATIC_STRUCT_ROOTS_H

#include "vm/typed/values.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <set>
#include <utility>
#include <vector>

namespace novaclr::vm::typed {

// Ordinary, non-thread-static FieldDefs can alias one array or one mutable
// box. The image retains typed edges and scalar bytes only. The execution's
// ValuePool IDs, addresses and field plans never cross the call boundary.
class StaticStructRoots final {
    // FieldDefs and object[] heap handles occupy separate namespaces. A
    // direct static field and a handle may own the same mutable payload.
    using Key = uint64_t;
    static constexpr Key handle_base = Key{1} << 32;

    struct Root {
        size_t offset;
        ValueReference reference;
    };
    static size_t payload_cost(size_t bytes, size_t roots) noexcept {
        return 192 + bytes + roots * sizeof(Root);
    }

    struct Slot {
        Kind kind;
        uint32_t type;
        int32_t length;
        std::vector<uint8_t> bytes;
        std::vector<Root> roots;
        size_t fields = 0;
        uint32_t handle = 0;

        size_t cost() const noexcept { return payload_cost(bytes.size(), roots.size()); }
    };
    using Shared = std::shared_ptr<Slot>;

public:
    template<class F>
    void visit(F retain, bool include_handles = false) const {
        // An array shared by several fields contributes its edges only once.
        std::set<const Slot*> visited;
        for (const auto& entry : fields_) {
            // Handle-only references are conditional edges in this heap.
            // An idle peer projects its committed static array contents.
            if (!include_handles && entry.first >= handle_base) break;
            if (entry.second->fields > 1 && !visited.insert(entry.second.get()).second) continue;
            for (const auto& root : entry.second->roots) {
                if (root.reference.bits) retain(root.reference);
            }
        }
    }

    void erase(Key key) {
        const auto found = fields_.find(key);
        if (found == fields_.end()) return;
        if (key >= handle_base) found->second->handle = 0;
        if (--found->second->fields == 0) remaining_ += found->second->cost();
        fields_.erase(found);
    }

    class Invocation final {
        using Identity = std::pair<Kind, uint32_t>;
        struct Attached {
            uint32_t id;
            std::weak_ptr<Slot> slot;
        };

    public:
        Invocation(StaticStructRoots& image, ValuePool& pool) : image_(image), pool_(pool) {}
        Invocation(const Invocation&) = delete;
        Invocation& operator=(const Invocation&) = delete;

        ValueReference load(Key key, Type declared) {
            const auto found = image_.fields_.find(key);
            if (found == image_.fields_.end()) return {};
            auto& slot = *found->second;
            check(declared, slot.kind, slot.type);
            const auto attached = active_.find(&slot);
            if (attached != active_.end() && !attached->second.slot.expired())
                return {attached->second.id, slot.kind};

            const auto& type = pool_.layout(slot.type);
            const auto& layout = type.descriptor();
            if (!type.static_storage() || layout.size_bytes * size_t(slot.length) != slot.bytes.size() ||
                layout.reference_offsets.size() * size_t(slot.length) != slot.roots.size())
                throw StorageError{3, "static value payload layout changed"};
            const auto id = slot.kind == Kind::BoxedStruct ? pool_.new_box(slot.type) :
                            pool_.new_array(slot.type, slot.length);
            if (!slot.bytes.empty()) {
                auto* bytes = data(slot, id);
                std::memcpy(bytes, slot.bytes.data(), slot.bytes.size());
                for (const auto& root : slot.roots) {
                    const auto bits = pool_.encode_reference(root.reference);
                    for (size_t j = 0; j < sizeof(gc::RefSlot); ++j)
                        bytes[root.offset + j] = static_cast<uint8_t>(bits >> (8 * j));
                }
            }
            attach(found->second, id);
            return {id, slot.kind};
        }

        void store(Key key, Type declared, ValueReference value) {
            const auto kind = value.kind;
            const auto id = value.bits;
            const bool box = kind == Kind::BoxedStruct;
            if (!id || (box ? !std::binary_search(pool_.boxes_.begin(), pool_.boxes_.end(), id)
                            : kind != Kind::StructArray))
                throw StorageError{3, "invalid static value payload"};
            const auto token = box ? pool_.type(id) : pool_.array_element_type(id);
            check(declared, kind, token);
            const auto old = image_.fields_.find(key);
            const auto& type = pool_.layout(token);
            if (!type.static_storage()) throw StorageError{5, "unsupported static value payload layout"};
            const auto known = identities_.find({kind, id});
            Shared slot = known == identities_.end() ? nullptr : known->second.lock();
            if (slot && old != image_.fields_.end() && old->second == slot) return;
            if (!slot) {
                const auto length = box ? 1 : pool_.array_length(id);
                const auto& layout = type.descriptor();
                const auto size = size_t(length) * layout.size_bytes;
                const auto refs = size_t(length) * layout.reference_offsets.size();
                const auto refund = old != image_.fields_.end() && old->second->fields == 1
                    ? old->second->cost() : 0;
                if (payload_cost(size, refs) > image_.remaining_ + refund)
                    throw StorageError{7, "static value payload budget"};
                slot = std::make_shared<Slot>();
                slot->type = token;
                slot->kind = kind;
                slot->length = length;
                slot->bytes.resize(size);
                slot->roots.reserve(refs);
                if (refs) {
                    for (size_t at = 0; at < size; at += layout.size_bytes)
                        for (const auto offset : layout.reference_offsets)
                            slot->roots.push_back({at + offset, {}});
                }
                attach(slot, id, key >= handle_base);
            }
            // Complete every allocation before replacing the previous owner.
            auto& target = image_.fields_[key];
            if (target && --target->fields == 0) image_.remaining_ += target->cost();
            if (slot->fields == 0) image_.remaining_ -= slot->cost();
            ++slot->fields;
            target = std::move(slot);
        }

        bool has_handles() const {
            return !image_.fields_.empty() && image_.fields_.rbegin()->first >= handle_base;
        }

        bool has_handle(uint32_t handle) const { return image_.fields_.count(handle_base + handle) != 0; }

        uint32_t load_handle(uint32_t handle) {
            return load(handle_base + handle, Type{Kind::Object}).bits;
        }

        uint32_t attached_handle(uint32_t record) const {
            const auto found = identities_.find({Kind::BoxedStruct, record});
            if (found == identities_.end()) return 0;
            const auto slot = found->second.lock();
            return slot ? slot->handle : 0;
        }

        // Model the final unique owners before the first store. A removed
        // handle refunds its payload only when no direct static field or
        // other array slot still owns it. Freshly boxed values are distinct.
        void prepare_handles(const std::set<uint32_t>& handles, const std::map<uint32_t, uint32_t>& records,
                             const ValueLayout* fresh = nullptr, size_t count = 0) {
            size_t budget = image_.remaining_;
            for (auto it = image_.fields_.lower_bound(handle_base); it != image_.fields_.end(); ++it) {
                if (it->second->fields == 1 && !handles.count(it->second->handle))
                    budget += it->second->cost();
            }
            size_t needed = 0;
            const auto include = [&](const ValueLayout& type, size_t copies) {
                const auto& layout = type.descriptor();
                if (layout.token >> 24 != 2 || !type.static_storage())
                    throw StorageError{5, "unsupported static box element layout"};
                const auto cost = payload_cost(layout.size_bytes, layout.reference_offsets.size());
                if (copies > budget / cost) throw StorageError{7, "static value payload budget"};
                budget -= copies * cost;
                needed += copies;
            };
            if (fresh) include(*fresh, count);
            for (const auto handle : handles) {
                if (has_handle(handle)) continue;
                const auto record = records.at(handle);
                const auto known = identities_.find({Kind::BoxedStruct, record});
                if (known != identities_.end()) {
                    const auto slot = known->second.lock();
                    if (slot && (!slot->handle || slot->fields > 1 || handles.count(slot->handle))) continue;
                }
                include(*pool_.record(record).layout, 1);
            }
            // Pay the per-execution binding cost before publishing a
            // vector. The actual attach below consumes each reservation once.
            if (needed > reserved_) {
                pool_.charge((needed - reserved_) * binding_cost);
                reserved_ = needed;
            }
        }

        template<class F>
        void visit_removed(const std::set<uint32_t>& handles, F visit) const {
            for (auto it = image_.fields_.lower_bound(handle_base); it != image_.fields_.end(); ++it) {
                if (!handles.count(it->second->handle)) visit(it->second->handle);
            }
        }

        // Alias counts describe owners, never the number of array elements.
        // A handle can occur in many arrays and can outlive its direct owner.
        void keep_handles(const std::set<uint32_t>& handles, const std::map<uint32_t, uint32_t>& records) {
            prepare_handles(handles, records);
            for (auto it = image_.fields_.lower_bound(handle_base); it != image_.fields_.end();) {
                const auto key = (it++)->first;
                if (!handles.count(static_cast<uint32_t>(key))) image_.erase(key);
            }
            for (const auto handle : handles) {
                if (has_handle(handle)) continue;
                const auto key = handle_base + handle;
                store(key, Type{Kind::Object}, {records.at(handle), Kind::BoxedStruct});
                image_.fields_.at(key)->handle = handle;
            }
        }

        template<class F>
        void visit_handles(F visit) const {
            for (auto it = image_.fields_.lower_bound(handle_base); it != image_.fields_.end(); ++it) {
                const auto& slot = *it->second;
                for (const auto& root : slot.roots) {
                    if (root.reference.bits) visit(slot.handle, root.reference);
                }
            }
        }

        void refresh(bool commit = false) const {
            for (const auto& entry : active_) {
                auto slot = entry.second.slot.lock();
                if (!slot || slot->bytes.empty()) continue;
                const auto* bytes = data(*slot, entry.second.id);
                if (commit) std::memcpy(slot->bytes.data(), bytes, slot->bytes.size());
                for (auto& root : slot->roots) {
                    uint64_t bits = 0;
                    for (size_t j = 0; j < sizeof(gc::RefSlot); ++j)
                        bits |= uint64_t{bytes[root.offset + j]} << (8 * j);
                    root.reference = pool_.decode_reference(bits);
                    if (commit) std::memset(slot->bytes.data() + root.offset, 0, sizeof(gc::RefSlot));
                }
            }
        }

        // Mutations through ldelema or unbox are observable even if a later
        // instruction exits through a managed exception.
        template<class F>
        void run(F action) {
            try {
                action();
            } catch (...) {
                refresh(true);
                throw;
            }
            refresh(true);
        }

    private:
        static void check(Type declared, Kind kind, uint32_t token) {
            const bool box = kind == Kind::BoxedStruct && declared == Type{Kind::Object};
            const bool array = kind == Kind::StructArray && declared == Type{Kind::StructArray, token};
            if (token >> 24 != 2 || (!box && !array))
                throw StorageError{5, "unsupported static value payload identity"};
        }

        void attach(const Shared& slot, uint32_t id, bool publishing = false) {
            if (publishing && reserved_) --reserved_;
            else pool_.charge(binding_cost);
            identities_[{slot->kind, id}] = slot;
            active_[slot.get()] = {id, slot};
        }

        uint8_t* data(const Slot& slot, uint32_t id) const {
            if (slot.kind == Kind::BoxedStruct) return pool_.data(id);
            const auto& array = pool_.array(id);
            return pool_.pages_.at(array.page).data();
        }

        static constexpr size_t binding_cost = 192;
        size_t reserved_ = 0;
        StaticStructRoots& image_;
        ValuePool& pool_;
        std::map<Identity, std::weak_ptr<Slot>> identities_;
        std::map<const Slot*, Attached> active_;
    };

private:
    std::map<Key, Shared> fields_;
    size_t remaining_ = 16 * 1024 * 1024;
};

}  // namespace novaclr::vm::typed

#endif
