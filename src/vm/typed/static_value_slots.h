#ifndef NOVACLR_VM_TYPED_STATIC_VALUE_SLOTS_H
#define NOVACLR_VM_TYPED_STATIC_VALUE_SLOTS_H

#include "vm/typed/thread_static_slots.h"
#include "vm/typed/values.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <map>
#include <utility>
#include <vector>

namespace novaclr::vm::typed {

// Image-owned scalar bytes and typed identities. The layout has already
// excluded boxes and any other kind whose ID expires with a ValuePool.
class StaticValueSlots {
    struct Root {
        uint32_t offset;
        ValueReference reference;
    };
    struct Slot {
        uint32_t type;
        uint32_t thread;
        std::vector<uint8_t> bytes;
        std::vector<Root> roots;

        size_t cost() const noexcept { return 192 + bytes.size() + roots.size() * sizeof(Root); }
    };

public:
    // Called with the same execution right as ThreadStaticSlots::reclaim.
    void erase(uint32_t key) {
        const auto found = slots_.find(key);
        if (found == slots_.end()) return;
        remaining_ += found->second.cost();
        slots_.erase(found);
    }

    template<class F>
    void visit(const ThreadStaticSlots& threads, F retain) const {
        for (const auto& item : slots_) {
            const auto& slot = item.second;
            if (slot.thread && !threads.alive(slot.thread)) continue;
            for (const auto& root : slot.roots) {
                if (root.reference.bits) retain(root.reference);
            }
        }
    }

    // One stable receiver per touched field in this invocation. All addresses
    // (including interior fields) observe whole-value stores and initobj in
    // place. No plan, layout or ValuePool ID is stored on the image.
    class Invocation {
        using Translate = std::function<ValueReference(uint32_t, ValueReference, bool)>;
        struct Binding {
            uint32_t id;
            StaticValueSlots* owner;
            Translate translate;
        };

    public:
        Invocation(StaticValueSlots& slots, ValuePool& pool) : image_(slots), pool_(pool) {}
        Invocation(const Invocation&) = delete;
        Invocation& operator=(const Invocation&) = delete;

        uint32_t address(uint32_t key, uint32_t type, uint32_t thread) {
            return address(image_, key, type, type, thread, {});
        }

        uint32_t address(StaticValueSlots& image, uint32_t key, uint32_t type, uint32_t definition,
                         uint32_t thread, Translate translate) {
            // Slot addresses are stable under the execution right. Two
            // images can independently issue exactly the same numeric key.
            auto current = image.slots_.find(key);
            if (current != image.slots_.end()) {
                check(current->second, definition, thread);
                const auto found = active_.find(&current->second);
                if (found != active_.end()) {
                    if (pool_.type(found->second.id) != type)
                        throw StorageError{3, "conflicting static value view"};
                    return found->second.id;
                }
            }
            const auto& value = pool_.layout(type);
            if (!value.static_storage()) throw StorageError{5, "unsupported static value layout"};
            const auto& layout = value.descriptor();
            if (current == image.slots_.end()) {
                const auto count = layout.reference_offsets.size();
                const auto cost = 192 + layout.size_bytes + count * sizeof(Root);
                if (cost > image.remaining_) throw StorageError{7, "static value storage limit"};
                Slot next{definition, thread, std::vector<uint8_t>(layout.size_bytes), {}};
                next.roots.reserve(count);
                for (const auto offset : layout.reference_offsets) next.roots.push_back({offset, {}});
                current = image.slots_.emplace(key, std::move(next)).first;
                image.remaining_ -= cost;
            }
            auto& slot = current->second;
            check(slot, definition, thread);
            if (slot.bytes.size() != layout.size_bytes || slot.roots.size() != layout.reference_offsets.size())
                throw StorageError{3, "static value size mismatch"};
            for (size_t n = 0; n < slot.roots.size(); ++n) {
                if (slot.roots[n].offset != layout.reference_offsets[n])
                    throw StorageError{3, "static value reference layout mismatch"};
            }
            pool_.charge(translate ? 256 : 128);
            const auto id = pool_.create(type);
            Binding binding{id, &image, std::move(translate)};
            load(slot, binding);
            active_.emplace(&slot, std::move(binding));
            return id;
        }

        void refresh_roots() const {
            for (const auto& entry : active_) {
                const auto& binding = entry.second;
                const auto* bytes = pool_.data(binding.id);
                for (auto& root : entry.first->roots) {
                    uint64_t bits = 0;
                    for (size_t j = 0; j < sizeof(gc::RefSlot); ++j) {
                        bits |= uint64_t{bytes[root.offset + j]} << (8 * j);
                    }
                    const auto local = pool_.decode_reference(bits);
                    root.reference = binding.translate ? binding.translate(root.offset, local, false) : local;
                }
            }
        }

        // A sibling initializer can change a slot while the caller holds an
        // interior address. Reload into the same record on both exit paths.
        void publish() { write_back(); }

        void reload(StaticValueSlots& owner) {
            for (const auto& entry : active_) {
                if (entry.second.owner == &owner) load(*entry.first, entry.second);
            }
        }

        // Commit the outer invocation even when managed code throws. Decoding
        // checked pool indices belongs in the normal error path, never in a
        // destructor running during exception unwinding.
        template<class F>
        void run(F action) {
            try {
                action();
            } catch (...) {
                write_back();
                throw;
            }
            write_back();
        }

    private:
        void load(const Slot& slot, const Binding& binding) {
            auto* bytes = pool_.data(binding.id);
            std::memcpy(bytes, slot.bytes.data(), slot.bytes.size());
            // A reference ID belongs to its own heap. On 32-bit targets
            // even the encoded word belongs to a single invocation.
            for (const auto& root : slot.roots) {
                const auto local = binding.translate
                    ? binding.translate(root.offset, root.reference, true) : root.reference;
                const auto bits = pool_.encode_reference(local);
                for (size_t j = 0; j < sizeof(gc::RefSlot); ++j) {
                    bytes[root.offset + j] = static_cast<uint8_t>(bits >> (8 * j));
                }
            }
        }

        void write_back() {
            refresh_roots();
            for (const auto& entry : active_) {
                const auto& binding = entry.second;
                auto& slot = *entry.first;
                std::memcpy(slot.bytes.data(), pool_.data(binding.id), slot.bytes.size());
                for (const auto& root : slot.roots) {
                    std::memset(slot.bytes.data() + root.offset, 0, sizeof(gc::RefSlot));
                }
            }
        }

        static void check(const Slot& slot, uint32_t type, uint32_t thread) {
            if (slot.type != type || slot.thread != thread) throw StorageError{3, "static value identity mismatch"};
        }

        StaticValueSlots& image_;
        ValuePool& pool_;
        std::map<Slot*, Binding> active_;
    };

private:
    std::map<uint32_t, Slot> slots_;
    size_t remaining_ = 16 * 1024 * 1024;
};

}  // namespace novaclr::vm::typed

#endif
