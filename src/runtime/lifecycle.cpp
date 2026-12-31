#include "lifecycle.h"

#include "catalog.h"
#include "context_slot.h"

#include <mutex>
#include <new>

namespace novaclr::runtime {
namespace {

std::mutex registry_mutex;
ContextSlot slot;
thread_local std::uint64_t owned_handle = 0;
thread_local bool in_request = false;
bool faulted = false;

struct ActiveRequest {
    ActiveRequest() noexcept { in_request = true; }
    ~ActiveRequest() { in_request = false; }
};

// The slot stays active throughout destruction. Reentry is barred by the
// enclosing ActiveRequest, while allocators run outside the registry lock.
SlotStatus retire(std::uint64_t handle) {
    retire_catalog();
    const std::lock_guard<std::mutex> lock(registry_mutex);
    faulted = false;
    return slot.close(owned_handle, handle);
}

}  // namespace

SlotStatus create_context(std::uint64_t& result) {
    const std::lock_guard<std::mutex> lock(registry_mutex);
    return slot.create(owned_handle, result);
}

SlotStatus close_context(std::uint64_t handle) {
    {
        const std::lock_guard<std::mutex> lock(registry_mutex);
        const SlotStatus status = slot.validate(owned_handle, handle);
        if (status != SlotStatus::Ok || in_request || needs_drain()) {
            return status == SlotStatus::Ok ? SlotStatus::Busy : status;
        }
    }
    ActiveRequest active;
    return retire(handle);
}

void perform(Operation& op) {
    {
        const std::lock_guard<std::mutex> lock(registry_mutex);
        switch (slot.validate(owned_handle, op.context)) {
            case SlotStatus::Ok:
                break;
            case SlotStatus::Stale:
                throw Failure{Error::StaleHandle, "Context has been retired"};
            case SlotStatus::NotOwner:
                throw Failure{Error::WrongState, "Only the owning thread may enter"};
            default:
                throw Failure{Error::BadArgument, "Invalid context handle"};
        }
        if (in_request) {
            throw Failure{Error::WrongState, "Reentrant operation"};
        }
        op.admitted = true;
        op.faulted = faulted;
        const bool cleanup = op.action == Action::AdvanceTimer || op.action == Action::RequestClose;
        if (faulted && !(cleanup && needs_drain())) {
            throw Failure{Error::WrongState, "Context requires close"};
        }
    }

    // After admission only the current thread can run or retire this catalog.
    // Reentry is barred even when an allocator calls out to user code.
    ActiveRequest active;
    try {
        run_operation(op);
        if (op.action == Action::AdvanceTimer && op.event == AsyncEvent::Closed) {
            // Closed is the only point with all producers, claims and
            // execution leases gone and sufficient report capacity.
            retire(op.context);
        } else if (op.faulted) {
            faulted = true;
        }
    } catch (const Failure& error) {
        if (error.code == Error::InternalError || op.faulted) {
            faulted = op.faulted = true;
        }
        throw;
    } catch (const std::bad_alloc&) {
        faulted = op.faulted;
        throw;
    } catch (...) {
        faulted = op.faulted = true;
        throw;
    }
}

SlotStatus ContextSlot::create(std::uint64_t& owner, std::uint64_t& result) noexcept {
    if (active_) {
        return SlotStatus::Busy;
    }
    if (generation_ >= max_generation) {
        return SlotStatus::Exhausted;
    }

    // No throwing operations after acquiring ownership. A failed attempt must
    // leave both the caller's output and the previous owner's token intact.
    ++generation_;
    active_ = true;
    owner = context_tag | generation_;
    result = owner;
    return SlotStatus::Ok;
}

SlotStatus ContextSlot::validate(std::uint64_t owner, std::uint64_t handle) const noexcept {
    if ((handle & ~max_generation) != context_tag || (handle & max_generation) == 0) {
        return SlotStatus::Invalid;
    }
    if (!active_ || handle != (context_tag | generation_)) {
        return SlotStatus::Stale;
    }
    if (owner != handle) {
        return SlotStatus::NotOwner;
    }
    return SlotStatus::Ok;
}

SlotStatus ContextSlot::close(std::uint64_t& owner, std::uint64_t handle) noexcept {
    const auto status = validate(owner, handle);
    if (status != SlotStatus::Ok) {
        return status;
    }
    active_ = false;
    owner = 0;
    return SlotStatus::Ok;
}

}  // namespace novaclr::runtime
