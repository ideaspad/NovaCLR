#include "novaclr_extensions.h"

#include "bcl/net10/corelib.h"
#include "host/context.h"
#include "host/diagnostic.h"
#include "vm/objects/execute.h"
#if defined(NOVACLR_WITH_AOT) && NOVACLR_WITH_AOT
#include "aot/bridge.h"
#endif

#include <cstdio>
#include <new>

namespace {

using namespace novaclr;

// No host buffer or context pointer is retained. The generation check also
// invalidates activation after destruction and recreation on the same thread.
thread_local bcl::net10::CoreLib core;
thread_local uint64_t generation = 0;

int32_t report(int32_t status, uint32_t token, uint32_t offset, const char* reason) noexcept {
    char message[256]{};
    std::snprintf(message, sizeof(message), "extension: 0x%08X IL_%04X: %s",
                  token, offset, reason ? reason : "execution failed");
    return host::fail(status, message);
}

template<class Action>
int32_t guarded(Action action) noexcept {
    try {
        return action();
    } catch (const metadata::ParseError& error) {
        return host::fail(error.status, error.reason);
#if defined(NOVACLR_WITH_AOT) && NOVACLR_WITH_AOT
    } catch (const ir::Error& error) {
        return report(error.status, error.token, error.il_offset, error.reason);
#endif
    } catch (const std::bad_alloc&) {
        return host::fail(7, "extension: allocation failed");
    } catch (...) {
        return host::fail(6, "extension: internal execution error");
    }
}

template<class Action>
int32_t invoke(uint64_t context, uint64_t method, uint32_t count, Action action) noexcept {
    const metadata::Image* image = nullptr;
    const metadata::Method* entry = nullptr;
    if (const auto status = host::find_method(context, method, image, entry)) {
        return status;
    }
    if (entry->parameter_count != count) {
        return host::fail(2, "extension: mismatched parameter count");
    }
    if (generation != context || !core.active()) {
        return host::fail(5, "extension: no active CoreLib for this context");
    }
    host::ExecutionScope scope(context);
    if (scope.status()) {
        return scope.status();
    }
    return guarded([&] { return action(*image, *entry); });
}

}  // namespace

extern "C" int32_t novaclr_activate_corelib_v1(uint64_t context, const uint8_t* bytes,
                                               uint32_t size) {
    if (!bytes || !size) {
        return host::fail(2, "corelib: missing implementation bytes");
    }
    host::ExecutionScope scope(context);
    if (scope.status()) {
        return scope.status();
    }
    return guarded([&]() -> int32_t {
        if (generation == context) {
            return host::fail(8, "corelib: cannot replace an active implementation");
        }
        bcl::net10::CoreLib candidate;
        if (candidate.activate(bytes, size) != bcl::net10::Error::None) {
            return host::fail(5, "corelib: incompatible implementation, layout or bindings");
        }
        core = candidate;
        generation = context;
        return 0;
    });
}

extern "C" int32_t novaclr_invoke_object_i32_v1(uint64_t context, uint64_t method,
                                                int32_t argument, int32_t* result) {
    if (!result) {
        return host::fail(2, "object: null output");
    }
    return invoke(context, method, 1, [&](const metadata::Image& image,
                                          const metadata::Method& entry) -> int32_t {
        gc::Heap heap;
        const auto outcome = vm::objects::execute(core, heap, image, entry.token, argument);
        if (outcome.status) {
            return report(outcome.status, outcome.token, outcome.il_offset, outcome.reason);
        }
        *result = outcome.value;
        return 0;
    });
}

#if defined(NOVACLR_WITH_AOT) && NOVACLR_WITH_AOT
extern "C" int32_t novaclr_invoke_aot_i32_v1(uint64_t context, uint64_t method,
                                             const int32_t* args, uint32_t count,
                                             int32_t* result, uint32_t* compiled_entries) {
    if (!result || !compiled_entries || (count && !args) ||
        static_cast<void*>(result) == static_cast<void*>(compiled_entries)) {
        return host::fail(2, "aot: invalid arguments or output buffers");
    }
    return invoke(context, method, count, [&](const metadata::Image& image,
                                              const metadata::Method& entry) -> int32_t {
        const auto& package = aot::generated();
        if (!aot::compatible(package, image)) {
            return host::fail(5, "aot: incompatible assembly or package");
        }
        const auto program = ir::compile(image, entry);
        struct Counted : aot::Plan {
            using Plan::Plan;
            uint32_t hits = 0;
        };
        Counted plan(image, program, package);
        for (const auto& slot : plan.slots()) {
            if (slot.reason != aot::Reason::Compiled || !slot.entry) {
                return host::fail(5, "aot: incomplete or incompatible method bindings");
            }
        }
        plan.on_aot = [](aot::Trace* trace, uint32_t) noexcept {
            ++static_cast<Counted*>(trace)->hits;
        };
        const auto outcome = interp::execute(program, args, count, plan.options());
        if (outcome.status) {
            return report(outcome.status, outcome.method ? outcome.method->token : entry.token,
                          outcome.il_offset, outcome.reason);
        }
        if (!plan.hits) {
            return host::fail(6, "aot: no compiled method entered");
        }
        *result = outcome.value;
        *compiled_entries = plan.hits;
        return 0;
    });
}
#endif
