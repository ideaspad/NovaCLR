#ifndef NOVACLR_VM_MONITOR_STATE_H
#define NOVACLR_VM_MONITOR_STATE_H

#include "gc/precise_heap.h"

#include <cstdint>
#include <unordered_map>

namespace novaclr::vm {

// The VM grants exclusive execution before an operation, including during
// root enumeration. No managed callback, suspension or waiting takes place
// inside this service. A later blocking path must leave this fast path first.
class MonitorState final {
public:
    explicit MonitorState(gc::PreciseHeap& heap) : heap_(heap) {}
    MonitorState(const MonitorState&) = delete;
    MonitorState& operator=(const MonitorState&) = delete;

    // Called only by validated, non-null Monitor fast paths. A normal return
    // commits exactly one acquisition or release for the current thread.
    void enter(gc::ObjectRef object);
    void exit(gc::ObjectRef object);

    // Domain teardown only. The caller has retired all execution, producers
    // and scanners. Discard any unbalanced explicit acquisitions without
    // running managed finally blocks or pretending a thread exited normally.
    void retire_domain() noexcept;
    bool empty() const noexcept { return held_.empty(); }

    // At a stop, each occupied monitor contributes one strong root regardless
    // of recursive depth. The collector never mutates the monitor table.
    template<class Visit>
    void visit_roots(Visit&& visit) const {
        for (const auto& pair : held_) {
            visit(pair.second.object);
        }
    }

private:
    struct Entry {
        gc::ObjectRef object;
        std::uint64_t owner;
        std::uint32_t depth;
    };

    using Held = std::unordered_map<std::uintptr_t, Entry>;
    Held::iterator find(gc::ObjectRef object);

    gc::PreciseHeap& heap_;
    Held held_;
};

}  // namespace novaclr::vm

#endif
