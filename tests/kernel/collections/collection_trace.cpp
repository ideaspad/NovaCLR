#include "il/decode.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "types/layout_table.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <array>
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace novaclr;
using namespace novaclr::types;
using Location = std::pair<MethodId, std::uint32_t>;

void require(bool ok, const char* reason) {
    if (!ok) {
        throw std::runtime_error(reason);
    }
}

std::vector<std::uint8_t> read_file(const char* path) {
    std::ifstream input(path, std::ios::binary);
    require(input.good(), "missing input");
    return {std::istreambuf_iterator<char>{input}, std::istreambuf_iterator<char>{}};
}

Bytes view(const std::vector<std::uint8_t>& data) {
    require(data.size() <= UINT32_MAX, "oversized image");
    return {data.data(), static_cast<std::uint32_t>(data.size())};
}

enum Event { Add, Count, Factory, Current, Advance, Dispose, EventCount };

struct Trace {
    std::map<MethodId, Event> targets;
    std::map<Location, std::set<MethodId>> calls;
    std::map<MethodId, std::uint32_t> entered;
    std::set<Location> boxes;
    std::set<MethodId> unboxed;
    std::array<std::uint32_t, EventCount> entries{};
    std::array<std::uint32_t, EventCount> unboxed_entries{};
    std::array<Event, 16> sequence{};
    std::size_t observed = 0;
    std::uint32_t box_count = 0;
    MethodId first_factory = 0;
    bool distinct_factories = false;
    bool missing_entry = false;
    const std::set<MethodId>* pending = nullptr;

    static void record(void* user, MethodId id, std::uint32_t pc, std::uint32_t il) noexcept {
        auto& trace = *static_cast<Trace*>(user);
        if (trace.boxes.count({id, il})) {
            ++trace.box_count;
        }
        const auto call = trace.calls.find({id, il});
        if (call != trace.calls.end()) {
            trace.missing_entry |= trace.pending != nullptr;
            trace.pending = &call->second;
        }
        if (pc != 0 || !trace.pending || !trace.pending->count(id)) {
            return;
        }
        trace.pending = nullptr;
        const auto found = trace.targets.find(id);
        if (trace.observed < trace.sequence.size()) {
            trace.sequence[trace.observed] = found->second;
        }
        ++trace.observed;
        ++trace.entries[found->second];
        if (trace.unboxed.count(id)) {
            ++trace.unboxed_entries[found->second];
        }
        ++trace.entered.find(id)->second;
        if (found->second == Factory) {
            if (!trace.first_factory) {
                trace.first_factory = id;
            }
            trace.distinct_factories |= trace.first_factory != id;
        }
    }
};

Trace inspect(InstantiationTable& table, const prepare::CallPlan& plan, bool framework) {
    Trace result;
    const auto& scope = table.scope();
    constexpr std::array<std::string_view, EventCount> names{
        "Add", "get_Count", "GetEnumerator", "get_Current", "MoveNext", "Dispose"
    };
    for (const auto& edge : plan.dispatch.targets()) {
        const auto& [caller, offset, declaration, receiver] = edge.first;
        if (table.method(caller).definition.image != 0) {
            continue;
        }
        const auto& chosen = edge.second;
        const auto slot = table.method(declaration).definition;
        const auto body = table.method(chosen.method).definition;
        const auto name = scope.image(slot.image).method(slot.token).name;
        for (std::size_t i = 0; i < names.size(); ++i) {
            if (name != names[i]) {
                continue;
            }
            require(slot.image == scope.core_library(), "non-framework interface declaration");
            require(framework ? body.image == scope.core_library() : body.image == 0,
                    "wrong implementation image");
            // The empty iterator inherits MoveNext and Dispose from a base.
            const auto owner = table.method(chosen.method).owner;
            require((owner == receiver || (framework && (i == Advance || i == Dispose) &&
                                           owner == table.base_type(receiver))) &&
                    chosen.explicit_implementation == (framework && i == Factory),
                    "wrong collection method owner or explicit mapping");
            if (table.is_value_type(receiver)) {
                require(chosen.receiver == ReceiverAction::Unbox, "boxed receiver was not unboxed");
                result.unboxed.insert(chosen.method);
            } else {
                require(chosen.receiver == ReceiverAction::Object, "reference receiver was adjusted");
            }
            // No optional dispatch cache exists. Recompute each exact interface
            // slot independently, then compare with the immutable prepared edge.
            const auto uncached = resolve_virtual(table, declaration, receiver);
            require(uncached.method == chosen.method && uncached.receiver == chosen.receiver &&
                    uncached.explicit_implementation == chosen.explicit_implementation,
                    "uncached target or receiver adjustment differs");
            std::fprintf(stderr, "caller=%u IL_%04x slot=%08x receiver=%u target=%u:%08x action=%u\n",
                         caller, offset, slot.token, receiver, body.image, body.token,
                         static_cast<unsigned>(chosen.receiver));
            result.targets.emplace(chosen.method, static_cast<Event>(i));
            result.calls[{caller, offset}].insert(chosen.method);
            result.entered.emplace(chosen.method, 0);
        }
    }
    for (const auto& method : plan.methods) {
        const auto it = result.targets.find(method.id);
        if (method.definition.image != 0 && (it == result.targets.end() || it->second != Factory)) {
            continue;
        }
        // Count only fixture boxes and the observed enumerator factory's
        // box instruction. Unrelated internal conversions are not iterators.
        const auto& image = scope.image(method.definition.image);
        for (const auto& op : il::decode(image.body(method.definition.token).il)) {
            if (op.code == il::Code::Box) {
                result.boxes.emplace(method.id, op.il_offset);
            }
        }
    }
    return result;
}

// These are controls on eligibility, not additional claims of compatibility.
// Check them in the same table as a proven loop to expose leaked assumptions.
void check_conflict(InstantiationTable& table, const char* name) {
    const auto token = table.scope().image(0).resolve_i32("CollectionCases.Workload", name, "i32(i32)");
    prepare::CallPlan plan{};
    try {
        plan = prepare::plan_managed(table, table.entry({0, token}));
    } catch (const Failure& failure) {
        if (failure.code != Error::Unsupported || failure.steps) throw;
        std::fprintf(stderr, "control=%s rejected before execution at %08x IL_%04x\n",
                     name, failure.token, failure.il_offset);
        return;
    }
    for (const auto& method : plan.methods) {
        if (method.definition != Definition{1, 0x0600a48f}) continue;
        for (const auto& proof : method.checked.proofs) {
            require(proof.il_offset != 0x18, "version check consumed stale evidence");
        }
    }
    LayoutTable layouts(table);
    vm::StaticState statics;
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap, true};
    const auto program = runtime::compile_calls(plan, statics);
    for (std::int32_t x : {7, -1}) {
        interp::Execution ledger{100000};
        runtime::CallStatus status;
        const auto observed = runtime::invoke_calls(program, statics, &x, 1, ledger, {}, &status, &services);
        const auto expected = std::string_view(name) == "Repeated" ? 2 * x + 4 : x < 0 ? 43 : 1;
        require(observed == expected, "mutation control produced a wrong result");
    }
}

void run(const BindingScope& scope, std::string_view name, std::int32_t input, bool rebuild) {
    InstantiationTable table(scope);
    const bool original = name == "Dispatch";
    const auto type = original ? "Nova.Tests.KernelCases" : "CollectionCases.Workload";
    const auto token = scope.image(0).resolve_i32(type, name, "i32(i32)");
    const auto plan = prepare::plan_managed(table, table.entry({0, token}));
    const bool empty = name == "Empty";
    const bool alternate = name == "Alternate";
    const bool framework = !alternate && name != "CursorFault";
    const bool fault = name == "ListFault" || name == "CursorFault";
    const auto target_map = inspect(table, plan, framework);
    LayoutTable layouts(table);
    vm::StaticState statics;
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap, true};
    const auto program = runtime::compile_calls(plan, statics);
    if (name == "One") {
        check_conflict(table, "MixedWrite");
        check_conflict(table, "Repeated");
    }
    for (int repeat = 0; repeat < (rebuild ? 1 : 2); ++repeat) {
        auto trace = target_map;
        interp::Execution ledger{100000};
        ledger.user = &trace;
        ledger.method_trace = Trace::record;
        runtime::CallStatus status;
        const auto result = runtime::invoke_calls(program, statics, &input, 1, ledger, {}, &status, &services);
        const auto& counts = trace.entries;
        const char* mode = rebuild ? "rebuild" : repeat ? "reuse" : "fresh";
        for (const auto& item : trace.entered) {
            const auto def = table.method(item.first).definition;
            std::fprintf(stderr, "mode=%s method=%u:%08x entries=%u\n",
                         mode, def.image, def.token, item.second);
        }
        std::printf("%s,%d,%u,%u,%u,%u,%u,%u,%u,%llu,%llu,%llu,%llu\n",
                    mode, result, counts[Add], counts[Count],
                    counts[Factory], counts[Current], counts[Advance], counts[Dispose],
                    trace.box_count, status.collection_calls, status.stress_collections,
                    status.cleanups, status.handlers);
        const auto loops = alternate ? 2u : 1u;
        const auto items = empty ? 0u : loops;
        std::size_t position = 0;
        const auto expect = [&](Event expected) {
            require(position < trace.observed && position < trace.sequence.size() &&
                    trace.sequence[position] == expected, "wrong interface execution order");
            ++position;
        };
        if (framework && !empty) {
            expect(Add);
        }
        if (original) {
            expect(Count);
        }
        for (unsigned i = 0; i < loops; ++i) {
            expect(Factory);
            expect(Advance);
            if (!empty) {
                expect(Current);
                if (!fault) {
                    expect(Advance);
                }
            }
            expect(Dispose);
        }
        require(position == trace.observed, "extra collection calls");
        require(!status.faulted && status.interpreted_entries && !status.compiled_entries &&
                status.stress_collections && status.collection_calls == (original ? 0u : items),
                "wrong execution or GC path");
        require(counts[Add] == (framework && !empty ? 1u : 0u) && counts[Factory] == loops &&
                counts[Count] == (original ? 1u : 0u) &&
                counts[Advance] == (fault ? 1u : loops + items) && counts[Current] == items &&
                counts[Dispose] == loops && status.cleanups == loops && status.handlers == (fault ? 1u : 0u),
                "wrong collection call or cleanup count");
        require(!trace.missing_entry && !trace.pending && trace.distinct_factories == alternate,
                "receiver selection or implementation entry mismatch");
        const auto boxed_iterator = alternate || (framework && !empty);
        const auto& unboxed = trace.unboxed_entries;
        require(!unboxed[Add] && !unboxed[Count] && unboxed[Factory] == (alternate ? 1u : 0u) &&
                unboxed[Advance] == (boxed_iterator ? (fault ? 1u : 2u) : 0u) &&
                unboxed[Current] == (boxed_iterator ? 1u : 0u) &&
                unboxed[Dispose] == (boxed_iterator ? 1u : 0u), "wrong iterator receiver branch");
        require(trace.box_count == (alternate ? 2u : framework && !empty ? 1u : 0u),
                "unexpected enumerator boxing");
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 3, "expected method and i32 argument");
        const std::string_view value = argv[2];
        std::int32_t input = 0;
        const auto parsed = std::from_chars(value.data(), value.data() + value.size(), input);
        require(parsed.ec == std::errc{} && parsed.ptr == value.data() + value.size(), "invalid argument");
        const bool original = std::string_view(argv[1]) == "Dispatch";
        const metadata::CliImage cases(view(read_file(original ? "KernelCases.dll" : "CollectionCases.dll")));
        const loader::FrameworkInput core(view(read_file("System.Private.CoreLib.dll")), "win-x64");
        const loader::FrameworkInput runtime(view(read_file("System.Runtime.dll")), "win-x64");
        const loader::FrameworkInput collections(view(read_file("System.Collections.dll")), "win-x64");
        const BindingScope scope({&cases, &core.image(), &runtime.image(), &collections.image()},
                                 {&core, &runtime, &collections});
        std::puts("Mode,Result,Add,Count,GetEnumerator,Current,MoveNext,Dispose,Boxes,Collect,Stress,Cleanups,Handlers");
        run(scope, argv[1], input, false);
        run(scope, argv[1], input, true);
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "image %u token %08x IL_%04x: %s\n", failure.image_index,
                     failure.token, failure.il_offset, failure.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
