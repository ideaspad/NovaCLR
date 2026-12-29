#ifndef NOVACLR_VM_TYPED_LIST_SPAN_SLOTS_H
#define NOVACLR_VM_TYPED_LIST_SPAN_SLOTS_H

#include "vm/typed/plan.h"
#include "vm/typed/span_bind.h"
#include "vm/typed/storage.h"

#include <cstdint>
#include <map>
#include <utility>
#include <vector>

namespace novaclr::vm::typed {

// An invocation owns each projection once. Copies, slices and byrefs carry a
// slot plus its ticket. Retired slots may be reused, but tickets never wrap.
class ListSpanSlots final {
public:
    struct Handle {
        uint16_t slot;
        uint32_t ticket;
    };

    Handle add(SpanView view) {
        if (next_ticket_ == UINT32_MAX || (!free_ && entries_.size() == UINT16_MAX))
            throw StorageError{7, "list span slot limit"};
        if (!free_) {
            entries_.emplace_back();
            free_ = static_cast<uint16_t>(entries_.size());
        }
        const auto slot = free_;
        auto& entry = entries_[slot - 1];
        free_ = entry.next;
        entry.view = std::move(view);
        entry.ticket = ++next_ticket_;
        entry.next = active_;
        active_ = slot;
        return {slot, entry.ticket};
    }

    const SpanView& view(Handle handle) const {
        if (!handle.slot || handle.slot > entries_.size() || !handle.ticket ||
            entries_[handle.slot - 1].ticket != handle.ticket)
            throw StorageError{3, "expired list span slot"};
        return entries_[handle.slot - 1].view;
    }

    void retain(Handle handle) {
        view(handle);
        entries_[handle.slot - 1].marked = true;
    }

    // A compiler temporary can outlive the final IL read of a projection.
    // Keep method caches local to this invocation and retain conservatively
    // when the frame is not a simple managed caller.
    bool may_read(const Function& fn, uint32_t pc, size_t count, size_t index) {
        const auto base = fn.signature.parameters.size() + (fn.signature.instance ? 1u : 0u);
        if (pc >= fn.code.size() || count != base + fn.locals.size() || index >= count)
            return true;
        auto& window = reads_[&fn];
        // Bound retained analysis to one word per instruction, even for a
        // method with many locals. Another group can replace the cache.
        if (window.live.empty() || index < window.first || index - window.first >= 64) {
            window.live = read_masks(fn, base, index);
            window.first = index;
        }
        return (window.live[pc] & (uint64_t{1} << (index - window.first))) != 0;
    }

    // The executor visits all suspended values before changing the list
    // budget. Releasing both functions returns the old backing at its last
    // alias. No sweep is needed on individual span element accesses.
    void sweep() noexcept {
        // Traverse only occupied entries, even after a deep recursion.
        auto* link = &active_;
        while (*link) {
            const auto slot = *link;
            auto& entry = entries_[slot - 1];
            if (entry.marked) {
                entry.marked = false;
                link = &entry.next;
                continue;
            }
            *link = entry.next;
            entry.view = {};
            entry.ticket = 0;
            entry.next = free_;
            free_ = slot;
        }
    }

    bool empty() const noexcept { return !active_; }

private:
    struct Window {
        size_t first = 0;
        std::vector<uint64_t> live;
    };

    // A variable is needed if some successor reaches a read before a
    // write. Propagate from each use to predecessors, stopping at stores.
    // Pending indices are unique. Loops require no recursion or path limit.
    static std::vector<uint64_t> read_masks(const Function& fn, size_t base, size_t first) {
        const auto bit = [first](size_t slot) {
            return slot >= first && slot - first < 64 ? uint64_t{1} << (slot - first) : uint64_t{0};
        };
        const auto size = fn.code.size();
        std::vector<uint64_t> live(size);
        std::vector<std::vector<uint32_t>> branches(size);
        std::vector<uint32_t> pending;
        std::vector<bool> queued(size);
        const auto add = [&](uint32_t pc, uint64_t bits) {
            if (!(bits & ~live[pc])) return;
            live[pc] |= bits;
            if (!queued[pc]) {
                queued[pc] = true;
                pending.push_back(pc);
            }
        };
        // A filter can temporarily move the interrupted frame's PC.
        // For filters and nested cleanup, retain reads shared by any
        // protected path. Other handlers only need edges from their try.
        uint32_t protected_begin = UINT32_MAX, protected_end = 0;
        uint64_t shared = 0, resumed = 0;
        bool grouped = false;
        for (const auto& h : fn.handlers) {
            const auto begin = h.begin < h.handler ? h.begin : h.handler;
            const auto end = h.end > h.handler_end ? h.end : h.handler_end;
            if (h.filter != UINT32_MAX || (begin < protected_end && end > protected_begin))
                grouped = true;
            if (begin < protected_begin) protected_begin = begin;
            if (h.filter < protected_begin) protected_begin = h.filter;
            if (protected_end < end) protected_end = end;
        }
        if (protected_end > size) return std::vector<uint64_t>(size, UINT64_MAX);
        std::vector<uint32_t> cleanup_exits;
        std::vector<bool> resumes;
        if (!grouped && !fn.handlers.empty()) {
            // These regions are disjoint, so the total number of added
            // edges is bounded by the instruction count.
            resumes.resize(size);
            for (const auto& h : fn.handlers) {
                for (auto i = h.begin; i < h.end; ++i) {
                    branches.at(h.handler).push_back(i);
                    const auto& ins = fn.code[i];
                    if (ins.op == 0xdd || ins.op == 0xde) resumes.at(ins.target) = true;
                }
                for (auto i = h.handler; i < h.handler_end; ++i)
                    if (fn.code[i].op == 0xdc) cleanup_exits.push_back(i);
            }
        }
        for (uint32_t i = 0; i < size; ++i) {
            const auto& ins = fn.code[i];
            const auto op = ins.op;
            if ((op >= 0x2b && op <= 0x44) || op == 0xdd || op == 0xde)
                branches.at(ins.target).push_back(i);
            if (op == 0x45)
                for (const auto target : ins.targets) branches.at(target).push_back(i);
            if ((op >= 0x02 && op <= 0x05) || op == 0x0e || op == 0x0f || op == 0xfe09 || op == 0xfe0a)
                add(i, bit(ins.operand));
            if ((op >= 0x06 && op <= 0x09) || op == 0x11 || op == 0x12 || op == 0xfe0c || op == 0xfe0d)
                add(i, bit(base + ins.operand));
        }
        while (!pending.empty()) {
            const auto i = pending.back();
            pending.pop_back();
            queued[i] = false;
            const auto bits = live[i];
            // At endfinally a saved leave may resume after the handler.
            // Propagate each continuation bit to the exits at most once.
            if (!resumes.empty() && resumes[i] && (bits & ~resumed)) {
                for (const auto cleanup : cleanup_exits) add(cleanup, bits & ~resumed);
                resumed |= bits;
            }
            if (grouped && i >= protected_begin && i < protected_end && (bits & ~shared)) {
                const auto extra = bits & ~shared;
                shared |= extra;
                for (auto j = protected_begin; j < protected_end; ++j) add(j, extra);
            }
            for (const auto from : branches[i]) add(from, bits);
            if (!i) continue;
            const auto& prev = fn.code[i - 1];
            const auto op = prev.op;
            if (op == 0x27 || op == 0x2a || op == 0x2b || op == 0x38 || op == 0x7a ||
                op == 0xdc || op == 0xdd || op == 0xde || op == 0xfe11 || op == 0xfe1a)
                continue;
            uint64_t killed = 0;
            if (op == 0x10 || op == 0xfe0b) killed = bit(prev.operand);
            if ((op >= 0x0a && op <= 0x0d) || op == 0x13 || op == 0xfe0e)
                killed = bit(base + prev.operand);
            add(i - 1, bits & ~killed);
        }
        return live;
    }

    struct Entry {
        SpanView view;
        uint32_t ticket = 0;
        uint16_t next = 0;
        bool marked = false;
    };
    std::map<const Function*, Window> reads_;
    std::vector<Entry> entries_;
    uint32_t next_ticket_ = 0;
    uint16_t free_ = 0;
    uint16_t active_ = 0;
};

}  // namespace novaclr::vm::typed

#endif
