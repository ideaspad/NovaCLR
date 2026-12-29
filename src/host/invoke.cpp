#include "invoke.h"

#include "context.h"
#include "diagnostic.h"
#include "novaclr.h"
#include "vm/typed/module_index.h"
#include "vm/registry.h"
#include "vm/managed_calls.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>
#include <new>
#include <optional>
#include <unordered_map>
#include <vector>

namespace novaclr::host {
namespace {

struct ImageState {
    vm::typed::StaticState statics;
    std::optional<std::vector<bool>> needs_initialization;
};

// The public context has one owner. Each successful load owns a distinct,
// immovable image until context close, even for identical DLL bytes. Key by
// that lifetime, not by MVID, assembly name, method handle or metadata token.
struct Invocations {
    std::shared_ptr<vm::typed::ArrayStatics> arrays = vm::typed::create_array_statics();
    std::shared_ptr<vm::typed::ManagedProcessState> process = std::make_shared<vm::typed::ManagedProcessState>();
    vm::typed::ModuleIndex metadata_index;
    std::unordered_map<uint64_t, ir::Program> entries;
    std::unordered_map<const metadata::Image*, ImageState> images;
    size_t bytes = 0;
};

thread_local std::unique_ptr<Invocations> invocations;
constexpr size_t cache_limit = 128u * 1024 * 1024;
constexpr uint32_t max_batch_count = 65536;

std::vector<bool> initializer_checks(const metadata::Image& image) {
    if (std::none_of(image.methods.begin(), image.methods.end(),
                     [](const auto& method) { return method.name == ".cctor"; })) {
        return {};
    }
    // Static field operations already require the typed interpreter. For
    // BeforeFieldInit types, calls without field access can defer initialization.
    constexpr uint32_t before_field_init = 0x00100000;
    constexpr uint32_t module_type = 0x02000001;
    const vm::typed::Module module(image);
    const bool module_init = module.classes.at(module_type).initializer != 0;
    std::vector<bool> checks;
    checks.reserve(image.methods.size());
    for (const auto& method : image.methods) {
        const uint32_t owner = module.owners.at(method.token);
        const bool has_init = module.classes.at(owner).initializer != 0;
        checks.push_back(module_init || (has_init &&
            (module.tables.get(2, owner & 0x00ffffff, 0) & before_field_init) == 0));
    }
    return checks;
}

bool needs_initializer(const metadata::Image& image, ImageState& state,
                       const ir::Program& program) {
    if (!state.needs_initialization) {
        state.needs_initialization = initializer_checks(image);
    }
    const auto& checks = *state.needs_initialization;
    if (checks.empty()) {
        return false;
    }
    // A pure i32 entry can reach a different class through several calls.
    // Select typed execution before publishing any scalar cache entry.
    return std::any_of(program.functions.begin(), program.functions.end(),
                       [&](const auto& fn) {
                           return fn.image == &image && checks.at((fn.method->token & 0x00ffffff) - 1);
                       });
}

const metadata::Method* method_at(const metadata::Image& image, uint32_t token) noexcept {
    const uint32_t rid = token & 0x00ffffff;
    return (token >> 24) == 0x06 && rid && rid <= image.methods.size()
        ? &image.methods[rid - 1] : nullptr;
}

int32_t report(const metadata::Image& image, const metadata::Method& method,
               int32_t status, uint32_t il_offset, const char* reason,
               uint32_t row = UINT32_MAX, const ir::Error* error = nullptr) noexcept {
    char location[24]{};
    if (row != UINT32_MAX) {
        std::snprintf(location, sizeof(location), "row=%u ", row);
    }
    // Leave room past the TLS buffer limit so fail() can detect a partial UTF-8 tail.
    char message[1028]{};
    // Keep the caller's call site first and qualify both tokens by their own image.
    const auto* caller = error && error->caller_image
        ? method_at(*error->caller_image, error->caller_token) : nullptr;
    const auto& primary = caller ? *caller : method;
    const auto& owner = caller ? *error->caller_image : image;
    const int used = std::snprintf(message, sizeof(message), "invoke: %s0x%08X IL_%04X: %s [%s!%s.%s]",
                                   location, primary.token, caller ? error->caller_il : il_offset,
                                   reason ? reason : "execution failed", owner.module_name.c_str(),
                                   primary.type.c_str(), primary.name.c_str());
    if (caller && used > 0 && static_cast<size_t>(used) < sizeof(message)) {
        std::snprintf(message + used, sizeof(message) - used, " origin=0x%08X IL_%04X [%s!%s.%s]",
                      method.token, il_offset, image.module_name.c_str(), method.type.c_str(), method.name.c_str());
    }
    return fail(status, message);
}

// Both interpreters use the same output transaction. A row may return a
// failure or throw an ir::Error, neither of which commits earlier results.
template<typename Run>
int32_t execute_batch(const int32_t* args, uint32_t arg_count, uint32_t batch_count,
                      int32_t* results, Run run) {
    // Stage all rows before committing. An early store could corrupt a later
    // row's arguments when results overlaps args, even for a successful batch.
    constexpr uint32_t local_capacity = 64;
    int32_t local[local_capacity];
    std::unique_ptr<int32_t[]> storage;
    if (batch_count > local_capacity) {
        storage.reset(new int32_t[batch_count]);
    }
    int32_t* pending = storage ? storage.get() : local;
    for (uint32_t row = 0; row < batch_count; ++row) {
        // Each call creates a fresh execution, including its own step count.
        const int32_t status = run(args, pending[row], row);
        if (status != 0) {
            return status;
        }
        if (arg_count != 0) {
            args += arg_count;
        }
    }
    std::memcpy(results, pending, batch_count * sizeof(*pending));
    return 0;
}

// Select a backend only during verification. Keep the scalar compiler's
// diagnostic unless typed validation progressed further in the call graph.
vm::typed::Plan compile_typed(const metadata::Image& image, const metadata::Method& entry,
                              const ir::Error& original, const vm::Registry& registry) {
    try {
        return invocations->metadata_index.compile(image, entry, registry.loaded_images());
    } catch (const ir::Error& error) {
        // MethodDef tokens and IL offsets are relative to one image. A
        // verified entry can lead to a rejection in a different method
        // (including a closed generic helper) before any code has run.
        const auto* first = original.image ? original.image : &image;
        const auto* next = error.image ? error.image : &image;
        const bool same = first == next && original.token == error.token;
        // A local helper can stop scalar verification before a registered
        // dependency is visited. Prefer the typed failure in that dependency
        // only when both locations identify actual methods. Keep the original
        // ordering for two different local helpers or an external first error.
        const bool crossed_image = first != next && method_at(*first, original.token);
        const bool advanced = same ? error.il_offset > original.il_offset :
            first == &image && (original.token == entry.token || crossed_image) &&
            method_at(*next, error.token);
        if (error.status == 5 && !advanced) {
            throw original;
        }
        throw;
    } catch (const metadata::ParseError& error) {
        if (error.status == 5) {
            throw original;
        }
        throw;
    }
}

}  // namespace

void invalidate_programs() noexcept {
    if (invocations) {
        invocations->entries.clear();
        invocations->bytes = 0;
    }
}

void close_invocations() noexcept {
    invocations.reset();
}

const ir::Program* cached_program(uint64_t method) noexcept {
    if (!invocations) {
        return nullptr;
    }
    const auto found = invocations->entries.find(method);
    return found == invocations->entries.end() ? nullptr : &found->second;
}

namespace {

// Scalar and batch share the owner, method and IR checks. Keep the execution
// scope active until every requested row has completed or one has failed.
int32_t invoke_checked(uint64_t context, uint64_t method, const int32_t* args,
                       uint32_t count, int32_t* result, const interp::Options& options,
                       uint32_t rows, bool batch) noexcept {
    if (!result || (count != 0 && !args)) {
        return fail(2, "invoke: invalid argument or result buffer");
    }
    const metadata::Image* image = nullptr;
    const metadata::Method* entry = nullptr;
    const int32_t status = find_method(context, method, image, entry);
    if (status != 0) {
        return status;
    }
    if (count != entry->parameter_count) {
        return fail(2, "invoke: argument count does not match signature");
    }
    vm::Registry* registry = nullptr;
    const auto access = get_registry(context, registry);
    if (access != 0) return access;
    ExecutionScope scope(context);
    if (scope.status() != 0) {
        return scope.status();
    }
    uint32_t error_row = batch ? 0u : UINT32_MAX;
    try {
        const ir::Program* program = cached_program(method);
        if (!program) {
            if (!invocations) {
                invocations = std::make_unique<Invocations>();
            }
            ImageState& state = invocations->images[image];
            state.statics.arrays = invocations->arrays;
            state.statics.process = invocations->process;
            ir::Program verified;
            std::optional<ir::Error> unsupported;
            try {
                auto calls = invocations->metadata_index.managed(registry->loaded_images());
                verified = calls ? calls->compile(*image, *entry) : ir::compile(*image, *entry);
            } catch (const ir::Error& original) {
                if (original.status != 5) {
                    throw;
                }
                unsupported = original;
            }
            if (unsupported || needs_initializer(*image, state, verified)) {
                // Typed frames have no scalar backend-selection or observer
                // hooks. Never silently bypass a requested hook.
                if (options.select || options.on_enter || options.on_call || options.on_safepoint) {
                    if (unsupported) {
                        throw *unsupported;
                    }
                    return report(*image, *entry, 5, 0, "scalar hooks cannot run type initializers",
                                  error_row);
                }
                // Only the immutable module index can be reused. Typed plans
                // and their verification stay local to this invocation.
                const auto plan = unsupported ? compile_typed(*image, *entry, *unsupported, *registry)
                    : invocations->metadata_index.compile(*image, *entry, registry->loaded_images());
                vm::typed::StaticImages images;
                for (const auto& item : plan.closed_owners) {
                    const auto* source = item.second.defining_image;
                    if (!source) continue;
                    if (!images.generation)
                        images.generation = invocations->metadata_index.managed(registry->loaded_images()).get();
                    auto& statics = invocations->images[source].statics;
                    statics.process = invocations->process;
                    images.states.emplace(source, &statics);
                }
                const uint32_t depth = std::min(options.max_depth, interp::depth_limit);
                const auto run = [&](const int32_t* input, int32_t& value, uint32_t row) {
                    error_row = row;
                    // Static writes are managed side effects, independent of
                    // the all-or-nothing host result buffer transaction.
                    value = images.states.empty()
                        ? vm::typed::execute(plan, input, count, options.budget, depth, &state.statics)
                        : vm::typed::execute_with_images(plan, input, count, options.budget, depth,
                                                         state.statics, images, [](const metadata::Image& peer) {
                                                             return &invocations->images[&peer].statics;
                                                         });
                    return int32_t{0};
                };
                if (batch) {
                    return execute_batch(args, count, rows, result, run);
                }
                return run(args, *result, UINT32_MAX);
            }
            const size_t bytes = program_size(verified, cache_limit);
            if (bytes > cache_limit - invocations->bytes) {
                return fail(7, "invoke: verified program cache limit");
            }
            program = &invocations->entries.emplace(method, std::move(verified)).first->second;
            invocations->bytes += bytes;
        }
        const auto run = [&](const int32_t* input, int32_t& value, uint32_t row) {
            const interp::Result outcome = interp::execute(*program, input, count, options);
            if (outcome.status != 0) {
                return report(outcome.image ? *outcome.image : *image, outcome.method ? *outcome.method : *entry,
                              outcome.status, outcome.il_offset, outcome.reason, row);
            }
            value = outcome.value;
            return int32_t{0};
        };
        if (batch) {
            return execute_batch(args, count, rows, result, run);
        }
        return run(args, *result, UINT32_MAX);
    } catch (const ir::Error& error) {
        const auto& owner = error.image ? *error.image : *image;
        const auto* origin = method_at(owner, error.token);
        return report(origin ? owner : *image, origin ? *origin : *entry, error.status, error.il_offset,
                      error.reason, error_row, origin ? &error : nullptr);
    } catch (const metadata::ParseError& error) {
        char message[512]{};
        std::snprintf(message, sizeof(message), "invoke: file_offset=%zu: %s",
                      error.offset, error.reason);
        return fail(error.status, message);
    } catch (const std::bad_alloc&) {
        return fail(7, "invoke: allocation failed");
    } catch (...) {
        return fail(6, "invoke: unexpected native failure");
    }
}

}  // namespace

int32_t invoke(uint64_t context, uint64_t method, const int32_t* args,
               uint32_t count, int32_t* result, const interp::Options& options) noexcept {
    return invoke_checked(context, method, args, count, result, options, 1, false);
}

int32_t invoke_batch(uint64_t context, uint64_t method, const int32_t* args,
                     uint32_t arg_count, uint32_t batch_count, int32_t* results,
                     const interp::Options& options) noexcept {
    if (batch_count == 0 || batch_count > max_batch_count ||
        arg_count > SIZE_MAX / sizeof(int32_t) / batch_count) {
        return fail(2, "invoke: invalid batch dimensions");
    }
    return invoke_checked(context, method, args, arg_count, results, options, batch_count, true);
}

}  // namespace novaclr::host

extern "C" int32_t novaclr_invoke_i32(uint64_t context, uint64_t method,
                                      const int32_t* args, uint32_t count, int32_t* result) {
    return novaclr::host::invoke(context, method, args, count, result, {});
}

extern "C" int32_t novaclr_invoke_i32_batch(uint64_t context, uint64_t method,
                                            const int32_t* args, uint32_t arg_count,
                                            uint32_t batch_count, int32_t* results) {
    return novaclr::host::invoke_batch(context, method, args, arg_count, batch_count, results, {});
}
