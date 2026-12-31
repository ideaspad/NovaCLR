#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"
#include <string>
#include <string_view>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <vector>

namespace {

using namespace novaclr;

void check(bool condition, const char* description) {
    if (!condition) throw std::runtime_error(description);
}

struct Source {
    explicit Source(const std::filesystem::path& file) {
        std::ifstream stream(file, std::ios::binary);
        bytes.assign(std::istreambuf_iterator<char>(stream), {});
        check(!bytes.empty() && bytes.size() <= UINT32_MAX, "invalid fixture");
    }
    Bytes view() const { return {bytes.data(), static_cast<std::uint32_t>(bytes.size())}; }
    std::vector<std::uint8_t> bytes;
};

constexpr const char* names[]{"Override", "Direct", "Direct", "Boxed", "Constrained",
                              "DefaultBody", "Override", "Failure", "Failure", "Alias", "Alias",
                              "VirtualFailure", "VirtualFailure"};
constexpr std::int32_t args[]{5, 7, -3, 9, 2, 11, 4, 1, -5, 17, -11, 13, -7};


struct Trace {
    struct Step { std::uint32_t method, pc, il; };
    Step events[512]{};
    std::size_t size = 0;

    static void record(void* context, std::uint32_t method, std::uint32_t pc, std::uint32_t il) noexcept {
        auto& trace = *static_cast<Trace*>(context);
        if (trace.size < std::size(trace.events)) trace.events[trace.size] = {method, pc, il};
        ++trace.size;
    }
};

// An invocation deliberately interrupted after an observable effect must
// never resume or run a second initializer. Use a new scope for every cut.
void cutoffs(types::InstantiationTable& table, types::LayoutTable& layouts,
             const prepare::CallPlan& plan, bool stress, std::int32_t expected) {
    const std::int32_t x = 17;
    Trace reference;
    constexpr std::uint64_t seed = 19;
    for (std::size_t cut = 0; cut <= reference.size; ++cut) {
        vm::ManagedHeap heap(table, layouts);
        vm::StaticState state;
        runtime::ManagedServices services{table, layouts, heap, stress};
        const auto program = runtime::compile_calls(plan, state);
        runtime::CallStatus status;
        Trace observed;
        const auto limit = cut ? cut : std::size(observed.events);
        interp::Execution counter{limit, seed};
        counter.method_trace = Trace::record;
        counter.user = &observed;
        try {
            const auto actual = runtime::invoke_calls(program, state, &x, 1, counter, {}, &status, &services);
            check((!cut || cut == reference.size) && actual == expected, "wrong result or early return");
            check(status.started_initializer && status.collection_calls == 1 && !status.faulted,
                  "missing cold initializer");
            if (!cut) reference = observed;
        } catch (const Failure& f) {
            if (!cut || cut >= reference.size) throw;
            const auto& stop = reference.events[cut];
            const auto& owner = program.method(stop.method);
            check(f.code == Error::LimitExceeded && f.steps == seed + cut && counter.remaining == 0 &&
                  f.image_index == owner.image && f.token == owner.token && f.il_offset == stop.il &&
                  counter.method == stop.method, "incorrect cutoff location or charge");
            check(status.faulted == (status.managed_sites != 0), "unexpected committed-effect state");
            if (status.faulted) {
                interp::Execution retry{512};
                try {
                    runtime::invoke_calls(program, state, &x, 1, retry, {}, nullptr, &services);
                    check(false, "replayed interrupted invocation");
                } catch (const Failure& frozen) {
                    check(!retry.executed && frozen.steps == f.steps && frozen.code == f.code &&
                          frozen.token == f.token && frozen.image_index == f.image_index &&
                          frozen.il_offset == f.il_offset, "lost first failure or replayed an effect");
                }
            }
        }
        check(reference.size && reference.size <= std::size(reference.events) &&
              observed.size == (cut ? cut : reference.size) && counter.executed == seed + observed.size &&
              counter.remaining + counter.executed == limit + seed, "inconsistent cumulative charge");
        for (std::size_t i = 0; i < observed.size; ++i) {
            const auto& a = observed.events[i];
            const auto& b = reference.events[i];
            check(a.method == b.method && a.pc == b.pc && a.il == b.il, "mismatched execution prefix");
        }
    }
    std::fprintf(stderr, "entry=%u verified=%zu cutoffs including exact budget\n", plan.entry, reference.size);
}

// Change one immutable dependency at a time before publication. A rejected
// plan must leave the same domain usable, including any cached exception.
void reject_plan(const prepare::CallPlan& plan, vm::StaticState& state) {
    const auto bytes = state.retained_bytes();
    try {
        (void)runtime::compile_calls(plan, state);
    } catch (const Failure& failure) {
        check(failure.code == Error::Unsupported && !failure.steps &&
              state.retained_bytes() == bytes, "late or stateful plan rejection");
        return;
    }
    throw std::runtime_error("inconsistent initialization plan was published");
}

void publication(const types::BindingScope& scope, std::uint32_t client) {
    types::InstantiationTable table(scope);
    vm::StaticState state;
    const auto build = [&](const char* name) {
        const auto token = scope.image(client).resolve_i32("Pending.Entry", name, "i32(i32)");
        return prepare::plan_managed(table, table.entry({client, token}));
    };
    const auto original = build("Direct");
    const auto other = build("Constrained");
    types::MethodId selected = 0, alternate = 0;
    for (const auto& method : original.methods) {
        if (method.definition.image == client &&
            scope.image(client).method(method.definition.token).name == "Consume") {
            for (const auto& candidate : other.methods) {
                if (method.definition == candidate.definition && candidate.owner != method.owner) {
                    selected = method.id;
                    alternate = candidate.id;
                }
            }
        }
    }
    check(selected && alternate, "missing distinct closed implementations");
    const auto& root = table.method(original.entry);
    const auto owner = table.method(selected).owner;
    const auto init = table.initializer(owner);
    const auto second = table.initializer(table.method(alternate).owner);
    check(init && second && init != second && table.method(init).definition == table.method(second).definition,
          "expected two constructions of the same initializer");

    const auto check_method = [&](types::MethodId id, auto edit) {
        auto plan = original;
        for (auto& method : plan.methods) {
            if (method.id == id) {
                edit(method);
                reject_plan(plan, state);
                return;
            }
        }
        throw std::runtime_error("missing initialized method");
    };
    const auto check_type = [&](auto edit) {
        auto plan = original;
        for (auto& item : plan.types) {
            if (item.id == owner) {
                edit(item);
                reject_plan(plan, state);
                return;
            }
        }
        throw std::runtime_error("missing initialized type");
    };
    check_method(selected, [&](auto& method) { method.owner = root.owner; });
    check_method(selected, [&](auto& method) { method.definition = root.definition; });
    check_method(init, [&](auto& method) { method.definition = root.definition; });
    check_type([](auto& type) { type.before_field_init = !type.before_field_init; });
    check_type([](auto& type) { type.module = 0; });
    check_type([](auto& type) { type.initializer = 0; });
    check_type([&](auto& type) { type.initializer = second; });
    auto missing = original;
    const auto found = std::find_if(missing.methods.begin(), missing.methods.end(),
                                    [&](const auto& method) { return method.id == init; });
    check(found != missing.methods.end(), "missing initializer");
    missing.methods.erase(found);
    reject_plan(missing, state);
    auto field = original;
    check(!field.fields.empty(), "missing static field");
    auto& item = field.fields.front();
    item.reference = !item.reference;
    reject_plan(field, state);
    item.reference = !item.reference;
    item.thread_static = !item.thread_static;
    reject_plan(field, state);
    (void)runtime::compile_calls(original, state);
}

void exercise(const types::BindingScope& scope, std::uint32_t client, bool stress) {
    publication(scope, client);
    gc::ObjectRef cached[2]{};
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    vm::StaticState state;
    runtime::ManagedServices services{table, layouts, heap, stress};
    const auto& image = scope.image(client);
    for (std::size_t index = 0; index < std::size(names); ++index) {
        const auto entry = table.entry({client, image.resolve_i32("Pending.Entry", names[index], "i32(i32)")});
        const auto plan = prepare::plan_managed(table, entry);
        const auto program = runtime::compile_calls(plan, state);
        runtime::CallStatus status;
        interp::Execution counter{8192, 19};
        const auto value = runtime::invoke_calls(program, state, &args[index], 1, counter, {}, &status, &services);
        std::printf("%s,%d,%d\n", names[index], args[index], value);
        std::fprintf(stderr,"%s started=%d writes=%d handlers=%llu steps=%llu collections=%llu stress=%llu\n",
                     names[index], status.started_initializer, status.wrote_statics, status.handlers,
                     counter.executed - 19, status.collection_calls, status.stress_collections);
        check(!status.faulted && counter.remaining + counter.executed == 8211, "incorrect charge");
        constexpr bool cold[]{false, true, false, true, true, true, false, true, false, true, false, true, false};
        static_assert(std::size(cold) == std::size(names) && std::size(args) == std::size(names));
        const std::string_view method(names[index]);
        check(status.started_initializer == cold[index] && status.collection_calls == (cold[index] ? 1u : 0u),
              "initializer repeated or skipped");
        check(status.handlers == (method == "Failure" || method == "VirtualFailure" ? 1u : 0u),
              "wrong exception path");
        check(status.wrote_statics && (status.stress_collections != 0) == stress, "effect or stress missing");
        if (method == "Failure" || method == "VirtualFailure") {
            const auto slot = method == "Failure" ? 0u : 1u;
            bool found = false;
            for (const auto& type : plan.types) {
                const auto error = state.failure_root(type.id);
                if (!error.address) continue;
                check(!found && type.initializer && heap.heap().alive(error), "unexpected failure root");
                found = true;
                if (cold[index]) {
                    cached[slot] = error;
                    auto invalid = plan;
                    for (auto& copy : invalid.types) {
                        if (copy.id == type.id) copy.initializer = 0;
                    }
                    reject_plan(invalid, state);
                }
                check(cached[slot] == error && state.failure_root(type.id) == error,
                      "initializer exception identity changed");
            }
            check(found, "missing initializer failure");
        }
        if (cold[index] && (method == "Boxed" || method == "Alias" || method == "VirtualFailure")) {
            cutoffs(table, layouts, plan, stress, method == "Boxed" ? 2117 : 1017);
        }
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 5, "expected DLL, runtime, order, stress");
        const std::filesystem::path fx(argv[2]);
        const Source a(argv[1]), b(fx / "System.Private.CoreLib.dll"), c(fx / "System.Runtime.dll");
        const metadata::CliImage image(a.view());
        const loader::FrameworkInput core(b.view(), "win-x64"), runtime(c.view(), "win-x64");
        const auto reverse = std::string_view(argv[3]) == "reverse";
        const auto stress = std::string_view(argv[4]) == "stress";
        if (reverse) {
            const types::BindingScope scope({&runtime.image(), &core.image(), &image}, {&runtime, &core});
            exercise(scope, 2, stress);
        } else {
            const types::BindingScope scope({&image, &core.image(), &runtime.image()}, {&core, &runtime});
            exercise(scope, 0, stress);
        }
    } catch (const Failure& f) {
        std::fprintf(stderr, "%s token=%08x IL=%08x steps=%llu\n", f.reason, f.token, f.il_offset, f.steps);
        return 1;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 1;
    }
    return 0;
}
