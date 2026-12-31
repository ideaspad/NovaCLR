#include "monitor_state.h"

#include "base/kernel.h"
#include "object_ops.h"
#include "thread_identity.h"

namespace novaclr::vm {

MonitorState::Held::iterator MonitorState::find(gc::ObjectRef object) {
    if (!object.address) {
        throw Failure{Error::InternalError, "Null object reached a Monitor fast path"};
    }
    // This heap query first authenticates the allocation and its generation.
    if (heap_.building_string(object)) {
        throw Failure{Error::Unsupported, "Unfinished String cannot escape into a Monitor"};
    }
    const auto it = held_.find(object.address);
    if (it != held_.end() && it->second.object != object) {
        throw Failure{Error::InternalError, "Held Monitor lost its allocation"};
    }
    return it;
}

void MonitorState::enter(gc::ObjectRef object) {
    const auto it = find(object);
    const auto owner = current_thread_identity();
    if (it == held_.end()) {
        // The heap's object quota bounds the number of distinct entries.
        held_.emplace(object.address, Entry{object, owner, 1});
        return;
    }
    auto& entry = it->second;
    if (entry.owner != owner) {
        throw Failure{Error::Unsupported, "Contended Monitor requires a blocking path"};
    }
    if (entry.depth == UINT32_MAX) {
        throw Failure{Error::LimitExceeded, "Monitor recursion limit reached"};
    }
    ++entry.depth;
}

void MonitorState::exit(gc::ObjectRef object) {
    const auto it = find(object);
    if (it == held_.end() || it->second.owner != current_thread_identity()) {
        throw ObjectFault{FaultKind::SynchronizationLock};
    }
    if (--it->second.depth == 0) {
        held_.erase(it);
    }
}

void MonitorState::retire_domain() noexcept {
    held_.clear();
}

}  // namespace novaclr::vm
