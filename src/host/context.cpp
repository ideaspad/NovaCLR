#include "context.h"

#include "diagnostic.h"
#include "invoke.h"
#include "novaclr.h"
#include "vm/registry.h"

namespace novaclr::host {
namespace {

ContextSlot process_slot;
vm::Registry process_registry;

// Thread IDs can be reused after exit. TLS starts empty even if the OS
// recycled an owner's ID. Hosts must destroy before the owner exits.
thread_local ContextSlot* owned_slot = nullptr;

constexpr std::int32_t abi_mismatch = 1;
constexpr std::int32_t invalid_argument = 2;
constexpr std::int32_t limit_exceeded = 7;
constexpr std::int32_t invalid_state = 8;

}  // namespace

std::int32_t ContextSlot::create(std::uint64_t& out) noexcept {
    std::uint64_t previous = state_.load();
    for (;;) {
        if ((previous & 1u) != 0 || owned_slot != nullptr) {
            return fail(invalid_state, "create: a context is already active");
        }
        // Leave room for both the live handle and the final closed state.
        if (previous / 2 >= max_generations_ || previous == UINT64_MAX - 1) {
            return fail(limit_exceeded, "create: context generations exhausted");
        }
        if (state_.compare_exchange_weak(previous, previous + 1)) {
            owned_slot = this;
            out = previous + 1;
            return 0;
        }
    }
}

std::int32_t ContextSlot::check_ready(std::uint64_t handle) const noexcept {
    if ((handle & 1u) == 0 || state_.load() != handle) {
        return fail(invalid_argument, "invalid or expired context handle");
    }
    if (owned_slot != this) {
        return fail(invalid_state, "context accessed outside the owner thread");
    }
    if (executing_) {
        return fail(invalid_state, "context is already executing");
    }
    return 0;
}

std::int32_t ContextSlot::destroy(std::uint64_t handle) noexcept {
    const std::int32_t status = check_ready(handle);
    if (status != 0) {
        return status;
    }
    // Block reentry during cleanup. Release any cached IR before its image,
    // then publish availability as the last operation of the old lifetime.
    if (this == &process_slot) {
        executing_ = true;
        close_invocations();
        process_registry.close();
        executing_ = false;
    }
    owned_slot = nullptr;
    state_.store(handle + 1);
    return 0;
}

std::int32_t get_registry(std::uint64_t context, vm::Registry*& out) noexcept {
    const std::int32_t status = process_slot.check_ready(context);
    if (status == 0) {
        out = &process_registry;
    }
    return status;
}

std::int32_t find_method(std::uint64_t context, std::uint64_t method,
                         const metadata::Image*& image_out,
                         const metadata::Method*& method_out) noexcept {
    vm::Registry* registry = nullptr;
    const std::int32_t status = get_registry(context, registry);
    if (status != 0) {
        return status;
    }
    if (!registry->find_method(method, image_out, method_out)) {
        return fail(invalid_argument, "invalid or expired method handle");
    }
    return 0;
}

ExecutionScope::ExecutionScope(std::uint64_t handle) noexcept
    : status_(process_slot.check_ready(handle)) {
    if (status_ == 0) {
        process_slot.executing_ = true;
    }
}

ExecutionScope::~ExecutionScope() noexcept {
    if (status_ == 0) {
        process_slot.executing_ = false;
    }
}

}  // namespace novaclr::host

// These C entries use only nonthrowing operations. No allocation, callbacks
// or runtime initialization are required to query the version or a failure.
extern "C" uint32_t novaclr_abi_version(void) {
    return NOVACLR_ABI_V1;
}

extern "C" int32_t novaclr_create(uint32_t abi, uint64_t* context) {
    if (context == nullptr) {
        return novaclr::host::fail(novaclr::host::invalid_argument, "create: null context output");
    }
    if (abi != NOVACLR_ABI_V1) {
        return novaclr::host::fail(novaclr::host::abi_mismatch, "create: ABI version mismatch");
    }
    return novaclr::host::process_slot.create(*context);
}

extern "C" int32_t novaclr_destroy(uint64_t context) {
    return novaclr::host::process_slot.destroy(context);
}
